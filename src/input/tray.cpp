#include "pointer.hpp"

// A left click visits a known base, including the remains of a fallen HQ.
// The commander can also order the selected troops to attack from here.
void CommandPointer::TeamStrip() const
{
	auto& g = game;
	auto& m = g.mission;
	const float width = g.Width();
	for (unsigned side=0;side<m.armies.size();++side)
	{
		if (!Contains(g.HQBox(side,width),g.mouse)) continue;
		if (!m.KnowsHQ(side)) return m.Notify("Scout this HQ first");
		const auto& hq = m.armies[side].Headquarters();
		if (Left())
		{
			g.strategy.Stop();
			g.strategy.center = g.map.Headquarters(Team(side));
			g.strategy.targetZoom = 88;
			g.strategy.Clamp();
		}
		else if (Right() && side!=m.Side() && hq.built && !g.placement &&
			g.factories.empty() && !g.selectedBuilding && !g.selectedProject)
		{
			g.OrderAt(hq.point,-1,m.InView(hq.point) ? int(hq.building) : -1);
		}
		return;
	}
}

void CommandPointer::RequestSupport(int id) const
{
	auto& g = game;
	auto& m = g.mission;
	const int choice = PickAction(4,g.mouse,g.Width());
	if (choice<0) return;
	if (choice==3)
	{
		if (!Right()) g.ToggleControl(id);
		return;
	}
	const auto* call = m.armies[m.Side()].PendingCall(id);
	if (Right())
	{
		if (call && int(call->power)==choice) g.Submit({Action::CancelCall,choice,id});
		g.targetingCall = -1;
	}
	else if (!call) g.Submit({Action::PrepareCall,choice,id});
	else if (int(call->power)!=choice) m.Notify("Right click your request to cancel it");
	else if (m.ticks<call->ready) m.Notify("Support is still preparing");
	else g.targetingCall = id;
}

bool CommandPointer::Tray() const
{
	auto& g = game;
	auto& m = g.mission;
	const auto mouse = g.mouse;
	if (pressed && Left() && Contains(g.MeltButton(),mouse) && g.SelectedMelt())
	{
		if (clicks>=2) g.RequestMelt();
		else m.Notify("Select again to melt");
		return true;
	}
	// The hint strip consumes taps. Build cards can extend up the left
	// edge of the field, outside the main command tray.
	if (mouse.y>=536)
	{
		if (mouse.y<g.FieldBottom(mobile)) return false;
		if (mouse.y<565) return true;
	}
	const bool builder = g.factories.empty() && m.Builder(m.Side());
	const int tool = builder ? PickBuild(mouse,g.Width()) : -1;
	if (mouse.y<565 && tool<0) return false;

	if (!g.factories.empty())
	{
		const ProductionMenu menu(g.factories);
		const int choice = menu.Pick(mouse,g.Width());
		if (choice<0) return true;
		const auto order = menu.cards[unsigned(choice)].order;
		if (Right()) g.FactoryOrder(Action::Cancel,order.Code());
		else if (Left()) g.Train(order,mods & SDL_KMOD_SHIFT);
	}
	else if (const int id = g.SelectedOperator(); id>=0) RequestSupport(id);
	else if (Right())
	{
		g.ClearBuildingSelection();
		g.placement.reset();
	}
	else if (Left())
	{
		if (builder)
		{
			if (tool>=0) g.ChooseBuild(buildMenu[tool].action);
		}
		else
		{
			const auto tactics = g.Tactics();
			const int choice = PickAction(int(tactics.size()),mouse,g.Width());
			if (choice>=0) g.ChooseTactic(tactics[unsigned(choice)].tactic);
		}
	}
	return true;
}
