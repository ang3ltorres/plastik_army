#include "pointer.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <string_view>

using simplegl::Rect;
using simplegl::Vec2;
using Gesture = TouchControls::Gesture;

enum class TouchAction
{
	Menu, Order, Rotate, Cancel, Queue, Army, Squads, Stop, Control, Aim, Fire, Load, Hit, Up, Down,
	Board, Weapon, Paras, Glass, Bombs, Refund, Mine, Glue, Tacks
};

// Drawing and hit testing use the same logical rectangles, independent of DPI.
static void Controls(Game& g, auto button)
{
	using enum TouchAction;
	const float width = g.Width();
	auto& m = g.mission;
	if (m.Strategic())
	{
		const bool soldier = m.PlayerRole(m.localSlot)==Role::Soldier;
		const bool builder = !m.Observing() && !soldier && g.factories.empty() && m.Builder(m.Side());
		// Construction tools occupy the left edge. Put the touch actions on
		// the bulldozer tray instead, leaving the entire grid accessible.
		const float top = builder ? 572.f : 66.f;
		const float left = builder ? 84.f : 10.f;
		button(Menu,"Menu",Rect{left,top,86,52});
		if (m.Observing() || soldier || m.armies[m.Side()].eliminated) return;
		if (g.placement)
		{
			button(Rotate,"Rotate",Rect{left+92,top,88,52});
			button(Queue,"Queue",Rect{left+186,top,86,52});
			button(Cancel,"Cancel",Rect{left+278,top,88,52});
		}
		else
		{
			button(Order,"Order",Rect{left+92,top,88,52});
			button(Army,"Army",Rect{left+186,top,86,52});
			if (builder) button(Stop,"Stop",Rect{left+278,top,88,52});
			if (g.ShowGroups())
				button(Squads,g.touch.squads ? "Close squads" : "Squads",{g.minimap.Left(),Minimap::top-62,Minimap::size,52});
		}
		return;
	}

	button(Menu,"Menu",Rect{12,12,86,52});
	button(Control,"RTS",Rect{106,12,74,52});
	const auto& player = g.mission.Local();
	const bool air = g.vehicle && g.vehicle->Airborne();
	const bool passenger = g.vehicle && m.roster[unsigned(player.controlled)].Seat()>=2;
	const bool personal = !player.defense && (!g.vehicle || passenger);
	const bool radio = personal && player.rank==Rank::Radio;
	if (personal || player.defense || g.HasGunControl() || (g.vehicle && g.vehicle->Robot()))
	{
		button(Fire,"Fire",Rect{width-131,357,111,111});
		if (player.defense || (personal && player.equipped_weapon!=Weapon::None) || g.HasGunControl())
		{
			button(Aim,"Aim",Rect{width-125,288,99,58});
			if (!player.defense) button(Load,"Reload",Rect{width-125,477,99,52});
		}
	}
	if (player.defense) return;
	button(Board,g.vehicle ? "Exit" : "Board",Rect{width-112,12,100,52});
	if (air || !g.vehicle)
	{
		button(Up,air ? "Up" : "Jump",Rect{width-229,405,86,61});
		button(air ? Down : Hit,air ? "Down" : "Melee",Rect{width-229,477,86,52});
	}
	if (personal && player.rank==Rank::Sarge) button(Weapon,"Weapon",Rect{width-220,12,100,52});
	if (radio)
	{
		if (m.armies[m.Side()].PendingCall(player.controlled))
			button(Refund,"Refund",Rect{width-112,72,100,52});
		else
		{
			button(Paras,"Paras",Rect{width-112,72,100,52});
			button(Glass,"Glass",Rect{width-112,130,100,52});
			button(Bombs,"Bombs",Rect{width-112,188,100,52});
		}
	}
	if (g.vehicle && g.vehicle->kind==VehicleKind::Jeep && g.vehicle->crew[0] && g.vehicle->crew[0]->pilot==&player)
	{
		button(Mine,"Mine",Rect{width-112,72,100,52});
		button(Glue,"Glue",Rect{width-112,130,100,52});
		button(Tacks,"Tacks",Rect{width-112,188,100,52});
	}
}

// Finger positions are already in logical HUD space. Share picking and
// dispatch with the mouse without converting through a window-sized event.
static void Pointer(Game& g, Vec2 p, bool down, bool right = false, unsigned clicks = 1)
{
	const Uint8 button = right ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
	CommandPointer{g,p,button,down,clicks,SDL_GetModState()}.Handle();
}

