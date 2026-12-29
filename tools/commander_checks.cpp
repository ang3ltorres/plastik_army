// Controlled starts for the economic and military planners. Actors still
// move, pay, collect and unload through the same fixed steps as a real game.
#include "game.hpp"
#include "commander_plan.hpp"
#include "logistics.hpp"
#include "plastik.hpp"
#include "spotter.hpp"

#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string_view>
#include <vector>

using simplegl::Vec3;

static SquadMember& PaidUnit(Mission& m, unsigned side, Recruitment order, Vec3 point)
{
	auto* u = m.Deploy(side,order,point,point);
	assert(u && m.armies[side].plastik>=order.Cost());
	m.armies[side].plastik -= order.Cost();
	assert(m.armies[side].energy>=order.Energy());
	m.armies[side].energy -= order.Energy();
	m.armies[side].spentEnergy += order.Energy();
	return *u;
}

// Relocate the unused toys' material into an inactive opponent's bank.
static void ClearSupplies(Mission& m, int keep = 0)
{
	for (unsigned i=0;i<m.map.yard.resources.size();++i)
	{
		auto& item = m.map.yard.resources[i];
		if (!item.remaining || int(i+1)==keep) continue;
		(item.kind==ResourceKind::Energy ? m.armies[1].energy : m.armies[1].plastik) += item.remaining;
		item.remaining = 0;
		m.map.physics.remove_kinematic_box(item.body);
	}
	m.RefreshRoutes();
}

// A full local pile behind a solid wall cannot keep a base supplied.
// Use the same position, budget and roster with and without the wall.
static void SealedStock(Game& game)
{
	auto& m = game.mission;
	Plastik ledger(m);
	m.participants = 14;
	ClearSupplies(m,6);
	PaidUnit(m,0,{VehicleKind::Bulldozer},{10,0,100});
	const auto local = m.Ground(m.buildings[0].point+Front(game.map.Facing(0,0))*42,true);
	m.armies[1].plastik -= 300;
	m.map.Spill(local,300,{});
	Spotter scout(m,0,m.Stock(6).point+Vec3{15,0,0});
	const auto plan = [&] { return ExpandSupply(m,0,ArmyReport(m,0)); };
	const auto funds = m.armies[0].plastik;
	assert(!plan() && m.armies[0].plastik==funds && m.projects.empty());
	m.tracks.Block(local,{10,0,10},0);
	// A builder can reach the new field, but the only truck is cut off.
	// Check the same proposal on both sides of the road closure.
	auto& truck = m.roster[3].tank->patrol.position;
	truck = {92,0,100};
	m.tracks.Block({52,0,0},{4,0,220},0);
	m.tracks.fields.clear();
	assert(!plan() && m.armies[0].plastik==funds && m.projects.empty());
	// A second truck on the builder's side makes the site useful even
	// though the first truck still has no path through the wall.
	PaidUnit(m,0,{VehicleKind::Truck},{-10,0,108});
	const auto remaining = m.armies[0].plastik;
	assert(plan() && m.projects.size()==1);
	assert(GroundDistance(m.projects.begin()->second.point,m.Stock(6).point)<36);
	assert(m.armies[0].plastik==remaining-Cost(Structure::Depot));
	ledger.Check(m);
}

static void Outpost(Game& game, bool wrecks, bool power = false)
{
	auto& m = game.mission;
	auto& green = m.armies[0];
	Plastik ledger(m);
	assert(ledger.Total()==(game.session.level==Battlefield::Hill ? 54600 : 46600));
	m.participants = 14;
	m.commanders[0].nextThink = 60*300;
	for (auto& body : m.map.tanks) body.actor->haul.automatic = false;
	const bool hose = game.session.level==Battlefield::Hose;
	const auto home = m.map.Home(0);
	auto& worker = PaidUnit(m,0,{VehicleKind::Bulldozer},home+Vec3{10,0,-30});
	const auto plan = [&] { return ExpandSupply(m,0,ArmyReport(m,0)); };
	// Plenty within one truck's ordinary circuit. Keep the depot budget in reserve.
	assert(!plan());
	ClearSupplies(m,wrecks ? 0 : 6);
	const Vec3 field = wrecks ? (hose ? Vec3{12,0,144} : Vec3{96,0,94}) : m.Stock(6).point;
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
	else assert(m.Stock(6).amount==5000 && m.Stock(6).kind==ResourceKind::Plastik);
	if (power)
	{
		// Keep the exact same route and switch only the material. The
		// bank exchanges the field stock with energy from removed toys.
		auto& fixed = m.map.yard.resources[5];
		fixed.kind = ResourceKind::Energy;
		m.armies[1].plastik += fixed.remaining;
		m.armies[1].energy += green.energy-fixed.remaining;
		green.energy = 0;
		ledger.Check(m);
	}
	m.UpdateVision();
	assert(!plan()); // A rich field that no one has found yet.
	Spotter scout(m,0,field+Vec3{-15,0,0});

	const auto funds = green.plastik;
	green.plastik = Cost(Structure::Depot)+Recruitment{VehicleKind::Truck}.Cost()-1;
	assert(!plan());
	green.plastik = funds;
	// The only rich patch is on the other side of a sealed road.
	m.tracks.Block({(home.x+field.x)*.5f,0,0},{4,0,220},0);
	m.tracks.fields.clear();
	assert(!plan() && green.plastik==funds && m.projects.empty());
	m.RefreshRoutes();
	// An enemy's private blueprint is not a target. A visible foundation
	// is enough to avoid competing for the same field.
	auto& rival = PaidUnit(m,1,{VehicleKind::Bulldozer},m.Ground(field+Vec3{0,0,34},true));
	m.UpdateVision();
	const auto site = field+(hose ? Vec3{20,0,0} : Vec3{0,0,20});
	assert(m.Build(1,site,Structure::Depot,false,~UnitMask{}));
	rival.tank->patrol.position = rival.order.goal;
	const int rivalSite = rival.work;
	for (unsigned t=0;t<m.projects.at(rivalSite).SetupTicks();++t) m.Work();
	assert(!rival.work && m.projects.at(rivalSite).progress);
	assert(!plan() && green.plastik==funds && m.projects.size()==1);
	ledger.Check(m);
	m.EndProject(rivalSite,Mission::ProjectEnd::Cancelled);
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
	for (int tick=0;tick<120*60 && depot.Unloaded()<200;++tick)
	{
		step();
		dispatched |= truck.haul.outpost;
	}
	assert(dispatched && depot.Unloaded()>=200 && !m.buildings[0].Unloaded());
	if (power) assert(green.energy==depot.deliveredEnergy && green.energy>=200 && !depot.delivered);
	assert(green.delivered==depot.delivered && green.plastik==funds-Cost(Structure::Depot)+green.delivered);
	assert(green.recycled>=int(wrecks)*200);
	game.selectedBuilding = index;
	game.Draw();
	std::printf("Forward depot at %.0f,%.0f accepted %d PLASTIK and %d energy after %.1f s\n",
		double(at.x),double(at.z),depot.delivered,depot.deliveredEnergy,double(m.ticks)/60);
}

// Start with a working, paid unloading lane. Check both a large toy and
// a cluster of small wrecks, then follow the new line through its first exit.
static void ForwardBase(Game& game, bool wrecks, bool power)
{
	Outpost(game,wrecks,power);
	auto& m = game.mission;
	m.armies[0].Site(Facility::HQ).level = 2;
	Plastik ledger(m);
	auto& army = m.armies[0];
	const auto depot = m.buildings.size()-1;
	const auto center = m.buildings[depot].point;
	auto& bot = m.commanders[0];
	bot.nextThink = 600*60;
	m.roster[3].tank->haul.automatic = false;
	const int funding = 900+(power ? army.deliveredEnergy : 0);
	m.armies[1].plastik -= funding;
	army.plastik += funding;
	const auto home = m.map.Home(0);
	const auto station = [&](Structure type, Vec3 point) {
		m.Construct(0,type,home+point);
		army.plastik -= Cost(type);
	};
	station(Structure::Barracks,{-22,0,-20});
	station(Structure::Tower,{26,0,-26});
	station(Structure::AmmoTent,{18,0,-10});
	m.RefreshRoutes();
	auto& truck = PaidUnit(m,0,{VehicleKind::Truck},m.Ground(center+Vec3{0,0,-30},true));
	truck.tank->haul.automatic = false;
	for (int i=0;i<4;++i) PaidUnit(m,0,{},m.Ground(home+Vec3{float(2*i),0,-30}));
	const auto expand = [&](int spare) { return DevelopOutpost(m,0,ArmyReport(m,0),spare); };
	assert(!expand(350)); // Don't send the only crew away from home.
	auto& backup = PaidUnit(m,0,{VehicleKind::Bulldozer},m.Ground(home+Vec3{30,0,-10},true));
	ledger.Check(m);
	const auto balance = army.plastik;
	assert(!expand(80));
	bot.UnderAttack(m.ticks,0,false);
	assert(!expand(350));
	bot.watch = {};
	const int delivered = m.buildings[depot].Unloaded();
	auto& counter = power ? m.buildings[depot].deliveredEnergy : m.buildings[depot].delivered;
	counter = 0;
	assert(!expand(350));
	counter = delivered;
	assert(army.plastik==balance && m.projects.empty());

	const auto step = [&] {
		game.MissionStep(1.f/60);
		ledger.Check(m);
	};
	const auto construct = [&](Structure type) {
		const int funds = army.plastik;
		assert(expand(350));
		assert(m.projects.size()==1 && !backup.work && m.projects.begin()->second.type==type);
		assert(army.plastik==funds-Cost(type) && !expand(350));
		for (int t=0;t<3600 && !m.projects.empty();++t) step();
		assert(m.projects.empty());
		const auto& site = m.buildings.back();
		assert(site.type==type && site.Ready() && GroundDistance(site.point,center)<36);
		const auto ramp = DepotLane(m.tracks,m.map.navigation,m.buildings[depot],m.map.Home(0));
		assert(ramp && ramp->entry!=ramp->exit);
	};
	construct(Structure::Tower);
	construct(Structure::Barracks);
	const auto& site = army.sites.back();
	assert(site.built && site.type==Facility::Barracks);
	ArmyReport report(m,0);
	assert(report.AtHome(Structure::Barracks)==1 && report.forwardBarracks);
	const Strategy plan{4,4,14,18,48,114,3,20,3,80,6};
	const int trained = army.trained;
	TrainForces(m,bot,0,plan,report,200,army.plastik-Spec(Rank::Grunt).price);
	assert(site.queue.size()==1 && army.sites.front().queue.empty());
	for (int t=0;t<1800 && (army.trained==trained || m.buildings[site.building].passage.slot>=0);++t) step();
	assert(army.trained==trained+1 && site.queue.empty() && m.buildings[site.building].passage.slot<0);
	const auto& rookie = m.roster[unsigned(army.strength-1)];
	assert(rookie.Alive() && GroundDistance(rookie.Position(),site.point)<36);
	CommandSquads(m,bot,0,plan,ArmyReport(m,0),{},100);
	assert(GroundDistance(rookie.order.goal,site.yard)<24);

	// Resupply the deployed squad before buying cover. Leave money for
	// another Grunt and prove a loaded truck can still finish the circuit.
	construct(Structure::AmmoTent);
	// Two loads justify a lookout. Its sight must not disrupt the next
	// wall, another delivery, or trigger a duplicate radar order.
	// A scout truck can temporarily cover one of the two unseen sectors.
	// Return it to this lane and measure radar demand when it unloads.
	if (power)
	{
		const int before = m.buildings[depot].deliveredEnergy;
		m.Dispatch(0,8,6,-1);
		for (int t=0;t<7200 && m.buildings[depot].deliveredEnergy==before;++t) step();
		assert(m.buildings[depot].deliveredEnergy>before);
	}
	assert(NeedsRadar(m,0,center,300));
	construct(Structure::Radar);
	assert(!NeedsRadar(m,0,center,300));
	const int funds = army.plastik;
	assert(!expand(Spec(Rank::Grunt).price+2*Cost(Structure::Wall)));
	assert(expand(350) && m.projects.size()==1 && !backup.work);
	const auto& wall = m.projects.begin()->second;
	assert(wall.type==Structure::Wall && wall.sections>=3 && funds-army.plastik==wall.Value());
	const auto path = wall.wallPath;
	assert(!expand(350));
	for (int t=0;t<3600 && !m.projects.empty();++t) step();
	assert(m.projects.empty());
	for (auto cell : path) assert(m.walls.Friendly(cell,0));
	// Wire can now protect each exposed flank after the wall is finished.
	// No duplicate posts, even when both dozers are available.
	unsigned posts = 0;
	while (expand(350))
	{
		assert(posts<2 && m.projects.size()==1 && !backup.work);
		assert(m.projects.begin()->second.type==Structure::WirePost && !expand(350));
		for (int t=0;t<2400 && !m.projects.empty();++t) step();
		assert(m.projects.empty() && m.buildings.back().type==Structure::WirePost);
		++posts;
	}
	assert(posts && m.wires.size()==posts);
	const auto ramp = DepotLane(m.tracks,m.map.navigation,m.buildings[depot],m.map.Home(0));
	assert(ramp && ramp->entry!=ramp->exit);
	// The initial eight scrap piles can be empty by now. Recycle one
	// more load at the surveyed location to exercise the finished lanes.
	if (wrecks)
	{
		m.armies[1].plastik -= Tank::capacity;
		m.map.Spill(game.session.level==Battlefield::Hose ? Vec3{12,0,144} : Vec3{96,0,94},Tank::capacity,{});
		m.UpdateVision();
	}
	// Automatic hauling switches to PLASTIK above the energy reserve.
	// Keep the battery order explicit and count only the requested load.
	const auto received = [&] {
		const auto& b = m.buildings[depot];
		return power ? b.deliveredEnergy : b.delivered;
	};
	const int target = received()+100;
	m.Dispatch(0,1ULL<<3,power ? 6 : 0,-1);
	for (int t=0;t<7200 && received()<target;++t) step();
	assert(received()>=target);
	game.Draw();
}

