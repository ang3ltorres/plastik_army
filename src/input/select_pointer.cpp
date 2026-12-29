#include "pointer.hpp"

// A soldier can browse friendlies for possession, but never enters the
// commander's building or multi-selection paths.
void CommandPointer::Browse() const
{
	if (!pressed || !Left()) return;
	auto& g = game;
	auto& m = g.mission;
	if (g.mouse.y>=g.FieldBottom(mobile))
	{
		if (g.mouse.y>=576 && (g.Selection() || g.selectedBuilding)) g.ToggleControl();
		return;
	}
	g.ClearBuildingSelection();
	const int id = g.Pick(g.mouse,0);
	for (auto& unit : m.roster) unit.selected = false;
	if (id>=0) m.roster[unsigned(id)].selected = true;
	else if (const auto b = g.PickBuilding(g.mouse); b && Defense(m.buildings[*b].type)) g.selectedBuilding = b;
	if (clicks>=2 && (id>=0 || g.selectedBuilding)) g.ToggleControl(id);
}

static UnitMask BoxHits(const Game& g, std::span<const SquadMember> team)
{
	const auto a = g.dragStart, b = g.mouse;
	const float width = g.Width();
	UnitMask hits;
	for (unsigned i=0;i<team.size();++i)
	{
		if (!team[i].Alive()) continue;
		const auto p = g.strategy.Project(team[i].Position(),width);
		if ((p.x-a.x)*(p.x-b.x)<=0 && (p.y-a.y)*(p.y-b.y)<=0) hits.Add(i);
	}
	return hits;
}

void CommandPointer::Select() const
{
	auto& g = game;
	auto& m = g.mission;
	const auto mouse = g.mouse;
	const bool ctrl = mods & SDL_KMOD_CTRL;
	const bool shift = mods & SDL_KMOD_SHIFT;
	if (pressed)
	{
		if (clicks>=2 && !ctrl)
		{
			const auto b = g.PickBuilding(mouse);
			if (b && Defense(m.buildings[*b].type)) return g.Submit({Action::TakeDefense,int(*b)});
			if (const int id = g.Pick(mouse,0); id>=0 && !b && !g.PickSite(mouse)) return g.ToggleControl(id);
		}
		g.strategy.Stop();
		g.dragStart = mouse;
		g.dragging = true;
		return;
	}
	if (!g.dragging) return;
	g.dragging = false;
	const bool box = std::hypot(mouse.x-g.dragStart.x,mouse.y-g.dragStart.y)>5;
	const int id = box ? -1 : g.Pick(mouse,0);
	if (!box && ctrl)
	{
		if (id>=0) return g.SelectType(id,shift);
		if (const auto* site = g.PickSite(mouse)) return g.SelectProducers(site->type,shift,site);
	}

	// Project each actor once. Ordinary boxes prefer troops. Ctrl forces
	// factories and Shift can extend an existing production selection.
	const int first = g.First();
	auto team = std::span(m.roster).subspan(unsigned(first),Mission::teamSize);
	const bool forceFactories = box && ctrl;
	const auto hits = box && !forceFactories ? BoxHits(g,team) : UnitMask{};
	const bool troops = hits && !(shift && !g.factories.empty());
	g.selectedProject = box ? 0 : g.PickProject(mouse);
	bool pickedFactory = false;
	if (g.selectedProject || troops) g.factories.clear();
	else pickedFactory = g.SelectFactories(box,mods);
	g.selectedBuilding = box || pickedFactory || g.selectedProject ? std::nullopt : g.PickBuilding(mouse);
	g.groundOrder = Action::Move;
	if (g.selectedProject || pickedFactory || g.selectedBuilding || forceFactories)
	{
		for (auto& u : m.roster) u.selected = false;
		m.noticeTime = 0;
		return;
	}

	if (id>=0 && !shift) return g.SelectUnit(id);

	// Resolve Shift removals before adding newcomers. A full squad keeps
	// its members even when a lower roster slot gets clicked.
	UnitMask add;
	int count = 0;
	for (unsigned i=0;i<team.size();++i)
	{
		auto& member = team[i];
		const bool eligible = member.Alive() && !member.Passenger();
		const bool pick = eligible && (box ? hits.Contains(i) : first+int(i)==id);
		if (pick && !(shift && member.selected)) add.Add(i);
		member.selected = eligible && shift && member.selected && !pick;
		count += member.selected;
	}
	for (;add && count<Mission::squadLimit;add.DropFirst(),++count)
	{
		auto& member = team[add.First()];
		member.selected = true;
		if (!box && !member.tank && !member.pilot) member.soldier->Respond(double(m.ticks)/60);
	}
	if (add) m.Notify("Squad full   /   64 units");
}
