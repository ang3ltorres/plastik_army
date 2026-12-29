#include "game.hpp"
#include "platform.hpp"

#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <bit>
#include <cstdio>

using simplegl::Color;
using simplegl::Vec2;

void Game::SelectGroup(unsigned key, GroupAction action)
{
	auto team = std::span(mission.roster).subspan(unsigned(First()),Mission::teamSize);
	const auto bit = GroupBit(key);
	auto& manual = mission.savedGroups[mission.Side()];
	if (action==GroupAction::Save || action==GroupAction::Reset)
	{
		const bool reset = action==GroupAction::Reset;
		if (!reset && !Selection()) { mission.Notify("Select units to save a squad"); return; }
		if (reset) manual &= ~bit;
		else manual |= bit;
		for (auto& u : team)
		{
			const bool include = reset ? bool(u.automaticGroup & bit) : u.selected;
			if (include) u.groups |= bit;
			else u.groups &= ~bit;
		}
		mission.Notify("Squad "+std::to_string(key)+(reset ? "   /   Automatic" : " saved"));
		return;
	}

	ClearBuildingSelection();
	placement = Placement::None;
	wallStart.reset();
	// A role button can always find its builders or trucks, even after
	// the corresponding number key has been bound to a custom squad.
	UnitMask current, first, rest;
	int count = 0;
	for (unsigned i=0;i<team.size();++i)
	{
		const auto& u = team[i];
		if (!u.Alive() || u.Passenger()) continue;
		if (u.selected) current.Add(i);
		const auto groups = action==GroupAction::Automatic ? u.automaticGroup : u.groups;
		if (key ? !(groups & bit) : u.tank ? !u.tank->Combat() : u.Actor().rank==Rank::Radio) continue;
		(count++<Mission::squadLimit ? first : rest).Add(i);
	}
	// Large automatic groups rotate in stable roster order. Shift keeps
	// existing members and fills the remaining slots from either page.
	const bool second = rest && current==first;
	auto chosen = second ? rest : first;
	if (action==GroupAction::Extend)
	{
		chosen = current;
		auto add = (first | rest) & ~chosen;
		for (int n=chosen.Count(); add && n<Mission::squadLimit; ++n,add.DropFirst())
			chosen.Add(add.First());
		if (add) mission.Notify("Squad full   /   64 selected");
	}
	else if (rest)
		mission.Notify(second ? "Squad 2 of 2   /   Press again to switch" : "Squad 1 of 2   /   Press again to switch");
	for (unsigned i=0;i<team.size();++i) team[i].selected = chosen.Contains(i);
}

void Game::GroupShortcut(unsigned key, SDL_Keymod mods, bool right)
{
	if (mods & SDL_KMOD_CTRL)
	{
		SelectGroup(key,right ? GroupAction::Reset : GroupAction::Save);
		recalledGroup = 0;
		return;
	}
	const auto now = SDL_GetTicks();
	const bool twice = recalledGroup==key && now<=recallUntil;
	const auto previous = twice ? Selection() : UnitMask{};
	SelectGroup(key,mods & SDL_KMOD_SHIFT ? GroupAction::Extend : GroupAction::Recall);
	if (right || (twice && previous && previous==Selection())) FocusSelection();
	recalledGroup = right || twice ? 0 : key;
	recallUntil = now+400;
}

// Nine buttons share the minimap's width and logical pixel grid.
static constexpr float column = (Minimap::size+10)/3;
static const float row = platform::mobile ? 49.f : 24.f;
static const float top = Minimap::top-3*row-(platform::mobile ? 68.f : 12.f);

bool Game::ShowGroups() const
{
	return !debug.open && ChartVisible() && mission.PlayerRole(mission.localSlot)!=Role::Soldier && placement==Placement::None && !dragging && !flight.Active() &&
		targetingCall<0 && mission.Strategic() && !mission.Observing() && !mission.armies[mission.Side()].eliminated;
}

unsigned Game::GroupAt(Vec2 p) const
{
	const float left = minimap.Left()-4;
	if ((platform::mobile && !touch.squads) || p.x<left || p.x>=left+3*column-2 || p.y<top || p.y>=top+3*row-2 || !ShowGroups()) return 0;
	return 1+unsigned((p.x-left)/column)+3*unsigned((p.y-top)/row);
}

void Game::DrawGroups()
{
	const auto side = mission.Side();
	const auto color = hudTeams[side];
	const auto manual = mission.savedGroups[side];
	const float left = minimap.Left()-4;
	const auto hover = platform::mobile ? 0u : GroupAt(mouse);
	constexpr Color ink{31,34,22}, gold{255,197,80}, paper{248,242,211}, dim{142,160,165};
	const auto scale = label.scale;
	const auto rect = [&](float x, float y, float w, float h, Color tint) {
		renderer.fill_rect({x*scale,y*scale,w*scale,h*scale},tint);
	};
	struct Tally { int ready{}, selected{}; };
	std::array<Tally,10> groups{};
	for (const auto& u : std::span(mission.roster).subspan(unsigned(First()),Mission::teamSize))
	{
		if (!u.Alive() || u.Passenger()) continue;
		for (auto bits = u.groups & numberedGroups; bits; bits &= bits-1)
		{
			auto& tally = groups[unsigned(std::countr_zero(bits))];
			++tally.ready;
			tally.selected += u.selected;
		}
	}
	const auto& font = platform::mobile ? label : small;
	const float offset = (row-2-font.line_height())/2;
	char text[96];
	for (unsigned key=1;key<=9;++key)
	{
		const auto bit = GroupBit(key);
		const auto [count,selected] = groups[unsigned(std::countr_zero(bit))];
		const float x = left+column*float((key-1)%3), y = top+row*float((key-1)/3);
		const bool active = count && count==selected;
		rect(x,y,column-2,row-2,hover==key ? Color{105,99,56} : count ? HudSkin::tile : ink);
		rect(x,y,18,row-2,active ? color : Color{23,25,13});
		text[0] = char('0'+key);
		text[1] = 0;
		font.draw(renderer,text,{x+9-font.Width(text)/2,y+offset},active ? ink : manual & bit ? gold : count ? color : dim);
		if (count) std::snprintf(text,sizeof text,"%d",count);
		else std::snprintf(text,sizeof text,"-");
		font.draw(renderer,text,{x+35-font.Width(text)/2,y+offset},count ? paper : dim);
		if (selected) rect(x+18,y+row-4,(column-20)*float(selected)/float(count),2,color);
		if (manual & bit) rect(x,y,18,2,gold);
	}
	if (!hover || platform::mobile) return;
	constexpr const char* names[]{"Starting pair","Infantry","Tanks","Light armor","Helicopters","Planes","Builders","Trucks","Medics"};
	const bool saved = manual & GroupBit(hover);
	std::snprintf(text,sizeof text,"%u   %s   /   Shift to add   /   Right click to center",hover,saved ? "Saved squad" : names[hover-1]);
	const auto hint = saved ? "Ctrl click to replace   /   Ctrl right click to reset" : "Ctrl click to save selection";
	const float w = std::max(small.Width(text),small.Width(hint))+16;
	const float tooltip = Width()-w-8;
	rect(tooltip,top-48,w,44,ink);
	small.draw(renderer,text,{tooltip+8,top-46},paper);
	small.draw(renderer,hint,{tooltip+8,top-26},gold);
}