// A truck one load away from paying for an operator or a landing
// party can justify postponing ordinary purchases for one trip.
static void RadioBudget(Game& game)
{
	auto& m = game.mission;
	auto& force = m.armies[0];
	auto& hq = force.Site(Facility::HQ);
	hq.level = 3;
	m.Construct(0,Structure::Barracks,{22,0,118});
	PaidUnit(m,0,{VehicleKind::Bulldozer},{-14,0,100});
	for (int i=0;i<4;++i) PaidUnit(m,0,{},m.Ground({float(2*i),0,105}));
	for (auto& vehicle : game.map.tanks) vehicle.actor->haul.automatic = false;
	auto& truck = *m.roster[3].tank;
	// Keep a real load in transit. The other line must wait for the
	// last 150 P, and clearing the ramp must release exactly one order.
	force.plastik = 950;
	const Strategy plan{4,4,14,18,48,114,3,20,3,80,6};
	const auto shop = [&] {
		ArmyReport report(m,0);
		TrainForces(m,m.commanders[0],0,plan,report,300,700);
		assert(force.Site(Facility::Barracks).queue.empty());
	};
	Plastik ledger(m);
	for (bool support : {false,true})
	{
		const int budget = support ? 1050 : 950;
		m.armies[1].plastik -= budget-force.plastik+Tank::capacity;
		force.plastik = budget;
		truck.cargo = Tank::capacity;
		m.Dispatch(0,UnitMask::One(3),0,0);
		assert(ArmyReport(m,0).incomingPlastik==Tank::capacity);
		shop();
		assert(force.plastik==budget && hq.queue.empty() && force.calls.empty());
		for (int t=0;t<1800 && (truck.cargo || m.roster[3].soldier->facility>=0);++t)
			game.MissionStep(1.f/60);
		assert(!truck.cargo && force.plastik==budget+Tank::capacity);
		truck.haul.automatic = false;
		shop();
		assert(force.plastik==700);
		if (!support)
		{
			assert(hq.queue.size()==1 && hq.queue.front().rank==Rank::Radio);
			FastProduce(m,0,60);
		}
		else assert(force.calls.size()==1 && force.calls[0].power==RadioPower::Paratroopers && force.energy==800);
		ledger.Check(m);
	}

	// A second truck and steady deliveries let an airborne commander
	// save longer. Energy alone must not extend the wait indefinitely.
	assert(m.CancelCall(force.calls[0].caller));
	PaidUnit(m,0,{VehicleKind::Truck},{-17,0,88}).tank->haul.automatic = false;
	m.commanders[0].doctrine = 1;
	m.armies[1].plastik += force.plastik-800;
	force.plastik = 800;
	const int delivery = force.lastPlastikDelivery;
	assert(delivery && m.ticks-delivery<20*60);
	shop();
	assert(force.calls.empty());
	m.ticks = delivery+19*60;
	truck.cargo = Tank::capacity;
	truck.cargoKind = ResourceKind::Energy;
	m.armies[1].energy -= Tank::capacity;
	m.Dispatch(0,UnitMask::One(3),0,0);
	for (int t=0;t<1800 && (truck.cargo || m.roster[3].soldier->facility>=0);++t)
		game.MissionStep(1.f/60);
	assert(!truck.cargo && force.deliveredEnergy==Tank::capacity);
	assert(m.ticks>=delivery+20*60 && force.lastPlastikDelivery==delivery);
	shop();
	assert(force.calls.size()==1 && force.calls.front().power==RadioPower::Magnifier && force.plastik==700);
	ledger.Check(m);
}

// Losing the last three links of the supply chain costs 200 + 500 + 150.
// Reclaim a waiting factory card and a reserved site only if the whole
// replacement can be funded. Do not gift the losing side any PLASTIK.
static void SellOff(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	m.ticks = 240*60;
	m.participants = 14;
	for (auto& bot : m.commanders) bot.nextThink = 300*60;
	m.Construct(0,Structure::Barracks,{22,0,118});
	m.Construct(0,Structure::Barracks,{-26,0,94});
	m.RefreshRoutes();
	auto& school = army.Site(Facility::Barracks);
	school.level = 2;
	const auto spare = m.buildings.size()-1;
	assert(school.building!=spare);
	army.Site(Facility::HQ).level = 3;
	auto& radio = PaidUnit(m,0,{.rank=Rank::Radio},{4,0,94});
	const int id = int(&radio-m.roster.data());
	army.plastik = 500;
	Plastik ledger(m);

	assert(!m.PrepareCall(id,RadioPower::Paratroopers));
	assert(!RecoverBudget(m,0,651,1,true));
	assert(army.PendingCall(id) && army.plastik==0 && m.buildings[spare].Ready());
	assert(RecoverBudget(m,0,500,1,true));
	assert(!army.PendingCall(id) && army.plastik==500 && army.energy==1000);
	ledger.Check(m);

	// No sale for a routine purchase. With no working truck, the spare
	// basic line alone gets the convoy moving again. Protect the Super line.
	m.armies[1].plastik += army.plastik;
	army.plastik = 0;
	assert(!RecoverBudget(m,0,150,1) && m.buildings[spare].Ready());
	m.KillSelected(0,UnitMask::One(3));
	game.MissionStep(1.f/60);
	assert(!ArmyReport(m,0).trucks);
	m.commanders[0].Update(m,0);
	assert(!m.buildings[spare].health && school.built && school.Upgraded());
	const auto& queue = army.Headquarters().queue;
	assert(!army.plastik && army.calls.empty() && queue.size()==1 && queue.front().vehicle==VehicleKind::Truck);
	ledger.Check(m);
	const int start = m.ticks;
	while (!army.delivered && m.ticks<start+120*60)
	{
		game.MissionStep(1.f/60);
		ledger.Check(m);
	}
	assert(army.delivered && army.depotsBuilt && school.built && school.Upgraded());
}

static void Blackout(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	Plastik ledger(m);
	m.ticks = 90*60;
	m.participants = 14;
	for (auto& bot : m.commanders) bot.nextThink = 300*60;
	m.Construct(0,Structure::Barracks,{22,0,118});
	army.plastik -= Cost(Structure::Barracks);
	auto& factory = army.Site(Facility::Barracks);
	assert(m.Train(0,factory,{}));
	auto& crew = PaidUnit(m,0,{VehicleKind::Bulldozer},{-14,0,100});
	assert(m.Build(0,{26,0,86},Structure::Tower));
	const int tower = crew.work;
	m.armies[1].plastik += army.plastik-599;
	army.plastik = 599;
	m.DamageBuilding(0,999);
	m.KillSelected(0,UnitMask::One(3) | UnitMask::One(unsigned(&crew-m.roster.data())));
	game.MissionStep(1.f/60);
	ledger.Check(m);
	assert(!army.depotsBuilt && !army.builders && !ArmyReport(m,0).trucks);
	auto& commander = m.commanders[0];
	commander.Update(m,0);
	assert(army.plastik==599 && m.projects.contains(tower) && factory.queue.size()==1);
	--m.armies[1].plastik;
	++army.plastik;
	commander.Update(m,0);
	ledger.Check(m);
	assert(factory.queue.empty() && !m.projects.contains(tower));
	const auto& queue = army.Headquarters().queue;
	assert(army.plastik==650 && queue.size()==1 && queue.front().vehicle==VehicleKind::Bulldozer);
	const int start = m.ticks;
	while (!army.delivered && m.ticks<start+160*60)
	{
		game.MissionStep(1.f/60);
		ledger.Check(m);
	}
	assert(army.delivered && army.depotsBuilt && army.builders && ArmyReport(m,0).trucks);
	std::printf("Supply chain rebuilt, first delivery of %d PLASTIK at %.1f s\n",
		army.delivered,double(m.ticks-start)/60);
}

static void DamagedDepot(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	Plastik ledger(m);
	m.participants = 14;
	m.ticks = 90*60;
	m.commanders[0].nextThink = 300*60;
	auto& crew = PaidUnit(m,0,{VehicleKind::Bulldozer},{-16,0,108});
	const auto point = m.buildings[0].point;
	m.DamageBuilding(0,999);
	assert(m.Build(0,point,Structure::Depot));
	const int id = crew.work;
	const auto step = [&] {
		game.MissionStep(1.f/60);
		ledger.Check(m);
	};
	const int start = m.ticks;
	while (m.projects.at(id).Health()<18 && m.ticks<start+30*60) step();
	const auto& job = m.projects.at(id);
	assert(job.Health()==18);
	const auto depot = unsigned(job.building);
	m.DamageBuilding(depot,9);
	assert(job.missing==125 && job.Health()==9);
	m.KillSelected(0,UnitMask::One(3) | UnitMask::One(unsigned(&crew-m.roster.data())));
	step();
	// The foundation keeps rebuilding after the builder dies. The last
	// savings must buy a truck, even if there is no money for a dozer.
	const int savings = job.missing+fleet[unsigned(VehicleKind::Truck)].price;
	m.armies[1].plastik += army.plastik-savings;
	army.plastik = savings;
	m.commanders[0].Update(m,0);
	assert(army.plastik==job.missing && m.projects.contains(id));
	assert(army.Headquarters().queue.front().vehicle==VehicleKind::Truck);
	while (!army.delivered && m.ticks<start+175*60) step();
	assert(army.delivered && army.depotsBuilt==1 && !m.projects.contains(id));
	assert(m.buildings[depot].delivered==army.delivered && army.plastik==army.delivered);
	assert(m.buildings[depot].health==m.buildings[depot].MaxHealth());
	std::printf("Resumed depot %u after losing both workers, delivery at %.1f s\n",
		depot,double(m.ticks-start)/60);
}

