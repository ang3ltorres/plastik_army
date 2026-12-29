#include "pointer.hpp"

#include <numbers>

// Finger positions are already in logical HUD space. Share picking and
// dispatch with the mouse without converting through a window-sized event.
static void Pointer(Game& g, Vec2 p, bool down, bool right = false, unsigned clicks = 1)
{
	const Uint8 button = right ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
	CommandPointer{g,p,button,down,clicks,SDL_GetModState()}.Handle();
}

float TouchControls::Distance(Vec2 a, Vec2 b)
{
	return std::hypot(a.x-b.x,a.y-b.y);
}

void TouchControls::Begin(Game& g, Finger& finger)
{
	// Once two fingers own the camera a resting thumb must not issue an order.
	for (const auto& other : fingers)
		if (other.id && other.gesture==Gesture::Pinch)
		{
			finger.gesture = Gesture::Button;
			return;
		}
	if (PressButton(g,finger)) return;
	const auto p = finger.start;
	if (squads && !g.GroupAt(p)) squads = false;
	if (!g.mission.Strategic())
	{
		finger.gesture = p.x<g.Width()*.4f && !g.mission.Local().defense ? Gesture::Move : Gesture::Look;
		return;
	}
	for (auto& other : fingers)
		if (&other!=&finger && other.id && (other.gesture==Gesture::Tap || other.gesture==Gesture::Pan))
		{
			finger.gesture = other.gesture = Gesture::Pinch;
			return;
		}
	g.mouse = p;
}

void TouchControls::Pinch(Game& g, const Finger& finger, Vec2 previous, bool released)
{
	for (auto& other : fingers)
	{
		if (&other==&finger || !other.id || other.gesture!=Gesture::Pinch) continue;
		if (released)
		{
			// Consume the partner's release too, without sending a click.
			other.gesture = Gesture::Button;
			return;
		}
		const auto p = finger.position, q = other.position;
		const float old = Distance(previous,q), span = Distance(p,q);
		if (std::min(span,old)<30) return;
		const float angle = std::atan2(p.y-q.y,p.x-q.x)-std::atan2(previous.y-q.y,previous.x-q.x);
		g.strategy.Orbit(-std::remainder(angle,2*std::numbers::pi_v<float>),(previous.y-p.y)/560);
		g.strategy.Wheel(std::log(span/old)/-std::log(.83f),{});
		return;
	}
}

void TouchControls::Tap(Game& g, const Finger& finger, Uint64 now)
{
	const auto p = finger.position;
	const bool held = now-finger.began>=400;
	if (squads)
	{
		if (const auto group = g.GroupAt(p))
		{
			if (held) g.SelectGroup(group,g.Selection() ? Game::GroupAction::Save : Game::GroupAction::Reset);
			else g.GroupShortcut(group,SDL_KMOD_NONE,false);
		}
		squads = order = false;
		return;
	}
	const bool right = held || ((order || g.groundOrder!=Action::Move) && p.y>=57 && p.y<536);
	const bool twice = !right && lastTapTime && now-lastTapTime<=370 && Distance(lastTap,p)<25;
	lastTap = p;
	lastTapTime = right || twice ? 0 : now;
	order = false;
	Pointer(g,p,true,right,twice ? 2 : 1);
	Pointer(g,p,false,right);
}

void TouchControls::Drag(Game& g, Finger& finger, Vec2 previous, Uint64 now, bool released)
{
	const auto p = finger.position;
	if (finger.gesture==Gesture::Tap)
	{
		// Small movements are still taps. Decide what a drag does only
		// when it crosses the threshold, then keep that choice until release.
		if (Distance(finger.start,p)<=10)
		{
			if (released) Tap(g,finger,now);
			return;
		}
		if (g.ChartVisible() && g.minimap.Contains(finger.start)) finger.gesture = Gesture::Map;
		else if (g.debug.open && g.debug.Contains(finger.start)) finger.gesture = Gesture::Button;
		else if (g.placement || (g.debug.Building() && (g.debug.Card().type==Structure::Wall ||
			g.debug.Card().type==Structure::WirePost))) finger.gesture = Gesture::Place;
		else finger.gesture = now-finger.began>=300 ? Gesture::Box : Gesture::Pan;
		const bool line = g.debug.Building() || g.placement==Structure::Wall || g.placement==Structure::WirePost;
		if (finger.gesture==Gesture::Box || (finger.gesture==Gesture::Place && line))
			Pointer(g,finger.start,true);
	}
	g.mouse = p;
	if (finger.gesture==Gesture::Pan)
		g.strategy.Grab({previous.x-g.Width()/2,previous.y-320},{p.x-g.Width()/2,p.y-320});
	else if (finger.gesture==Gesture::Map) g.ChartPan(p);
	else if (released)
	{
		if (finger.gesture==Gesture::Place && !g.wallStart) Pointer(g,p,true);
		Pointer(g,p,false);
	}
}

