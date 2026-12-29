#include "common.hpp"

#include <array>
#include <cstdio>

using simplegl::Rect;

TouchControls::Selection TouchControls::CurrentSelection(const Game& g)
{
	const auto& m = g.mission;
	if (!m.Strategic() || m.Observing() || m.armies[m.Side()].eliminated || g.debug.open ||
		m.PlayerRole(m.localSlot)==Role::Soldier || g.placement || g.targetingCall>=0 || g.factories.size()>1)
		return {};
	const int building = !g.factories.empty() ? int(g.factories.front()->building) :
		g.selectedBuilding ? int(*g.selectedBuilding) : -1;
	return {m.Side(),g.Selection(),building,g.selectedProject};
}

bool TouchControls::ClosePopup()
{
	if (popup.menu==Menu::None) return false;
	popup = {};
	for (auto& finger : fingers)
		if (finger.gesture==Gesture::Tap || finger.gesture==Gesture::Popup) finger.gesture = Gesture::Button;
	return true;
}

// The order cards stay near the original contact without covering it.
// Use the same layout to draw and to check both ends of the next tap.
struct TouchMenu
{
	enum Choice { None, Attack, Patrol, Hold, Escort, Haul, AutoFire, Cancel, Delete };
	struct Card
	{
		Choice choice;
		const char* title;
		int icon;
	};

	Rect panel;
	std::array<Card,5> cards{};
	unsigned count{};
	float cell{}, top{}, height{};

	TouchMenu(const TouchControls::Popup& popup, float width)
	{
		if (popup.menu==TouchControls::Menu::Delete)
		{
			panel = {width/2-188,251,376,138};
			top = panel.y+66;
			height = 62;
			cell = 180;
			cards[count++] = {Cancel,"Cancel",-1};
			cards[count++] = {Delete,"Confirm",-1};
			return;
		}

		if (popup.owner.building>=0) cards[count++] = {AutoFire,"Auto fire",3};
		else
		{
			cards[count++] = {Attack,"Attack move",2};
			cards[count++] = {Patrol,"Patrol",1};
			cards[count++] = {Hold,"Hold",13};
			if (popup.escort>=0) cards[count++] = {Escort,"Escort",6};
			if (popup.haul) cards[count++] = {Haul,"Auto haul",8};
		}
		cell = 116;
		height = 78;
		const auto p = popup.anchor;
		const float w = cell*float(count)+16;
		const float x = std::clamp(p.x-w/2,10.f,width-w-10);
		const float y = p.y>=193 ? p.y-128 : p.y+34;
		panel = {x,y,w,height+16};
		top = y+8;
	}

	Rect Box(unsigned i) const { return {panel.x+11+cell*float(i),top,cell-6,height}; }
	Choice Pick(Vec2 p) const
	{
		for (unsigned i=0;i<count;++i) if (Contains(Box(i),p)) return cards[i].choice;
		return None;
	}
};

void TouchControls::Choose(Game& g, const Finger& finger)
{
	if (popup.menu==Menu::None) return;
	const auto request = popup;
	ClosePopup();
	if (request.owner!=CurrentSelection(g) || Distance(finger.start,finger.position)>tapSlop) return;
	const TouchMenu menu(request,g.Width());
	const auto choice = menu.Pick(finger.position);
	if (choice!=menu.Pick(finger.start)) return;

	switch (choice)
	{
	case TouchMenu::Attack:
	case TouchMenu::Patrol:
		g.groundOrder = choice==TouchMenu::Attack ? Action::AttackMove : Action::Patrol;
		g.OrderAt(request.destination);
		break;
	case TouchMenu::Hold:
	case TouchMenu::AutoFire: g.ChooseTactic(Game::Tactic::Hold); break;
	case TouchMenu::Escort: g.Submit({Action::Escort,request.escort}); break;
	case TouchMenu::Haul: g.Submit({Action::Haul,0}); break;
	case TouchMenu::Delete: g.DeleteSelection(); break;
	case TouchMenu::Cancel:
	case TouchMenu::None: break;
	}
}

void TouchControls::DrawPopup(Game& g) const
{
	if (popup.menu==Menu::None) return;
	const TouchMenu menu(popup,g.Width());
	const auto scale = g.label.scale;
	auto& skin = g.session.skin;
	const auto fill = [&](Rect r, simplegl::Color color) {
		g.renderer.fill_rect({r.x*scale,r.y*scale,r.width*scale,r.height*scale},color);
	};
	const auto text = [&](std::string_view title, float x, float y, simplegl::Color tint) {
		g.label.draw(g.renderer,title,{x-g.label.Width(title)/2,y-g.label.line_height()/2},tint);
	};
	const auto [x,y,w,h] = menu.panel;
	if (popup.menu==Menu::Delete)
		fill({0,0,g.Width(),640},{0,0,0,115});
	else
	{
		const auto p = popup.anchor;
		// Pin the exact destination after the player's finger lifts.
		fill({p.x-11,p.y-2,22,4},HudSkin::ink);
		fill({p.x-2,p.y-11,4,22},HudSkin::ink);
		fill({p.x-10,p.y-1,20,2},HudSkin::gold);
		fill({p.x-1,p.y-10,2,20},HudSkin::gold);
	}
	fill({x,y+4,w,h},{0,0,0,96});
	skin.Panel(scale,menu.panel);
	if (popup.menu==Menu::Delete)
	{
		char message[72];
		const int n = popup.owner.units.Count();
		if (popup.owner.project) std::snprintf(message,sizeof message,"Cancel construction?");
		else if (popup.owner.building>=0)
		{
			const auto type = g.mission.buildings[unsigned(popup.owner.building)].type;
			if (type==Structure::HQ) std::snprintf(message,sizeof message,"Destroy HQ and lose your army?");
			else std::snprintf(message,sizeof message,"Demolish %s?",StructureName(type));
		}
		else std::snprintf(message,sizeof message,"Delete %d %s?",n,n==1 ? "unit" : "units");
		text(message,x+w/2,y+33,HudSkin::paper);
	}
	TouchMenu::Choice hover = TouchMenu::None;
	for (const auto& finger : fingers)
		if (finger.id && finger.gesture==Gesture::Popup && menu.Pick(finger.start)==menu.Pick(finger.position))
			hover = menu.Pick(finger.position);
	for (unsigned i=0;i<menu.count;++i)
	{
		const auto& card = menu.cards[i];
		const auto r = menu.Box(i);
		const float mid = r.x+r.width/2;
		const bool lit = card.choice==hover;
		if (card.choice==TouchMenu::Delete && !lit) fill(r,{144,50,35});
		else skin.Plate(scale,r,lit);
		if (card.icon>=0)
			g.renderer.draw_region(skin.commands,{32*float(card.icon%4),32*float(card.icon/4),32,32},
				{(mid-18)*scale,(r.y+7)*scale,36*scale,36*scale});
		text(card.title,mid,r.y+(card.icon>=0 ? 59 : r.height/2),lit ? HudSkin::ink : HudSkin::paper);
	}
}