// One truck still has a short collection at home. The second one must
// serve a new site in parallel, even on a low difficulty setting.
static void TwoCrews(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	Plastik ledger(m);
	m.participants = 14;
	m.difficulty = Difficulty::VeryEasy;
	m.ticks = 240*60;
	for (auto& body : m.map.tanks) body.actor->haul.automatic = false;
	PaidUnit(m,0,{VehicleKind::Bulldozer},{14,0,102});
	const auto post = Snap(Vec3{58,0,98},Structure::Depot);
	assert(m.CanBuild(0,post,Structure::Depot));
	m.Construct(0,Structure::Depot,post);
	army.plastik -= Cost(Structure::Depot);
	m.RefreshRoutes();
	const auto index = m.buildings.size()-1;
	m.armies[1].plastik += army.plastik-700;
	army.plastik = 700;
	m.armies[1].plastik -= 300;
	m.map.Spill(m.Ground(post+Vec3{20,0,-8},true),300,{});
	m.Dispatch(0,1ULL<<3,0,-1);
	m.commanders[0].Update(m,0);
	assert(army.plastik==550 && ArmyReport(m,0).trucks==2);
	m.commanders[0].nextThink = 400*60;
	const auto start = m.ticks;
	while (m.ticks<start+100*60 && (!m.buildings[index].delivered || !m.buildings[0].delivered))
	{
		game.MissionStep(1.f/60);
		ledger.Check(m);
	}
	assert(m.buildings[0].delivered>=Tank::capacity && m.buildings[index].delivered>=Tank::capacity);
	assert(army.plastik==550+army.delivered);
	std::printf("Two depots received %d and %d PLASTIK in %.1f s\n",
		m.buildings[0].delivered,m.buildings[index].delivered,double(m.ticks-start)/60);
}

static void Reserve(Game& game, std::string_view loss)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	Plastik ledger(m);
	m.participants = 14;
	m.ticks = 240*60;
	m.roster[3].tank->haul.automatic = false;
	PaidUnit(m,0,{VehicleKind::Bulldozer},{14,0,102});
	m.Construct(0,Structure::Barracks,{22,0,118});
	army.plastik -= Cost(Structure::Barracks);
	const auto factory = army.Site(Facility::Barracks).building;
	m.DamageBuilding(factory,35);
	const bool convoy = loss=="lostconvoy" || loss=="lostcolumn";
	const bool twoDepots = loss=="lostroute" || convoy;
	const int savings = twoDepots ? 650 : 700;
	if (twoDepots)
	{
		PaidUnit(m,0,{VehicleKind::Bulldozer},{10,0,92});
		const auto post = Snap(Vec3{58,0,98},Structure::Depot);
		assert(m.CanBuild(0,post,Structure::Depot));
		m.Construct(0,Structure::Depot,post);
		army.plastik -= Cost(Structure::Depot);
		m.RefreshRoutes();
	}
	const auto outpost = m.buildings.size()-1;
	if (convoy)
	{
		// Two trucks on the same road can fall together after a failed
		// attack or during a second strike on the base.
		auto& second = PaidUnit(m,0,{VehicleKind::Truck},{10,0,94});
		second.tank->haul.automatic = false;
		if (loss=="lostcolumn")
			m.commanders[0].rally = {.minimum=8,.until=m.ticks+60*60,.failures=1,.start=2};
		else
		{
			m.KillSelected(0,1ULL<<2); // Two remaining fighters defer the next tower.
			m.commanders[0].UnderAttack(m.ticks-15*60,0,false);
		}
	}
	m.armies[1].plastik += army.plastik-(savings+6);
	army.plastik = savings+6;
	const auto step = [&] {
		game.MissionStep(1.f/60);
		ledger.Check(m);
	};
	for (int i=0;i<25*60;++i) step();
	assert(army.plastik==savings && m.buildings[factory].health>65);
	const int start = m.ticks;
	if (loss=="dualloss")
	{
		// Strike just after HQ accepts a replacement worker. A surviving
		// truck full of PLASTIK is worthless without an unloading ramp.
		m.KillSelected(0,1ULL<<4);
		while (army.Headquarters().queue.empty() && m.ticks<start+10*60) step();
		assert(army.plastik==500 && !army.Headquarters().queue.empty());
		m.roster[3].tank->haul.automatic = true;
	}
	else
	{
		m.KillSelected(0,(1ULL<<3)|(convoy ? 1ULL<<6 : 0));
		if (twoDepots)
		{
			m.DamageBuilding(outpost,999);
			while (army.Headquarters().queue.empty() && m.ticks<start+10*60) step();
			assert(army.plastik==500 && !army.Headquarters().queue.empty());
		}
	}
	m.DamageBuilding(0,999);
	while (!army.delivered && m.ticks<start+160*60) step();
	assert(army.delivered && army.depotsBuilt && ArmyReport(m,0).trucks);
	std::printf("Repair crew kept the last %d PLASTIK for replacement, recovery in %.1f s\n",
		savings,double(m.ticks-start)/60);
}

// A roster full of soldiers across the yard cannot cover a truck
// leaving HQ. Wait out the ambush when this is the very last 150.
static void LastTruck(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	Plastik ledger(m);
	m.participants = 14;
	m.ticks = 240*60;
	auto& bot = m.commanders[0];
	bot.nextThink = 300*60;
	m.KillSelected(0,1ULL<<3);
	game.MissionStep(1.f/60);
	for (int i=0;i<3;++i)
		m.roster[unsigned(i)].Actor().character.respawn({-100.f+4*i,0,98});
	auto& raider = m.roster[Mission::teamSize+1].Actor();
	const auto spawn = raider.character.feet(1);
	raider.character.respawn({-22,0,96});
	m.armies[1].plastik += army.plastik-150;
	army.plastik = 150;
	bot.Update(m,0);
	ledger.Check(m);
	assert(army.plastik==150 && army.Headquarters().queue.empty());
	raider.character.respawn(spawn);
	const int start = m.ticks;
	while (!army.delivered && m.ticks<start+90*60)
	{
		game.MissionStep(1.f/60);
		ledger.Check(m);
	}
	assert(army.delivered && ArmyReport(m,0).trucks);
	std::printf("Last truck dispatched after ambush cleared, delivery at %.1f s\n",double(m.ticks-start)/60);
}

// Protect the only remaining income until the first load can pay for
// another truck. The escort has to leave its guard post and come back.
static void Convoy(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	Plastik ledger(m);
	m.participants = 14;
	m.difficulty = Difficulty::Normal;
	m.ticks = 240*60;
	for (auto& body : m.map.tanks) body.actor->haul.automatic = false;
	ClearSupplies(m);
	auto& driver = m.roster[3];
	driver.tank->haul.automatic = true;
	m.armies[1].plastik += army.plastik-Tank::capacity;
	army.plastik = 0;
	const auto home = game.map.Home(0);
	m.map.Spill(m.Ground(home+Front(game.map.Facing(0,0))*56,true),Tank::capacity,{});
	const auto step = [&] {
		game.MissionStep(1.f/60);
		ledger.Check(m);
	};
	step();
	const auto escorts = [&] {
		int count = 0;
		for (unsigned i=0;i<3;++i)
			count += m.roster[i].order.escort==3;
		return count;
	};
	assert(escorts()==1);
	bool covered = false;
	const int start = m.ticks;
	while (!army.delivered && m.ticks<start+90*60)
	{
		step();
		for (unsigned i=0;i<3;++i)
		{
			const auto& guard = m.roster[i];
			if (guard.order.escort!=3) continue;
			covered |= GroundDistance(guard.Position(),home)>32 &&
				GroundDistance(guard.Position(),driver.Position())<18;
		}
	}
	assert(covered && army.delivered==Tank::capacity);
	for (int i=0;i<15*60 && escorts();++i) step();
	assert(!escorts());
	std::printf("Last truck covered, 150 PLASTIK delivered and escort released in %.1f s\n",double(m.ticks-start)/60);
}

// A strike between planning ticks knocks out the right tower. The attacker
// has gone. Rebuild on that flank, cover it and then resume the offensive.
static void Breach(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	auto& bot = m.commanders[0];
	Plastik ledger(m);
	m.participants = 14;
	m.difficulty = Difficulty::Normal;
	m.ticks = 120*60;
	for (auto& body : m.map.tanks) body.actor->haul.automatic = false;
	m.armies[1].plastik -= 320;
	army.plastik += 320;
	PaidUnit(m,0,{VehicleKind::Bulldozer},{14,0,90});
	for (int i=0;i<6;++i) PaidUnit(m,0,{},m.Ground({float(i*4)-10,0,104}));
	const auto home = game.map.Home(0);
	const auto front = Front(game.map.Facing(0,0)), right = Front(game.map.Facing(0,1));
	for (float offset : {-26.f,26.f})
	{
		const auto post = Snap(home+front*26+right*offset,Structure::Tower);
		assert(m.CanBuild(0,post,Structure::Tower));
		m.Construct(0,Structure::Tower,post);
		army.plastik -= Cost(Structure::Tower);
	}
	m.RefreshRoutes();
	// The first decision books a second truck before the hit.
	m.armies[1].plastik += army.plastik-1050;
	army.plastik = 1050;
	bot.nextBuild = bot.nextRecruit = bot.nextSurvey = m.ticks+120*60;
	const auto step = [&] {
		game.MissionStep(1.f/60);
		ledger.Check(m);
	};
	for (int t=0;t<5*60;++t) step();
	assert(bot.raid.units.Count()>=6 && army.plastik==900);
	auto& tower = m.buildings.back();
	assert(tower.Ready() && tower.type==Structure::Tower);
	m.Strike(Team::Tan,tower.body,tower.point+Vec3{0,2,0},tower.health,0);
	assert(!tower.health && !ArmyReport(m,0).invaders);
	const int start = m.ticks;
	while (m.projects.empty() && m.ticks<start+8*60) step();
	assert(m.projects.size()==1 && army.plastik==700 && !bot.raid.units);
	const auto& job = m.projects.begin()->second;
	assert(job.side==0 && job.type==Structure::Tower && dot(job.point-home,right)>0);
	const auto covering = std::ranges::count_if(std::span(m.roster).first(Mission::teamSize),[&](const auto& unit) {
		return unit.Alive() && !unit.tank && dot(unit.order.goal-home,right)>12 &&
			GroundDistance(unit.order.goal,home)<45;
	});
	assert(covering>=2);
	m.roster[3].tank->haul.automatic = true;
	int restored = 0, launched = 0;
	while (m.ticks<start+120*60 && (!restored || !launched || !army.delivered))
	{
		step();
		if (!restored && m.projects.empty() && ArmyReport(m,0).flanks[1].tower)
			restored = m.ticks-start;
		if (!launched && bot.raid.units) launched = m.ticks-start;
	}
	assert(restored && army.delivered && launched>=12*60);
	std::printf("Breach covered by %d guards, rebuilt in %.1f s, attack resumed after %.1f s\n",
		int(covering),double(restored)/60,double(launched)/60);
}

