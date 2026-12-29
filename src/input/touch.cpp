#include "pointer.hpp"

#include <numbers>
#include <utility>

// Finger positions are already in logical HUD space. Share picking and
// dispatch with the mouse without converting through a window-sized event.
static void Pointer(Game& g, Vec2 p, bool down, bool right = false, unsigned clicks = 1)
{
	const Uint8 button = right ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
	CommandPointer{g,p,button,down,clicks,SDL_GetModState(),true}.Handle();
}

float TouchControls::Distance(Vec2 a, Vec2 b)
{
	return std::hypot(a.x-b.x,a.y-b.y);
}

void TouchControls::Begin(Game& g, Finger& finger)
{
	if (g.mission.Strategic())
	{
		// A second finger takes over a pending long press before either
		// finger can click a command or a button beneath the pinch.
		for (auto& other : fingers)
		{
			if (&other==&finger || !other.id) continue;
			if (other.gesture==Gesture::Tap || other.gesture==Gesture::Pan)
			{
				popup = {};
				lastTap = {};
				finger.gesture = other.gesture = Gesture::Pinch;
			}
			else finger.gesture = Gesture::Button;
			return;
		}
		if (popup.menu!=Menu::None)
		{
			finger.gesture = Gesture::Popup;
			return;
		}
	}
	if (PressButton(g,finger))
	{
		lastTap = {};
		return;
	}
	const auto p = finger.start;
	if (squads && !g.GroupAt(p)) squads = false;
	if (!g.mission.Strategic())
	{
		const bool steering = std::ranges::any_of(fingers,[](const Finger& t) {
			return t.id && t.gesture==Gesture::Move;
		});
		finger.gesture = p.x<g.Width()*.4f && !g.mission.Local().defense && !steering ? Gesture::Move : Gesture::Look;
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

// Capture HUD touches consistently for taps, long presses and drags.
// The chart has its own pan gesture and also accepts destinations.
static bool HudAt(Game& g, Vec2 p)
{
	if (p.y<57 || g.AlertAt(p) || (g.touch.squads && g.GroupAt(p))) return true;
	if (g.ChartVisible() && g.minimap.Contains(p)) return false;
	if (p.y>=536 && p.y>=g.FieldBottom(true)) return true;
	if (g.debug.open) return g.debug.Contains(p);
	if (Contains(g.MeltButton(),p) && g.SelectedMelt()) return true;
	return PickBuild(p,g.Width())>=0 && g.mission.Builder(g.mission.Side());
}

static bool HasTruck(const Game& g, UnitMask units)
{
	for (;units;units.DropFirst())
	{
		const auto* tank = g.mission.roster[unsigned(g.First())+units.First()].tank;
		if (tank && tank->Collector()) return true;
	}
	return false;
}

bool TouchControls::OpenOrders(Game& g, Vec2 p)
{
	auto& m = g.mission;
	if (squads || HudAt(g,p)) return false;
	const auto owner = CurrentSelection(g);
	if (!owner.units && (owner.building<0 || !Defense(m.buildings[unsigned(owner.building)].type))) return false;
	const bool chart = g.ChartVisible() && g.minimap.Contains(p);
	const auto goal = chart ? g.minimap.World(p) : g.Unproject(p);
	if (std::max(std::abs(goal.x),std::abs(goal.z))>g.strategy.extent) return false;
	g.strategy.Stop();
	lastTap = {};
	popup = {Menu::Orders,owner,p,goal};
	if (!chart && owner.units)
	{
		const int ally = g.Pick(p,0,18);
		if (ally>=0 && !m.roster[unsigned(ally)].selected) popup.escort = ally;
	}
	popup.haul = HasTruck(g,owner.units);
	return true;
}

void TouchControls::Update(Game& g, Uint64 now)
{
	if (popup.menu!=Menu::None)
	{
		if (popup.owner!=CurrentSelection(g)) ClosePopup();
		return;
	}
	// SDL may send no motion events while the finger is stationary.
	// Use the real-time clock, independent of simulation speed or FPS.
	for (auto& finger : fingers)
	{
		if (!finger.id || finger.gesture!=Gesture::Tap || finger.checkedHold || now<finger.began+holdDelay) continue;
		finger.checkedHold = true;
		OpenOrders(g,finger.start);
	}
}

void TouchControls::Tap(Game& g, const Finger& finger, Uint64 now)
{
	const auto p = finger.start;
	const bool held = now>=finger.began+holdDelay;
	const auto previous = std::exchange(lastTap,TapTarget{});
	const auto twice = [&](Shortcut kind, std::size_t id) {
		if (!held && previous.time && previous.kind==kind && previous.id==id &&
			now-previous.time<=380 && Distance(previous.point,p)<36) return true;
		if (!held) lastTap = {kind,id,p,now};
		return false;
	};

	if (squads)
	{
		if (const auto group = g.GroupAt(p))
		{
			if (held) g.SelectGroup(group,g.Selection() ? Game::GroupAction::Save : Game::GroupAction::Reset);
			else g.GroupShortcut(group,SDL_KMOD_NONE,false);
		}
		squads = false;
		return;
	}
	// A slow frame may contain both down and up. Opening a menu consumes
	// this release just as it does when the finger is still on screen.
	if (popup.menu!=Menu::None || (held && !finger.checkedHold && OpenOrders(g,p))) return;

	auto& m = g.mission;
	const bool playing = !m.Observing() && !m.armies[m.Side()].eliminated;
	const bool commander = playing && m.PlayerRole(m.localSlot)!=Role::Soldier;
	const auto click = [&](bool right, bool doubleClick = false) {
		Pointer(g,p,true,right,doubleClick ? 2 : 1);
		Pointer(g,p,false,right);
	};
	if (commander && Contains(g.MeltButton(),p))
		if (const auto offer = g.SelectedMelt())
			return click(false,twice(Shortcut::Melt,offer->building));
	if (!playing || g.debug.open || g.placement || g.targetingCall>=0 || HudAt(g,p))
	{
		// Production cards still use a hold to cancel an item. An alert
		// must always move the camera, never the selected troops.
		return click(held && commander && !g.AlertAt(p) && !g.placement);
	}

	const auto units = g.Selection();
	const bool gun = g.selectedBuilding && Defense(m.buildings[*g.selectedBuilding].type);
	const bool order = commander && (units || !g.factories.empty() || gun || g.groundOrder!=Action::Move);
	if ((g.ChartVisible() && g.minimap.Contains(p)) || g.groundOrder!=Action::Move) return click(order);

	// Prefer the structure over a truck unloading behind it or a soldier
	// passing through the exit. Workers can interact with the whole roof.
	if (const auto project = g.PickProject(p))
	{
		if (commander && m.Builder(m.Side()) && !m.projects.at(project).Started()) return g.Submit({Action::Assist,project});
		return click(false);
	}
	if (g.PickSite(p)) return click(false);
	if (const auto building = g.PickBuilding(p))
	{
		const auto type = m.buildings[*building].type;
		if (commander && type==Structure::Depot && HasTruck(g,units))
			return g.Submit({Action::Haul,0,int(*building)});
		return click(false,Defense(type) && twice(Shortcut::Defense,*building));
	}
	if (const int ally = g.Pick(p,0,18); ally>=0)
	{
		if (commander && held && !g.factories.empty()) return g.RallyAt(g.Unproject(p),ally);
		if (twice(Shortcut::Unit,unsigned(ally))) g.ToggleControl(ally);
		else g.SelectUnit(ally);
		return;
	}
	click(order);
}

void TouchControls::Drag(Game& g, Finger& finger, Vec2 previous, Uint64 now, bool released)
{
	const auto p = finger.position;
	if (finger.gesture==Gesture::Tap)
	{
		// Small movements are still taps. Decide what a drag does only
		// when it crosses the threshold, then keep that choice until release.
		if (Distance(finger.start,p)<=tapSlop)
		{
			if (released) Tap(g,finger,now);
			return;
		}
		lastTap = {};
		popup = {};
		if (g.ChartVisible() && g.minimap.Contains(finger.start)) finger.gesture = Gesture::Map;
		else if (HudAt(g,finger.start))
		{
			finger.gesture = Gesture::Button;
			return;
		}
		else if (g.placement || (g.debug.Building() && (g.debug.Card().type==Structure::Wall ||
			g.debug.Card().type==Structure::WirePost))) finger.gesture = Gesture::Place;
		else finger.gesture = now>=finger.began+300 && !g.debug.open && g.targetingCall<0 &&
			g.mission.PlayerRole(g.mission.localSlot)!=Role::Soldier ? Gesture::Box : Gesture::Pan;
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
		*finger = {f.fingerID,Gesture::Tap,p,p,now,now};
		Begin(g,*finger);
		return true;
	}
	const Vec2 previous = finger->position;
	finger->position = p;
	if (up) finger->id = 0;
	switch (finger->gesture)
	{
	case Gesture::Popup:
		if (up) Choose(g,*finger);
		break;
	case Gesture::Move:
	{
		// Follow an overextended thumb. Reversing direction never requires
		// dragging all the way back to the initial touch.
		const auto radius = Distance(p,finger->start);
		if (radius>stickRadius)
		{
			const float t = stickRadius/radius;
			finger->start = {std::lerp(p.x,finger->start.x,t),std::lerp(p.y,finger->start.y,t)};
		}
		break;
	}
	case Gesture::Nitro:
	case Gesture::Fire:
	case Gesture::Look:
	{
		// Slow drags make small sight adjustments. A flick can still turn
		// the camera quickly, including while holding fire or boost.
		const float ms = float(now>finger->lastMotion ? now-finger->lastMotion : 1);
		finger->lastMotion = now;
		const float gain = .95f+std::min(1.1f,Distance(previous,p)/ms);
		g.Look((p.x-previous.x)*gain,(p.y-previous.y)*gain);
		break;
	}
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

static unsigned StickInput(float right, float forward, bool mounted)
{
	constexpr float dead = 6.f;
	if (mounted)
	{
		// Independent axes let a driver feather the wheel at full throttle.
		const auto axis = [](float value) {
			const float t = std::clamp((std::abs(value)-dead)/48.f,0.f,1.f);
			return std::copysign(t*(.65f+.35f*t),value);
		};
		return Player::Stick(axis(right),axis(forward));
	}
	const float radius = std::hypot(right,forward);
	if (radius<=dead) return 0;
	// Cross from walking to running at the same ground speed.
	constexpr float walk = 40;
	const float ratio = ArmyMen::StanceFor(Motion::Walking).move_speed/ArmyMen::StanceFor(Motion::Running).move_speed;
	const bool run = radius>walk;
	const float strength = run ? std::lerp(ratio,1.f,(radius-walk)/(TouchControls::stickRadius-walk)) :
		(radius-dead)/(walk-dead);
	return Player::Stick(right*strength/radius,forward*strength/radius) | (run ? unsigned(Player::Sprint) : 0u);
}

unsigned TouchControls::Buttons(bool mounted) const
{
	unsigned buttons = mouseFire ? unsigned(Player::Fire) : 0u;
	for (const auto& t : fingers)
	{
		if (!t.id) continue;
		switch (t.gesture)
		{
		case Gesture::Fire: buttons |= Player::Fire; break;
		case Gesture::Nitro: if (mounted) buttons |= Player::Sprint; break;
		case Gesture::Hit: buttons |= Player::Melee; break;
		case Gesture::Up: buttons |= Player::Climb; break;
		case Gesture::Down: buttons |= Player::Land; break;
		case Gesture::Move:
			buttons |= StickInput(t.position.x-t.start.x,t.start.y-t.position.y,mounted);
			break;
		default: break;
		}
	}
	if (mounted && (buttons&Player::Sprint) && !(buttons&Player::Back)) buttons |= Player::ForwardKey;
	return buttons;
}
