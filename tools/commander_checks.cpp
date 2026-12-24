// Controlled starts for the economic and military planners. Actors still
// move, pay, collect and unload through the same fixed steps as a real game.
#include "game.hpp"
#include "commander_plan.hpp"
#include "plastik.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string_view>

using simplegl::Vec3;

static SquadMember& PaidUnit(Mission& m, unsigned side, Recruitment order, Vec3 point)
{
	auto* u = m.Deploy(side,order,point,point);
	assert(u && m.armies[side].plastik>=order.Cost());
	m.armies[side].plastik -= order.Cost();
	return *u;
}

// Relocate the unused toys' material into an inactive opponent's bank.
static void ClearSupplies(Mission& m, int keep = 0)
{
	for (unsigned i=0;i<m.map.yard.resources.size();++i)
	{
		auto& item = m.map.yard.resources[i];
		if (!item.remaining || int(i+1)==keep) continue;
		m.armies[1].plastik += item.remaining;
		item.remaining = 0;
		m.map.physics.remove_kinematic_box(item.body);
	}
	m.RefreshRoutes();
}

static void Outpost(Game& game, bool wrecks)
{
	auto& m = game.mission;
	auto& green = m.armies[0];
	Plastik ledger(m);
	assert(ledger.Total()==12720);
	m.participants = 14;
	m.commanders[0].nextThink = 60*300;
	for (auto& body : m.map.tanks) body.actor->haul.automatic = false;
	auto& worker = PaidUnit(m,0,{VehicleKind::Bulldozer},{10,0,100});
	const auto plan = [&] { return ExpandSupply(m,0,ArmyReport(m,0)); };
	// Plenty within one truck's ordinary circuit. Save the 60 PLASTIK.
	assert(!plan());
	ClearSupplies(m,wrecks ? 0 : 6);
	const Vec3 field = wrecks ? Vec3{96,0,94} : m.Stock(6).point;
	if (wrecks)
	{
		// Several individually small stains split across survey cells.
		for (int i=0;i<8;++i)
		{
			m.armies[1].plastik -= 60;
			m.map.Spill(field+Vec3{float(i%4)*6-9,0,float(i/4)*9-4},60,{});
			if (i==1) assert(!plan());
		}
		assert(m.map.deposits.size()==8);
	}
	else assert(m.Stock(6).amount==800);

	const auto funds = green.plastik;
	green.plastik = Cost(Structure::Depot)+Recruitment{VehicleKind::Truck}.Cost()-1;
	assert(!plan());
	green.plastik = funds;
	// The only rich patch is on the other side of a sealed road.
	m.tracks.Block({field.x*.5f,0,0},{4,0,220},0);
	m.tracks.fields.clear();
	assert(!plan() && green.plastik==funds && m.projects.empty());
	m.RefreshRoutes();
	// A competing foundation already paid for by another team is visible
	// before it gets a collider. Don't spend on the other end of that field.
	auto& rival = PaidUnit(m,1,{VehicleKind::Bulldozer},{0,0,-100});
	assert(m.Build(1,field+Vec3{0,0,20},Structure::Depot,false,~0ULL));
	assert(!plan() && green.plastik==funds && m.projects.size()==1);
	ledger.Check(m);
	m.EndProject(rival.work,Mission::ProjectEnd::Cancelled);
	// A live enemy gun on the site is also a reason to postpone spending.
	const auto ambush = m.Ground(field+Vec3{0,0,-18},true);
	auto& guard = PaidUnit(m,1,{VehicleKind::Tank},ambush);
	assert(!plan() && green.plastik==funds);
	guard.tank->patrol.position = guard.tank->patrol.target = {12,0,-100};
	guard.order = {guard.Position()};
	assert(plan() && worker.work && m.projects.size()==1);
	const auto at = m.projects.at(worker.work).point;
	assert(std::hypot(at.x-field.x,at.z-field.z)<35);
	assert(green.plastik==funds-Cost(Structure::Depot));
	assert(!plan());
	ledger.Check(m);
	const auto step = [&] {
		game.MissionStep(1.f/60);
		ledger.Check(m);
	};
	for (int tick=0;tick<60*60 && green.depotsBuilt<2;++tick) step();
	assert(green.depotsBuilt==2 && !worker.work && !plan());
	const auto index = m.buildings.size()-1;
	auto& depot = m.buildings[index];
	assert(depot.AcceptsCargo(0) && depot.point==at);
	// A chip trapped underneath the new footprint is closer than any
	// reachable pickup. It must not make the entire depot look unusable.
	m.armies[1].plastik -= 10;
	m.map.Spill(at,10,{});
	auto& truck = *m.roster[3].tank;
	m.Dispatch(0,1ULL<<3,0,-1);
	bool dispatched = false;
	for (int tick=0;tick<120*60 && depot.delivered<200;++tick)
	{
		step();
		dispatched |= truck.haul.outpost;
	}
	assert(dispatched && depot.delivered>=200 && !m.buildings[0].delivered);
	assert(green.delivered==depot.delivered && green.plastik==funds-Cost(Structure::Depot)+green.delivered);
	assert(green.recycled>=int(wrecks)*200);
	game.selectedBuilding = index;
	game.Draw();
	std::printf("Forward depot at %.0f,%.0f accepted %d PLASTIK after %.1f s\n",
		double(at.x),double(at.z),depot.delivered,double(m.ticks)/60);
}

bool CommanderCheck(Game& game, std::string_view name)
{
	if (name=="outpost" || name=="salvagepost") Outpost(game,name=="salvagepost");
	else return false;
	std::printf("%.*s passed\n",int(name.size()),name.data());
	return true;
}
