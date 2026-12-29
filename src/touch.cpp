#include "game.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <string_view>

using simplegl::Rect;
using simplegl::Vec2;
using Gesture = TouchControls::Gesture;
using Placement = Game::Placement;

enum class TouchAction { Menu, Order, Rotate, Cancel, Army, Control, Aim, Fire, Load, Hit, Up, Down, Board, Weapon };

// Drawing and hit testing use the same logical rectangles, independent of DPI.
static void Controls(Game& g, auto button)
{
	using enum TouchAction;
	const float width = g.Width();
	button(Menu,"Menu",Rect{10,66,88,50});
	if (g.mission.Strategic())
	{
		if (g.mission.Observing() || g.mission.PlayerRole(g.mission.localSlot)==Role::Soldier) return;
		if (g.placement!=Placement::None)
		{
			button(Rotate,"Rotate",Rect{10,122,88,50});
			button(Cancel,"Cancel",Rect{10,178,88,50});
		}
		else
		{
			button(Order,"Order",Rect{10,122,88,50});
			button(Army,"Army",Rect{10,178,88,50});
		}
		return;
	}

	button(Control,"RTS",Rect{104,66,80,50});
	const auto& player = g.mission.Local();
	const bool air = g.vehicle && g.vehicle->Airborne();
	if (!g.vehicle || g.vehicle->Armed())
	{
		button(Fire,"Fire",Rect{width-125,365,108,94});
		button(Aim,"Aim",Rect{width-111,294,94,62});
		button(Load,"Reload",Rect{width-111,468,94,61});
	}
	if (player.defense) return;
	button(Board,g.vehicle ? "Exit" : "Board",Rect{width-110,66,100,50});
	if (air || !g.vehicle)
	{
		button(Up,air ? "Up" : "Jump",Rect{width-218,398,86,61});
		button(air ? Down : Hit,air ? "Down" : "Melee",Rect{width-218,468,86,61});
	}
	if (!g.vehicle && player.rank==Rank::Sarge) button(Weapon,"Weapon",Rect{width-216,66,100,50});
}

// Reuse the same selection, placement and role checks as mouse commands.
static void Pointer(Game& g, Vec2 p, bool down, bool right = false, int clicks = 1)
{
	int w,h;
	if (!SDL_GetWindowSize(g.window,&w,&h)) return;
	SDL_Event event{};
	auto& b = event.button;
	b.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
	b.button = right ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
	b.clicks = Uint8(clicks);
	b.down = down;
	b.x = p.x*float(w)/g.Width();
	b.y = p.y*float(h)/640;
	g.MissionEvent(event);
}

static void Press(Game& g, TouchControls::Finger& finger, TouchAction action)
{
	finger.gesture = Gesture::Button;
	switch (action)
	{
	case TouchAction::Menu: g.OpenPause(); break;
	case TouchAction::Army: g.SelectGroup(0); break;
	case TouchAction::Order: g.touch.order = !g.touch.order; break;
	case TouchAction::Rotate: g.rotation = (g.rotation+1)%4; break;
	case TouchAction::Cancel:
		g.placement = Placement::None;
		g.wallStart.reset();
		g.touch.order = false;
		break;
	case TouchAction::Control: g.ToggleControl(); break;
	case TouchAction::Aim: g.touch.aim = !g.touch.aim; break;
	case TouchAction::Fire: finger.gesture = Gesture::Fire; g.shotRequested = true; break;
	case TouchAction::Load: g.Submit({Action::Reload}); break;
	case TouchAction::Board: g.Submit({Action::Board}); break;
	case TouchAction::Hit: finger.gesture = Gesture::Hit; g.Submit({Action::Melee}); break;
	case TouchAction::Up: finger.gesture = Gesture::Up; if (!g.vehicle) g.Submit({Action::Jump}); break;
	case TouchAction::Down: finger.gesture = Gesture::Down; break;
	case TouchAction::Weapon:
		g.Submit({Action::Equip,1+int(g.mission.Local().equipped_weapon)%int(Weapon::Sidearm)});
		break;
	}
}