// No towers yet and the only available money is the replacement fund.
// A pair of raiders probes both approaches and withdraws, so the AI
// has to remember where to put the first real load of PLASTIK.
static void Rearm(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	auto& bot = m.commanders[0];
	Plastik ledger(m);
	m.participants = 14;
	m.difficulty = Difficulty::Normal;
	m.ticks = 240*60;
	for (auto& body : m.map.tanks) body.actor->haul.automatic = false;
	ClearSupplies(m);
	const auto home = game.map.Home(0);
	const auto front = Front(game.map.Facing(0,0)), right = Front(game.map.Facing(0,1));
	m.map.Spill(m.Ground(home+front*56,true),Tank::capacity,{});
	m.Construct(0,Structure::Barracks,{22,0,118});
	army.plastik -= Cost(Structure::Barracks);
	PaidUnit(m,0,{VehicleKind::Bulldozer},{14,0,90});
	m.armies[1].plastik += army.plastik-750-Tank::capacity;
	army.plastik = 750;
	for (int flank : {-1,1})
	{
		auto& scout = m.roster[Mission::teamSize+1].Actor();
		auto& leader = m.roster[Mission::teamSize+2].Actor();
		const auto a = scout.character.feet(1), b = leader.character.feet(1);
		const auto position = home+front*36+right*float(29*flank);
		scout.character.respawn(m.Ground(position));
		leader.character.respawn(m.Ground(position+front*5));
		assert(ArmyReport(m,0).invaders==2);
		bot.Update(m,0);
		assert(m.projects.empty() && army.plastik==750);
		scout.character.respawn(a);
		leader.character.respawn(b);
	}
	assert(!ArmyReport(m,0).invaders);
	const int start = m.ticks;
	m.roster[3].tank->haul.automatic = true;
	while (m.ticks<start+60*60 && m.projects.empty())
	{
		game.MissionStep(1.f/60);
		ledger.Check(m);
	}
	assert(m.ticks>=start+12*60 && army.delivered==Tank::capacity && m.projects.size()==1);
	const auto& job = m.projects.begin()->second;
	assert(job.type==Structure::Tower && dot(job.point-home,right)>0 && army.plastik>=700);
	std::printf("Spent first delivery on the last threatened approach in %.1f s\n",double(m.ticks-start)/60);
}

// Collapse a real sortie at the first bend. Survivors have to be given
// new orders, reach home, earn reinforcements and join a larger second push.
static void Repulse(Game& game, bool breakthrough)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	Plastik ledger(m);
	m.ticks = 120*60;
	m.difficulty = Difficulty::Normal;
	m.participants = 14;
	m.Construct(0,Structure::Barracks,{22,0,118});
	army.plastik -= Cost(Structure::Barracks);
	for (int i=0;i<6;++i)
		PaidUnit(m,0,{},m.Ground({float(i*4)-10,0,104}));
	auto& bot = m.commanders[0];
	const auto step = [&] {
		game.MissionStep(1.f/60);
		ledger.Check(m);
	};
	step();
	const auto first = bot.raid.units;
	assert(first.Count()==6 && bot.raid.start>=0);
	for (int i=0;i<8*60;++i) step();
	assert(bot.raid.units==first);
	auto keep = first;
	for (int i=0;i<4;++i) keep.DropFirst();
	const auto hq = m.armies[unsigned(bot.raid.start)].Headquarters().building;
	if (breakthrough)
	{
		m.DamageBuilding(hq,130);
		Spotter scout(m,0,m.buildings[hq].point+Vec3{20,0,0});
	}
	m.KillSelected(0,first & ~keep);
	const int start = m.ticks;
	const auto income = army.delivered;
	for (int tick=0;tick<6*60 && bot.raid.start>=0;++tick) step();
	if (breakthrough)
	{
		assert(bot.raid.units==keep && !bot.rally.Active(m.ticks));
		for (int tick=0;tick<18*60 && bot.raid.units;++tick)
		{
			for (auto bits=keep;bits;bits.DropFirst())
				if (m.roster[bits.First()].order.structure==int(hq)) return;
			step();
		}
		assert(!m.buildings[hq].health);
		return;
	}
	assert(bot.raid.start<0 && !bot.raid.units);
	for (auto bits=keep;bits;bits.DropFirst())
	{
		const auto& u = m.roster[bits.First()];
		const auto delta = u.order.goal-game.map.Home(0);
		assert(u.Alive() && u.order.structure<0 && dot(delta,delta)<48*48);
	}
	bool home = false;
	while (!bot.raid.units && m.ticks<start+180*60)
	{
		step();
		bool together = true;
		for (auto bits=keep;bits;bits.DropFirst())
		{
			const auto delta = m.Position(int(bits.First()))-game.map.Home(0);
			together &= dot(delta,delta)<48*48;
		}
		home |= together;
	}
	const int next = bot.raid.units.Count();
	std::printf("Repulse at 6, returned=%d, second wave=%d after %.1f s with %d PLASTIK collected\n",
		int(home),next,double(m.ticks-start)/60,army.delivered-income);
	assert(home && next>=8 && army.delivered>income && m.ticks-start>=20*60);
	assert((bot.raid.units&keep)!=0 && ArmyReport(m,0).defenders>=2);
}

// Destroy both neighboring HQs, leave the far one standing and close
// one side with a tower. A failed frontal attack should change the next
// actual route, including which side of the base the column reaches.
static void Outflank(Game& game, int direction)
{
	auto& m = game.mission;
	Plastik ledger(m);
	m.participants = 14;
	m.difficulty = Difficulty::Normal;
	m.ticks = 360*60;
	for (auto& body : m.map.tanks) body.actor->haul.automatic = false;
	for (unsigned side : {2u,3u}) m.DamageBuilding(m.armies[side].Headquarters().building,999);
	{ Spotter west(m,0,m.map.Home(2)); }
	{ Spotter east(m,0,m.map.Home(3)); }
	const auto post = Snap(game.map.Home(1)+Vec3{-30.f*direction,0,26},Structure::Tower);
	assert(m.CanBuild(1,post,Structure::Tower));
	m.Construct(1,Structure::Tower,post);
	m.armies[1].plastik -= Cost(Structure::Tower);
	m.RefreshRoutes();
	Spotter scout(m,0,post+Vec3{0,0,50});
	for (int i=0;i<9;++i) PaidUnit(m,0,{},m.Ground({float(i*4)-16,0,102}));
	auto& bot = m.commanders[0];
	bot.raid.next = m.ticks;
	bot.rally = {.minimum=8,.until=m.ticks+120*60,.failures=1,.start=1};
	const int start = m.ticks;
	int atBend = 0, reached = 0;
	while (m.ticks<start+115*60 && !reached)
	{
		game.MissionStep(1.f/60);
		ledger.Check(m);
		if (m.ticks==start+1)
		{
			assert(bot.raid.start==1 && bot.raid.units.Count()>=8);
			assert(bot.rally.road==(direction>0 ? 3 : 2));
		}
		int nearby = 0;
		for (auto members=bot.raid.units;members;members.DropFirst())
		{
			const auto p = m.Position(int(members.First()));
			if (p.x*direction>75 && std::abs(p.z)<38) ++nearby;
			if (p.x*direction>15 && GroundDistance(p,game.map.Home(1))<60) reached = m.ticks-start;
		}
		atBend = std::max(atBend,nearby);
	}
	assert(atBend>=4 && reached);
	std::printf("Flank %d, %d fighters at bend, entered enemy base from open side after %.1f s\n",
		direction,atBend,double(reached)/60);
}

// Both crews face a target behind a friendly barracks. Only the mortar
// should stay in place and fire over the roof on a designated attack.
static void Bombard(Game& game)
{
	auto& m = game.mission;
	Plastik ledger(m);
	m.participants = 15;
	const auto yard = [&](float x) { return m.map.yard.Surface({x,0,2}); };
	const auto screen = m.buildings.size();
	m.Construct(0,Structure::Barracks,yard(2));
	m.armies[0].plastik -= Cost(Structure::Barracks);
	const auto target = m.buildings.size();
	m.Construct(1,Structure::Pillbox,yard(26));
	m.armies[1].plastik -= Cost(Structure::Pillbox);
	m.RefreshRoutes();
	PaidUnit(m,0,{.rank=Rank::Bazooka},yard(-22));
	auto& mortar = PaidUnit(m,0,{.rank=Rank::Mortar},yard(-30));
	ledger.Check(m);
	const auto point = m.buildings[target].point;
	const auto eye = mortar.Position()+Vec3{0,1.65f,0};
	std::optional<std::size_t> body;
	(void)m.map.physics.cast_ray(eye,point+Vec3{0,1,0}-eye,&body);
	assert(body==m.buildings[screen].body);
	m.UpdateVision();
	m.Act(5);
	assert(m.map.shots.empty());
	game.Formation(0,{Action::Move,-1,int(target),48,point.x,point.z});
	m.Act(4);
	assert(m.map.shots.empty());
	m.Act(5);
	assert(m.map.shots.size()==1 && m.map.shots.front().weapon==Weapon::Mortar);
	const auto& shell = m.map.shots.front();
	const Trajectory arc(m,shell);
	assert(shell.direction.y>.7f && arc.count && GroundDistance(arc.points[arc.count-1],point)<6);
	game.shot_effects.Add(shell);
	for (int i=0;i<330;++i)
	{
		game.shot_effects.Update(m,1.f/60);
		ledger.Check(m);
	}
	assert(m.buildings[target].health<m.buildings[target].MaxHealth());
	assert(m.buildings[screen].health==m.buildings[screen].MaxHealth());
}

// Repeated attacks on a tower can exhaust a basic army. Check that even
// a late Very Easy commander pays for both an upgrade and a mortar crew,
// waits for the factory exit and sends that crew on the next assault.
static void SiegeTraining(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	m.armies[0].Site(Facility::HQ).level = 2;
	Plastik ledger(m);
	m.participants = 14;
	m.difficulty = Difficulty::VeryEasy;
	m.ticks = 600*60;
	for (auto& body : m.map.tanks) body.actor->haul.automatic = false;
	m.Construct(0,Structure::Barracks,{22,0,118});
	army.plastik -= Cost(Structure::Barracks);
	m.Construct(3,Structure::Tower,{108,0,26});
	m.armies[3].plastik -= Cost(Structure::Tower);
	PaidUnit(m,0,{VehicleKind::Bulldozer},{14,0,90});
	for (int i=0;i<4;++i) PaidUnit(m,0,{},m.Ground({float(i*4)-10,0,104}));
	const int upgrade = Recruitment{.upgrade=true}.Cost();
	const int price = Spec(Rank::Mortar).price;
	const int budget = 700+upgrade+price;
	m.armies[1].plastik -= budget-army.plastik;
	army.plastik = budget;
	auto& bot = m.commanders[0];
	bot.rally = {.minimum=6,.until=m.ticks+120*60,.failures=2,.start=3};
	bot.raid.next = m.ticks+55*60;
	bot.nextBuild = m.ticks+120*60;
	auto& line = army.Site(Facility::Barracks);
	{
		Spotter scout(m,0,{72,0,55});
		bot.Update(m,0);
	}
	ledger.Check(m);
	assert(line.Upgrading() && army.plastik==budget-upgrade);
	bool paid = false, launched = false;
	for (int tick=0;tick<150*60 && !launched;++tick)
	{
		game.MissionStep(1.f/60);
		ledger.Check(m);
		if (line.Upgraded() && !line.queue.empty() && line.queue.front().rank==Rank::Mortar)
			paid = army.plastik==700;
		for (auto bits=bot.raid.units;bits;bits.DropFirst())
		{
			const auto& u = m.roster[bits.First()];
			if (u.Actor().rank==Rank::Mortar && u.soldier->facility<0) launched = true;
		}
	}
	assert(paid && launched);
}

