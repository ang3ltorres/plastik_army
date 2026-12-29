#include "common.hpp"

void Game::DebugSpawn(Vec3 point)
{
	auto& m = mission;
	if (!DebugAllowed() || !debug.open || !m.Strategic() || m.phase!=Phase::Live) return;
	if (debug.Building())
	{
		const auto plan = PlacementPlan(point);
		if (const auto* reason = m.InstantBuildError(plan)) { m.Notify(reason); return; }
		for (unsigned i=0;i<plan.sections;++i)
			m.Construct(plan.side,plan.type,plan.Section(map,i),plan.turns);
		if (debug.Card().upgraded)
			m.armies[plan.side].FindSite(m.buildings.size()-1)->level = 2;
		m.RefreshRoutes();
		if (plan.type!=Structure::HQ) m.Notify(std::string(debug.Card().name)+" placed");
		return;
	}
	const auto order = debug.Order(debug.index);
	if (m.armies[debug.side].eliminated) { m.Notify("Team eliminated"); return; }
	if (!m.armies[debug.side].HasSlot()) { m.Notify("Unit slots full"); return; }
	const auto& grid = order.vehicle ? m.tracks : map.navigation;
	const int cell = grid.Index(point);
	const auto at = grid.Position(cell);
	const auto pass = order.vehicle ? VehicleAccess(Team(debug.side),*order.vehicle) : Access(Team(debug.side));
	if (!map.yard.Contains(point) || grid.Blocked(unsigned(cell),pass) ||
		!m.YardClear(at,order.vehicle ? fleet[unsigned(*order.vehicle)].clearance : 1.f))
	{
		m.Notify("Choose clear ground");
		return;
	}
	m.Deploy(debug.side,order,at,at);
}

void Game::DebugClick(bool pressed, bool right)
{
	if (!DebugAllowed()) return;
	if (right)
	{
		if (!wallStart) debug.open = false;
		wallStart.reset();
		return;
	}
	const bool onGround = mouse.y>=57 && mouse.y<536 && !debug.Contains(mouse);
	if (!pressed)
	{
		if (wallStart && onGround) DebugSpawn(Unproject(mouse));
		wallStart.reset();
		return;
	}
	if (onGround)
	{
		const auto point = Unproject(mouse);
		if (debug.Building() && (debug.Card().type==Structure::Wall || debug.Card().type==Structure::WirePost))
			wallStart = Snap(point,debug.Card().type);
		else DebugSpawn(point);
		return;
	}
	if (!debug.Contains(mouse)) return;
	const float x = mouse.x-DebugMenu::left;
	if (mouse.y>=142 && mouse.y<173)
		debug.side = std::min(unsigned(x/DebugMenu::TeamWidth(mission.armies.size())),unsigned(mission.armies.size()-1));
	else if (mouse.y>=176 && mouse.y<207)
	{
		debug.tab = DebugMenu::Tab(unsigned(x/DebugMenu::tabWidth));
		debug.index = rotation = 0;
	}
	else if (mouse.y>=501)
	{
		for (unsigned i=0;i<std::size(DebugMenu::rates);++i)
			if (Contains(DebugMenu::SpeedBox(i),mouse)) { debug.speed = i; break; }
	}
	else if (mouse.y>=461 && mouse.y<498 && !mission.armies[debug.side].eliminated)
	{
		const bool power = x>=DebugMenu::width/2;
		Grant(debug.side,power);
	}
	else
	{
		for (unsigned i=0;i<debug.Count();++i)
			if (Contains(debug.Box(i),mouse)) { debug.index = i; break; }
	}
}

// Keep one local player. Only the commander mask and team affiliation
// change. No army, vehicle or production queue is recreated.
void Game::SwitchTeam(unsigned side)
{
	auto& m = mission;
	if (!DebugAllowed() || side>m.armies.size()) return;
	const bool observe = side==m.armies.size();
	if (!observe && m.armies[side].eliminated) { m.Notify("Team eliminated"); return; }
	auto& player = m.Local();
	m.Release(player);
	const auto previous = m.Side();
	for (auto& member : m.roster) member.selected = false;
	SyncControl();
	flight = {};
	damageFlash = 0;
	debug.open = false;
	wallStart.reset();
	productionTargets[m.localSlot].clear();
	m.alarm = {};
	SDL_SetWindowRelativeMouseMode(window,false);
	if (!observe)
	{
		player.team = Team(side);
		player.character.set_collision_groups(Access(player.team));
		debug.side = side;
		strategy.center = map.Home(side);
		strategy.targetZoom = 96;
		strategy.Clamp();
	}
	m.SetParticipants(observe ? 0u : 1u<<side);
	if (!m.Human(previous)) m.commanders[previous].nextThink = m.ticks;
	if (!observe) SelectGroup(1);
	m.Notify(observe ? "All teams under AI control" : std::string("Commanding ")+teamNames[side]);
}