static void Press(Game& g, TouchControls::Finger& finger, TouchAction action)
{
	finger.gesture = Gesture::Button;
	switch (action)
	{
	case TouchAction::Menu: g.OpenPause(); break;
	case TouchAction::Army: g.SelectGroup(0); break;
	case TouchAction::Squads: g.touch.squads = !g.touch.squads; break;
	case TouchAction::Stop: g.ChooseTactic(Game::Tactic::Hold); break;
	case TouchAction::Order:
		g.touch.order = !g.touch.order;
		g.groundOrder = Action::Move;
		break;
	case TouchAction::Queue: g.touch.queue = !g.touch.queue; break;
	case TouchAction::Rotate: g.rotation = (g.rotation+1)%4; break;
	case TouchAction::Cancel:
		g.placement.reset();
		g.wallStart.reset();
		g.touch.order = g.touch.queue = false;
		break;
	case TouchAction::Control: g.ToggleControl(); break;
	case TouchAction::Aim: g.touch.aim = !g.touch.aim; break;
	case TouchAction::Fire: finger.gesture = Gesture::Fire; g.shotRequested = true; break;
	case TouchAction::Load: g.Submit({Action::Reload}); break;
	case TouchAction::Board: g.Submit({Action::Board}); break;
	case TouchAction::Hit: finger.gesture = Gesture::Hit; g.Submit({Action::Melee}); break;
	case TouchAction::Up: finger.gesture = Gesture::Up; if (!g.vehicle) g.Submit({Action::Jump}); break;
	case TouchAction::Down: finger.gesture = Gesture::Down; break;
	case TouchAction::Paras:
	case TouchAction::Glass:
	case TouchAction::Bombs:
		g.Submit({Action::PrepareCall,int(action)-int(TouchAction::Paras),g.mission.Local().controlled});
		break;
	case TouchAction::Refund:
	{
		const int id = g.mission.Local().controlled;
		if (const auto* call = g.mission.armies[g.mission.Side()].PendingCall(id))
			g.Submit({Action::CancelCall,int(call->power),id});
		break;
	}
	case TouchAction::Mine:
	case TouchAction::Glue:
	case TouchAction::Tacks:
		g.Submit({Action::Plant,int(action)-int(TouchAction::Mine)});
		break;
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
	auto& t = *finger;
	const auto now = f.timestamp/1'000'000;
	if (down)
	{
		t = {f.fingerID,Gesture::Tap,p,p,now};
		// Once two fingers own the camera, ignore stray contacts until
		// release. In particular, a resting thumb is not an order.
		if (std::ranges::any_of(fingers,[](const Finger& other) {
			return other.id && other.gesture==Gesture::Pinch;
		}))
		{
			t.gesture = Gesture::Button;
			return true;
		}
		Controls(g,[&](TouchAction action, const char*, Rect r) {
			if (p.x>=r.x && p.x<r.x+r.width && p.y>=r.y && p.y<r.y+r.height) Press(g,t,action);
		});
		if (!t.id || t.gesture!=Gesture::Tap) return true;
		if (squads && !g.GroupAt(p)) squads = false;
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
			else if (g.placement) t.gesture = Gesture::Place;
			else t.gesture = age>=300 ? Gesture::Box : Gesture::Pan;
			if (t.gesture==Gesture::Box || (t.gesture==Gesture::Place &&
				(g.placement==Structure::Wall || g.placement==Structure::WirePost))) Pointer(g,t.start,true);
		}
		else
		{
			if (!up) break;
			if (squads)
			{
				if (const auto group = g.GroupAt(p))
				{
					if (age>=400)
						g.SelectGroup(group,g.Selection() ? Game::GroupAction::Save : Game::GroupAction::Reset);
					else g.GroupShortcut(group,SDL_KMOD_NONE,false);
				}
				squads = order = false;
				break;
			}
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

// A small mask gives the stick and fire button smooth edges at any DPI.
// Create it once, only for devices that actually draw touch controls.
static void Pad(Game& g, Vec2 center, float radius, simplegl::Color tint)
{
	auto& mask = g.session.skin.thumbPad;
	if (!mask)
	{
		constexpr int size = 128;
		std::array<simplegl::Color,size*size> pixels;
		for (int y=0;y<size;++y)
			for (int x=0;x<size;++x)
			{
				const float r = std::hypot(float(x)-63.5f,float(y)-63.5f);
				const float coverage = std::clamp(64.f-r,0.f,1.f);
				pixels[unsigned(size*y+x)] = {255,255,255,std::uint8_t(coverage*255)};
			}
		mask = g.renderer.create_texture({size,size},pixels,simplegl::Filter::linear);
	}
	const auto s = g.label.scale;
	g.renderer.draw(mask,{(center.x-radius)*s,(center.y-radius)*s,2*radius*s,2*radius*s},{.tint=tint});
}

void TouchControls::Draw(Game& g) const
{
	const auto s = g.label.scale;
	Controls(g,[&](TouchAction action,std::string_view label,Rect r) {
		const bool fire = action==TouchAction::Fire;
		const bool lit = (action==TouchAction::Aim && aim) || (action==TouchAction::Order && order) ||
			(action==TouchAction::Queue && queue) || (action==TouchAction::Squads && squads) ||
			(fire && (Buttons()&Player::Fire));
		if (fire)
		{
			const Vec2 at{r.x+r.width/2,r.y+r.height/2};
			Pad(g,at,55,{255,210,109,220});
			if (!lit) Pad(g,at,51,{25,34,26,227});
		}
		else g.renderer.fill_rect({r.x*s,r.y*s,r.width*s,r.height*s},lit ? HudSkin::gold : simplegl::Color{21,39,33,213});
		const auto& font = fire ? g.hud_font : g.label;
		const Vec2 at{r.x+(r.width-font.Width(label))/2,r.y+(r.height-font.line_height())/2};
		font.draw(g.renderer,label,at,lit ? HudSkin::ink : fire ? HudSkin::gold : HudSkin::paper);
	});
	if (g.mission.Strategic() || g.mission.Local().defense) return;
	Vec2 center{116,420}, knob = center;
	for (const auto& t : fingers)
		if (t.id && t.gesture==Gesture::Move)
		{
			center = t.start;
			const float scale = 54/std::max(54.f,Distance(t.position,center));
			knob = {center.x+(t.position.x-center.x)*scale,center.y+(t.position.y-center.y)*scale};
		}
	Pad(g,center,72,{244,255,222,120});
	Pad(g,center,69,{15,25,20,155});
	Pad(g,knob,27,knob!=center ? HudSkin::gold : simplegl::Color{246,249,215,172});
}