// Fire through the possession path from the ridge, beyond every starting
// guard's sight range. On Hose the shooter stands on a disconnected ledge.
static void Ambush(Game& game, bool withdraw, Weapon weapon = Weapon::Bazooka)
{
	auto& m = game.mission;
	Plastik ledger(m);
	m.participants = 13; // Only Tan is AI.
	m.ticks = 44*60;
	auto& player = m.Local();
	m.Take(player,0);
	player.Equip(weapon);
	const bool hose = game.session.level==Battlefield::Hose;
	const bool sniper = weapon==Weapon::Sniper;
	const auto ridge = hose ? Vec3{48,0,-28} : Vec3{-116,0,-158};
	const auto launch = m.Ground(sniper ? ridge : hose ? Vec3{54,0,-90} : Vec3{-8,0,-30});
	player.character.respawn(launch);
	const bool depot = hose && !sniper;
	const auto site = depot ? 1u : m.armies[1].Headquarters().building;
	const auto point = m.buildings[site].point+Vec3{0,depot ? 5.f : 2.2f,0};
	assert(GroundDistance(launch,point)>100);
	const auto& alarm = m.commanders[1].contact;
	int fired = 0, hit = 0, sent = 0, returned = 0;
	for (int tick=0;tick<32*60;++tick)
	{
		const auto delta = point-player.View(1).eye;
		player.yaw = std::atan2(delta.x,-delta.z);
		player.pitch = std::atan2(delta.y,std::hypot(delta.x,delta.z))-.0024f;
		player.buttons = Player::Aim;
		if (tick>=12 && tick%4==0 && (!withdraw || !fired) && fired<(sniper ? 20 : 5) &&
			player.rounds && player.cooldown<=0 && !player.reload && m.buildings[site].health)
		{
			player.trigger = true;
			++fired;
		}
		game.MissionStep(1.f/60);
		ledger.Check(m);
		if (tick==20 && withdraw) player.character.respawn(m.Ground(m.map.Home(0)));
		if (!hit && alarm.confirmed)
		{
			assert(m.buildings[site].health<m.buildings[site].MaxHealth());
			assert(alarm.hits==1 && alarm.home && alarm.building && alarm.heavy!=sniper);
			assert(!m.vision[1].Visible(launch) && alarm.enemy==Commander::Contact::unknown);
			assert(std::abs(GroundDistance(alarm.origin,alarm.impact)-120)<4);
			hit = m.ticks;
		}
		if (alarm.units && !sent)
		{
			assert(hit && m.ticks>=alarm.ready && alarm.units.Count()<=2);
			sent = m.ticks;
		}
		for (const auto& guard : alarm.guards)
			if (guard.slot>=0)
			{
				const auto& u = m.roster[Mission::teamSize+unsigned(guard.slot)];
				assert(GroundDistance(guard.post,guard.goal)<=cellSize*(u.tank ? 24.f : 18.f));
			}
		for (const auto& shot : m.map.shots)
			if (!returned && shot.team==Team::Tan)
			{
				const auto offset = launch+Vec3{0,1,0}-shot.origin;
				if (dot(offset,shot.direction)>.998f*std::sqrt(dot(offset,offset))) returned = m.ticks;
			}
		if (!withdraw && player.health<player.MaxHealth()) break;
	}
	assert(sent>hit && hit>0);
	if (withdraw)
	{
		assert(!returned && !alarm.units && alarm.enemy==-1 && player.health==player.MaxHealth());
	}
	else
	{
		assert(returned>=sent && player.health<player.MaxHealth());
		std::printf("First return fire %.2f s after the hit\n",double(returned-hit)/60);
	}
}

// The tank occupies a shelf with a clear line to Tan HQ. A guard at
// ground level sees the turret first. Use the player's actual gun and
// stop the test as soon as a returning round connects.
static void HullDown(Game& game)
{
	auto& m = game.mission;
	Plastik ledger(m);
	m.participants = 13;
	m.ticks = 44*60;
	const auto hill = game.session.level==Battlefield::Hill;
	const auto hq = m.armies[1].Headquarters().building;
	const auto target = m.buildings[hq].point+Vec3{0,2.3f,0};
	const auto launch = m.Ground(hill ? Vec3{10,0,-46} : Vec3{62,0,-62},true);
	auto& crew = PaidUnit(m,0,{VehicleKind::Tank},launch);
	game.ToggleControl(int(&crew-m.roster.data()));
	auto& player = m.Local();
	auto& tank = *crew.tank;
	assert(game.vehicle==&tank);
	assert(GroundDistance(launch,target)>90 && GroundDistance(launch,target)<Shot::shellRange);
	// A forward picket buys enough time for a rocket to fly back. The
	// attacker still starts well beyond the patrol's sight on either map.
	auto& picket = m.roster[Mission::teamSize+1];
	const auto post = m.Ground(launch+(target-launch)*(74.f/GroundDistance(launch,target)));
	picket.Actor().character.respawn(post);
	picket.order = {post};
	m.UpdateVision();
	assert(!m.vision[1].Visible(launch));
	const auto& contact = m.commanders[1].contact;
	int seen = 0;
	for (int i=0;i<20*60 && tank.armor==tank.spec.armor && !m.armies[1].eliminated;++i)
	{
		const auto d = target-tank.Shell().origin;
		player.yaw = std::atan2(d.x,-d.z);
		const float time = std::hypot(d.x,d.z)/Shot::cannon.speed;
		player.pitch = std::atan2(d.y+.5f*Shot::cannon.gravity*time*time,std::hypot(d.x,d.z));
		player.buttons = Player::Aim;
		if (i>12) player.buttons |= Player::Fire;
		game.MissionStep(1.f/60);
		ledger.Check(m);
		if (!seen && !m.vision[1].Visible(launch))
			for (const auto& shot : m.map.shots) assert(shot.team!=Team::Tan);
		if (contact.seen && !seen)
		{
			assert(m.vision[1].Visible(launch));
			assert(contact.Armored() && contact.direct && contact.confirmed);
			assert(m.buildings[hq].health<m.buildings[hq].MaxHealth());
			seen = i;
		}
	}
	assert(seen && tank.armor<tank.spec.armor);
}

static void Overwatch(Game& game)
{
	auto& m = game.mission;
	m.SetParticipants(13);
	m.ticks = 600;
	// The Hill lane runs through a ridge on Hose. Start on a clear
	// stretch of the opposite bank, then add the blocker explicitly.
	const auto base = game.session.level==Battlefield::Hose ? Vec3{2,0,124} : Vec3{-10,0,-100};
	m.Construct(1,Structure::Tower,m.map.yard.Surface(base));
	auto& tower = m.buildings.back();
	const auto ledge = m.Ground(tower.point+Vec3{90,0,0});
	auto& shooter = m.roster[1].Actor();
	shooter.character.respawn(ledge);
	m.UpdateVision();
	const auto eye = tower.SightOrigin();
	assert(GroundDistance(tower.point,ledge)>Shot::towerReach);
	assert(!m.map.physics.cast_ray(eye,ledge+Vec3{0,1,0}-eye,nullptr,{&tower.body,1}));
	const auto check = [&](bool visible) {
		m.map.shots.clear();
		m.Defend(tower);
		assert(m.map.shots.size()==unsigned(visible));
		if (visible) assert(m.map.shots.front().CrossesYard());
	};
	const Shot shot{ledge+Vec3{0,1,0},tower.point-ledge,Team::Green,false,Weapon::Sniper};
	check(false);
	m.ReportFire(shot,tower.point,0,2);
	check(false);
	m.ReportFire(shot,tower.point,0,2);
	check(false);
	m.ticks = m.commanders[1].contact.ready;
	check(m.vision[1].Visible(ledge));
	Spotter scout(m,1,tower.point+Vec3{44,0,10});
	check(true);
	const auto wall = m.map.physics.add_kinematic_box((tower.point+ledge)*.5f+Vec3{0,6,0},{3,7,7});
	check(false);
	m.map.physics.remove_kinematic_box(wall);
	shooter.character.respawn(m.Ground(ledge-Vec3{0,0,18}));
	check(false);
	shooter.character.respawn(ledge);
	check(true);
	m.ticks += 5*60;
	check(false);
}

// A truck hit en route can turn back, but the resource at the other
// end of the route is no evidence of an ambush.
static void ConvoyStray(Game& game)
{
	auto& m = game.mission;
	m.participants = 14;
	m.ticks = 1800;
	auto& driver = m.roster[3];
	auto& truck = *driver.tank;
	auto& job = truck.haul;
	for (unsigned i=1;i<=m.map.yard.resources.size();++i)
	{
		const auto stock = m.Stock(int(i));
		if (stock.Distance(driver.Position())<=150) continue;
		Spotter scout(m,0,stock.point);
		break;
	}
	ForEachPickup(m,0,[&](Pickup site) {
		if (site.amount && site.Distance(driver.Position())>150) job.source = site.id;
	});
	const int remote = job.source;
	assert(remote && job.automatic && !truck.cargo);
	job.lastArmor = truck.armor;
	const auto target = driver.Position()+Vec3{0,truck.parts.hull_center.y,0};
	const auto offset = Front(game.map.Facing(0,0))*140+Vec3{0,110,0};
	const Shot round{target+offset,offset*(-1.f/std::sqrt(dot(offset,offset))),Team::Tan};
	m.map.QueueAutonomousShot(round,30);
	ShotEffects flight;
	flight.Add(m.map.shots.back());
	for (int i=0;i<180 && !flight.projectiles.empty();++i) flight.Update(m,1.f/60);
	assert(truck.armor==job.lastArmor-1 && m.commanders[0].contact.enemy<0);
	m.Haul(driver);
	assert(!job.source && job.avoid==remote && job.retry>m.ticks);
	assert(!ArmyReport(m,0).escort);
	// A later survey can still request a real escort for this deposit.
	m.ticks = job.avoidUntil;
	job.escort = remote;
	assert(ArmyReport(m,0).escort==remote);
}

// Keep the gun firing even after a counterattack would kill the shooter.
// Low rifle fire can be screened. Rockets can destroy a fresh section
// in one hit, so both repairers should stay off the line of approach.
static void Shelter(Game& game, bool rockets)
{
	auto& m = game.mission;
	Plastik ledger(m);
	m.participants = 14;
	m.ticks = 120*60;
	m.difficulty = Difficulty::Normal;
	auto& bot = m.commanders[0];
	bot.nextBuild = bot.nextRecruit = bot.nextVehicle = 1000*60;
	for (auto& v : m.map.tanks) v.actor->haul.automatic = false;
	const auto home = m.map.Home(0);
	const auto hq = m.armies[0].Headquarters().building;
	const auto front = Front(game.map.Facing(0,0)), right = Front(game.map.Facing(0,1));
	const auto crew = [&](float lane) -> SquadMember& {
		return PaidUnit(m,0,{VehicleKind::Bulldozer},m.Ground(home+front*6+right*lane,true));
	};
	const auto& first = crew(6);
	const auto& second = crew(14);
	const auto low = game.session.level==Battlefield::Hose ? Vec3{-6,0,124} : Vec3{-96,0,140};
	const auto target = m.buildings[hq].point+Vec3{0,2,0};
	const auto muzzle = m.Ground(rockets ? target+front*105 : low)+Vec3{0,1.55f,0};
	const auto ray = target-muzzle;
	const Shot round{muzzle,ray*(1.f/std::sqrt(dot(ray,ray))),Team::Tan,false,rockets ? Weapon::Bazooka : Weapon::Sniper};
	int restored = 0;
	bool together = false, hit = false, repaired = false, checkedBudget = false;
	for (int tick=0;tick<18*60;++tick)
	{
		const auto before = m.buildings[hq].health;
		if (tick%100==0 && tick<1000) game.AddShot(round);
		game.MissionStep(1.f/60);
		ledger.Check(m);
		const auto& clue = bot.contact;
		assert(!m.armies[0].eliminated);
		repaired |= m.buildings[hq].health>before;
		restored += std::max(0,m.buildings[hq].health-before);
		if (rockets)
		{
			assert(!clue.screened);
			together |= first.order.repair==int(hq) && second.order.repair==int(hq);
			continue;
		}
		if (clue.hits<3) { assert(!clue.screened); continue; }
		if (!clue.screened)
		{
			assert(!ShieldHeadquarters(m,0,2*Cost(Structure::Wall)));
			checkedBudget = true;
			continue;
		}
		assert(!ShieldHeadquarters(m,0,400));
		if (clue.directLine && GroundDistance(clue.impact,target)>8)
			for (const auto& b : m.buildings)
				if (b.type==Structure::Wall && b.side==0 && GroundDistance(clue.impact,b.point)<3) hit = true;
	}
	assert(repaired && bot.contact.hits>=5);
	if (rockets)
	{
		// The old 12-second replacement truck intercepted the last rocket.
		// Both crews now have to keep HQ alive through all ten impacts.
		assert(together && restored>=100 && m.buildings[hq].health>0);
		for (int tick=0;tick<30*60 && m.buildings[hq].health<150;++tick)
		{
			game.MissionStep(1.f/60);
			ledger.Check(m);
		}
		assert(m.buildings[hq].health==150);
	}
	else assert(checkedBudget && hit);
}