static float Distance(Vec2 a, Vec2 b)
{
	return std::hypot(a.x-b.x,a.y-b.y);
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
	const bool down = event.type==SDL_EVENT_FINGER_DOWN;
	const bool up = event.type==SDL_EVENT_FINGER_UP;
	const bool cancel = event.type==SDL_EVENT_FINGER_CANCELED;
	if (!down && !up && !cancel && event.type!=SDL_EVENT_FINGER_MOTION) return false;
	if (g.flight.Active() || cancel)
	{
		*this = {};
		g.dragging = g.minimap.dragging = false;
		g.wallStart.reset();
		return true;
	}
	const auto& f = event.tfinger;
	const Vec2 p{f.x*g.Width(),f.y*640};
	auto* finger = std::ranges::find(fingers,down ? SDL_FingerID{} : f.fingerID,&Finger::id);
	if (finger==std::end(fingers)) return true;
	auto& t = *finger;
	const auto now = f.timestamp/1'000'000;
	if (down)
	{
		t = {f.fingerID,Gesture::Tap,p,p,now};
		Controls(g,[&](TouchAction action, const char*, Rect r) {
			if (p.x>=r.x && p.x<r.x+r.width && p.y>=r.y && p.y<r.y+r.height) Press(g,t,action);
		});
		if (!t.id || t.gesture!=Gesture::Tap) return true;
		if (!g.mission.Strategic())
		{
			t.gesture = p.x<g.Width()*.4f && !g.mission.Local().defense ? Gesture::Move : Gesture::Look;
			return true;
		}
		for (auto& other : fingers)
			if (&other!=finger && other.id && (other.gesture==Gesture::Tap || other.gesture==Gesture::Pan))
			{
				t.gesture = other.gesture = Gesture::Pinch;
				return true;
			}
		g.mouse = p;
		return true;
	}
	const Vec2 previous = t.position;
	t.position = p;
	const auto age = now-t.began;
	if (up) t.id = 0;
	switch (t.gesture)
	{
	case Gesture::Fire:
	case Gesture::Look:
		g.Look((p.x-previous.x)*1.7f,(p.y-previous.y)*1.7f);
		break;
	case Gesture::Pinch:
		for (auto& other : fingers)
			if (&other!=finger && other.id && other.gesture==Gesture::Pinch)
			{
				if (up) { other.gesture = Gesture::Button; break; }
				const auto q = other.position;
				const float old = Distance(previous,q), span = Distance(p,q);
				if (std::min(span,old)<30) break;
				const float angle = std::atan2(p.y-q.y,p.x-q.x)-std::atan2(previous.y-q.y,previous.x-q.x);
				g.strategy.Orbit(-std::remainder(angle,6.2831853f),(previous.y-p.y)/560);
				g.strategy.Wheel(std::log(span/old)/-std::log(.83f),{});
				break;
			}
		break;
	case Gesture::Tap:
		if (Distance(t.start,p)>10)
		{
			if (g.ChartVisible() && g.minimap.Contains(t.start)) t.gesture = Gesture::Map;
			else if (g.placement!=Placement::None) t.gesture = Gesture::Place;
			else t.gesture = age>=300 ? Gesture::Box : Gesture::Pan;
			if (t.gesture==Gesture::Box || (t.gesture==Gesture::Place &&
				(g.placement==Placement::Wall || g.placement==Placement::WirePost))) Pointer(g,t.start,true);
		}
		else
		{
			if (!up) break;
			const bool right = age>=400 || ((order || g.groundOrder!=Action::Move) && p.y>=57 && p.y<536);
			const bool twice = !right && lastTapTime && now-lastTapTime<=370 && Distance(lastTap,p)<25;
			lastTap = p;
			lastTapTime = right || twice ? 0 : now;
			order = false;
			Pointer(g,p,true,right,twice ? 2 : 1);
			Pointer(g,p,false,right);
			break;
		}
		[[fallthrough]];
	case Gesture::Pan:
	case Gesture::Box:
	case Gesture::Map:
	case Gesture::Place:
		g.mouse = p;
		if (t.gesture==Gesture::Pan)
			g.strategy.Grab({previous.x-g.Width()/2,previous.y-320},{p.x-g.Width()/2,p.y-320});
		else if (t.gesture==Gesture::Map) g.ChartPan(p);
		else if (up)
		{
			if (t.gesture==Gesture::Place && !g.wallStart) Pointer(g,p,true);
			Pointer(g,p,false);
		}
		break;
	default: break;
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

void TouchControls::Draw(Game& g) const
{
	const auto s = g.label.scale;
	Controls(g,[&](TouchAction action,std::string_view label,Rect r) {
		const bool lit = (action==TouchAction::Aim && aim) || (action==TouchAction::Order && order) ||
			(action==TouchAction::Fire && (Buttons()&Player::Fire));
		g.session.skin.Plate(s,r,lit);
		const Vec2 at{r.x+(r.width-g.label.Width(label))/2,r.y+(r.height-g.label.line_height())/2};
		g.label.draw(g.renderer,label,at,lit ? simplegl::Color{25,28,18} : simplegl::Color{255,242,197});
	});
	if (g.mission.Strategic() || g.mission.Local().defense) return;
	Vec2 center{114,432}, knob = center;
	for (const auto& t : fingers)
		if (t.id && t.gesture==Gesture::Move)
		{
			center = t.start;
			const float scale = 54/std::max(54.f,Distance(t.position,center));
			knob = {center.x+(t.position.x-center.x)*scale,center.y+(t.position.y-center.y)*scale};
		}
	g.renderer.fill_rect({(center.x-64)*s,(center.y-64)*s,128*s,128*s},{15,23,15,105});
	g.renderer.fill_rect({(center.x-54)*s,(center.y-1)*s,108*s,2*s},{247,234,179,140});
	g.renderer.fill_rect({(center.x-1)*s,(center.y-54)*s,2*s,108*s},{247,234,179,140});
	g.session.skin.Plate(s,{knob.x-20,knob.y-20,40,40},knob!=center);
}
