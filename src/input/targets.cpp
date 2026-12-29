#include "pointer.hpp"

using Placement = Game::Placement;

// A dragged wall or fence is one command. The authoritative tick rebuilds
// its path in case another player paid for an endpoint in the meantime.
bool CommandPointer::FinishLine() const
{
	auto& g = game;
	if (!g.wallStart || (g.placement!=Placement::Wall && g.placement!=Placement::WirePost)) return false;
	if (Right())
	{
		g.wallStart.reset();
		g.placement = Placement::None;
		return true;
	}
	if (pressed || !Left()) return false;

	const auto start = *g.wallStart;
	const auto point = g.mouse;
	if (point.y<57 || point.y>=536 || PickBuild(point,g.Width())>=0 ||
		(g.ChartVisible() && g.minimap.Contains(point)))
	{
		g.wallStart.reset();
		return true;
	}
	const auto end = Snap(g.Unproject(point),g.PlacementType());
	const auto plan = g.WallPlan(end);
	g.wallStart.reset();
	if (!g.mission.Build(plan,true))
	{
		g.mission.Notify(plan.sections ? "Check cells, sight, bulldozer and PLASTIK" : "Drag to extend the line");
		return true;
	}

	const auto delta = end-start;
	const bool append = AppendBuild();
	if (delta==Vec3{})
		g.Submit({append ? Action::QueueBuild : Action::Build,int(g.PlacementType()),int(g.rotation),0,start.x,start.z});
	else
	{
		const bool wire = g.placement==Placement::WirePost;
		const auto action = wire ? (append ? Action::QueueWire : Action::Wire) :
			(append ? Action::QueueWall : Action::Wall);
		g.Submit({action,int(delta.x)/cellSize,int(delta.z)/cellSize,0,start.x,start.z});
	}
	if (!append) g.placement = Placement::None;
	return true;
}

void CommandPointer::Place() const
{
	auto& g = game;
	if (!Left())
	{
		g.placement = Placement::None;
		return;
	}
	const auto ground = g.Unproject(g.mouse);
	const auto type = g.PlacementType();
	if (g.placement==Placement::Wall || g.placement==Placement::WirePost)
	{
		g.wallStart = Snap(ground,type);
		return;
	}
	auto& m = g.mission;
	const auto point = g.placement==Placement::Door ? g.PlacementPlan(ground).point : ground;
	if (!m.Build(int(m.Side()),point,type,true,{},g.rotation))
	{
		const auto* reason = m.FootprintError(int(m.Side()),point,type);
		m.Notify(reason ? reason : "No open position for a bulldozer");
		return;
	}
	const bool append = AppendBuild();
	g.Submit({append ? Action::QueueBuild : Action::Build,int(type),int(g.rotation),0,point.x,point.z});
	if (!append) g.placement = Placement::None;
}

void CommandPointer::TargetSupport() const
{
	auto& g = game;
	auto& m = g.mission;
	const auto* call = m.armies[m.Side()].PendingCall(g.targetingCall);
	if (!Right() && call && g.SelectedOperator()==g.targetingCall)
	{
		const auto at = g.Unproject(g.mouse);
		if (!g.map.yard.Contains(at,1) || !m.vision[m.Side()].Visible(at))
		{
			m.Notify("Target visible ground");
			return;
		}
		g.Submit({Action::LaunchCall,int(call->power),g.targetingCall,{},at.x,at.z});
	}
	g.targetingCall = -1;
}

void CommandPointer::Order() const
{
	auto& g = game;
	auto& m = g.mission;
	const auto mouse = g.mouse;
	// A low camera can point at the sky. Only a visible target or a
	// point inside the battlefield can receive a command.
	const auto point = g.Unproject(mouse);
	const bool onMap = std::max(std::abs(point.x),std::abs(point.z))<=g.strategy.extent;
	if (!g.factories.empty())
	{
		const int leader = g.Pick(mouse,0);
		if (onMap || leader>=0) g.RallyAt(point,leader);
		return;
	}
	if (g.selectedBuilding && Defense(m.buildings[*g.selectedBuilding].type))
	{
		if (const auto target = g.PickBuilding(mouse,true))
			g.Submit({Action::FocusDefense,int(*g.selectedBuilding),int(*target)});
		else g.ClearBuildingSelection();
		return;
	}
	if (g.selectedBuilding || g.selectedProject) return g.ClearBuildingSelection();

	// Preserve the precedence of overlapping targets. Explicit attack-move
	// and patrol commands skip the special cases for ordinary movement.
	const bool move = g.groundOrder==Action::Move;
	if (move && m.Builder(m.Side()))
	{
		if (const int id = g.PickProject(mouse))
			return g.Submit({mods & SDL_KMOD_SHIFT ? Action::QueueAssist : Action::Assist,id});
	}
	if (const auto target = g.PickBuilding(mouse,true))
		return g.OrderAt(m.buildings[*target].point,-1,int(*target));
	if (move)
	{
		const int ally = g.Pick(mouse,0);
		if (ally>=0 && !m.roster[unsigned(ally)].selected) return g.Submit({Action::Escort,ally});
	}
	if (const int enemy = g.Pick(mouse,1); enemy>=0)
		return g.OrderAt(m.roster[unsigned(enemy)].Position(),enemy);
	if (move)
	{
		if (const auto* drop = g.PickKit(mouse)) return g.OrderAt(drop->point,-1);
	}
	if (onMap) g.OrderAt(point,-1);
}