// The only dozer has already paid for a garage. Interrupt it with a
// barrage and check that it returns to the same site without a refund.
static void Recall(Game& game)
{
	auto& m = game.mission;
	m.armies[0].Site(Facility::HQ).level = 2;
	Plastik ledger(m);
	m.participants = 14;
	m.ticks = 120*60;
	m.difficulty = Difficulty::Normal;
	auto& bot = m.commanders[0];
	bot.nextBuild = bot.nextRecruit = bot.nextVehicle = 1000*60;
	for (auto& v : m.map.tanks) v.actor->haul.automatic = false;
	const auto home = m.map.Home(0);
	const auto front = Front(game.map.Facing(0,0)), right = Front(game.map.Facing(0,1));
	const auto& crew = PaidUnit(m,0,{VehicleKind::Bulldozer},m.Ground(home+front*6+right*6,true));
	assert(m.Build(0,home+front*26+right*22,Structure::Garage));
	const auto project = crew.work;
	const auto site = m.projects.at(project).point;
	const auto hq = m.armies[0].Headquarters().building;
	const auto target = m.buildings[hq].point+Vec3{0,2,0};
	const auto muzzle = m.Ground(target+front*105)+Vec3{0,1.55f,0};
	const auto ray = target-muzzle;
	const Shot rocket{muzzle,ray*(1.f/std::sqrt(dot(ray,ray))),Team::Tan,false,Weapon::Bazooka};
	bool recalled = false, concurrent = false;
	for (int t=0;t<90*60 && m.projects.contains(project);++t)
	{
		if (t%135==0 && t<=6*135) game.AddShot(rocket);
		game.MissionStep(1.f/60);
		ledger.Check(m);
		assert(!m.armies[0].eliminated);
		if (crew.order.repair==int(hq))
		{
			assert(!crew.work);
			recalled = true;
			if (m.projects.contains(project) && m.projects.at(project).Started()) concurrent = true;
		}
	}
	assert(recalled && concurrent && std::ranges::any_of(m.buildings,[&](const auto& b) {
		return b.Ready() && b.point==site && b.type==Structure::Garage && b.side==0;
	}));
}

static void ContactRules(Game& game)
{
	auto& m = game.mission;
	m.ticks = 600;
	const auto home = m.map.Home(1);
	// A short search must agree with the shared route inside its
	// budget, including cells exactly at the limit. Reuse the buffer
	// across different ranges and grids to catch stale reachability.
	std::vector<NavigationGrid::Distance> scratch;
	const auto pass = Access(Team::Tan);
	for (auto* grid : {&m.map.navigation,&m.tracks})
	{
		const int start = grid->Index(grid->NearestOpen(home,pass));
		const auto& full = grid->Distances(start,pass);
		const auto lookups = grid->lookups;
		for (unsigned limit : {72u,54u,24u,1u,0u})
		{
			grid->Flood(start,pass,scratch,limit);
			assert(scratch.size()==full.size() && grid->lookups==lookups);
			for (unsigned i=0;i<full.size();++i)
				assert(scratch[i]==(full[i]<=limit ? full[i] : std::numeric_limits<NavigationGrid::Distance>::max()));
		}
	}
	auto& bot = m.commanders[1];
	Shot shot{m.Ground(home+Front(game.map.Facing(1,0))*72),{},Team::Green};
	shot.direction = home-shot.origin;
	m.ReportFire(shot,home,2,2);
	assert(bot.contact.enemy<0); // No AI orders for a human faction.
	m.SetParticipants(13);
	shot.control = Shot::Control::Autonomous;
	shot.targetDistance = 30;
	for (int i=0;i<10;++i) m.ReportFire(shot,home,2,0);
	assert(bot.contact.enemy<0); // Multiple misses on the same line are still strays.
	shot.targetDistance = 72;
	shot.weapon = Weapon::Sniper;
	m.ReportFire(shot,home,3,2);
	assert(!bot.contact.confirmed && bot.contact.hits==1);
	m.ticks += 180;
	bot.Respond(m,1);
	assert(!bot.contact.units && !bot.watch.Holding(m.ticks));
	m.ReportFire(shot,home,2,0);
	assert(bot.contact.confirmed && bot.watch.Holding(m.ticks));
	bot.raid.units = 1;
	bot.Respond(m,1);
	assert(bot.contact.units && !(bot.raid.units&bot.contact.units));
	for (const auto& guard : bot.contact.guards)
		if (guard.slot>=0) assert(GroundDistance(guard.post,guard.goal)<=8*cellSize);
	// A firefight on the opposite bank can produce cross-map hits.
	// Even a fresh hit must not redirect this patrol,
	// extend its lifetime or let nearby guns keep their extra range.
	const auto before = bot.contact;
	shot.origin = m.map.Home(0);
	shot.targetDistance = GroundDistance(shot.origin,home);
	assert(shot.targetDistance>100);
	m.ticks += 6*60;
	for (int i=0;i<5;++i) m.ReportFire(shot,home,2,2);
	assert(bot.contact.origin==before.origin && bot.contact.units==before.units);
	assert(bot.contact.hits==before.hits && bot.contact.until==before.until && !bot.contact.Warns(m.ticks,home));
	const auto assigned = unsigned(bot.contact.units.First());
	m.Casualty(Mission::teamSize+assigned);
	assert(!bot.contact.Assigned(int(assigned)));
	m.SetParticipants(15);
	assert(bot.contact.enemy<0 && !bot.contact.units);
}

// Exercise actual mouse selection and command dispatch across all four
// words. Deliberately put the last trained soldier outside the first squad.
static void LargeSquads(Game& game)
{
	auto& m = game.mission;
	static_assert(Mission::teamSize==128 && Mission::squadLimit==64);
	for (int i=4;i<Mission::teamSize;++i)
	{
		const auto p = m.Ground({float((i-4)%13-6)*5,0,float((i-4)/13-5)*5});
		assert(m.Deploy(0,{},p,p));
	}
	assert(!m.Deploy(0,{},{},{}) && !m.armies[0].HasSlot());
	game.strategy.center = {};
	game.strategy.zoom = game.strategy.targetZoom = 120;
	game.strategy.Orbit(-game.strategy.yaw,1.3f-game.strategy.pitch);
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	const auto mouse = [&](simplegl::Vec2 p, bool down) {
		SDL_Event event{};
		event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
		event.button.button = SDL_BUTTON_LEFT;
		event.button.x = p.x*float(w)/game.Width();
		event.button.y = p.y*float(h)/640;
		assert(game.MissionEvent(event));
	};
	const auto toggle = [&](int id) {
		auto p = game.Project(m.Position(id));
		p.y -= 4;
		assert(game.Pick(p,0)==id);
		SDL_SetModState(SDL_KMOD_LSHIFT);
		mouse(p,true);
		mouse(p,false);
		SDL_SetModState(SDL_KMOD_NONE);
	};
	const auto count = [&] { return std::ranges::count(m.roster,true,&SquadMember::selected); };
	mouse({game.Width()/2-240,110},true);
	mouse({game.Width()/2+240,510},false);
	assert(count()==64 && m.roster[4].selected && !m.roster[127].selected);
	toggle(127);
	assert(count()==64 && m.roster[4].selected && !m.roster[127].selected);
	toggle(4);
	toggle(127);
	assert(count()==64 && !m.roster[4].selected && m.roster[127].selected);
	const auto key = [&](SDL_Scancode code, SDL_Keymod mods = SDL_KMOD_NONE) {
		SDL_Event event{};
		event.type = SDL_EVENT_KEY_DOWN;
		event.key.scancode = code;
		event.key.mod = mods;
		assert(game.MissionEvent(event));
	};
	key(SDL_SCANCODE_5,SDL_KMOD_LCTRL);
	key(SDL_SCANCODE_Q);
	assert(count()==64 && m.roster[64].selected && !m.roster[65].selected && !m.roster[3].selected);
	key(SDL_SCANCODE_Q);
	assert(count()==63 && !m.roster[64].selected && m.roster[65].selected && m.roster[127].selected);
	key(SDL_SCANCODE_Q);
	assert(count()==64 && m.roster[0].selected && !m.roster[127].selected);
	key(SDL_SCANCODE_5);
	assert(count()==64 && m.roster[127].selected && !m.roster[4].selected);
	game.OrderAt({50,0,10});
	assert(m.roster[127].order.commanded && !m.roster[4].order.commanded && !m.roster[128].order.commanded);

	Command order{Action::Move};
	for (unsigned i=0;i<128;i+=2) order.selection.Add(i);
	assert(order.Valid() && order.selection.Count()==64);
	order.selection.Add(127);
	assert(!order.Valid());
	auto bits = order.selection;
	for (unsigned i=0;i<128;i+=2)
	{
		assert(bits.First()==i);
		bits.DropFirst();
	}
	assert(bits==UnitMask::One(127));
	bits.DropFirst();
	assert(!bits);

	// The AI can draw from the entire roster but sends only one squad.
	m.SetParticipants(0);
	auto& bot = m.commanders[0];
	const Strategy plan{4,4,14,18,48,114,3,20,3,80,6};
	const ArmyReport report(m,0);
	assert(report.ready.Count()==127 && report.ready.Contains(127));
	CommandSquads(m,bot,0,plan,report,{},180);
	assert(bot.raid.units.Count()==Mission::squadLimit);
	assert(bot.raid.units.words[2] || bot.raid.units.words[3]);
	game.Draw();

	// Exercise the same bit in all four words of the last team. A shift
	// wrapping at 32 or 64 would give a different dozer the order.
	m.SetParticipants(15);
	auto gray = std::span(m.roster).last(Mission::teamSize);
	for (unsigned i=4;i<gray.size();++i)
	{
		Recruitment recruit{};
		if (i%32==31) recruit.vehicle = VehicleKind::Bulldozer;
		if (i==32 || i==96) recruit.vehicle = VehicleKind::Truck;
		const auto p = m.Ground({float(i%12)*7+48,0,float(i/12)*7-75},recruit.vehicle.has_value());
		assert(m.Deploy(3,recruit,p,p)==&gray[i]);
	}
	m.UpdateVision();
	const auto builders = UnitMask::One(63) | UnitMask::One(127);
	assert(m.Build(3,{82,0,42},Structure::Barracks,false,builders));
	assert(gray[127].work && gray[127].work==gray[63].work && !gray[31].work && !gray[95].work);
	{ Spotter scout(m,3,m.Stock(1).point); }
	m.Dispatch(3,UnitMask::One(96),1,-1);
	assert(gray[96].tank->haul.assigned==1 && !gray[32].tank->haul.assigned);
	const int last = int(m.roster.size())-1;
	assert(m.Escort(3,UnitMask::One(126),last) && gray[126].order.escort==last);
	m.KillSelected(3,UnitMask::One(127));
	game.MissionStep(1.f/60);
	assert(!gray[127].enlisted && gray[126].order.escort==-1 && gray[63].work);
}

