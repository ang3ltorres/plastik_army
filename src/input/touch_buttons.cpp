#include "common.hpp"

#include <cstdio>

using simplegl::Rect;
using Gesture = TouchControls::Gesture;

enum class TouchAction
{
	Menu, CommandTeam, Observe, CloseDebug, Clear, Delete, Rotate, Cancel, Queue, Army, Squads, Control, Aim, Fire, Load, Hit, Up, Down,
	Board, Weapon, Nitro, Paras, Glass, Bombs, Refund, Mine, Glue, Tacks
};

// Drawing and hit testing use the same logical rectangles, independent of DPI.
static void Controls(Game& g, auto button)
{
	using enum TouchAction;
	const float width = g.Width();
	auto& m = g.mission;
	if (m.Strategic())
	{
		if (g.debug.open)
		{
			const float mid = width/2;
			button(CommandTeam,"Take command",{mid-295,578,180,52});
			button(Observe,"All AI",{mid-105,578,120,52});
			if (g.debug.Building()) button(Rotate,"Rotate",{mid+25,578,120,52});
			button(CloseDebug,"Close",{mid+155,578,140,52});
			return;
		}
		const bool soldier = m.PlayerRole(m.localSlot)==Role::Soldier;
		const bool builder = !m.Observing() && !soldier && g.factories.empty() && m.Builder(m.Side());
		// Construction tools occupy the left edge. Put the touch actions on
		// the bulldozer tray instead, leaving the entire grid accessible.
		const float top = builder ? 572.f : 66.f;
		const float left = builder ? 84.f : 10.f;
		button(Menu,"Menu",Rect{left,top,110,52});
		if (m.Observing() || m.armies[m.Side()].eliminated) return;
		if (g.placement)
		{
			button(Rotate,"Rotate",Rect{left+116,top,88,52});
			button(Queue,"Queue",Rect{left+210,top,86,52});
			button(Cancel,"Cancel",Rect{left+302,top,88,52});
			return;
		}
		if (!soldier) button(Army,"Army",Rect{left+116,top,86,52});
		const int selected = g.Selection().Count();
		if (selected || g.selectedBuilding || g.selectedProject || !g.factories.empty())
		{
			const float x = builder ? left+216 : left;
			const float y = builder ? top : top+58;
			char caption[24] = "Unselect";
			if (selected>1) std::snprintf(caption,sizeof caption,"Unselect  %d",selected);
			button(Clear,caption,Rect{x,y,110,52});
			if (!soldier && g.factories.size()<=1 && g.targetingCall<0)
				button(Delete,"Delete",Rect{x+116,y,86,52});
		}
		if (g.ShowGroups())
			button(Squads,g.touch.squads ? "Close squads" : "Squads",{g.minimap.Left(),Minimap::top-62,Minimap::size,52});
		return;
	}

	button(Menu,"Menu",Rect{12,12,86,52});
	button(Control,"RTS",Rect{106,12,74,52});
	const auto& player = g.mission.Local();
	const bool air = g.vehicle && g.vehicle->Airborne();
	const unsigned seat = g.vehicle ? m.roster[unsigned(player.controlled)].Seat() : 0;
	const bool passenger = seat>=2;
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
	if ((air && !seat) || !g.vehicle)
	{
		button(Up,air ? "Climb" : "Jump",Rect{width-229,405,86,61});
		button(air ? Down : Hit,air ? "Land" : "Melee",Rect{width-229,477,86,52});
	}
	else if (!seat) button(Nitro,"Nitro",Rect{width-251,390,108,78});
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

bool TouchControls::PressButton(Game& g, Finger& finger)
{
	// Actions can change the layout or even clear the fingers. Resolve
	// the hit before dispatching it so one press has exactly one owner.
	const auto p = finger.start;
	std::optional<TouchAction> hit;
	Controls(g,[&](TouchAction action, const char*, Rect r) {
		if (p.x>=r.x && p.x<r.x+r.width && p.y>=r.y && p.y<r.y+r.height) hit = action;
	});
	if (!hit) return false;
	finger.gesture = Gesture::Button;
	switch (*hit)
	{
	case TouchAction::CommandTeam: g.SwitchTeam(g.debug.side); break;
	case TouchAction::Observe: g.SwitchTeam(unsigned(g.mission.armies.size())); break;
	case TouchAction::CloseDebug: g.MissionKey(SDL_SCANCODE_F6,SDL_KMOD_NONE); break;
	case TouchAction::Menu: g.OpenPause(); break;
	case TouchAction::Army: g.SelectGroup(0); break;
	case TouchAction::Squads: squads = !squads; break;
	case TouchAction::Clear:
		squads = queue = false;
		g.ClearSelection();
		break;
	case TouchAction::Delete:
		squads = false;
		popup = {Menu::Delete,CurrentSelection(g),p,{}};
		break;
	case TouchAction::Queue: queue = !queue; break;
	case TouchAction::Rotate: g.rotation = (g.rotation+1)%4; break;
	case TouchAction::Cancel:
		g.placement.reset();
		g.wallStart.reset();
		queue = false;
		break;
	case TouchAction::Control: g.ToggleControl(); break;
	case TouchAction::Aim: aim = !aim; break;
	case TouchAction::Fire: finger.gesture = Gesture::Fire; g.shotRequested = true; break;
	case TouchAction::Nitro: finger.gesture = Gesture::Nitro; break;
	case TouchAction::Load: g.Submit({Action::Reload}); break;
	case TouchAction::Board: g.Submit({Action::Board}); break;
	case TouchAction::Hit: finger.gesture = Gesture::Hit; g.Submit({Action::Melee}); break;
	case TouchAction::Up: finger.gesture = Gesture::Up; if (!g.vehicle) g.Submit({Action::Jump}); break;
	case TouchAction::Down: finger.gesture = Gesture::Down; break;
	case TouchAction::Paras:
	case TouchAction::Glass:
	case TouchAction::Bombs:
		g.Submit({Action::PrepareCall,int(*hit)-int(TouchAction::Paras),g.mission.Local().controlled});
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
		g.Submit({Action::Plant,int(*hit)-int(TouchAction::Mine)});
		break;
	case TouchAction::Weapon:
		g.Submit({Action::Equip,1+int(g.mission.Local().equipped_weapon)%int(Weapon::Sidearm)});
		break;
	}
	return true;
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
		if (action==TouchAction::Nitro)
		{
			const auto& d = g.vehicle->drive;
			const auto tint = d.depleted ? HudSkin::gold : energyColor;
			const float fraction = float(d.charge)/GroundDrive::full;
			g.renderer.fill_rect({r.x*s,r.y*s,r.width*s,r.height*s},d.boosting ? tint : simplegl::Color{10,36,44,224});
			const auto ink = d.boosting ? HudSkin::ink : tint;
			const Vec2 at{r.x+(r.width-g.hud_font.Width(label))/2,r.y+(r.height-g.hud_font.line_height())/2-5};
			g.hud_font.draw(g.renderer,label,at,ink);
			g.renderer.fill_rect({(r.x+10)*s,(r.y+r.height-14)*s,(r.width-20)*fraction*s,5*s},ink);
			return;
		}
		const bool fire = action==TouchAction::Fire;
		const bool lit = (action==TouchAction::Aim && aim) ||
			(action==TouchAction::Queue && queue) || (action==TouchAction::Squads && squads) ||
			(fire && (Buttons()&Player::Fire));
		if (fire)
		{
			const Vec2 at{r.x+r.width/2,r.y+r.height/2};
			Pad(g,at,55,{255,210,109,220});
			if (!lit) Pad(g,at,51,{25,34,26,227});
		}
		else
		{
			const auto fill = action==TouchAction::Delete ? simplegl::Color{93,39,32,224} : simplegl::Color{21,39,33,220};
			g.renderer.fill_rect({r.x*s,r.y*s,r.width*s,r.height*s},lit ? HudSkin::gold : fill);
		}
		const auto& font = fire ? g.hud_font : g.label;
		const Vec2 at{r.x+(r.width-font.Width(label))/2,r.y+(r.height-font.line_height())/2};
		font.draw(g.renderer,label,at,lit ? HudSkin::ink : fire ? HudSkin::gold :
			action==TouchAction::Clear ? HudSkin::lime : HudSkin::paper);
	});
	if (g.mission.Strategic()) return DrawPopup(g);
	if (g.mission.Local().defense) return;
	Vec2 center{116,420}, knob = center;
	for (const auto& t : fingers)
		if (t.id && t.gesture==Gesture::Move)
		{
			center = t.start;
			const float scale = 54/std::max(54.f,Distance(t.position,center));
			knob = {center.x+(t.position.x-center.x)*scale,center.y+(t.position.y-center.y)*scale};
		}
	Pad(g,center,stickRadius,{244,255,222,120});
	Pad(g,center,stickRadius-3,{15,25,20,155});
	Pad(g,knob,27,knob!=center ? HudSkin::gold : simplegl::Color{246,249,215,172});
}