bool TouchControls::Event(Game& g, const SDL_Event& event)
{
	// SDL also generates a left mouse button for the first finger. Only
	// let that synthetic click reach the ordinary menu and pause screens.
	if (event.type==SDL_EVENT_MOUSE_MOTION)
	{
		if (event.motion.which==SDL_TOUCH_MOUSEID) return true;
		if (!g.mission.Strategic()) g.Look(event.motion.xrel,event.motion.yrel);
		return false;
	}
	if (event.type==SDL_EVENT_MOUSE_BUTTON_DOWN || event.type==SDL_EVENT_MOUSE_BUTTON_UP)
	{
		if (event.button.which==SDL_TOUCH_MOUSEID) return true;
		if (event.button.button==SDL_BUTTON_LEFT && !g.mission.Strategic())
		{
			mouseFire = event.button.down;
			if (mouseFire) g.shotRequested = true;
		}
		return false;
	}
	if (!g.placement) queue = false;
	if (squads && !g.ShowGroups()) squads = false;
	const bool down = event.type==SDL_EVENT_FINGER_DOWN;
	const bool up = event.type==SDL_EVENT_FINGER_UP;
	const bool cancel = event.type==SDL_EVENT_FINGER_CANCELED;
	if (!down && !up && !cancel && event.type!=SDL_EVENT_FINGER_MOTION) return false;
	if (g.flight.Active() || cancel)
	{
		*this = {};
		g.dragging = g.minimap.dragging = g.shotRequested = false;
		g.wallStart.reset();
		return true;
	}
	const auto& f = event.tfinger;
	const Vec2 p{f.x*g.Width(),f.y*640};
	auto* finger = std::ranges::find(fingers,down ? SDL_FingerID{} : f.fingerID,&Finger::id);
	if (finger==std::end(fingers)) return true;
	const auto now = f.timestamp/1'000'000;
	if (down)
	{
		*finger = {f.fingerID,Gesture::Tap,p,p,now};
		Begin(g,*finger);
		return true;
	}
	const Vec2 previous = finger->position;
	finger->position = p;
	if (up) finger->id = 0;
	switch (finger->gesture)
	{
	case Gesture::Fire:
	case Gesture::Look:
		g.Look((p.x-previous.x)*1.7f,(p.y-previous.y)*1.7f);
		break;
	case Gesture::Pinch:
		Pinch(g,*finger,previous,up);
		break;
	case Gesture::Tap:
	case Gesture::Pan:
	case Gesture::Box:
	case Gesture::Map:
	case Gesture::Place:
		Drag(g,*finger,previous,now,up);
		break;
	default: break; // Held controls are sampled by Buttons().
	}
	return true;
}

unsigned TouchControls::Buttons() const
{
	unsigned buttons = mouseFire ? unsigned(Player::Fire) : 0u;
	for (const auto& t : fingers)
	{
		if (!t.id) continue;
		switch (t.gesture)
		{
		case Gesture::Fire: buttons |= Player::Fire; break;
		case Gesture::Hit: buttons |= Player::Melee; break;
		case Gesture::Up: buttons |= Player::Climb; break;
		case Gesture::Down: buttons |= Player::Land; break;
		case Gesture::Move:
		{
			const float dx = t.position.x-t.start.x, dy = t.position.y-t.start.y;
			const float radius = Distance(t.position,t.start);
			const float dead = std::max(10.f,radius*.38f);
			if (dx>dead) buttons |= Player::Right;
			if (dx<-dead) buttons |= Player::Left;
			if (dy>dead) buttons |= Player::Back;
			if (dy<-dead) buttons |= Player::ForwardKey;
			if (radius>64) buttons |= Player::Sprint;
			break;
		}
		default: break;
		}
	}
	return buttons;
}