// A depot on the open floor of Test Range can afford several different
// projects. Hold the terrain and crew constant and vary the reason to build.
static void FieldWorks(Game& game)
{
	auto& m = game.mission;
	assert(game.session.level==Battlefield::Range);
	m.SetParticipants(0);
	m.armies[0].Site(Facility::HQ).level = 2;
	Plastik ledger(m);
	auto& army = m.armies[0];
	for (unsigned side : {1u,2u,3u})
	{
		army.plastik += 260;
		m.armies[side].plastik -= 260;
	}
	const auto home = m.map.Home(0);
	const auto main = m.Ground(home*.95f,true);
	const auto next = m.Ground({-68,0,20},true);
	const auto building = [&](Structure type, Vec3 point) {
		m.Construct(0,type,point);
		army.plastik -= Cost(type);
		return m.buildings.size()-1;
	};
	building(Structure::Tower,home+Vec3{26,0,26});
	building(Structure::Barracks,home+Vec3{-26,0,26});
	const auto depot = building(Structure::Depot,{-84,0,42});
	const auto point = m.buildings[depot].point;
	m.map.Spill(point+Vec3{38,0,0},300,{});
	army.plastik -= 300;
	m.RefreshRoutes();
	auto& field = PaidUnit(m,0,{VehicleKind::Bulldozer},next);
	auto& local = PaidUnit(m,0,{VehicleKind::Bulldozer},main);
	auto& truck = *PaidUnit(m,0,{VehicleKind::Truck},m.Ground(point+Vec3{0,0,32},true)).tank;
	for (int i=0;i<3;++i) PaidUnit(m,0,{},m.Ground(home+Vec3{-20,0,float(i)*3}));
	ledger.Check(m);
	// The first roster slot belongs to the field worker. A home job
	// should still go to the other crew, and explicit selections win.
	const auto bit = [&](const SquadMember& u) { return UnitMask::One(unsigned(&u-m.roster.data())); };
	const Construction homeJob{Structure::HQ,home}, fieldJob{Structure::Depot,point};
	assert(m.BuildCrew(homeJob)==bit(local));
	assert(m.BuildCrew(homeJob,bit(field))==bit(field));
	assert(m.BuildCrew(fieldJob)==bit(field));

	const auto expand = [&](int funds) {
		m.UpdateVision();
		return DevelopOutpost(m,0,ArmyReport(m,0),funds);
	};
	const auto proposal = [&](int funds, Structure type) {
		const int balance = army.plastik;
		assert(expand(funds) && m.projects.size()==1 && field.work && !local.work);
		const auto job = m.projects.at(field.work);
		assert(job.type==type && balance-army.plastik==job.Value() && job.Value()<=funds);
		assert(!expand(funds));
		ledger.Check(m);
		m.EndProject(field.work,Mission::ProjectEnd::Cancelled);
		assert(army.plastik==balance);
		return job;
	};
	assert(!expand(350));
	// Cargo contributes evidence of a useful route but remains on the
	// truck until it actually unloads. The team pays out of its own bank.
	truck.haul.stop = int(depot);
	truck.cargo = Tank::capacity;
	army.plastik -= truck.cargo;
	const auto job = proposal(250,Structure::Tower);
	m.Construct(0,job.type,job.point,job.turns);
	army.plastik -= job.Value();
	m.RefreshRoutes();
	truck.haul.stop = -1;
	army.plastik += truck.cargo;
	m.buildings[depot].delivered = truck.cargo;
	truck.cargo = 0;
	const int cover = 3*Cost(Structure::Wall)+Spec(Rank::Grunt).price;
	assert(!expand(cover-1));
	assert(proposal(cover,Structure::Wall).sections==3);
	m.buildings[depot].delivered += Tank::capacity;
	proposal(350,Structure::Barracks);
	// An idle factory is no reason to block a cheaper defense order.
	assert(proposal(cover,Structure::Wall).sections==3);
	auto& plane = *PaidUnit(m,1,{VehicleKind::Plane},m.Ground(point+Vec3{0,0,-90},true)).tank;
	{
		Spotter scout(m,0,point+Vec3{0,0,-45});
		proposal(300,Structure::Turret);
	}
	plane.patrol.position = point+Vec3{0,0,30};
	assert(!expand(350));
	plane.patrol.position = m.map.Home(1);
	m.ticks += 61*60;
	assert(!expand(350));
	ledger.Check(m);
}

// A passing column can cut one working supply line. It must not split
// up at an empty depot, a defended crossing or behind an obstruction.
static void Interdict(Game& game)
{
	auto& m = game.mission;
	Plastik ledger(m);
	m.SetParticipants(0);
	m.ticks = 180*60;
	m.difficulty = Difficulty::Normal;
	m.armies[2].plastik -= 200;
	m.armies[0].plastik += 200;
	m.Construct(1,Structure::Depot,{42,0,28});
	m.armies[1].plastik -= Cost(Structure::Depot);
	const auto id = unsigned(m.buildings.size()-1);
	const auto at = m.buildings[id].point;
	m.RefreshRoutes();
	auto& bot = m.commanders[0];
	auto& raid = bot.raid;
	for (int i=0;i<12;++i)
	{
		const auto point = m.Ground(at+Vec3{float(2*i-12),0,46});
		auto& u = PaidUnit(m,0,{.rank=i ? Rank::Grunt : Rank::Mortar},point);
		raid.units.Add(unsigned(&u-m.roster.data()));
	}
	raid.start = 1;
	raid.end = m.ticks+110*60;
	raid.strength = raid.units.Count();
	raid.initialHealth = 150;
	const auto full = raid;
	const Strategy plan{4,4,14,18,48,114,3,20,3,80,6};
	const auto command = [&] {
		m.UpdateVision();
		bot.nextSquads = 0;
		CommandSquads(m,bot,0,plan,ArmyReport(m,0),{},m.ticks/60);
		assert(raid.units==full.units);
	};
	command();
	assert(!raid.strikers);
	m.buildings[id].delivered = Tank::capacity;
	m.buildings[id].lastDelivery[1] = m.ticks;
	command();
	assert(!raid.strikers); // The owner saw the delivery, the raiders did not.
	m.buildings[id].lastDelivery[0] = m.ticks-61*60;
	command();
	assert(!raid.strikers); // A stale delivery.
	m.buildings[id].lastDelivery[0] = m.ticks;
	const auto obstacle = m.map.physics.add_kinematic_box(at+Vec3{0,4,20},{22,6,2});
	command();
	assert(!raid.strikers); // Nobody can see through the obstruction.
	m.map.physics.remove_kinematic_box(obstacle);
	command();
	assert(raid.depot==int(id) && raid.strikers.Count()==3);
	assert(!(raid.strikers&ArmyReport(m,0).mortars));
	for (auto bits=raid.units;bits;bits.DropFirst())
		assert((m.roster[bits.First()].order.structure==int(id))==raid.strikers.Contains(bits.First()));
	const auto split = raid;
	// Let the issued orders play out. The main column should keep
	// marching while the breakaway group gets into actual firing range.
	for (auto& commander : m.commanders) commander.nextThink = raid.end;
	const int health = m.buildings[id].health;
	for (int i=0;i<12*60 && m.buildings[id].health==health;++i)
	{
		game.MissionStep(1.f/60);
		ledger.Check(m);
	}
	assert(m.buildings[id].health<health && m.buildings[id].Ready());
	m.ticks = raid.rejoin;
	command();
	assert(!raid.strikers);
	for (auto bits=split.strikers;bits;bits.DropFirst())
		assert(m.roster[bits.First()].order.structure!=int(id));
	command();
	assert(!raid.strikers); // No second detour in this wave.
	for (int i=0;i<3;++i) PaidUnit(m,1,{},m.Ground(at+Vec3{float(i*3),0,-18}));
	raid = full;
	command();
	assert(!raid.strikers);
	raid = split;
	raid.rejoin = m.ticks+20*60;
	m.DamageBuilding(id,999);
	command();
	assert(!raid.strikers);
	ledger.Check(m);
}

// Two working depots without factories need a watch even during a raid.
// This fixture uses Test Range, so no unit at HQ can defend either by accident.
static void Garrison(Game& game)
{
	auto& m = game.mission;
	assert(game.session.level==Battlefield::Range);
	Plastik ledger(m);
	m.SetParticipants(0);
	auto& bot = m.commanders[0];
	auto& army = m.armies[0];
	m.armies[1].plastik -= 300;
	army.plastik += 300;
	const auto build = [&](Vec3 point) {
		m.Construct(0,Structure::Depot,point);
		army.plastik -= Cost(Structure::Depot);
		auto& depot = m.buildings.back();
		depot.delivered = Tank::capacity;
		depot.lastDelivery[0] = m.ticks;
		return int(m.buildings.size()-1);
	};
	const auto first = build({-80,0,40});
	const auto second = build({80,0,40});
	m.RefreshRoutes();
	const auto home = m.map.Home(0);
	for (int i=0;i<8;++i)
		PaidUnit(m,0,{},m.Ground(home+Vec3{float(i*2-8),0,22}));
	for (auto depot : {first,second})
		PaidUnit(m,0,{},m.Ground(m.buildings[unsigned(depot)].point+Vec3{0,0,20}));
	ledger.Check(m);

	const Strategy plan{4,4,14,18,48,114,3,20,3,80,6};
	const auto command = [&] {
		bot.nextSquads = 0;
		CommandSquads(m,bot,0,plan,ArmyReport(m,0),{},180);
	};
	const auto guards = [&](int index) {
		for (const auto& post : bot.posts) if (post.depot==index) return post.units;
		return UnitMask{};
	};
	command();
	assert(bot.raid.units.Count()>=plan.assault);
	const auto a = guards(first), b = guards(second);
	assert(a.Count()==1 && b.Count()==1 && !(a&b) && !((a|b)&(bot.raid.units|1)));
	for (auto depot : {first,second})
	{
		const auto& sentry = m.roster[unsigned(guards(depot).First())];
		assert(GroundDistance(sentry.order.goal,m.buildings[unsigned(depot)].point)<25);
	}
	command();
	assert(guards(first)==a && guards(second)==b);
	// A guard on a medical detour is free to get treatment. Use a
	// replacement immediately and leave the advancing wave intact.
	const auto raid = bot.raid.units;
	PaidUnit(m,0,{},m.Ground(home+Vec3{24,0,22}));
	const auto injury = unsigned(a.First());
	auto& hurt = m.roster[injury];
	hurt.clinicGoal = home;
	command();
	assert(guards(first) && !(guards(first)&a) && guards(second)==b && bot.raid.units==raid);
	hurt.clinicGoal.reset();

	// A stale site releases its squad while the active one stays covered.
	m.ticks += 70*60;
	m.buildings[unsigned(second)].lastDelivery[0] = m.ticks;
	command();
	assert(!guards(first) && guards(second));
	m.DamageBuilding(unsigned(second),1000);
	command();
	assert(!guards(second));
	m.buildings[unsigned(first)].lastDelivery[0] = m.ticks;
	command();
	assert(guards(first));
	bot.UnderAttack(m.ticks,0,false);
	command();
	assert(!guards(first));
	bot.watch = {};
	command();
	assert(guards(first));
	m.SetParticipants(1);
	assert(!guards(first) && !bot.raid.units);
	ledger.Check(m);
}

