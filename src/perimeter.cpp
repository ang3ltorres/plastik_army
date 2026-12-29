#include "commander_plan.hpp"

#include <algorithm>
#include <bit>
#include <limits>

using simplegl::Vec3;

// Find a crossing between the HQ's vehicle lanes and the open yard. Use
// the same pass and distance fields as haulers. A closed friendly door
// already counts as a route, even if nobody is near enough to open it.
static ExitPlan FindExit(Mission& m, unsigned side, bool allowDoor, bool allowShortcut)
{
	const auto home = m.map.Home(side);
	const auto front = Front(m.map.Facing(side,0));
	const auto nearby = [&](const Building& b) {
		return b.health && (unsigned(b.side)==side || m.vision[side].Visible(b.point)) &&
			(b.type==Structure::Wall || (b.door && unsigned(b.side)!=side)) &&
			dot(b.point-home,b.point-home)<96*96;
	};
	if (std::ranges::none_of(m.buildings,nearby)) return {};

	auto& grid = m.tracks;
	const auto pass = Access(Team(side));
	const auto yard = grid.NearestOpen(home+front*6,pass);
	const auto roads = BaseRoads(m.map,side);
	const auto road = grid.NearestOpen(roads[0],pass);
	const auto flank = grid.NearestOpen(roads[1],pass);
	if (grid.ClearSegment(yard,flank,pass) && (!allowShortcut || grid.ClearSegment(yard,road,pass))) return {};
	const auto cell = [&](Vec3 p) { return unsigned(grid.Index(p)); };
	const auto& inside = grid.Distances(grid.Index(yard),pass);
	constexpr int unreachable = std::numeric_limits<NavigationGrid::Distance>::max();
	// If a flank is open, only consider a voluntary shortcut that
	// saves the column at least 40 metres on the way to the ramp.
	const auto other = grid.NearestOpen(roads[2],pass);
	const bool connected = inside[cell(flank)]!=unreachable || inside[cell(other)]!=unreachable;
	const int detour = inside[cell(road)];
	constexpr int saving = 20; // Two metres per navigation cell.
	if (connected && (!allowShortcut || detour==unreachable || detour<23+saving)) return {};

	// A large ring may include the staging point as well as the base.
	const auto& field = grid.Distances(grid.Index(!connected && detour!=unreachable ? flank : road),pass);

	ExitPlan best;
	int shortest = unreachable;
	for (unsigned i=0;i<m.buildings.size();++i)
	{
		const auto& b = m.buildings[i];
		if (!nearby(b) || b.retrofit) continue;
		const bool own = unsigned(b.side)==side;
		if (own && !b.Ready()) continue;
		for (unsigned d=0;d<8;++d)
		{
			// The vehicle grid expands a wall section by just under 7 m
			// per axis. Require walkable ground on BOTH sides of the gap.
			const auto offset = WallGrid::step[d]*8;
			const auto entry = b.point-offset, exit = b.point+offset;
			if (!m.map.yard.Contains(entry) || !m.map.yard.Contains(exit)) continue;
			const int cost = inside[cell(entry)]+field[cell(exit)]+(d%2 ? 16 : 8);
			if (cost>=unreachable) continue;
			const auto axis = (d+2)%4;
			const auto work = b.point-WallGrid::Direction(d)*11;
			const bool door = allowDoor && own && b.wall==(0x11u<<axis) &&
				inside[cell(work)]!=unreachable && m.FindDoorSite(side,b.point).has_value();
			if (connected && (!door || cost+saving>detour)) continue;
			// Keep cover whenever possible. Prefer a paid retrofit, then
			// a breach in hostile cover, then sacrificing our own sandbags.
			// Widen an existing breach before cutting another narrow slit.
			const bool end = std::has_single_bit(m.walls.Links(b.point));
			const int score = cost+(door ? 0 : own ? 1000 : 500)-(end ? 16 : 0);
			if (score>=shortest) continue;
			shortest = score;
			best = {int(i),door,connected,entry};
		}
	}
	return best;
}

// Emergency work may interrupt a paid site. The regular planner can
// resume that site afterwards. Voluntary shortcuts use idle crews only.
static bool DispatchCrew(Mission& m, unsigned side, int project, const ExitPlan& exit)
{
	const auto crews = std::span(m.roster).subspan(side*Mission::teamSize,Mission::teamSize);
	for (bool busy : {false,true})
	{
		if (busy && exit.shortcut) break;
		for (unsigned slot=0;slot<crews.size();++slot)
		{
			const auto& u = crews[slot];
			if (!u.Alive() || !u.tank || !u.tank->Builder() || u.pilot || u.clinicGoal ||
				u.soldier->facility>=0 || bool(u.work)!=busy) continue;
			if (exit.shortcut && (u.order.repair>=0 || u.order.Yielding())) continue;
			const auto mask = UnitMask::One(unsigned(slot));
			if (project)
			{
				if (m.Assign(side,project,mask)) return true;
			}
			else if (m.Build(int(side),m.buildings[unsigned(exit.wall)].point,Structure::Door,false,mask))
				return true;
		}
	}
	return false;
}

// Returning true reserves this decision's construction budget. Hostile
// targets are handed back to the squad planner for a coordinated attack.
bool RestoreExit(Mission& m, unsigned side, const ArmyReport& report, ExitPlan& exit)
{
	int project = 0;
	for (const auto& [id,job] : m.projects)
		if (job.side==side && job.type==Structure::Door)
		{
			if (job.Started() || std::ranges::any_of(m.roster,[&](const auto& u){ return u.work==id; })) return false;
			project = id;
			break;
		}

	auto& army = m.armies[side];
	if (!project)
	{
		const bool surplus = !report.invaders && army.plastik>=200 && army.builders && army.depotsBuilt &&
			report.trucks && report.Has(Structure::Barracks);
		exit = FindExit(m,side,true,surplus);
		if (exit.wall<0 || unsigned(m.buildings[unsigned(exit.wall)].side)!=side) return false;
		if (exit.shortcut) return DispatchCrew(m,side,0,exit);
	}
	if (project || exit.retrofit)
	{
		const int price = (project ? 0 : Cost(Structure::Door))+
			(report.dozers ? 0 : fleet[unsigned(VehicleKind::Bulldozer)].price);
		RecoverBudget(m,side,price,!report.dozers);
		if (army.plastik>=price && (report.dozers || army.HasSlot()))
		{
			// The default rally point may itself be outside the enclosure.
			if (!army.builders)
			{
				auto& hq = army.Site(Facility::HQ);
				hq.rally = m.Ground(m.map.Home(side)+Front(m.map.Facing(side,0))*6,true);
				if (!report.dozers) m.Purchase(int(side),VehicleKind::Bulldozer,hq.rally);
				return true;
			}
			if (DispatchCrew(m,side,project,exit)) return true;
			// A crew may still be leaving HQ or recovering at a clinic.
			return false;
		}
		if (project)
		{
			m.EndProject(project,Mission::ProjectEnd::Cancelled);
			return true;
		}
		exit = FindExit(m,side,false,false);
	}

	// No straight run or no way to pay for a crew. Use normal demolition
	// and salvage, one cell at a time until a truck can get through.
	if (exit.wall<0) return false;
	const auto& wall = m.buildings[unsigned(exit.wall)];
	if (unsigned(wall.side)!=side) return false;
	m.DamageBuilding(unsigned(exit.wall),wall.health);
	return true;
}