// Mix a latecomer, several infantry, a faster jeep and an aircraft. The
// convoy should hold together without waiting for the latecomer at HQ.
static void March(Game& game)
{
	auto& m = game.mission;
	Plastik ledger(m);
	m.ticks = 180*60;
	m.difficulty = Difficulty::Normal;
	m.SetParticipants(14);
	auto& bot = m.commanders[0];
	auto& raid = bot.raid;
	bot.nextThink = m.ticks+100*60;
	raid.start = 1;
	raid.initialHealth = 150;
	raid.end = m.ticks+180*60;
	const auto end = m.map.yard.homes[unsigned(raid.start)];
	const Vec3 start{0,0,100};
	const auto forward = (end-start)*(1/GroundDistance(start,end));
	const Vec3 right{-forward.z,0,forward.x};
	const auto deploy = [&](Recruitment role, float lead, float lane) {
		const auto point = m.Ground(start+right*lane+forward*lead,bool(role.vehicle));
		auto& member = PaidUnit(m,0,role,point);
		const auto slot = unsigned(&member-m.roster.data());
		raid.units.Add(slot);
		return slot;
	};
	const int flank = int(deploy({},-108,6));
	for (int i=-2;i<=2;++i) deploy({},0,float(i*4));
	const auto jeep = deploy({VehicleKind::Jeep},9,-12);
	const auto wing = deploy({VehicleKind::Plane},4,18);
	raid.strength = raid.units.Count();
	const Strategy plan{4,4,14,18,48,114,3,20,3,80,6};
	const auto command = [&] {
		m.UpdateVision();
		bot.nextSquads = 0;
		CommandSquads(m,bot,0,plan,ArmyReport(m,0),{},m.ticks/60);
	};
	command();
	const auto& vehicle = m.roster[jeep];
	assert(vehicle.order.throttle>.35f && vehicle.order.throttle<.85f);
	assert(GroundDistance(m.roster[wing].order.goal,start)<65);
	assert(GroundDistance(m.Position(flank),start)>90);
	const auto startDistance = GroundDistance(start,end);
	for (int i=0;i<20*60;++i)
	{
		if (i%(4*60)==0) command();
		game.MissionStep(1.f/60);
		ledger.Check(m);
	}
	const auto advance = startDistance-GroundDistance(vehicle.Position(),end);
	const auto troops = startDistance-GroundDistance(m.roster[jeep-2].Position(),end);
	std::printf("Jeep %.1f m, column center %.1f m\n",double(advance),double(troops));
	assert(troops>80 && advance>80 && std::abs(advance-troops)<34);
	// A direct command must return the full throttle immediately.
	game.Formation(0,{Action::Move,-1,-1,UnitMask::One(jeep),0,0});
	assert(vehicle.order.throttle==1);
}

// Three survivors have opened a path to a full-health enemy HQ. Hold
// the ground only while the approach remains scouted and lightly guarded.
static void Breachhead(Game& game)
{
	auto& m = game.mission;
	Plastik ledger(m);
	m.ticks = 300*60;
	m.SetParticipants(14);
	m.difficulty = Difficulty::Normal;
	const Strategy plan{4,4,14,18,48,114,3,20,3,80,6};
	auto& bot = m.commanders[0];
	auto& raid = bot.raid;
	raid.start = int(m.map.starts[1]);
	raid.strength = 8;
	raid.initialHealth = 150;
	raid.end = m.ticks+60*60;
	const auto home = game.map.Home(1);
	const auto front = Front(game.map.Facing(1,0)), right = Front(game.map.Facing(1,1));
	for (int i=-1;i<=1;++i)
	{
		auto& u = PaidUnit(m,0,{.rank=i ? Rank::Grunt : Rank::Bazooka},
			m.Ground(home+front*34+right*(float(i)*5)));
		raid.units.Add(unsigned(&u-m.roster.data()));
	}
	const auto decide = [&] {
		m.UpdateVision();
		bot.nextSquads = 0;
		CommandSquads(m,bot,0,plan,ArmyReport(m,0),{},m.ticks/60);
		ledger.Check(m);
	};
	// A healthy HQ takes precedence over the extra depot in front of it.
	m.Construct(1,Structure::Depot,home+front*17-right*15);
	m.armies[1].plastik -= Cost(Structure::Depot);
	const auto survivors = raid.units;
	decide();
	assert(m.vision[0].Visible(home) && raid.units==survivors);
	assert(m.Spotted(0,m.buildings.back()));
	for (auto bits=survivors;bits;bits.DropFirst())
		assert(m.roster[bits.First()].order.structure==int(m.armies[1].Headquarters().building));
	assert(!bot.rally.Active(m.ticks));
	m.Construct(1,Structure::Tower,home+front*21+right*12);
	m.armies[1].plastik -= Cost(Structure::Tower);
	decide();
	assert(m.Spotted(0,m.buildings.back()) && !raid.units && bot.rally.Active(m.ticks));
	// A local scout has gone. Even removing the tower cannot reveal an
	// empty base to the next detachment across the map.
	m.DamageBuilding(m.buildings.size()-1,m.buildings.back().health);
	for (auto bits=survivors;bits;bits.DropFirst())
		m.roster[bits.First()].Actor().character.respawn(m.map.Home(0));
	raid = {.units=survivors,.start=int(m.map.starts[1]),.end=m.ticks+60*60,.strength=8,.initialHealth=150};
	decide();
	assert(!m.vision[0].Visible(home) && !raid.units);
}

// The escort deals with infantry en route. The bazooka may interrupt
// its march for enemy armor, and the mortar fires on a spotted objective.
static void SiegeCrew(Game& game)
{
	auto& m = game.mission;
	Plastik ledger(m);
	m.SetParticipants(14);
	m.difficulty = Difficulty::Normal;
	const auto at = [&](float x, float z) { return m.map.yard.Surface({x,0,z}); };
	auto& crew = PaidUnit(m,0,{.rank=Rank::Mortar},at(-17,2));
	auto& rocket = PaidUnit(m,0,{.rank=Rank::Bazooka},at(-14,5));
	auto& escort = PaidUnit(m,0,{},at(-11,-2));
	auto& enemy = PaidUnit(m,1,{},at(11,2));
	const auto index = [&](const SquadMember& u) { return int(&u-m.roster.data()); };
	auto& raid = m.commanders[0].raid;
	raid.start = int(m.map.starts[1]);
	for (auto* member : {&crew,&rocket,&escort})
	{
		raid.units.Add(unsigned(index(*member)));
		member->order = {at(60,2)};
		member->order.attackMove = true;
	}
	rocket.Actor().magazines = 2;
	m.UpdateVision();
	assert(m.Spotted(0,enemy));
	m.Act(index(crew));
	m.Act(index(rocket));
	assert(m.map.shots.empty());
	m.Act(index(escort));
	assert(m.map.shots.size()==1 && m.map.shots.back().weapon==Weapon::Rifle);

	auto& tank = PaidUnit(m,1,{VehicleKind::Tank},at(19,14));
	m.UpdateVision();
	assert(m.Spotted(0,tank));
	m.Act(index(rocket));
	assert(m.map.shots.size()==2 && m.map.shots.back().weapon==Weapon::Bazooka);
	assert(m.map.shots.back().direction.z>.14f);
	const auto target = int(m.buildings.size());
	m.Construct(1,Structure::Tower,at(28,-8));
	m.armies[1].plastik -= Cost(Structure::Tower);
	m.RefreshRoutes();
	m.UpdateVision();
	crew.order.structure = target;
	m.Act(index(crew));
	assert(m.map.shots.size()==3 && m.map.shots.back().weapon==Weapon::Mortar);
	const Trajectory arc(m,m.map.shots.back());
	assert(arc.count && GroundDistance(arc.points[arc.count-1],m.buildings.back().point)<7);
	// Test a lone mortar against two walls. Only the second one
	// crosses the path. Let the actual flight prove which it chose.
	raid.units = UnitMask::One(unsigned(index(crew)));
	const auto reload = [&] {
		crew.Actor().reload = crew.Actor().cooldown = crew.soldier->brain.cooldown = 0;
		crew.Actor().rounds = 1;
	};
	const auto wall = [&](Vec3 point) {
		m.Construct(1,Structure::Wall,point);
		m.armies[1].plastik -= Cost(Structure::Wall);
		m.RefreshRoutes();
		m.UpdateVision();
	};
	reload();
	crew.order.structure = -1;
	wall(at(-5,-9));
	m.Act(index(crew));
	assert(m.map.shots.size()==3);
	wall(at(-3,2));
	m.Act(index(crew));
	assert(m.map.shots.size()==4 && m.map.shots.back().weapon==Weapon::Mortar);
	const Trajectory opening(m,m.map.shots.back());
	assert(opening.count && GroundDistance(opening.points[opening.count-1],m.buildings.back().point)<4);
	// A team takeover clears the restriction immediately.
	m.SetParticipants(15);
	reload();
	crew.order = {crew.Position()};
	m.Act(index(crew));
	assert(m.map.shots.size()==5 && m.map.shots.back().weapon==Weapon::Mortar);
	ledger.Check(m);
}

bool CommanderCheck(Game& game, std::string_view name)
{
	if (name=="ambush" || name=="relocate") Ambush(game,name=="relocate");
	else if (name=="ridgeline") Ambush(game,false,Weapon::Sniper);
	else if (name=="hulldown") HullDown(game);
	else if (name=="convoystray") ConvoyStray(game);
	else if (name=="sandbags" || name=="shelter") Shelter(game,name=="shelter");
	else if (name=="recall") Recall(game);
	else if (name=="reports") ContactRules(game);
	else if (name=="overwatch") Overwatch(game);
	else if (name=="march") March(game);
	else if (name=="breachhead") Breachhead(game);
	else if (name=="siegecrew") SiegeCrew(game);
	else if (name=="squads") LargeSquads(game);
	else if (name=="fieldworks") FieldWorks(game);
	else if (name=="interdict") Interdict(game);
	else if (name=="garrison") Garrison(game);
	else if (name=="forwardbase" || name=="scrapbase" || name=="energybase") ForwardBase(game,name=="scrapbase",name=="energybase");
	else if (name=="outpost" || name=="salvagepost") Outpost(game,name=="salvagepost");
	else if (name=="sealedstock") SealedStock(game);
	else if (name=="twocrews") TwoCrews(game);
	else if (name=="blackout") Blackout(game);
	else if (name=="selloff") SellOff(game);
	else if (name=="radiobudget") RadioBudget(game);
	else if (name=="damageddepot") DamagedDepot(game);
	else if (name=="reserve" || name=="dualloss" || name=="lostroute" ||
		name=="lostconvoy" || name=="lostcolumn") Reserve(game,name);
	else if (name=="lasttruck") LastTruck(game);
	else if (name=="convoy") Convoy(game);
	else if (name=="breach") Breach(game);
	else if (name=="rearm") Rearm(game);
	else if (name=="repulse" || name=="breakthrough") Repulse(game,name=="breakthrough");
	else if (name=="siegeresponse") SiegeTraining(game);
	else if (name=="bombard") Bombard(game);
	else if (name=="west" || name=="east") Outflank(game,name=="east" ? 1 : -1);
	else return false;
	std::printf("%.*s passed\n",int(name.size()),name.data());
	return true;
}
