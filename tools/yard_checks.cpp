// Run against the same mission loop, physics world, meshes and GL context as
// the game. No display pacing, audio hardware, artificial income or network.
#include "game.hpp"
#include "commander_plan.hpp"
#include "plastik.hpp"
#include "spotter.hpp"
#include "logistics.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <limits>
#include <queue>
#include <random>
#include <string_view>

using simplegl::Vec3;

static void Step(Game& game, int count)
{
	for (int i=0;i<count;++i) game.MissionStep(1.f/60);
}

static SquadMember& TrainBuilder(Game& game)
{
	game.factories = {&game.mission.armies[0].Site(Facility::HQ)};
	game.Train({VehicleKind::Bulldozer});
	Step(game,60*Recruitment{VehicleKind::Bulldozer}.Seconds()+Passage::vehicle);
	game.SelectGroup(7);
	auto* worker = game.mission.Builder(0);
	assert(worker);
	return *worker;
}

// Project both footprints independently of the navigation masks and bumper
// solver. At least one of the four axes must separate the printed parts.
static void CheckClear(const Tank& vehicle, const Obstacle& box, Vec3 width = {1,0,0})
{
	const auto& path = vehicle.patrol;
	const Vec3 forward{std::sin(path.heading),0,std::cos(path.heading)};
	const Vec3 right{forward.z,0,-forward.x}, depth{-width.z,0,width.x};
	const auto& model = vehicle.parts.chassis;
	const auto offset = (model.min+model.max)*.5f, half = (model.max-model.min)*.5f;
	const auto delta = path.position-right*offset.x-forward*offset.z-box.center;
	for (const auto axis : {right,forward,width,depth})
	{
		const float chassis = std::abs(dot(axis,right))*half.x+std::abs(dot(axis,forward))*half.z;
		const float obstacle = std::abs(dot(axis,width))*box.half.x+std::abs(dot(axis,depth))*box.half.z;
		if (std::abs(dot(axis,delta))+.0005f>=chassis+obstacle) return;
	}
	assert(false && "vehicle overlaps a solid object");
}

// West base on Hill. Tank clearance closes both the lane through the
// towers and the gap beside the barracks. A worker fits through both.
static void WorkerLanes(Game& game)
{
	auto& m = game.mission;
	constexpr unsigned side = unsigned(Team::Blue);
	m.ConfigureTeams(Team::Blue);
	m.participants = 15;
	for (auto& u : m.roster)
		if (u.tank) u.tank->haul.automatic = false;
	auto& yard = m.map.yard;
	// Recreate the reported depot location after the water pistol is
	// harvested. A fresh match keeps its depot clear of that resource.
	auto& toy = yard.resources[1];
	assert(toy.remaining && toy.kind==ResourceKind::Plastik);
	m.armies[side].plastik += toy.remaining;
	toy.remaining = 0;
	m.map.physics.remove_kinematic_box(toy.body);
	assert(m.MeltBuilding(side,side));
	const auto depot = unsigned(m.buildings.size());
	m.Construct(side,Structure::Depot,{-134,0,-18});
	m.Construct(side,Structure::Tower,{-124,0,-32});
	m.Construct(side,Structure::Tower,{-104,0,-36});
	m.Construct(side,Structure::Tower,{-100,0,-28});
	m.Construct(side,Structure::Pillbox,{-120,0,-40});
	m.Construct(side,Structure::Pillbox,{-100,0,-44});
	m.Construct(side,Structure::Barracks,{-118,0,-10});
	m.Construct(side,Structure::AmmoTent,{-98,0,-22});
	m.Construct(side,Structure::Clinic,{-100,0,-8});
	m.RefreshRoutes();
	const auto gap = unsigned(m.tracks.Index({-108,0,-10}));
	assert(m.tracks.Blocked(gap,Access(Team::Blue)));
	assert(!m.tracks.Blocked(gap,TruckAccess(Team::Blue)));
	const auto at = yard.Surface({-104,0,-62});
	auto& worker = *m.Deploy(side,{VehicleKind::Bulldozer},at,at);
	const auto field = yard.Surface({-80,0,-30});
	auto& driver = *m.Deploy(side,{VehicleKind::Truck},field,field);
	auto& truck = *driver.tank;
	truck.haul.automatic = false;
	truck.cargo = Tank::capacity;
	Plastik ledger(m);
	auto distance = [&](SquadMember& member, auto arrived) {
		float length = 0;
		for (int tick=0;tick<900 && !arrived();++tick)
		{
			const auto before = member.Position();
			Step(game,1);
			ledger.Check(m);
			const auto p = member.Position(), d = p-before;
			length += std::hypot(d.x,d.z);
			assert(!m.tracks.Blocked(unsigned(m.tracks.Index(p)),member.tank->RoutePass()));
			// Check the model platforms independently of the route mask.
			for (const auto& b : m.buildings)
			{
				if (!b.health) continue;
				if (b.type==Structure::Depot)
				{
					for (const auto& piece : b.DepotParts()) CheckClear(*member.tank,piece);
				}
				else CheckClear(*member.tank,b.footprint);
			}
		}
		assert(arrived());
		return length;
	};
	game.SelectGroup(7);
	const auto goal = yard.Surface({-106,0,10});
	game.OrderAt(goal);
	const auto move = distance(worker,[&] {
		const auto d = worker.Position()-goal;
		return d.x*d.x+d.z*d.z<1.21f;
	});
	assert(move<76);
	const auto slot = unsigned(&driver-m.roster.data())%Mission::teamSize;
	m.Dispatch(side,UnitMask::One(slot),0,int(depot));
	const auto haul = distance(driver,[&] { return driver.soldier->facility>=0; });
	assert(haul<83 && driver.soldier->facility==int(depot));
	Step(game,Passage::approach+Passage::unload+Passage::departure);
	ledger.Check(m);
	assert(driver.soldier->facility<0 && !truck.cargo && m.buildings[depot].delivered==Tank::capacity);
	std::printf("Hill worker lanes passed, dozer %.1f m, truck %.1f m to the ramp\n",move,haul);
}

static void Sandbag(Mission& m, int x, int z)
{
	m.Construct(0,Structure::Wall,{float(x),0,float(z)});
	m.armies[0].plastik -= Cost(Structure::Wall);
}

// South base on Hill. The red robot and the inner sandbags leave a
// narrow route that used to disappear on the automatic driving grid.
static void RobotLane(Mission& m)
{
	for (auto& u : m.roster)
		if (u.tank) u.tank->haul.automatic = false;

	auto& green = m.armies[0];
	const auto wall = [&](int x, int z) { Sandbag(m,x,z); };
	green.plastik -= Cost(Structure::AmmoTent);
	green.energy -= BlueprintFor(Structure::AmmoTent).energy;
	green.spentEnergy += BlueprintFor(Structure::AmmoTent).energy;
	m.Construct(0,Structure::AmmoTent,{-2,0,134});

	for (int x=-26;x<=-14;x+=4) wall(x,146);
	wall(-26,142);
	wall(-26,138);
	wall(-30,134);
	wall(-34,130);
	for (int z=130;z<=178;z+=4) wall(-38,z);
	for (int x=-34;x<=6;x+=4) wall(x,178);
	wall(6,174);
	wall(6,170);
	wall(6,166);
	for (int z=162;z>=154;z-=4) wall(2,z);
	m.RefreshRoutes();
	m.UpdateVision();

	const auto& toy = m.map.yard.resources.at(11);
	assert(toy.point.x==-14 && toy.point.z==160);
	const auto gap = unsigned(m.tracks.Index({-18,0,152}));
	assert(!m.tracks.Blocked(gap,Access(Team::Green)));
	assert(!m.tracks.Blocked(gap,TruckAccess(Team::Green)));
	assert(m.tracks.Blocked(unsigned(m.tracks.Index({-18,0,154})),TruckAccess(Team::Green)));
}

static void WorkerGap(Game& game)
{
	auto& m = game.mission;
	Plastik balance(m);
	RobotLane(m);
	auto& green = m.armies[0];
	const auto& toy = m.map.yard.resources[11];
	const auto start = m.map.yard.Surface({-2,0,156});
	const auto goal = m.map.yard.Surface({-30,0,152});
	auto& driver = m.roster[3];
	auto& truck = *driver.tank;
	assert(m.tracks.ClearSegment({-2,0,160},start,truck.RoutePass()));
	auto& path = truck.patrol;
	path.position = path.previous = path.target = start;
	path.heading = path.previous_heading = 2.4f;
	driver.order = {start};
	balance.Check(m);

	const auto march = [&](SquadMember& unit) {
		game.OrderAt(goal);
		assert(unit.order.goal==goal);
		float length = 0;
		for (int i=0;i<360;++i)
		{
			const auto before = unit.Position();
			Step(game,1);
			balance.Check(m);
			const auto p = unit.Position();
			length += std::hypot(p.x-before.x,p.z-before.z);
			if (p.x<=-12 && p.x>=-24) assert(p.z>150 && p.z<153);
			if (std::hypot(p.x-goal.x,p.z-goal.z)<1) return length;
		}
		return std::numeric_limits<float>::infinity();
	};
	game.SelectGroup(8);
	const auto outbound = march(driver);
	assert(outbound<32);
	const auto before = toy.remaining;
	game.OrderAt(toy.point);
	assert(truck.haul.assigned==12);
	for (int i=0;i<480 && truck.cargo<Tank::capacity;++i)
	{
		Step(game,1);
		balance.Check(m);
	}
	assert(truck.cargo==Tank::capacity);

	// Hand control back partway through the same lane with a full truck.
	// Order one unload and let the next trip run automatically.
	game.ToggleControl(3);
	assert(game.vehicle==&truck);
	path.heading = path.previous_heading = std::numbers::pi_v<float>*.5f;
	for (int tick=0;tick<60;++tick) m.driving.Drive(m,truck,Player::ForwardKey,1.f/60);
	assert(path.position.x>-22 && path.position.x<-19);
	game.ToggleControl();
	game.SelectGroup(8);
	game.OrderAt(m.buildings[0].point);
	assert(truck.haul.stop==0 && truck.haul.returning);
	for (int i=0;i<2400 && (green.trips<2 || driver.soldier->facility>=0);++i)
	{
		Step(game,1);
		balance.Check(m);
	}
	assert(green.trips==2 && !truck.cargo && driver.soldier->facility<0);
	assert(m.buildings[0].delivered==2*Tank::capacity && before-toy.remaining==2*Tank::capacity);

	truck.haul.automatic = false;
	const auto parked = m.map.yard.Surface({-2,0,160});
	auto& dozer = *m.Deploy(0,{VehicleKind::Bulldozer},parked,parked);
	green.plastik -= dozer.tank->spec.price;
	game.ToggleControl(int(&dozer-m.roster.data()));
	assert(game.vehicle==dozer.tank);
	game.ToggleControl();
	Step(game,90);
	balance.Check(m);
	assert(dozer.order.goal==parked && dozer.Position()==parked);
	game.SelectGroup(7);
	const auto drive = march(dozer);
	assert(drive<36);

	// Close both paths around the toy. A dozer fits around the far side
	// even though a truck needs more turning room there.
	const auto barrier = m.buildings.size();
	Sandbag(m,-18,150);
	Sandbag(m,-18,154);
	for (int z=166;z<178;z+=4) Sandbag(m,-18,z);
	m.RefreshRoutes();
	balance.Check(m);
	assert(!DepotLane(m.tracks,m.map.navigation,m.buildings[0],goal));
	const auto waiting = dozer.Position();
	game.OrderAt(parked);
	Step(game,120);
	assert(dozer.order.goal==parked && dozer.Position()==waiting);

	// Reopen the lane. The pending move should resume without a second click.
	assert(m.MeltBuilding(0,barrier+1));
	assert(m.MeltBuilding(0,barrier));
	Step(game,360);
	balance.Check(m);
	assert(std::hypot(dozer.Position().x-parked.x,dozer.Position().z-parked.z)<1);
	std::printf("Resource gap, truck %.2f m, dozer %.2f m, delivered %d PLASTIK\n",outbound,drive,m.buildings[0].delivered);
}

static void CheckWalls(const Mission& m, const Tank& vehicle)
{
	for (const auto& b : m.buildings)
	{
		if (b.type!=Structure::Wall || !b.health) continue;
		const auto delta = vehicle.patrol.position-b.point;
		if (std::abs(delta.x)>10 || std::abs(delta.z)>10) continue;
		const WallLayout shape(m.map.yard,b.point,b.wall);
		for (unsigned i=0;i<shape.count;++i)
		{
			const auto& [transform,half] = shape.parts[i];
			const auto& v = transform.values;
			const float scale = std::hypot(v[0],v[2]);
			const auto center = b.point+Vec3{v[12],0,v[14]};
			CheckClear(vehicle,{center,{scale*half.x,0,half.z}},{v[0]/scale,0,v[2]/scale});
		}
	}
}

static void CheckPair(const Tank& a, const Tank& b)
{
	const auto& path = b.patrol;
	const Vec3 front{std::sin(path.heading),0,std::cos(path.heading)};
	const Vec3 across{front.z,0,-front.x};
	const auto& box = b.parts.chassis;
	const auto center = (box.min+box.max)*.5f;
	const auto at = path.position-across*center.x-front*center.z;
	CheckClear(a,{at,(box.max-box.min)*.5f},across);
}

// Three collectors meet head-on between the ramp, the tent and the toy.
// A bank total alone can't detect trucks driving through one another.
static void TruckQueue(Game& game)
{
	auto& m = game.mission;
	Plastik balance(m);
	RobotLane(m);
	auto& green = m.armies[0];
	auto& toy = m.map.yard.resources[11];
	auto& first = m.roster[3];
	auto& path = first.tank->patrol;
	path.position = path.previous = path.target = m.map.yard.Surface({-2,0,156});
	path.heading = path.previous_heading = 2.4f;
	first.order = {path.position};
	constexpr int stock = 30*Tank::capacity;
	green.plastik += toy.remaining-stock;
	toy.remaining = stock;
	std::array<Tank*,3> trucks{first.tank};
	for (unsigned i=1;i<trucks.size();++i)
	{
		const auto p = m.map.yard.Surface({-30,0,i==1 ? 150.f : 157.f});
		auto* u = m.Deploy(0,{VehicleKind::Truck},p,p);
		assert(u && u->tank);
		trucks[i] = u->tank;
		green.plastik -= u->tank->spec.price;
	}
	m.UpdateVision();
	balance.Check(m);
	game.SelectGroup(8);
	game.OrderAt(toy.point);
	const auto& depot = m.buildings[0];
	std::array<unsigned,3> loads{};
	for (int tick=0;tick<48000 && depot.delivered<stock;++tick)
	{
		Step(game,1);
		balance.Check(m);
		for (unsigned i=0;i<trucks.size();++i)
		{
			const auto& truck = *trucks[i];
			for (unsigned j=0;j<i;++j) CheckPair(truck,*trucks[j]);
			if (toy.remaining) CheckClear(truck,toy.shape);
			for (const auto& box : depot.DepotParts()) CheckClear(truck,box);
			if (depot.passage.slot>=0 && m.roster[unsigned(depot.passage.slot)].tank==&truck &&
				depot.passage.tick==Passage::approach+Passage::unload) ++loads[i];
		}
	}
	assert(!toy.remaining && depot.delivered==stock);
	for (auto n : loads) assert(n>=2);
	std::printf("Three trucks banked %d PLASTIK in %u, %u and %u trips\n",stock,loads[0],loads[1],loads[2]);
}

static void UnitGaps(Game& game)
{
	auto& m = game.mission;
	RobotLane(m);
	const auto& toy = m.map.yard.resources[11].shape;
	const auto start = m.map.yard.Surface({-4,0,156});
	const auto goal = m.map.yard.Surface({-30,0,152});
	// Drive each unit through the same gap without another vehicle
	// influencing its turn. Leave the starting truck at home.
	const auto march = [&](SquadMember& u) {
		const auto slot = unsigned(&u-m.roster.data());
		const auto at = u.Position();
		game.Formation(0,{Action::Move,-1,-1,UnitMask::One(slot),goal.x,goal.z});
		assert(u.order.goal==goal);
		float length = 0;
		for (int i=0;i<720;++i)
		{
			const auto before = u.Position();
			Step(game,1);
			const auto p = u.Position();
			length += std::hypot(p.x-before.x,p.z-before.z);
			if (u.tank)
			{
				CheckClear(*u.tank,toy);
				CheckWalls(m,*u.tank);
			}
			if (std::hypot(p.x-goal.x,p.z-goal.z)<1)
			{
				assert(length<std::hypot(at.x-goal.x,at.z-goal.z)+10);
				std::printf("%s through the toy lane in %.2f s, %.2f m\n",
					u.tank ? u.tank->spec.name : "Infantry",double(i+1)/60,length);
				return;
			}
		}
		assert(false && "move through the toy lane stalled");
	};
	auto& grunt = m.roster[1];
	const auto post = grunt.Position();
	grunt.soldier->character.respawn(start);
	march(grunt);
	grunt.soldier->character.respawn(post);
	grunt.order = {post};
	for (auto kind : groundVehicles)
	{
		auto& u = *m.Deploy(0,{kind},start,start);
		auto& path = u.tank->patrol;
		path.heading = path.previous_heading = .05f; // The tank must reverse before turning.
		march(u);
		const auto park = m.Ground({float(unsigned(kind))*12-50,0,86},true);
		path.position = path.previous = path.target = park;
		u.order = {park};
		Step(game,2);
	}
}

// One missing section leaves about 3.93 m. The dozer has 7 cm on each
// side when square to the wall. A loaded truck or tank needs a detour.
static void WallSlots(Game& game)
{
	auto& m = game.mission;
	for (int x=-54;x<=50;x+=4)
		if (x!=-2) Sandbag(m,x,2);
	m.RefreshRoutes();
	const auto gap = unsigned(m.tracks.Index({-2,0,2}));
	assert(!m.map.navigation.Blocked(gap,Access(Team::Green)));
	const auto start = m.map.yard.Surface({-24,0,-22});
	const auto goal = m.map.yard.Surface({18,0,14});
	for (auto kind : groundVehicles)
	{
		auto& u = *m.Deploy(0,{kind},start,start);
		auto& v = *u.tank;
		const bool fits = v.parts.chassis.max.x-v.parts.chassis.min.x<cellSize-2*WallLayout::overlap;
		assert(m.tracks.Blocked(gap,u.RoutePass())!=fits);
		v.patrol.heading = v.patrol.previous_heading = -2.8f;
		const auto slot = unsigned(&u-m.roster.data());
		game.Formation(0,{Action::Move,-1,-1,UnitMask::One(slot),goal.x,goal.z});
		bool crossed = false, arrived = false;
		for (int tick=0;tick<2100 && !arrived;++tick)
		{
			const auto before = u.Position();
			Step(game,1);
			const auto p = u.Position();
			CheckWalls(m,v);
			if (before.z<2 && p.z>=2)
			{
				crossed = true;
				if (fits) assert(std::abs(p.x+2)<1);
				else assert(p.x<-54 || p.x>50);
			}
			arrived = std::hypot(p.x-goal.x,p.z-goal.z)<1;
		}
		assert(crossed && arrived);
		const auto park = m.Ground({float(unsigned(kind))*12-50,0,86},true);
		v.patrol.position = v.patrol.previous = v.patrol.target = park;
		u.order = {park};
		Step(game,2);
	}
}

// The Blue truck was facing east here. The outside wall cuts diagonally
// across the turn to the south. Going back north and around the inner
// end cap makes the same vehicle negotiate two consecutive turns.
static void Hairpin(Game& game)
{
	auto& m = game.mission;
	m.participants = 15;
	constexpr Vec3 bend{-52,0,-156};
	constexpr unsigned blue = unsigned(Team::Blue);
	const auto wall = [&](int x, int z) {
		m.Construct(blue,Structure::Wall,bend+Vec3{2.f+cellSize*x,0,2.f+cellSize*z});
		m.armies[blue].plastik -= Cost(Structure::Wall);
	};
	for (int x=-5;x<=0;++x) wall(x,0);
	wall(0,1);
	for (int x=0;x>=-8;--x) wall(x,2);
	wall(-8,1);
	wall(-8,0);
	for (int z=-1;z>=-3;--z) wall(-7,z);
	for (int x=-6;x<=-4;++x) wall(x,-3);
	for (int x=-3;x<=1;++x) wall(x,-2);
	for (int z=-1;z<=1;++z) wall(2,z);
	for (int z=2;z<=4;++z) wall(3,z);
	for (int x=-9;x<=-3;++x) wall(x,4);
	wall(-2,5);
	m.RefreshRoutes();
	const auto start = m.map.yard.Surface(bend+Vec3{2.6f,0,-2});
	for (auto kind : groundVehicles)
	{
		auto& u = *m.Deploy(blue,{kind},start,start);
		auto& path = u.tank->patrol;
		path.heading = path.previous_heading = std::numbers::pi_v<float>*.5f;
		const auto slot = unsigned(&u-m.roster.data())%Mission::teamSize;
		const auto drive = [&](float x, float z, int limit) {
			x += bend.x;
			z += bend.z;
			game.Formation(blue,{Action::Move,-1,-1,UnitMask::One(slot),x,z});
			assert(u.order.goal.x==x && u.order.goal.z==z);
			for (int tick=0;tick<limit;++tick)
			{
				Step(game,1);
				CheckWalls(m,*u.tank);
				if (std::hypot(u.Position().x-x,u.Position().z-z)<1) return;
			}
			std::fprintf(stderr,"%s stopped at %.2f, %.2f going to %.0f, %.0f\n",
				u.tank->spec.name,u.Position().x,u.Position().z,x,z);
			assert(false && "wall corner stalled");
		};
		drive(6,18,420);
		drive(-18,6,1200);
		drive(6,18,1200);
		const auto park = m.Ground({float(unsigned(kind))*12-50,0,86},true);
		path.position = path.previous = path.target = park;
		u.order = {park};
		Step(game,2);
	}
}

// The gaps on either side of this base meet at a blind
// corner. The dozer and half-track can enter but cannot turn there.
static void Junction(Game& game)
{
	auto& m = game.mission;
	const auto facing = (4-m.map.Facing(0,0))%4;
	for (int z : {-6,-10}) Sandbag(m,2,z);
	for (int z : {-14,-18}) Sandbag(m,6,z);
	m.Construct(0,Structure::Barracks,{-10,0,-2},facing);
	m.Construct(0,Structure::Tower,{-8,0,-12},facing);
	m.Construct(0,Structure::AmmoTent,{2,0,2},facing);
	m.RefreshRoutes();
	const auto start = m.map.yard.Surface({14,0,-10});
	const auto goal = m.map.yard.Surface({-24,0,-2});
	for (auto kind : {VehicleKind::Bulldozer,VehicleKind::Halftrack})
	{
		auto& u = *m.Deploy(0,{kind},start,start);
		auto& path = u.tank->patrol;
		path.heading = path.previous_heading = -1.56f;
		game.Formation(0,{Action::Move,-1,-1,UnitMask::One(unsigned(&u-m.roster.data())),goal.x,goal.z});
		assert(u.order.goal==goal);
		const auto arrived = [&] { return dot(u.Position()-goal,u.Position()-goal)<1; };
		for (int tick=0;tick<750 && !arrived();++tick)
		{
			Step(game,1);
			CheckWalls(m,*u.tank);
			for (const auto& b : m.buildings)
				if (b.type==Structure::Barracks || b.type==Structure::Tower || b.type==Structure::AmmoTent)
					CheckClear(*u.tank,b.footprint);
		}
		assert(arrived());
		path.position = path.target = path.previous = m.Ground({float(unsigned(kind))*12-50,0,86},true);
		u.order = {path.position};
		Step(game,2);
	}
}

// Neither driver has room to turn around here. Stop bumper-to-bumper
// manually, then give them orders to swap ends of the single-file lane.
static void Passing(Game& game)
{
	auto& m = game.mission;
	constexpr int lane = -76, center = -140;
	for (int z=-22;z<=26;z+=4)
	{
		Sandbag(m,lane-6,center+z);
		Sandbag(m,lane+2,center+z);
	}
	m.RefreshRoutes();
	const auto add = [&](VehicleKind kind, float z, float heading) -> SquadMember& {
		const auto point = m.map.yard.Surface({lane-2,0,center+z});
		auto& unit = *m.Deploy(0,{kind},point,point);
		auto& path = unit.tank->patrol;
		path.position = path.previous = path.target = point;
		path.heading = path.previous_heading = heading;
		unit.order = {point};
		return unit;
	};
	auto& tank = add(VehicleKind::Tank,-12,0);
	auto& halftrack = add(VehicleKind::Halftrack,16,std::numbers::pi_v<float>);
	const auto check = [&] {
		CheckPair(*tank.tank,*halftrack.tank);
		CheckWalls(m,*tank.tank);
		CheckWalls(m,*halftrack.tank);
	};
	Step(game,2);
	const auto slot = [&](const auto& u) { return unsigned(&u-m.roster.data()); };
	game.ToggleControl(int(slot(tank)));
	assert(game.vehicle==tank.tank);
	for (int tick=0;tick<360;++tick)
	{
		m.driving.Drive(m,*tank.tank,Player::ForwardKey,1.f/60);
		check();
	}
	const float clearance = halftrack.Position().z-tank.Position().z+
		tank.tank->parts.chassis.min.z+halftrack.tank->parts.chassis.min.z;
	assert(clearance<.05f);
	game.ToggleControl();
	game.Formation(0,{Action::Move,-1,-1,UnitMask::One(slot(tank)),lane-2,center+40});
	game.Formation(0,{Action::Move,-1,-1,UnitMask::One(slot(halftrack)),lane-2,center-38});
	bool yielded = false;
	for (int tick=0;tick<1500;++tick)
	{
		Step(game,1);
		check();
		yielded |= tank.order.Yielding() || halftrack.order.Yielding();
		if (tank.Position().z>center+39 && halftrack.Position().z<center-37)
		{
			assert(yielded && tank.order.goal.z==center+40 && halftrack.order.goal.z==center-38);
			std::printf("Passing clearance %.3f m, both through in %.2f s\n",clearance,(tick+1)/60.);
			return;
		}
	}
	assert(false && "blocked drivers must still complete their original orders");
}

// Four ranks converge from both sides of the same bend. The second
// driver must wait for the lead tank to line up, even if it backs up.
static void NarrowColumn(Game& game)
{
	auto& m = game.mission;
	for (auto& u : m.roster)
		if (u.tank) u.tank->haul.automatic = false;
	for (int x=-110;x<=110;x+=4)
		if (std::abs(x)>2) Sandbag(m,x,2);
	m.RefreshRoutes();

	UnitMask column;
	std::array<SquadMember*,16> units;
	for (unsigned i=0;i<units.size();++i)
	{
		const auto start = m.map.yard.Surface({float(i%4)*12-18,0,-65-float(i/4)*12});
		auto& u = *m.Deploy(0,{VehicleKind::Tank},start,start);
		u.selected = true;
		u.tank->patrol.heading = u.tank->patrol.previous_heading = 0;
		units[i] = &u;
		column.Add(unsigned(&u-m.roster.data()));
	}
	game.Formation(0,{Action::Move,-1,-1,column,0,110});
	for (int tick=0;tick<7200;++tick)
	{
		Step(game,1);
		bool arrived = true;
		for (unsigned i=0;i<units.size();++i)
		{
			const auto& u = *units[i];
			const auto& path = u.tank->patrol;
			if (path.previous.z<2 && path.position.z>=2) assert(std::abs(path.position.x)<2);
			CheckWalls(m,*u.tank);
			for (unsigned j=0;j<i;++j) CheckPair(*u.tank,*units[j]->tank);
			const auto d = path.position-u.order.goal;
			if (std::hypot(d.x,d.z)>1.4f || u.order.Yielding()) arrived = false;
		}
		if (arrived)
		{
			std::printf("All %zu tanks through in %.2f s\n",units.size(),(tick+1)/60.);
			return;
		}
	}
	assert(false && "tanks must merge and reach their formation without overlap");
}

static void Pursuit(Game& game)
{
	auto& m = game.mission;
	auto& unit = m.roster[1];
	auto& target = m.roster[Mission::teamSize+1];
	unit.soldier->character.respawn({-12,0,93});
	target.soldier->character.respawn({12,0,93});
	game.SelectGroup(1);
	game.OrderAt(target.Position(),Mission::teamSize+1);
	m.Act(1);
	assert(unit.order.focus==Mission::teamSize+1 && unit.soldier->brain.velocity==Vec3{});
	assert(!m.map.shots.empty());
	target.soldier->character.respawn({30,0,106});
	m.Act(1);
	assert(unit.order.goal==m.Ground(target.Position()+unit.order.anchor));
	assert(unit.soldier->brain.velocity.x>0 && unit.order.approach==m.map.navigation.Index(m.Ground(target.Position())));
	game.Draw();
	target.soldier->character.respawn({14,0,93});
	m.Act(1);
	assert(unit.soldier->brain.velocity==Vec3{});
	m.Casualty(Mission::teamSize+1);
	assert(unit.order.focus==-1 && unit.order.goal==unit.Position());
}

static void Conquest(Game& game, bool mutual)
{
	auto& m = game.mission;
	Plastik ledger(m);
	// The creek prevents building at the center of Hose.
	for (unsigned side=0;side<4;++side)
	{
		Spotter scout(m,side,game.map.yard.Surface({}));
		if (game.session.level==Battlefield::Hill)
		{
			const auto front = Front(game.map.Facing(side,0));
			for (const auto* grid : {&game.map.navigation,&m.tracks})
				assert(grid->ClearSegment(front*-80,front*-42));
			assert(m.CanBuild(int(side),game.map.yard.Surface({}),Structure::Wall));
		}
		else assert(!m.CanBuild(int(side),{},Structure::Wall));
		assert(!m.CanBuild(int(side),game.map.yard.Surface({}),Structure::HQ));
		assert(m.armies[side].Headquarters().built);
	}
	for (auto action : {Action::Build,Action::QueueBuild})
		assert((!Command{action,int(Structure::HQ)}.Valid()));
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	const auto click = [&](unsigned side, Uint8 button) {
		const auto box = game.HQBox(side,game.Width());
		SDL_Event e{};
		e.button.button = button;
		e.button.x = (box.x+box.width/2)*float(w)/game.Width();
		e.button.y = (box.y+box.height/2)*float(h)/640;
		e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
		game.MissionEvent(e);
		e.type = SDL_EVENT_MOUSE_BUTTON_UP;
		game.MissionEvent(e);
	};
	game.SelectGroup(1);
	const auto enemy = m.armies[2].Headquarters().building;
	const auto old = game.strategy.center;
	click(2,SDL_BUTTON_LEFT);
	click(2,SDL_BUTTON_RIGHT);
	assert(game.strategy.center==old && m.roster[1].order.structure<0);
	{
		Spotter scout(m,0,game.map.Home(2));
		click(2,SDL_BUTTON_LEFT);
		assert(game.strategy.center==game.map.Headquarters(Team::Blue));
		click(2,SDL_BUTTON_RIGHT);
		assert(m.roster[1].order.structure==int(enemy));
	}
	click(2,SDL_BUTTON_RIGHT);
	assert(m.roster[1].order.structure<0); // Only a ground destination now.
	m.DamageBuilding(enemy,60);
	game.Draw();
	m.ticks = 20*60*60-1;
	Step(game,2);
	assert(!m.Finished());
	// Leave the local faction and one rival. Neither time nor the
	// accumulated damage alone should end this match.
	m.DamageBuilding(enemy,999);
	m.DamageBuilding(m.armies[3].Headquarters().building,999);
	Step(game,1);
	ledger.Check(m);
	assert(!m.Finished() && m.armies[2].eliminated && m.armies[3].eliminated);
	m.DamageBuilding(m.armies[0].Headquarters().building,999);
	if (mutual) m.DamageBuilding(m.armies[1].Headquarters().building,999);
	Step(game,1);
	ledger.Check(m);
	assert(m.phase==(mutual ? Mission::Phase::Draw : Mission::Phase::Defeat));
	game.Draw();
}

// Independent Dijkstra search for small yards. Check the skip-over
// optimization against every legal step, including locked gates and
// the choice between an easy approach and one behind a long wall.
static void WorkerRoads(const simplegl::HeightField& flat)
{
	std::minstd_rand random(1952);
	NavigationGrid grid(flat,{},17,14,1);
	const auto border = grid.blocked;
	const int start = grid.Index({8,0,7});
	const auto origin = grid.Position(start);
	const auto cell = [&] {
		const int x = 1+int(random()%unsigned(grid.width-2));
		const int z = 1+int(random()%unsigned(grid.height-2));
		return z*grid.width+x;
	};
	std::vector<Vec3> bends;
	for (unsigned trial=0;trial<512;++trial)
	{
		const auto pass = TruckAccess(Team(trial%4));
		grid.blocked = border;
		for (auto& mask : grid.blocked)
			if (!mask && random()%100<trial%55)
				mask = random()%3 ? 1 : std::uint8_t(1u<<(1+random()%5));
		grid.blocked[unsigned(start)] = 0;
		const auto open = [&](int i) { return !grid.Blocked(unsigned(i),pass); };
		constexpr unsigned infinity = 1'000'000;
		std::vector<unsigned> costs(grid.blocked.size(),infinity);
		using Entry = std::pair<unsigned,int>;
		std::priority_queue<Entry,std::vector<Entry>,std::greater<>> pending;
		costs[unsigned(start)] = 0;
		pending.emplace(0,start);
		while (!pending.empty())
		{
			const auto [cost,here] = pending.top();
			pending.pop();
			if (cost!=costs[unsigned(here)]) continue;
			for (int x : {-1,0,1}) for (int z : {-grid.width,0,grid.width})
			{
				const int next = here+x+z;
				if (!open(next) || !open(here+x) || !open(here+z)) continue;
				const auto score = cost+(x && z ? 141u : 100u);
				if (score>=costs[unsigned(next)]) continue;
				costs[unsigned(next)] = score;
				pending.emplace(score,next);
			}
		}

		std::vector<NavigationGrid::Stop> goals;
		unsigned best = infinity;
		for (unsigned i=0;i<=trial%6;++i)
		{
			const int id = cell();
			const auto extra = unsigned(random()%8);
			goals.push_back({grid.Position(id),float(extra)});
			best = std::min(best,costs[unsigned(id)]+100*extra);
		}
		const auto result = grid.PlanRoad(origin,goals,pass,&bends);
		assert(bool(result)==(best<infinity));
		assert(bool(result)==!bends.empty());
		if (!result) continue;
		float length = 0, extra = float(infinity);
		auto from = origin;
		for (auto p=bends.rbegin();p!=bends.rend();++p)
		{
			assert(grid.ClearSegment(from,*p,pass));
			length += std::hypot(p->x-from.x,p->z-from.z);
			from = *p;
		}
		assert(from==result->goal);
		for (const auto& goal : goals) if (goal.point==from) extra = std::min(extra,goal.extra);
		assert(std::abs(length+extra-result->length)<.001f);
		// A clear straight line can beat the discrete octile cost.
		if (bends.size()>1) assert(costs[unsigned(grid.Index(from))]+unsigned(extra*100)==best);
		assert(result->length<=float(best)*std::numbers::sqrt2_v<float>/141+.001f);
	}
}

// Cross-check a complete flood against the original bounds and slope
// tests, including a blocked goal on each edge of both grids.
static void Routes(Game& game)
{
	// At an exact corner the ray touches both flanking cells. Neither
	// diagonal direction may slip past a locked door on either flank.
	const simplegl::HeightField flat({},2,2,1,std::vector<float>(4));
	WorkerRoads(flat);
	NavigationGrid test(flat,{},9,9,1);
	test.passes = Access(Team::Green);
	const Vec3 center{4,0,4};
	for (float x : {-1.f,1.f})
		for (float z : {-1.f,1.f})
		{
			const Vec3 to = center+Vec3{x*3,0,z*3};
			for (Vec3 flank : {Vec3{x,0,0},Vec3{0,0,z},Vec3{x,0,z}})
			{
				auto& door = test.blocked[unsigned(test.Index(center+flank))];
				door = std::uint8_t(test.passes);
				assert(!test.ClearSegment(center,to,Access(Team::Tan)));
				assert(!test.ClearSegment(to,center,Access(Team::Tan)));
				assert(test.ClearSegment(center,to,Access(Team::Green)));
				assert(test.ClearSegment(to,center,Access(Team::Green)));
				door = 0;
			}
		}
	for (auto* grid : {&game.map.navigation,&game.mission.tracks})
	{
		const int width = grid->width, size = int(grid->blocked.size());
		for (int start : {0,width-1,size-width,size-1,width*8,14*width-1,
			grid->Index(game.map.yard.Surface({})),grid->Index(game.map.Home(0)),grid->Index(game.map.Home(3))})
		{
			std::vector<unsigned> reference(unsigned(size),std::numeric_limits<NavigationGrid::Distance>::max());
			std::vector<int> queue{start};
			reference[unsigned(start)] = 0;
			for (std::size_t i=0;i<queue.size();++i)
			{
				const int here = queue[i];
				for (int cell : {here-1,here+1,here-width,here+width})
				{
					if (cell<0 || cell>=size || std::abs(cell%width-here%width)>1 || grid->blocked[unsigned(cell)]) continue;
					if (std::abs(grid->Position(cell).y-grid->Position(here).y)>grid->step*.5f) continue;
					auto& cost = reference[unsigned(cell)];
					if (cost<=reference[unsigned(here)]+1) continue;
					cost = reference[unsigned(here)]+1;
					queue.push_back(cell);
				}
			}
			assert(std::ranges::equal(reference,grid->Distances(start)));
		}
	}
}

static void Chart(Game& game)
{
	auto& m = game.mission;
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	auto press = [&](Vec3 point, Uint8 button, bool down) {
		const auto p = game.minimap.Plot(point);
		const auto world = game.minimap.World(p);
		assert(std::hypot(point.x-world.x,point.z-world.z)<.001f);
		SDL_Event event{};
		event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
		event.button.button = button;
		event.button.x = p.x*float(w)/game.Width();
		event.button.y = p.y*float(h)/640;
		game.MissionEvent(event);
	};
	auto command = [&](Vec3 point) {
		press(point,SDL_BUTTON_RIGHT,true);
		press(point,SDL_BUTTON_RIGHT,false);
		assert(!game.strategy.rightDown && !game.dragging);
	};
	assert(game.ChartVisible());
	game.Draw();
	press(game.map.yard.Surface({}),SDL_BUTTON_LEFT,true);
	assert(game.minimap.dragging && std::abs(game.strategy.center.y-5)<.1f);
	const auto far = game.minimap.Plot({-136,0,20});
	SDL_Event motion{.type=SDL_EVENT_MOUSE_MOTION};
	motion.motion.x = far.x*float(w)/game.Width();
	motion.motion.y = far.y*float(h)/640;
	game.MissionEvent(motion);
	press({-136,0,20},SDL_BUTTON_LEFT,false);
	assert(!game.minimap.dragging && std::abs(game.strategy.center.x+136)<.01f);
	const auto target = m.armies[1].Site(Facility::HQ).building;
	command(m.buildings[target].point);
	assert(m.roster[1].order.structure<0);
	Spotter scout(m,0,m.map.Home(1));
	command(m.buildings[target].point);
	assert(m.roster[1].order.structure==int(target));
	game.SelectGroup(8);
	const auto& site = game.map.yard.resources.front();
	command(site.shape.center);
	assert(m.roster[3].tank->haul.assigned==1);
	game.factories = {&game.mission.armies[0].Site(Facility::HQ)};
	command({12,0,115});
	assert(std::abs(m.armies[0].Site(Facility::HQ).rally.x-12)<=2);
	SDL_Event key{.type=SDL_EVENT_KEY_DOWN};
	key.key.scancode = SDL_SCANCODE_F8;
	game.MissionEvent(key);
	assert(!game.ChartVisible());
}

// Send an actual SDL click. The palette wraps when new buildings are
// added or when several factories combine their production cards.
void ClickBlueprint(Game& game, Structure type)
{
	const auto* card = std::ranges::find(buildMenu,BuildChoice{type},&BuildCard::action);
	assert(card!=std::end(buildMenu));
	const auto box = BuildBox(int(card-buildMenu),game.Width());
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	SDL_Event click{};
	click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
	click.button.button = SDL_BUTTON_LEFT;
	click.button.x = (box.x+box.width/2)*float(w)/game.Width();
	click.button.y = (box.y+box.height/2)*float(h)/640;
	game.MissionEvent(click);
	assert(game.placement==type);
}

static void DragWall(Game& game, Vec3 start, Vec3 end, bool append=false, bool wire=false)
{
	SDL_Event key{.type=SDL_EVENT_KEY_DOWN};
	key.key.scancode = SDL_SCANCODE_L;
	if (wire) key.key.mod = SDL_KMOD_LCTRL;
	game.MissionEvent(key);
	assert(game.placement==(wire ? Structure::WirePost : Structure::Wall));
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	const auto mods = SDL_GetModState();
	if (append) SDL_SetModState(SDL_KMOD_LSHIFT);
	for (auto point : {start,end})
	{
		const auto p = game.Project(game.map.yard.Surface(point));
		SDL_Event e{};
		e.type = point==start ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
		e.button.button = SDL_BUTTON_LEFT;
		e.button.x = p.x*float(w)/game.Width();
		e.button.y = p.y*float(h)/640;
		game.MissionEvent(e);
	}
	SDL_SetModState(mods);
}

static void Wires(Game& game)
{
	auto& m = game.mission;
	auto& map = game.map;
	m.participants = 15;
	for (auto& body : map.tanks) body.actor->haul.automatic = false;
	const Vec3 start{-14,0,106}, corner{18,0,106}, end{18,0,90};
	for (int x=-10;x<=10;++x)
		for (int z=-10;z<=10;++z)
		{
			const auto other = start+Vec3{float(x*cellSize),0,float(z*cellSize)};
			const auto a = m.PlanWire(0,start,other), b = m.PlanWire(0,other,start);
			assert(a.sections==b.sections && a.sections>0);
			for (unsigned i=0;i<a.sections;++i)
			{
				assert(a.Section(map,i)==b.Section(map,b.sections-i-1));
				if (!i) continue;
				const auto d = a.Section(map,i)-a.Section(map,i-1);
				assert(std::hypot(d.x,d.z)<=WireLink::range && std::hypot(d.x,d.z)>=cellSize);
			}
		}
	Plastik balance(m);
	auto& worker = TrainBuilder(game);
	game.strategy.center = {2,0,102};
	game.strategy.zoom = game.strategy.targetZoom = 60;
	game.strategy.Clamp();
	const int budget = m.armies[0].plastik;
	const auto before = m.buildings.size();
	ClickBlueprint(game,Structure::WirePost);
	game.placement.reset();
	DragWall(game,start,corner,false,true);
	DragWall(game,corner,end,true,true);
	assert(worker.work && worker.buildQueue.size()==1);
	assert(m.projects.at(worker.work).sections==3 && m.projects.at(worker.buildQueue.front()).sections==1);
	assert(!m.PlanWire(0,end,corner).sections && m.armies[0].plastik==budget-4*Cost(Structure::WirePost));
	for (int i=0;!m.projects.empty() && i<4200;++i)
	{
		Step(game,1);
		balance.Check(m);
	}
	assert(!worker.work && m.buildings.size()==before+4 && m.wires.size()==3);
	assert(!m.PlanWire(0,corner,start).sections);
	game.Draw();
	const auto body = m.wires.front().body;
	m.RefreshRoutes();
	assert(m.wires.front().body==body);
	const auto p = map.yard.Surface({-6,0,106});
	const auto a = p-Vec3{0,0,9}, b = p+Vec3{0,0,9};
	for (auto* grid : {&map.navigation,&m.tracks})
	{
		assert(grid->ClearSegment(a,b,Access(Team::Green)));
		assert(!grid->ClearSegment(a,b,Access(Team::Tan)));
	}
	// Strands stop enemy movement, not shots, allies or aircraft.
	std::optional<std::size_t> hit;
	(void)map.physics.cast_ray(p+Vec3{0,1,2},{0,0,-4},&hit);
	assert(!hit);
	auto& ally = m.roster[1];
	auto& enemy = m.roster[Mission::teamSize+1];
	ally.soldier->character.respawn(p+Vec3{1,0,3});
	enemy.soldier->character.respawn(p+Vec3{-1,0,3});
	for (int i=0;i<90;++i)
	{
		ally.soldier->character.move({0,0,-4});
		enemy.soldier->character.move({0,0,-4});
		map.physics.step();
	}
	assert(ally.Position().z<p.z-2 && enemy.Position().z>p.z);
	ally.soldier->character.respawn(map.Home(0));
	enemy.soldier->character.respawn(map.Home(1));
	auto drive = [&](Tank& truck) {
		truck.patrol.position = truck.patrol.previous = a;
		truck.patrol.heading = 0;
		for (int i=0;i<110;++i) m.driving.Drive(m,truck,Player::ForwardKey,1.f/60);
		const float z = truck.patrol.position.z;
		truck.patrol.position = truck.patrol.previous = map.Home(unsigned(truck.team));
		return z;
	};
	assert(drive(*worker.tank)>p.z+2);
	auto& truck = *m.roster[Mission::teamSize+3].tank;
	assert(drive(truck)<p.z);
	m.DamageBuilding(before+1,1000);
	assert(m.wires.size()==1 && m.tracks.ClearSegment(a,b,Access(Team::Tan)));
	assert(drive(truck)>p.z+2);
	balance.Check(m);
	m.Construct(1,Structure::Tower,{-28,0,104},0);
	assert(m.wires.size()==1);
	m.Construct(0,Structure::Tower,{-16,0,92},0);
	assert(m.wires.size()==2);
	game.Draw();
}

static void Walls(Game& game)
{
	auto& m = game.mission;
	m.roster[3].tank->haul.automatic = false;
	auto& worker = TrainBuilder(game);
	auto& force = m.armies[0];
	int budget = force.plastik;
	assert(!m.Build(0,{198,0,106},Structure::Wall,false,{},0,4) && force.plastik==budget);
	game.strategy.center = {0,0,110};
	game.strategy.zoom = game.strategy.targetZoom = 60;
	game.strategy.Clamp();
	DragWall(game,{-14,0,106},{14,0,106});
	assert(m.projects.at(worker.work).sections==8 && force.plastik==budget-8*Cost(Structure::Wall));
	const auto before = m.buildings.size();
	for (int i=0;i<50 && !m.projects.empty();++i) Step(game,60);
	assert(m.buildings.size()==before+8 && budget-8*Cost(Structure::Wall)==force.plastik);
	auto clear = [&] { return m.map.navigation.ClearSegment({0,0,100},{0,0,112}); };
	assert(!clear());
	for (auto i=before;i<before+8;++i) m.DamageBuilding(i,100);
	assert(clear());
	budget = force.plastik;
	DragWall(game,{-6,0,106},{-6,0,118});
	assert(m.projects.at(worker.work).sections==4 && force.plastik==budget-4*Cost(Structure::Wall));
	for (int i=0;i<1440 && m.projects.at(worker.work).sections==4;++i) Step(game,1);
	assert(m.buildings.size()==before+9);
	const int wall = worker.work;
	game.Submit({Action::Hold});
	assert(force.plastik==budget-4*Cost(Structure::Wall) && !worker.work && m.projects.at(wall).sections==3);
	game.OrderAt({-6,0,118});
	assert(worker.work==wall);
	game.Submit({Action::CancelSite,wall});
	assert(force.plastik==budget-Cost(Structure::Wall) && !worker.work && m.projects.size()==1);
	assert(m.projects.begin()->second.Started());
	Step(game,180);
	assert(m.projects.empty() && m.buildings.back().Ready());
}

static void Joins(Game& game)
{
	auto& m = game.mission;
	auto& map = game.map;
	const Vec3 center{2,0,98};
	// Catch slivers of sky between the tapered bags that a solid Jolt
	// box cannot reveal. Frame the middle stack and a shared cell edge.
	const auto size = game.renderer.framebuffer_size();
	std::vector<simplegl::Color> pixels(std::size_t(size.width)*size.height);
	const simplegl::PhongLighting light{.ambient=1,.diffuse=0,.specular=0};
	for (unsigned d=0;d<4;++d)
	{
		const auto step = WallGrid::step[d]*cellSize;
		const auto mid = map.yard.Surface(center+step*.25f)+Vec3{0,WallLayout::height*.5f,0};
		const auto eye = mid+simplegl::cross(WallGrid::Direction(d),{0,1,0})*4.4f;
		const auto view = simplegl::perspective(.64f,1.5f,.05f,30)*simplegl::look_at(eye,mid);
		game.renderer.begin({255,0,255});
		for (int i=-1;i<=1;++i)
			map.DrawWall({game.scene,view,eye,light,1,{}},map.yard.Surface(center+step*float(i)),
				TeamColor(Team::Green),WallGrid::Mask(0x11u<<d),false);
		game.renderer.read_pixels(pixels);
		game.renderer.end();
		for (int y=size.height/8;y<size.height*7/8;++y)
			for (int x=size.width/16;x<size.width*15/16;++x)
				assert(pixels[std::size_t(y)*size.width+x].r!=255);
	}
	// The same layout must result whether a shared corner goes in first
	// or last. Orthogonal connections supersede diagonal shortcuts.
	for (unsigned mask=0;mask<256;++mask)
		for (bool first : {false,true})
		{
			WallGrid grid(game.map.yard.extent);
			if (first) grid.Add(center,0);
			for (unsigned i=0;i<8;++i)
				grid.Add(center+WallGrid::step[i]*cellSize,(mask>>i)&1 ? 0 : 1);
			if (!first) grid.Add(center,0);
			for (unsigned i=0;i<8;++i)
			{
				const auto other = center+WallGrid::step[i]*cellSize;
				const bool corner = i%2 && ((mask>>((i+1)%8) | mask>>((i+7)%8)) & 1);
				const bool joined = (mask>>i & 1) && !corner;
				assert(bool(grid.Links(center) & (1u<<i))==joined);
				assert(bool(grid.Links(other) & (1u<<((i+4)%8)))==joined);
			}
			const auto shape = grid.Shape(center,0);
			assert(std::popcount(shape)>=2 && std::popcount(shape)<=4);
			grid.Remove(center);
			assert(!grid.Links(center));
			for (unsigned i=0;i<8;++i)
				assert(!(grid.Links(center+WallGrid::step[i]*cellSize) & (1u<<((i+4)%8))));
		}
	// Include half-cell ties in every octant, in both drag directions.
	for (int x=-7;x<=7;++x)
		for (int z=-7;z<=7;++z)
		{
			const auto end = center+Vec3{float(x*cellSize),0,float(z*cellSize)};
			const auto a = m.PlanWall(0,center,end), b = m.PlanWall(0,end,center);
			assert(a.sections==unsigned(std::max(std::abs(x),std::abs(z))+1) && a.sections==b.sections);
			for (unsigned i=0;i<a.sections;++i) assert(a.Section(game.map,i)==b.Section(game.map,a.sections-1-i));
		}
	assert(m.PlanWall(0,{-198,0,198},{198,0,-198}).sections==unsigned(m.walls.width));

	Plastik balance(m);
	assert(balance.Total()==54600);
	for (auto& body : map.tanks) body.actor->haul.automatic = false;
	auto& worker = TrainBuilder(game);
	game.strategy.center = center;
	game.strategy.zoom = game.strategy.targetZoom = 60;
	game.strategy.Clamp();
	const Vec3 start{-18,0,90}, bend{2,0,110}, end{18,0,110};
	const auto before = m.buildings.size();
	const int budget = m.armies[0].plastik;
	DragWall(game,start,bend);
	DragWall(game,bend,end,true);
	assert(worker.work && worker.buildQueue.size()==1);
	assert(m.projects.at(worker.work).sections==6 && m.projects.at(worker.buildQueue.front()).sections==4);
	assert(m.armies[0].plastik==budget-10*Cost(Structure::Wall));
	assert(!m.PlanWall(0,bend,start).sections);
	for (int tick=0;!m.projects.empty() && tick<5400;++tick)
	{
		Step(game,1);
		balance.Check(m);
	}
	assert(!worker.work && m.projects.empty() && m.buildings.size()==before+10);
	assert(m.buildings[before+5].wall==0x21);
	assert(!m.PlanWall(0,end,bend).sections);

	// A diagonal blocks a low shot at every seam and stops a real Jolt
	// character. Removing one section opens the same passage for both.
	const Vec3 normal{.70710678f,0,-.70710678f};
	const auto shot = [&](Vec3 p, float height=.75f) {
		std::optional<std::size_t> hit;
		(void)map.physics.cast_ray(map.yard.Surface(p)+Vec3{0,height,0}-normal*3,normal*6,&hit);
		return hit;
	};
	for (unsigned i=0;i<5;++i)
	{
		const auto& a = m.buildings[before+i];
		const auto& b = m.buildings[before+i+1];
		for (float h : {.75f,WallLayout::height-.05f})
		{
			const auto hit = shot((a.point+b.point)*.5f,h);
			assert(hit==a.body || hit==b.body);
		}
	}
	const auto& section = m.buildings[before+2];
	const auto p = section.point;
	assert(section.Height()==2.75f);
	assert(shot(p)==section.body);
	assert(shot(p,ArmyMen::StanceFor(Motion::Standing).eye_height)==section.body);
	assert(shot(p,WallLayout::height-.05f)==section.body);
	assert(!shot(p,WallLayout::height+.05f));
	const auto cross = [&] {
		simplegl::Character soldier(map.physics,map.yard.Surface(p-normal*3));
		for (int i=0;i<75;++i)
		{
			soldier.move(normal*5);
			map.physics.step();
		}
		return dot(soldier.feet()-p,normal);
	};
	assert(cross()<-.6f);
	m.DamageBuilding(before+2,100);
	balance.Check(m);
	assert(!shot(p) && cross()>2);
	assert(m.PlanWall(0,start,bend).sections==1);
}

static void ClickAt(Game& game, Vec3 point, Uint8 button = SDL_BUTTON_LEFT)
{
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	const auto p = game.Project(game.map.yard.Surface(point));
	SDL_Event e{};
	e.button.button = button;
	e.button.x = p.x*float(w)/game.Width();
	e.button.y = p.y*float(h)/640;
	e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
	game.MissionEvent(e);
	e.type = SDL_EVENT_MOUSE_BUTTON_UP;
	game.MissionEvent(e);
}

static void Doors(Game& game)
{
	auto& m = game.mission;
	auto& map = game.map;
	m.participants = 15;
	// Check both clips in model space. The posts never move, the panes
	// slide in opposite directions and reversing must preserve the pose.
	const auto& [opening,closing] = map.doorClips;
	const auto& model = map.structures[unsigned(Structure::Door)];
	assert(model.islands==4 && opening.frames.size()==closing.frames.size());
	float last = -1;
	for (unsigned i=0;i<opening.frames.size();i+=Door::parts)
	{
		for (unsigned part=0;part<Door::parts;++part)
		{
			const auto& pose = opening.frames[i+part].values;
			const auto& inverse = closing.frames[closing.frames.size()-Door::parts-i+part].values;
			assert(pose==inverse);
			if (part<2) assert(pose==opening.frames[part].values);
		}
		const auto& left = opening.frames[i+2].values;
		const auto& right = opening.frames[i+3].values;
		const float gap = right[0]*model.bounds[3].min.x+right[12];
		assert(std::abs(gap+left[0]*model.bounds[2].max.x+left[12])<.001f);
		assert(gap>=last && (i || std::abs(gap)<.001f));
		assert(right[0]*model.bounds[3].max.x+right[12]<=Door::span);
		last = gap;
	}
	assert(last>=Door::opening);
	Plastik balance(m);
	assert(balance.Total()==54600);
	for (auto& body : map.tanks) body.actor->haul.automatic = false;
	auto& worker = TrainBuilder(game);
	const Vec3 center{2,0,98};
	game.strategy.center = center;
	game.strategy.zoom = game.strategy.targetZoom = 60;
	game.strategy.Clamp();
	const auto before = m.buildings.size();
	DragWall(game,{-14,0,98},{18,0,98});
	for (int i=0;i<5400 && !m.projects.empty();++i) Step(game,1);
	assert(!worker.work && m.buildings.size()==before+9);
	balance.Check(m);
	auto& budget = m.armies[0].plastik;
	const int start = budget;
	const auto gate = before+4;
	auto& b = m.buildings[gate];
	assert(!m.CanBuild(1,center,Structure::Door) && !m.CanBuild(0,{2,0,82},Structure::Door));
	const auto order = [&] {
		SDL_Event key{.type=SDL_EVENT_KEY_DOWN};
		key.key.scancode = SDL_SCANCODE_B;
		game.MissionEvent(key);
		assert(game.placement==Structure::Door);
		game.mouse = game.Project(center);
		game.Draw();
		ClickAt(game,center);
		assert(worker.work && m.projects.at(worker.work).type==Structure::Door);
		assert(budget==start-Cost(Structure::Door));
		assert(!m.Build(0,{6,0,98},Structure::Door,true));
	};
	order();
	const int job = worker.work;
	for (int i=0;i<900 && !m.projects.at(job).progress;++i) Step(game,1);
	assert(m.projects.at(job).progress && b.Ready() && !worker.work);
	const int progress = m.projects.at(job).progress;
	game.Submit({Action::Hold});
	Step(game,10);
	assert(m.projects.at(job).progress==progress+10*m.projects.at(job).MaxHealth());
	game.Submit({Action::CancelSite,job});
	assert(!b.retrofit && budget==start);
	order();
	for (int i=0;!m.projects.empty() && i<1600;++i)
	{
		Step(game,1);
		if (i==90) game.Draw();
		balance.Check(m);
	}
	assert(b.door && b.Ready() && !b.door->Open() && b.Salvage()==Cost(Structure::Door)+3*Cost(Structure::Wall));
	assert(!m.CanBuild(0,{6,0,98},Structure::Wall) && !m.CanBuild(0,center,Structure::Door));
	const auto shot = [&](float x=0) {
		std::optional<std::size_t> hit;
		(void)map.physics.cast_ray(center+Vec3{x,1.6f,3},{0,0,-6},&hit);
		return hit;
	};
	assert(shot()==b.body);
	const auto from = center+Vec3{0,0,14}, to = center-Vec3{0,0,14};
	for (auto* grid : {&map.navigation,&m.tracks})
	{
		assert(grid->ClearSegment(from,to,Access(Team::Green)));
		assert(!grid->ClearSegment(from,to,Access(Team::Tan)));
		const auto goal = grid->Index(to);
		const auto origin = unsigned(grid->Index(from));
		const auto friendly = grid->Distances(goal,Access(Team::Green))[origin];
		assert(grid->Distances(goal,Access(Team::Tan))[origin]>friendly);
	}

	// A stationary hostile unit cannot open the gate. The owner opens it
	// immediately, even while the first visual key is still on screen.
	auto& enemy = m.roster[Mission::teamSize+1];
	enemy.soldier->character.respawn(center+Vec3{2,0,1.5f});
	m.UpdateDoors();
	assert(!b.door->Open() && shot()==b.body);
	const auto revision = m.tracks.version;
	auto& ally = m.roster[1];
	ally.soldier->character.respawn(center+Vec3{-1,0,1.5f});
	m.UpdateDoors();
	assert(b.door->Open() && b.door->tick==1 && !shot() && shot(5.2f)==b.body);
	// An explosion in the clear lane can miss both posts, even though the
	// same blast beside a post damages the door and sheds PLASTIK.
	const int intact = b.health;
	m.Strike(Team::Tan,{},center+Vec3{0,1,0},24,3.6f);
	assert(b.health==intact);
	m.Strike(Team::Tan,{},center+Vec3{5.2f,1,1.2f},24,2);
	assert(b.health==intact-6);
	balance.Check(m);
	for (int i=0;i<90;++i)
	{
		ally.soldier->character.move({0,0,-4});
		enemy.soldier->character.move({0,0,-4});
		m.UpdateDoors();
		map.physics.step();
		if (i==16 || i==50) game.Draw();
	}
	assert(ally.Position().z<center.z-3 && enemy.Position().z>center.z+.5f);
	enemy.soldier->character.respawn(game.map.Home(1));
	for (int i=0;i<100;++i) m.UpdateDoors();
	assert(!b.door->Open() && !b.door->tick && shot()==b.body && m.tracks.version==revision);
	// Route an AI infantryman and the builder through the opening.
	ally.soldier->character.respawn(from);
	ally.order = {to};
	for (int t=0;t<720 && ally.Position().z>to.z+1;++t) Step(game,1);
	assert(ally.Position().z<to.z+1);
	ally.soldier->character.respawn(game.map.Home(0));
	worker.tank->patrol.position = worker.tank->patrol.previous = from;
	worker.order = {to};
	worker.tank->patrol.target = from;
	for (int t=0;t<720 && worker.Position().z>to.z+1;++t) Step(game,1);
	assert(worker.Position().z<to.z+1);
	balance.Check(m);
	game.Submit({Action::Demolish,int(gate)});
	assert(!b.health && !b.door && !shot() && !shot(5.2f));
	assert(m.CanBuild(0,center,Structure::Wall) && m.tracks.ClearSegment(from,to));
	game.Draw();
	balance.Check(m);

	// A destroyed support releases all three reservations. Only the upgrade
	// is refunded. The missing wall itself must become recoverable PLASTIK.
	game.SelectGroup(7);
	const int remaining = budget;
	assert(m.Build(0,{14,0,98},Structure::Door,false));
	m.DamageBuilding(before+7,100);
	m.Work();
	assert(!worker.work && m.projects.empty() && budget==remaining);
	assert(!m.buildings[before+6].retrofit && !m.buildings[before+8].retrofit);
	balance.Check(m);
}

static void DebugTeams(Game& game)
{
	auto& m = game.mission;
	m.participants = 1;
	const auto key = [&](SDL_Scancode code) {
		SDL_Event event{.type=SDL_EVENT_KEY_DOWN};
		event.key.scancode = code;
		game.MissionEvent(event);
	};
	assert(game.DebugAllowed() && !m.Side() && m.participants==1);
	for (auto mode : {Multiplayer::Mode::Host,Multiplayer::Mode::Join})
	{
		game.multiplayer.mode = mode;
		key(SDL_SCANCODE_F2);
		key(SDL_SCANCODE_F5);
		key(SDL_SCANCODE_F6);
		assert(!m.Side() && m.participants==1 && !game.debug.open);
	}
	game.multiplayer.mode = Multiplayer::Mode::Offline;
	game.ToggleControl(1);
	assert(m.Local().controlled==1);
	for (unsigned side : {1u,2u,3u,0u})
	{
		key(SDL_Scancode(SDL_SCANCODE_F1+side));
		assert(m.Side()==side && m.Strategic() && !game.vehicle && !game.flight.Active());
		assert(m.participants==(1u<<side) && game.debug.side==side);
		assert(!game.selectedBuilding && game.factories.empty());
		for (unsigned i=0;i<4;++i) assert(m.Human(i)==(side==i));
		for (const auto& u : m.roster) assert(!u.pilot && (!u.selected || unsigned(u.soldier->team)==side));
		game.Submit({Action::Hold});
		assert(m.roster[side*Mission::teamSize+1].order.hold);
		game.ToggleControl(int(side*Mission::teamSize+3));
		assert(game.vehicle && unsigned(game.vehicle->team)==side);
	}
	key(SDL_SCANCODE_F5);
	assert(m.Observing() && !m.participants && m.Strategic() && !game.vehicle);
	game.Submit({Action::Take,1});
	assert(m.Strategic());
	Step(game,12);
	for (const auto& commander : m.commanders) assert(commander.nextThink>m.ticks);
	game.Draw();
	key(SDL_SCANCODE_F6);
	assert(game.debug.open);
	key(SDL_SCANCODE_F3);
	assert(!m.Observing() && m.Side()==2 && !game.debug.open);
	m.DamageBuilding(m.armies[2].Headquarters().building,999);
	Step(game,1);
	assert(m.Observing() && !m.Finished());
	key(SDL_SCANCODE_F3);
	assert(m.Observing());
	key(SDL_SCANCODE_F1);
	assert(!m.Observing() && m.Human(0));
	game.Draw();
}

static void AutoBoard(Game& game)
{
	auto& m = game.mission;
	auto& map = game.map;
	const auto point = map.yard.Surface({0,0,90});
	auto& jeep = map.SpawnVehicle(Team::Green,VehicleKind::Jeep,point);
	auto& driver = m.roster[1];
	auto& other = m.roster[2];
	other.soldier->rank = Rank::Sniper;
	other.soldier->character.respawn(map.yard.Surface({0,0,95}));
	other.order = {other.Position()};
	driver.soldier->character.respawn(map.yard.Surface({41,0,90}));
	m.RecruitDrivers();
	assert(!jeep.crew[0] && !driver.boardGoal && !other.boardGoal);
	driver.soldier->character.respawn(map.yard.Surface({40,0,90}));
	driver.order = {driver.Position()};
	m.Take(m.Local(),1);
	m.RecruitDrivers();
	assert(!driver.boardGoal && !driver.tank);
	m.Release(m.Local());
	m.RecruitDrivers();
	assert(driver.boardGoal && !driver.tank && !jeep.crew[0]);
	// Let the actual commander run during the approach from the tenth cell.
	m.SetParticipants(m.participants & ~m.Slots(0));
	for (int i=0;i<1200 && !driver.tank;++i) Step(game,1);
	assert(driver.tank==&jeep && jeep.crew[0]==&driver && driver.soldier->parked);
	other.soldier->rank = Rank::Grunt;
	other.soldier->character.respawn(map.yard.Surface({0,0,95}));
	m.RecruitDrivers();
	assert(!other.tank && !jeep.crew[1] && !other.boardGoal);
	auto& enemy = map.SpawnVehicle(Team::Tan,VehicleKind::Jeep,{0,0,99});
	auto& bot = map.SpawnVehicle(Team::Green,VehicleKind::Bulldozer,{4,0,95});
	auto& heli = map.SpawnVehicle(Team::Green,VehicleKind::Huey,{-5,10,95});
	m.RecruitDrivers();
	assert(!bot.crew[0] && !enemy.crew[0] && !heli.crew[0] && !other.boardGoal);
	heli.patrol.position = map.yard.Surface(heli.patrol.position);
	m.RecruitDrivers();
	assert(heli.crew[0]==&other && other.tank==&heli);
}

static void ClinicPulse(Game& game)
{
	auto& m = game.mission;
	m.Construct(0,Structure::Clinic,{0,0,90});
	auto& soldier = m.roster[0].Actor();
	soldier.character.respawn({-8,0,90});
	soldier.health = 6;
	auto& truck = *m.roster[3].tank;
	truck.haul.automatic = false;
	truck.patrol.position = truck.patrol.target = {8,0,90};
	m.roster[3].order = {truck.patrol.position};
	truck.armor = 6;
	Step(game,179);
	assert(soldier.health==6 && truck.armor==6);
	Step(game,1);
	assert(soldier.health==7 && truck.armor==8);
	Step(game,179);
	assert(soldier.health==7 && truck.armor==8);
	Step(game,1);
	assert(soldier.health==8 && truck.armor==10);
}

static void Radar(Game& game)
{
	auto& m = game.mission;
	auto& bank = m.armies[0].plastik;
	m.armies[0].Site(Facility::HQ).level = 2;
	Plastik ledger(m);
	m.roster[3].tank->haul.automatic = false;
	TrainBuilder(game);
	game.strategy.center = {0,0,106};
	game.strategy.zoom = game.strategy.targetZoom = 65;
	game.strategy.Clamp();
	const Vec3 site{-14,0,106};
	constexpr auto type = Structure::Radar;
	assert(Cost(type)==200 && BlueprintFor(type).energy==150 && Cells(type)==1 && !Defense(type));
	const int budget = bank;
	bank = Cost(type)-1;
	assert(!m.Build(0,site,type) && m.projects.empty());
	bank = budget;
	assert(NeedsRadar(m,0,site,budget) && !NeedsRadar(m,0,site,Cost(type)));

	SDL_Event key{};
	key.type = SDL_EVENT_KEY_DOWN;
	key.key.scancode = SDL_SCANCODE_K;
	game.MissionEvent(key);
	assert(game.placement==Structure::Radar && game.placement==type);
	game.placement.reset();
	ClickBlueprint(game,type);
	assert(game.placement==Structure::Radar && game.ChartVisible());
	game.mouse = game.Project(site);
	game.Draw();
	ClickAt(game,site);
	assert(m.projects.size()==1 && bank==budget-Cost(type) && m.armies[0].energy==850 && !NeedsRadar(m,0,site,budget));
	const auto center = m.projects.begin()->second.point;
	const auto edge = center+Vec3{0,0,-125};
	const auto beyond = edge+Vec3{0,0,-1};
	const auto& sight = m.vision[0];
	assert(!sight.Visible(edge));
	for (int i=0;i<2500 && !m.projects.empty();++i)
	{
		Step(game,1);
		if (!m.projects.empty()) assert(!sight.Visible(edge));
		ledger.Check(m);
	}
	const auto index = m.buildings.size()-1;
	const auto& radar = m.buildings[index];
	assert(radar.type==type && radar.Ready() && radar.health==50 && !radar.Production());
	m.UpdateVision();
	assert(sight.Visible(edge) && !sight.Visible(beyond) && !m.vision[1].Visible(edge));
	assert(!NeedsRadar(m,0,site,budget));
	game.selectedBuilding = index;
	game.Draw();
	m.DamageBuilding(index,49);
	m.UpdateVision();
	assert(sight.Visible(edge) && radar.health==1);
	m.DamageBuilding(index,1);
	m.UpdateVision();
	assert(!sight.Visible(edge) && m.map.remains.back().partCount==4);
	ledger.Check(m);
}

static void Tents(Game& game)
{
	auto& m = game.mission;
	m.roster[3].tank->haul.automatic = false;
	const Vec3 site{-6,0,106}, clinic{12,0,108}, yard{-16,0,94};
	m.Deploy(0,{VehicleKind::Bulldozer},yard,yard);
	game.SelectGroup(7);
	game.strategy.center = {0,0,106};
	game.strategy.zoom = game.strategy.targetZoom = 48;
	game.strategy.Clamp();

	SDL_Event key{};
	key.type = SDL_EVENT_KEY_DOWN;
	key.key.scancode = SDL_SCANCODE_E;
	game.MissionEvent(key);
	assert(game.placement==Structure::AmmoTent && Cells(*game.placement)==1);
	game.placement.reset();
	ClickBlueprint(game,Structure::AmmoTent);
	assert(game.placement==Structure::AmmoTent);
	game.mouse = game.Project(site);
	game.Draw();
	const int budget = m.armies[0].plastik;
	ClickAt(game,site);
	assert(m.roster[4].work && m.armies[0].plastik==budget-Cost(Structure::AmmoTent));
	for (int i=0;i<1000 && m.buildings.back().type!=Structure::AmmoTent;++i) Step(game,1);
	const auto index = m.buildings.size()-1;
	assert(m.buildings[index].type==Structure::AmmoTent && !m.buildings[index].Ready());
	auto& sarge = m.roster[0].Actor();
	sarge.character.respawn(site+Vec3{6,0,0});
	sarge.magazines = 0;
	m.ServiceTents();
	assert(!sarge.magazines);
	for (int i=0;i<600 && !m.buildings[index].Ready();++i) Step(game,1);
	assert(m.buildings[index].Ready() && m.buildings[index].point==game.map.yard.Surface(site));
	m.Construct(0,Structure::Clinic,clinic);
	// The first half-second boundary grants one magazine, never health.
	sarge.character.respawn(site+Vec3{6,0,0});
	sarge.health = 5;
	m.ticks = 600;
	Step(game,29);
	assert(!sarge.magazines && sarge.health==5);
	Step(game,1);
	assert(sarge.magazines==1 && sarge.health==5);
	ClickAt(game,site);
	assert(game.selectedBuilding==index);
	game.Draw();

	// Overlap two supply zones and keep a soldier just outside both.
	m.Construct(0,Structure::AmmoTent,site+Vec3{-4,0,0});
	auto& friendUnit = m.roster[1].Actor();
	auto& enemy = m.roster[Mission::teamSize+1].Actor();
	friendUnit.character.respawn(site+Vec3{0,0,Mission::tentRadius+.5f});
	enemy.character.respawn(site+Vec3{0,0,-6});
	enemy.magazines = friendUnit.magazines = 0;
	sarge.character.respawn(site+Vec3{0,0,5});
	sarge.rounds = 2;
	sarge.health = 5;
	sarge.magazines = 0;
	sarge.inventory[unsigned(Weapon::Mortar)].magazines = 0;
	m.ticks += 30;
	m.sounds.clear();
	m.ServiceTents();
	assert(sarge.magazines==1 && sarge.rounds==2 && sarge.health==5);
	assert(sarge.inventory[unsigned(Weapon::Mortar)].magazines==1);
	assert(!friendUnit.magazines && !enemy.magazines);
	assert(m.sounds.size()==1 && m.sounds.front().type==Mission::SoundEvent::Refill);

	// The last metre belongs to both tents. The exact edge counts.
	m.ticks = 720;
	for (float distance : {11.5f,12.f,12.01f})
	{
		const bool inside = distance<=12.f;
		friendUnit.character.respawn(site+Vec3{0,0,distance});
		friendUnit.magazines = 0;
		friendUnit.health = 2;
		m.ServiceTents();
		assert(friendUnit.magazines==int(inside) && friendUnit.health==2);

		friendUnit.character.respawn(clinic+Vec3{distance,0,0});
		m.ServiceTents();
		assert(friendUnit.health==2+int(inside));
	}

	// Active pilots and their vehicles use the same team coverage.
	m.Take(m.Local(),0);
	auto& pilot = m.Local();
	pilot.rounds = pilot.magazines = 0;
	const auto pad = site+Vec3{0,0,-9};
	m.Deploy(0,{VehicleKind::Tank},pad,pad);
	auto& tank = *m.roster[5].tank;
	tank.magazines = tank.shells = 0;
	m.ServiceTents();
	assert(pilot.reload>0 && tank.reload>0 && !pilot.magazines && !tank.magazines);
	for (int pass=0;pass<4;++pass) m.ServiceTents();
	assert(pilot.magazines==ArmyMen::reserves && tank.magazines==Tank::reserves);
	m.sounds.clear();
	m.ServiceTents();
	assert(m.sounds.empty());
	m.DamageBuilding(index,999);
	m.DamageBuilding(m.buildings.size()-1,999);
	pilot.magazines = tank.magazines = 0;
	m.ServiceTents();
	assert(!pilot.magazines && !tank.magazines);
}

// Last-hit infantry still fight without a usable clinic. Once they find one,
// keep their original order through reroutes and every healing pulse.
static void Retreat(Game& game)
{
	auto& m = game.mission;
	m.participants = 15;
	for (auto& v : m.map.tanks) v.actor->haul.automatic = false;
	const Vec3 post{0,0,100}, near{-20,0,104}, far{32,0,104};
	const auto inside = [](Vec3 a, Vec3 b) { return std::hypot(a.x-b.x,a.z-b.z)<=Mission::tentRadius; };
	auto& runner = m.roster[1];
	auto& grunt = runner.Actor();
	grunt.character.respawn(post);
	grunt.health = 1;
	runner.order = {post};
	auto& foe = m.roster[Mission::teamSize+1];
	foe.soldier->character.respawn({14,0,100});
	m.SeekClinic(runner);
	m.Act(1);
	assert(!runner.clinicGoal && !m.map.shots.empty());
	m.map.shots.clear();
	foe.soldier->character.respawn(foe.soldier->spawn);

	const auto index = m.buildings.size();
	m.Construct(0,Structure::Clinic,near);
	m.Construct(0,Structure::Clinic,far);
	m.RefreshRoutes();
	grunt.health = 2;
	Step(game,12);
	assert(!runner.clinicGoal);
	grunt.Hit();
	Step(game,12);
	assert(runner.clinicGoal && inside(*runner.clinicGoal,near));
	assert(grunt.motion==Motion::Running && game.OrderTarget(runner)==*runner.clinicGoal);
	game.strategy.center = {0,0,103};
	game.strategy.zoom = game.strategy.targetZoom = 61;
	game.strategy.Clamp();
	game.Draw();
	auto& grid = game.map.navigation;
	grid.Block(near,{12,0,12},0);
	++grid.version;
	Step(game,6);
	assert(runner.clinicGoal && inside(*runner.clinicGoal,far));
	m.RefreshRoutes();
	Step(game,6);
	assert(runner.clinicGoal && inside(*runner.clinicGoal,near));
	m.Take(m.Local(),1);
	assert(runner.pilot && !runner.clinicGoal);
	Step(game,12);
	assert(!runner.clinicGoal);
	m.Release(m.Local());
	runner.order = {post};
	Step(game,12);
	assert(runner.clinicGoal);
	m.DamageBuilding(index,500);
	Step(game,6);
	assert(runner.clinicGoal && inside(*runner.clinicGoal,far));
	for (int i=0;i<1100 && grunt.health==1;++i) Step(game,1);
	assert(grunt.health==2 && runner.clinicGoal && inside(runner.Position(),far));
	Step(game,620);
	assert(!runner.clinicGoal && grunt.health==grunt.MaxHealth() && runner.order.goal==post);
	Step(game,900);
	assert(std::hypot(runner.Position().x-post.x,runner.Position().z-post.z)<1.5f);

	// At exactly 20% a tank stays in combat. The next hit sends it back.
	// Aircraft descend into clinic range instead of orbiting out of reach.
	for (auto kind : {VehicleKind::Tank,VehicleKind::Huey,VehicleKind::Plane})
	{
		const Vec3 start{0,0,88};
		auto& driver = *m.Deploy(0,{kind},start,start);
		auto& vehicle = *driver.tank;
		if (kind==VehicleKind::Tank)
		{
			vehicle.armor = 4;
			Step(game,12);
			assert(!driver.clinicGoal);
		}
		vehicle.armor = vehicle.spec.armor/5-1;
		Step(game,12);
		assert(driver.clinicGoal && inside(*driver.clinicGoal,far));
		for (int i=0;i<3600 && driver.clinicGoal;++i) Step(game,1);
		assert(!driver.clinicGoal && vehicle.armor==vehicle.spec.armor && driver.order.goal==start);
		Step(game,480);
		assert(!inside(driver.Position(),far));
	}

	// A dry, wounded soldier seeks treatment first. If the final clinic
	// falls he can still rearm. Enemy tents never accept the detour.
	m.Construct(0,Structure::AmmoTent,{-22,0,106});
	m.RefreshRoutes();
	grunt.rounds = grunt.magazines = 0;
	Step(game,12);
	assert(runner.ammoGoal);
	grunt.health = 1;
	Step(game,12);
	assert(runner.clinicGoal && inside(game.OrderTarget(runner),far));
	m.DamageBuilding(index+1,500);
	m.Construct(1,Structure::Clinic,near);
	m.RefreshRoutes();
	Step(game,12);
	assert(!runner.clinicGoal && runner.ammoGoal);
}

static void AmmoRuns(Game& game)
{
	auto& m = game.mission;
	m.roster[3].tank->haul.automatic = false;
	const Vec3 post{0,0,100}, near{-22,0,106}, far{30,0,106};
	const auto inside = [](Vec3 a, Vec3 b) { return std::hypot(a.x-b.x,a.z-b.z)<=Mission::tentRadius; };
	auto& runner = m.roster[1];
	auto& grunt = runner.Actor();
	grunt.character.respawn(post);
	grunt.rounds = grunt.magazines = 0;
	runner.order = {post};
	m.SeekAmmo(runner);
	assert(!runner.ammoGoal);

	const auto index = m.buildings.size();
	m.Construct(0,Structure::AmmoTent,near);
	m.Construct(0,Structure::AmmoTent,far);
	m.RefreshRoutes();
	m.SeekAmmo(runner);
	assert(runner.ammoGoal && inside(*runner.ammoGoal,near));
	// Close every foot approach to the closer tent, then reopen it.
	auto& grid = game.map.navigation;
	grid.Block(near,{12,0,12},0);
	++grid.version;
	m.SeekAmmo(runner);
	assert(runner.ammoGoal && inside(*runner.ammoGoal,far));
	m.RefreshRoutes();
	Step(game,18);
	assert(runner.ammoGoal && inside(*runner.ammoGoal,near));
	m.Take(m.Local(),1);
	assert(!runner.ammoGoal && runner.pilot);
	m.Release(m.Local());
	runner.order = {post};
	Step(game,24);
	assert(runner.ammoGoal && runner.Position().x<0);
	m.DamageBuilding(index,999);
	Step(game,6);
	assert(runner.ammoGoal && inside(*runner.ammoGoal,far) && runner.order.goal==post);
	game.strategy.center = {6,0,106};
	game.strategy.zoom = game.strategy.targetZoom = 66;
	game.strategy.Clamp();
	game.Draw();
	for (int i=0;i<1200 && runner.ammoGoal;++i) Step(game,1);
	assert(!runner.ammoGoal && grunt.magazines==ArmyMen::reserves && grunt.rounds==ArmyMen::capacity);
	assert(inside(runner.Position(),far));
	Step(game,950);
	assert(std::hypot(runner.Position().x-post.x,runner.Position().z-post.z)<1.5f);

	// The ordinary fighter orbit is wider than the ring. All three chassis
	// must finish the reload and return to their original objectives.
	for (auto kind : {VehicleKind::Tank,VehicleKind::Huey,VehicleKind::Plane})
	{
		const Vec3 start{4,0,94};
		m.Deploy(0,{kind},start,start);
		auto& driver = m.roster[unsigned(m.armies[0].strength-1)];
		auto& vehicle = *driver.tank;
		vehicle.shells = vehicle.magazines = 0;
		Step(game,12);
		assert(driver.ammoGoal && inside(*driver.ammoGoal,far));
		for (int i=0;i<1500 && driver.ammoGoal;++i) Step(game,1);
		assert(!driver.ammoGoal && vehicle.shells==vehicle.spec.capacity && vehicle.magazines==Tank::reserves);
		assert(driver.order.goal==start);
		Step(game,480);
		assert(!inside(driver.Position(),far));
	}

	m.DamageBuilding(index+1,999);
	grunt.magazines = grunt.rounds = 0;
	Step(game,18);
	assert(!runner.ammoGoal && !grunt.magazines && !grunt.rounds);

	// The old shortcut cannot spend team funds, heal or replace ammo.
	const auto budget = m.armies[0].plastik;
	grunt.health = 2;
	SDL_Event key{};
	key.type = SDL_EVENT_KEY_DOWN;
	key.key.scancode = SDL_SCANCODE_F;
	game.MissionEvent(key);
	assert(game.ActionCount()==5 && !grunt.magazines && grunt.health==2 && budget==m.armies[0].plastik);

	// A commander can replace a lost tent even on a tight budget.
	m.participants &= ~1u;
	m.Construct(0,Structure::Barracks,{14,0,118});
	m.Deploy(0,{VehicleKind::Bulldozer},{-18,0,100},{-18,0,100});
	auto& force = m.armies[0];
	force.plastik = Cost(Structure::AmmoTent)+fleet[unsigned(VehicleKind::Truck)].price;
	m.ticks = 160*60;
	auto& bot = m.commanders[0];
	bot.Update(m,0);
	assert(m.projects.size()==1 && m.projects.begin()->second.type==Structure::AmmoTent);
	for (int i=0;i<1500 && !m.projects.empty();++i) Step(game,1);
	assert(m.projects.empty() && m.buildings.back().type==Structure::AmmoTent && m.buildings.back().Ready());
	Step(game,12);
	assert(runner.ammoGoal || grunt.reload>0 || grunt.magazines>0);
}

static void OpenGrid(Game& game)
{
	auto& m = game.mission;
	m.roster[3].tank->haul.automatic = false;
	const Vec3 yard{-16,0,100}, site{-10,0,90};
	m.Deploy(0,{VehicleKind::Bulldozer},yard,yard);
	game.SelectGroup(7);
	game.strategy.center = site;
	game.strategy.zoom = game.strategy.targetZoom = 48;
	game.strategy.Clamp();
	SDL_Event key{.type=SDL_EVENT_KEY_DOWN};
	key.key.scancode = SDL_SCANCODE_B;
	game.MissionEvent(key);
	assert(game.placement==Structure::Door);
	ClickAt(game,site);
	assert(m.projects.empty()); // B can only retrofit an existing wall.
	ClickAt(game,site,SDL_BUTTON_RIGHT);
	assert(!game.placement);
	// Open cells anywhere, including the center and approach roads.
	assert(!m.CanBuild(1,{-14,0,106},Structure::Depot));
	{
		Spotter scout(m,0,game.map.yard.Surface({}));
		assert(m.CanBuild(0,game.map.yard.Surface({}),Structure::Wall));
	}
	assert(m.CanBuild(0,{2,0,70},Structure::Wall));
	assert(!m.CanBuild(0,{198,0,90},Structure::Barracks));
	for (int side=0;side<4;++side)
	{
		Spotter scout(m,unsigned(side),site);
		assert(m.CanBuild(side,site,Structure::Depot));
	}

	// Only the building price is needed. One reservation excludes all teams.
	auto& budget = m.armies[0].plastik;
	budget = Cost(Structure::Depot);
	game.ChooseBuild(Structure::Depot);
	game.mouse = game.Project(site);
	game.Draw();
	ClickAt(game,site);
	const int id = m.roster[4].work;
	assert(id && !budget && m.projects.at(id).point==m.map.yard.Surface(site));
	{
		Spotter scout(m,1,site);
		assert(!m.CanBuild(1,site,Structure::Depot));
	}
	for (int i=0;i<2400 && m.projects.contains(id);++i) Step(game,1);
	const auto& depot = m.buildings.back();
	assert(depot.Ready() && depot.type==Structure::Depot && depot.point==m.map.yard.Surface(site));
	Spotter scout(m,1,site);
	assert(!m.CanBuild(1,site,Structure::Depot));
	m.DamageBuilding(m.buildings.size()-1,100);
	assert(m.CanBuild(1,site,Structure::Depot));
}

// Use the real SDL controls. The first arrival starts one independent clock
// and frees both dozers, even if the second is still driving to the site.
static void Builders(Game& game)
{
	auto& m = game.mission;
	auto& force = m.armies[0];
	m.roster[3].tank->haul.automatic = false;
	for (float x : {-16.f,16.f}) m.Deploy(0,{VehicleKind::Bulldozer},{x,0,90},{x,0,90});
	game.SelectGroup(7);
	auto& first = m.roster[4];
	auto& second = m.roster[5];
	assert(first.selected && second.selected);
	game.strategy.center = {0,0,110};
	game.strategy.zoom = game.strategy.targetZoom = 65;
	game.strategy.Clamp();
	const Vec3 a{-14,0,106}, b{14,0,106}, c{-4,0,116};
	const int budget = force.plastik;
	const auto before = m.buildings.size();
	game.ChooseBuild(Structure::Depot);
	SDL_SetModState(SDL_KMOD_LSHIFT);
	ClickAt(game,a);
	const int id = first.work;
	assert(id && id==second.work && first.order.goal!=second.order.goal);
	assert(game.ActionCount()==int(std::size(buildMenu)) && game.placement==Structure::Depot);
	ClickAt(game,b);
	ClickAt(game,b); // Already reserved. No second charge or duplicate queue entry.
	assert(game.placement==Structure::Depot && first.buildQueue.size()==1);
	game.ChooseBuild(Structure::Clinic);
	ClickAt(game,c);
	SDL_SetModState(SDL_KMOD_NONE);
	ClickAt(game,c,SDL_BUTTON_RIGHT);
	assert(!game.placement && m.projects.size()==3);
	assert(first.buildQueue.size()==2 && first.buildQueue==second.buildQueue);
	assert(force.plastik==budget-2*Cost(Structure::Depot)-Cost(Structure::Clinic));
	const int next = first.buildQueue.front();
	const int last = first.buildQueue.back();
	assert(m.projects.contains(id) && !m.Assign(1,id,~UnitMask{}));
	assert(!m.Assign(0,id,1)); // Infantry cannot build.
	for (int i=0;i<540 && !m.projects.at(id).setup;++i) Step(game,1);
	const auto& site = m.projects.at(id);
	assert(site.setup==1 && !site.Started() && m.buildings.size()==before);
	Step(game,20);
	assert(!site.Started() && first.work==id && second.work==id);
	// Interrupt the blade stroke. A ghost cannot grow without a visit.
	game.Submit({Action::Hold});
	Step(game,60);
	assert(!first.work && !second.work && !site.setup && !site.Started());
	assert(!m.CanBuild(0,a,Structure::Depot) && force.plastik==budget-2*Cost(Structure::Depot)-Cost(Structure::Clinic));
	game.Draw();

	// Issue paid assignments again without any money. The duplicate queue
	// entry and a redundant visit to a growing site must have no effect.
	force.plastik = 0;
	ClickAt(game,a,SDL_BUTTON_RIGHT);
	assert(first.work==id && second.work==id);
	SDL_SetModState(SDL_KMOD_LSHIFT);
	for (auto point : {b,c,c}) ClickAt(game,point,SDL_BUTTON_RIGHT);
	SDL_SetModState(SDL_KMOD_NONE);
	assert(first.buildQueue.size()==2 && first.buildQueue==second.buildQueue);
	for (int i=0;i<540 && !site.Started();++i) Step(game,1);
	assert(first.work==next && second.work==next && site.progress==site.MaxHealth());
	assert(!m.Assign(0,id,3ULL<<4) && first.work==next && second.work==next);
	game.Submit({Action::CancelSite,next});
	assert(first.work==last && second.work==last && m.buildings.size()==before+1);
	assert(m.buildings.back().point==a && first.buildQueue.empty() && second.buildQueue.empty());
	second.selected = false;
	game.OrderAt({-24,0,90});
	assert(!first.work && second.work==last);
	Step(game,45);
	assert(site.progress==46*site.MaxHealth() && !site.assigned);
	for (int i=0;i<900 && !m.projects.at(last).Started();++i) Step(game,1);
	assert(!second.work && m.projects.at(last).Started() && !m.buildings[before].Ready());
	assert(m.buildings.back().type==Structure::Clinic && force.plastik==Cost(Structure::Depot));
	game.SelectGroup(7);
	game.Submit({Action::Hold});
	game.Draw();
	for (int i=0;i<1900 && !m.projects.empty();++i) Step(game,1);
	assert(m.projects.empty() && m.buildings[before].Ready() && m.buildings[before+1].Ready());
	assert(!first.work && !second.work && force.plastik==Cost(Structure::Depot));

	// The other dozer can start a queued site before the assigned crew
	// reaches it. Remove that ID without disturbing the current drive.
	force.plastik = 600;
	assert(m.Build(0,b,Structure::Depot,false,1ULL<<4));
	const int depot = first.work;
	assert(m.Build(0,{-6,0,106},Structure::Wall,false,1ULL<<4,0,1,true));
	const int wall = first.buildQueue.front();
	assert(m.Assign(0,wall,1ULL<<5));
	second.tank->patrol.position = second.order.goal;
	for (unsigned i=0;i<m.projects.at(wall).SetupTicks();++i) m.Work();
	assert(m.projects.at(wall).Started() && !second.work && first.work==depot && first.buildQueue.empty());
	assert(game.OrderTarget(first)==b && force.plastik==75);
	game.Submit({Action::Hold});
	assert(!first.work && !second.work);
	m.Construct(0,Structure::Wall,{6,0,106});
	m.DamageBuilding(m.buildings.size()-1,100);
	assert(m.projects.contains(depot) && force.plastik==75);
	assert(m.Assign(0,depot,1ULL<<4) && first.work==depot && force.plastik==75);
}

// Run real dozers, with no other spending or income. Recount the whole map
// each tick so even a one-tick double charge or free repair is visible.
static void AutoRepair(Game& game)
{
	auto& m = game.mission;
	m.participants = 15;
	for (auto& v : m.map.tanks) v.actor->haul.automatic = false;
	auto& bank = m.armies[0].plastik;
	const Vec3 center{-14,0,106};
	const auto id = m.buildings.size();
	m.Construct(0,Structure::Depot,center);
	m.RefreshRoutes();
	for (float x : {-14.f,-6.f}) m.Deploy(0,{VehicleKind::Bulldozer},{x,0,88},{x,0,88});
	auto& a = m.roster[4];
	auto& b = m.roster[5];
	auto& plant = m.buildings[id];
	game.SelectGroup(7);
	game.strategy.center = center;
	game.strategy.zoom = game.strategy.targetZoom = 49;
	game.strategy.Clamp();
	assert(a.autoRepair && b.autoRepair && game.SelectedRepairMode()==Game::RepairMode::On);
	assert((!Command{Action::AutoRepair,2}.Valid()));
	Plastik total(m);
	const auto run = [&](int ticks) {
		for (int i=0;i<ticks;++i)
		{
			Step(game,1);
			total.Check(m);
		}
	};
	m.DamageBuilding(id,9);
	run(16);
	assert(a.order.repair==int(id) && b.order.repair==int(id) && a.order.goal!=b.order.goal);
	assert(game.OrderTarget(a)==center && bank==2000);
	game.Draw();
	SDL_Event key{};
	key.type = SDL_EVENT_KEY_DOWN;
	key.key.scancode = SDL_SCANCODE_F;
	game.MissionEvent(key);
	assert(!a.autoRepair && !b.autoRepair && a.order.repair<0 && b.order.repair<0);
	run(120);
	assert(plant.health==27 && bank==2000);

	// Mixed selection and a click on the actual command card.
	game.Execute(0,{Action::AutoRepair,1,-1,1u<<4});
	assert(game.SelectedRepairMode()==Game::RepairMode::Mixed);
	const auto* card = std::ranges::find(buildMenu,BuildChoice{BuilderTool::AutoRepair},&BuildCard::action);
	const auto box = BuildBox(int(card-buildMenu),game.Width());
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	SDL_Event click{};
	click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
	click.button.button = SDL_BUTTON_LEFT;
	const auto [x,y,width,height] = box;
	click.button.x = (x+width/2)*float(w)/game.Width();
	click.button.y = (y+height/2)*float(h)/640;
	game.MissionEvent(click);
	assert(a.autoRepair && b.autoRepair);
	for (int i=0;i<300 && plant.health==27;++i) run(1);
	assert(plant.health>27 && plant.health<36);
	game.Draw();
	run(240);
	assert(plant.health==36 && bank==1875 && a.order.repair<0 && b.order.repair<0);

	// A full repair costs exactly the amount shed. Two workers cannot
	// buy a damaged HP with the last single unit in the bank.
	m.DamageBuilding(id,9);
	m.armies[1].plastik += bank-1;
	bank = 1;
	run(120);
	assert(plant.health==27 && bank==1);
	m.armies[1].plastik -= 124;
	bank += 124;
	run(200);
	assert(plant.health==36 && !bank);

	// A move wins over repair. AI crews also run the same service loop,
	// with funds reserved for replacing the last truck.
	game.Submit({Action::Move,-1,-1,0,14,96});
	m.DamageBuilding(id,9);
	run(16);
	assert(a.order.repair<0 && b.order.repair<0);
	game.Submit({Action::Hold});
	m.armies[1].plastik -= 275;
	bank = 275;
	run(90);
	assert(bank==275 && plant.health==27 && game.SelectedRepairMode()==Game::RepairMode::Off);
	game.MissionEvent(key);
	assert(a.autoRepair && b.autoRepair && !a.order.hold && !b.order.hold);
	m.participants = 14;
	m.commanders[0].nextThink = m.ticks+2000;
	run(500);
	assert(plant.health==36 && bank==150);
	m.DamageBuilding(id,9);
	run(90);
	assert(plant.health==27 && bank==150);
	m.DamageBuilding(id,100);
	run(32);
	assert(!plant.health && a.order.repair<0 && b.order.repair<0);

	// Whole plastik rounding must be reversible for every structure,
	// including the HQ and the inexpensive wall.
	for (unsigned type=0;type<=unsigned(Structure::HQ);++type)
	{
		Building sample{game.map.yard.Surface({}),0,Structure(type)};
		for (int hp=1;hp<sample.MaxHealth();++hp)
		{
			sample.health = hp;
			const int lost = Cost(sample.type)+(sample.type==Structure::Door ? 3*Cost(Structure::Wall) : 0)-sample.Salvage();
			int spent = 0;
			for (;sample.health<sample.MaxHealth();++sample.health) spent += sample.RepairCost();
			assert(spent==lost);
		}
	}
}

static void AutoBuild(Game& game)
{
	auto& m = game.mission;
	m.roster[3].tank->haul.automatic = false;
	const Vec3 start{-14,0,90};
	m.Deploy(0,{VehicleKind::Bulldozer},start,start);
	game.SelectGroup(7);
	auto& worker = m.roster[4];
	auto wall = [&](Vec3 point,bool append=false) {
		assert(m.Build(0,point,Structure::Wall,false,{},0,1,append));
		return append ? worker.buildQueue.back() : worker.work;
	};
	auto startSite = [&](int id) {
		assert(worker.work==id);
		for (int tick=0;tick<900 && worker.work==id;++tick) Step(game,1);
		assert(m.projects.at(id).Started() && worker.work!=id);
	};

	const int far = wall({38,0,90});
	const int next = wall({6,0,106});
	const int first = wall({-6,0,90});
	const int queued = wall({14,0,90},true);
	// A closer enemy reservation must never attract this worker.
	const int enemy = m.nextProject++;
	m.projects.emplace(enemy,Construction{Structure::Wall,{6,0,86},0,0,1,1});
	m.armies[0].plastik = 0;
	startSite(first);
	startSite(queued);
	assert(worker.work==next && !m.projects.at(next).progress);
	startSite(next);
	assert(!worker.work && !m.armies[0].plastik);
	Step(game,180);
	assert(m.projects.size()==2 && !m.projects.at(far).progress && !m.projects.at(enemy).progress);

	// Cancellation before the first pour does not trigger auto-dispatch.
	m.armies[0].plastik = 100;
	const int waiting = wall({-18,0,90});
	const int cancel = wall({-6,0,106});
	game.Submit({Action::CancelSite,cancel});
	assert(!worker.work);
	const int lost = wall({-6,0,106});
	startSite(lost);
	assert(worker.work==waiting);
	m.DamageBuilding(unsigned(m.projects.at(lost).building),100);
	assert(!m.projects.contains(lost) && worker.work==waiting);
	game.Submit({Action::Hold});
	Step(game,30);
	assert(!worker.work && !m.projects.at(waiting).progress);
}

static void Clearance(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	army.Site(Facility::HQ).level = 3;
	auto& worker = m.roster[4];
	auto& sarge = m.roster[0];
	auto& grunt = m.roster[1];
	auto& jeep = m.roster[5];
	const Vec3 site{-14,0,106}, start{-14,0,94};
	auto stand = [](SquadMember& u,Vec3 point) {
		u.soldier->character.respawn(point);
		u.order = {point};
	};
	// Three neighboring factories. The airfield's preferred departure pad
	// falls inside the new garage even though none of their cells overlap.
	m.roster[3].tank->haul.automatic = false;
	m.Construct(0,Structure::Barracks,{2,0,114});
	m.Construct(0,Structure::Airfield,{-12,0,124});
	m.RefreshRoutes();
	m.Deploy(0,{VehicleKind::Bulldozer},start,start);
	const Vec3 parked{-11,0,108};
	m.Deploy(0,{VehicleKind::Jeep},parked,parked);
	stand(sarge,{-17,0,104});
	stand(grunt,{-16,0,106});
	game.SelectGroup(7);
	game.strategy.center = site;
	game.strategy.zoom = game.strategy.targetZoom = 54;
	game.strategy.Clamp();
	game.ChooseBuild(Structure::Garage);
	game.rotation = 3;
	game.mouse = game.Project(site);
	const auto funds = army.plastik;
	assert(m.Build(0,site,Structure::Garage,true,{},3));
	game.Draw();
	assert(!grunt.order.clearing && !jeep.order.clearing && !worker.work && funds==army.plastik);
	assert(!m.CanBuild(0,{2,0,114},Structure::Depot));
	ClickAt(game,site);
	assert(!game.placement);
	const int id = worker.work;
	assert(id && army.plastik==funds-Cost(Structure::Garage));
	auto& job = m.projects.at(id);
	Step(game,1);
	assert(!job.progress && job.blocker==Construction::Blocker::Ally);
	assert(sarge.order.clearing==id && grunt.order.clearing==id && jeep.order.clearing==id);
	assert(sarge.order.yieldPoint!=grunt.order.yieldPoint);
	assert(!m.CanBuild(0,site,Structure::Depot));
	game.Draw();
	for (int i=0;i<600 && !job.progress;++i) Step(game,1);
	assert(job.progress && job.blocker==Construction::Blocker::None);
	auto outside = [&](const SquadMember& u,float radius) {
		const auto d = u.Position()-site;
		return std::max(std::abs(d.x),std::abs(d.z))>=6+radius;
	};
	assert(outside(grunt,.4f) && outside(sarge,.4f) && outside(jeep,3));
	assert(!grunt.order.clearing && !jeep.order.clearing);
	Step(game,950);
	assert(army.Site(Facility::Garage).built && !worker.work);
	assert(outside(sarge,.4f) && simplegl::dot(sarge.soldier->brain.velocity,sarge.soldier->brain.velocity)==0);
	game.Draw();
	auto& airfield = army.Site(Facility::Airfield);
	assert(m.tracks.blocked[unsigned(m.tracks.Index(airfield.yard))]);
	assert(!m.Purchase(0,VehicleKind::Huey,{-38,0,108}));
	army.Site(Facility::Garage).level = 2;
	assert(m.Purchase(0,VehicleKind::Huey,{-38,0,108}));
	assert(airfield.queue.size()==1 && army.Site(Facility::Garage).queue.empty());
	FastProduce(m,0,40);
	assert(m.roster[6].tank && m.roster[6].Position()!=airfield.yard);

	// Preview and placement leave hostile orders untouched. Workers wait
	// until the blocker leaves. A possessed friendly also keeps control.
	const Vec3 point{14,0,106};
	auto& enemy = m.roster[Mission::teamSize];
	stand(enemy,point);
	worker.tank->patrol.position = {14,0,96};
	assert(m.Build(0,point,Structure::Depot));
	const int waiting = worker.work;
	const Vec3 later{14,0,118};
	auto& guard = m.roster[2];
	stand(guard,later);
	assert(m.Build(0,later,Structure::Depot,false,{},0,1,true));
	worker.tank->patrol.position = worker.order.goal;
	m.Work();
	assert(m.projects.at(waiting).blocker==Construction::Blocker::Enemy);
	assert(!enemy.order.Yielding() && enemy.order.goal==point && !m.projects.at(waiting).progress);
	stand(enemy,enemy.soldier->spawn);
	stand(grunt,point);
	m.Take(m.Local(),1);
	m.Work();
	assert(m.projects.at(waiting).blocker==Construction::Blocker::Manual);
	assert(!grunt.order.Yielding() && !m.projects.at(waiting).progress);
	m.Release(m.Local());
	m.Work();
	assert(grunt.order.clearing==waiting);
	const int queued = worker.buildQueue.front();
	for (int t=0;t<300 && !m.projects.at(waiting).Started();++t) Step(game,1);
	assert(m.projects.at(waiting).Started() && worker.work==queued);
	assert(!guard.order.Yielding() && guard.order.goal==later);
	m.EndProject(waiting,Mission::ProjectEnd::Cancelled);
	m.Work();
	assert(guard.order.clearing==queued);
	worker.LeaveWork();
	Step(game,1);
	assert(!guard.order.clearing && !m.projects.at(queued).progress);

	// Resume with three dozers. One starts on the site, another idle
	// dozer also overlaps the edge and must clear it without joining in.
	m.Deploy(0,{VehicleKind::Bulldozer},later,later);
	m.Deploy(0,{VehicleKind::Bulldozer},{28,0,102},{28,0,102});
	game.SelectGroup(7);
	const Vec3 edge = later+Vec3{4,0,0};
	m.Deploy(0,{VehicleKind::Bulldozer},edge,edge);
	auto& idle = m.roster[9];
	game.strategy.center = later;
	game.strategy.Clamp();
	ClickAt(game,later,SDL_BUTTON_RIGHT);
	assert(worker.work==queued && m.roster[7].work==queued && m.roster[8].work==queued);
	Step(game,1);
	assert(!idle.work && idle.order.clearing==queued && !m.projects.at(queued).progress);
	for (int i=0;i<2400 && m.projects.contains(queued);++i) Step(game,1);
	assert(!m.projects.contains(queued) && m.buildings.back().Ready() && m.buildings.back().point==m.map.yard.Surface(later) && !idle.order.clearing);
}

// Green's southwest 3x3 footprint beside the long salvage toy. The first
// barracks and garage are already operating on the north edge.
static void Factories(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	auto& truck = *m.roster[3].tank;
	truck.haul.automatic = false;
	army.Site(Facility::HQ).level = 3;
	army.plastik = 2000;
	const Vec3 point{-10,0,150}, start{-14,0,118};
	m.Construct(0,Structure::Garage,{-14,0,106},2);
	m.Construct(0,Structure::Barracks,{14,0,106},2);
	m.RefreshRoutes();
	auto& first = army.Site(Facility::Barracks);
	m.Deploy(0,{VehicleKind::Bulldozer},start,start);
	game.SelectGroup(7);
	assert(m.Build(0,point,Structure::Barracks,true,{},2));
	assert(!m.CanBuild(0,{-10,0,154},Structure::Barracks));
	for (auto& toy : m.map.yard.resources)
		if (toy.point.x==-14 && toy.point.z==160)
		{
			truck.haul.source = 1+int(&toy-m.map.yard.resources.data());
			toy.remaining = 1;
			m.Collect(truck);
		}
	assert(m.CanBuild(0,{-10,0,154},Structure::Barracks));
	game.strategy.center = {-6,0,132};
	game.strategy.zoom = game.strategy.targetZoom = 76;
	game.strategy.Clamp();
	game.ChooseBuild(Structure::Barracks);
	game.rotation = 2;
	game.mouse = game.Project(point);
	game.Draw();
	ClickAt(game,point);
	assert(m.roster[4].work && army.plastik==2000-Cost(Structure::Barracks));
	assert(!m.CanBuild(0,point,Structure::Barracks));
	assert(m.CanBuild(0,{2,0,118},Structure::Barracks));
	for (int i=0;i<1500 && !m.projects.empty();++i) Step(game,1);
	assert(!m.roster[4].work && first.built);
	ClickAt(game,point);
	const auto* second = game.factories.at(0);
	assert(second && second!=&first && second->type==Facility::Barracks && second->point==point);
	const auto oldRally = first.rally;
	ClickAt(game,{-32,0,136},SDL_BUTTON_RIGHT);
	assert(first.rally==oldRally && second->rally!=oldRally);
	game.Train({});
	ClickAt(game,first.point);
	assert(game.factories.front()==&first);
	game.Train({});
	assert(first.queue.size()==1 && second->queue.size()==1);
	FastProduce(m,0,11);
	assert(m.roster[5].order.goal==oldRally && m.roster[6].order.goal==second->rally);

	ClickAt(game,point);
	game.Train(game.TrainingOption(3));
	assert(second->Upgrading() && !first.Upgrading());
	FastProduce(m,0,40);
	assert(second->Upgraded() && !first.Upgraded() && game.ActionCount()==int(Rank::Sarge));
	game.Train({.rank=Rank::Bazooka});
	game.Draw();
	const int id = int(first.building);
	game.Submit({Action::Train,-1,id});
	game.Submit({Action::Train,-1,int(army.Site(Facility::Garage).building)});
	game.Submit({Action::Cancel,-1,int(second->building)});
	assert(first.queue.size()==1 && second->queue.size()==1 && army.Site(Facility::Garage).queue.empty());
	const int funds = army.plastik;
	m.DamageBuilding(first.building,999);
	assert(army.plastik==funds+Spec(Rank::Grunt).price && second->queue.size()==1);
	assert(&army.Site(Facility::Barracks)==second);
	m.Construct(0,Structure::Barracks,{14,0,106});
	game.Submit({Action::Train,-1,id}); // Late command for the destroyed building.
	assert(first.built && first.queue.empty() && !first.Upgraded() && second->Upgraded());
	FastProduce(m,0,40);
	assert(m.roster[7].soldier->rank==Rank::Bazooka && m.roster[7].order.goal==second->rally);

	// Extra vehicle factories receive the right cards and separate queues.
	for (auto type : {Structure::Garage,Structure::Airfield})
	{
		auto& original = army.Site(SiteType(type));
		if (!original.built) m.Construct(0,type,{34,0,132});
		m.Construct(0,type,type==Structure::Garage ? Vec3{-32,0,108} : Vec3{-36,0,144});
		auto& extra = army.sites.back();
		game.factories = {&extra};
		const auto order = game.TrainingOption(type==Structure::Airfield ? 1 : 0);
		assert(order.Site()==extra.type && order.vehicle);
		game.Train(order);
		assert(extra.queue.size()==1 && original.queue.empty());
		game.Submit({Action::Cancel,order.Code(),int(extra.building)});
		assert(extra.queue.empty());
	}
}

static void FactoryGroups(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	army.plastik = 4000;
	army.Site(Facility::HQ).level = 2;
	m.roster[3].tank->haul.automatic = false;
	game.strategy.center = {0,0,118};
	game.strategy.zoom = game.strategy.targetZoom = 91;
	game.strategy.Clamp();
	m.Construct(0,Structure::Garage,{-58,0,116});
	army.Site(Facility::Garage).level = 2;
	const Vec3 bases[]{{-22,0,106},{-2,0,106},{18,0,106},{-32,0,128},{32,0,128}};
	for (int i=0;i<5;++i) m.Construct(0,i<3 ? Structure::Barracks : Structure::Airfield,bases[i]);
	m.RefreshRoutes();
	const auto& hq = army.Site(Facility::HQ);
	const auto hqRally = hq.rally;
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	auto press = [&](simplegl::Vec2 at, Uint8 button, bool down) {
		SDL_Event e{};
		e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
		e.button.button = button;
		e.button.x = at.x*float(w)/game.Width();
		e.button.y = at.y*float(h)/640;
		game.MissionEvent(e);
	};
	auto card = [&](int i,Uint8 button=SDL_BUTTON_LEFT) {
		const auto b = ProductionMenu(game.factories).Box(i,game.Width());
		const simplegl::Vec2 p{b.x+b.width/2,b.y+b.height/2};
		press(p,button,true);
		press(p,button,false);
	};
	ClickAt(game,bases[0]);
	SDL_SetModState(SDL_KMOD_LSHIFT);
	for (int i=1;i<5;++i) ClickAt(game,bases[i]);
	assert(game.factories.size()==5 && game.ActionCount()==6);
	ClickAt(game,bases[3]);
	assert(game.factories.size()==4);
	ClickAt(game,bases[3]);
	SDL_SetModState(SDL_KMOD_NONE);
	assert(game.factories.size()==5);
	ClickAt(game,{0,0,86},SDL_BUTTON_RIGHT);
	for (const auto* site : game.factories) assert(site->rally==Vec3(0,0,86));
	assert(hq.rally==hqRally);
	// A single click spends once. Three rapid orders fill three idle lines.
	for (int i=0;i<3;++i) card(0);
	for (const auto* site : game.factories)
		assert(site->queue.size()==unsigned(site->type==Facility::Barracks));
	SDL_SetModState(SDL_KMOD_LSHIFT);
	card(4);
	SDL_SetModState(SDL_KMOD_NONE);
	assert(army.plastik==4000-3*Spec(Rank::Grunt).price-2*fleet[unsigned(VehicleKind::Huey)].price);
	auto summary = ProductionMenu(game.factories);
	assert(summary.active==5 && summary.queued==5 && summary.cards[4].queued==2);
	game.mouse = {0,0};
	game.Draw();
	FastProduce(m,0,5);
	card(0);
	card(0,SDL_BUTTON_RIGHT);
	for (const auto* site : game.factories)
		if (site->type==Facility::Barracks) assert(site->queue.size()==1 && site->production==5);
	card(3);
	FastProduce(m,0,20);
	FastProduce(m,0,40);
	assert(game.ActionCount()==int(Rank::Sarge)+3);
	card(3);
	assert(ProductionMenu(game.factories).cards[3].eligible==1);
	assert(ProductionMenu(game.factories).cards[3].queued==1);
	card(int(Rank::Sarge)+2);
	card(int(Rank::Sarge));
	game.Draw();

	// Ctrl-drag targets production even across units. A regular drag
	// still selects the soldiers inside this same screen rectangle.
	auto box = [&] {
		press(game.Project({-40,0,98}),SDL_BUTTON_LEFT,true);
		press(game.Project({40,0,132}),SDL_BUTTON_LEFT,false);
	};
	box();
	assert(game.factories.empty() && m.roster[1].selected);
	SDL_SetModState(SDL_KMOD_LCTRL);
	box();
	SDL_SetModState(SDL_KMOD_NONE);
	assert(game.factories.size()==5 && !m.roster[1].selected);
	const auto p = game.minimap.Plot({0,0,84});
	press(p,SDL_BUTTON_RIGHT,true);
	press(p,SDL_BUTTON_RIGHT,false);
	for (const auto* site : game.factories) assert(site->rally==Vec3(0,0,84));
	assert(hq.rally==hqRally);
	m.DamageBuilding(game.factories.back()->building,999);
	Step(game,1);
	assert(game.factories.size()==4);

	// A group can span multiple 64-ID records. Never target the slot
	// of a previously destroyed factory or another team's building.
	for (int i=0;i<66;++i)
		m.Construct(0,Structure::Wall,{-146.f+4.f*float(i),0,174});
	m.Construct(0,Structure::Garage,{52,0,116});
	m.Construct(0,Structure::Airfield,{32,0,128});
	m.RefreshRoutes();
	assert(game.factories.size()==4);
	for (const auto& line : army.sites)
		if (line.type==Facility::Garage && line.built) game.factories.push_back(&line);
	game.factories.push_back(&hq);
	assert(game.ActionCount()==ProductionMenu::capacity);
	game.FactoryOrder(Action::Rally,0,{0,0,86});
	for (const auto* site : game.factories) assert(site->rally==Vec3(0,0,86));
	game.mouse = {0,0};
	game.Draw();

	// A batch with only enough plastik for one grunt must charge once.
	army.plastik = Spec(Rank::Grunt).price;
	const auto before = ProductionMenu(game.factories).cards[0].queued;
	game.Train({},true);
	assert(!army.plastik && ProductionMenu(game.factories).cards[0].queued==before+1);
	game.FactoryOrder(Action::Cancel,-1);
	assert(army.plastik==Spec(Rank::Grunt).price);

	Vec3 center{};
	for (const auto* site : game.factories) center = center+site->point;
	center = center*(1.f/float(game.factories.size()));
	game.FocusSelection();
	assert(std::hypot(game.strategy.center.x-center.x,game.strategy.center.z-center.z)<.01f);
}

static void Exits(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	army.plastik = 5000;
	m.roster[3].tank->haul.automatic = false;
	const Vec3 center{-10,0,110};
	m.Construct(0,Structure::Barracks,center);
	auto& site = army.Site(Facility::Barracks);
	// Enclose the whole barracks, including the diagonal corners.
	const auto start = m.buildings.size();
	for (int x=-2;x<=2;++x) for (int z=-2;z<=2;++z)
		if (std::max(std::abs(x),std::abs(z))==2)
			m.Construct(0,Structure::Wall,center+Vec3{4.f*float(x),0,4.f*float(z)});
	m.RefreshRoutes();
	for (int i=0;i<9;++i) assert(m.Recruit(0));
	const int paid = army.plastik;
	FastProduce(m,0,11);
	assert(site.queue.size()==9 && site.production>0 && !m.roster[4].Alive());
	game.factories = {&site};
	game.strategy.center = center;
	game.strategy.zoom = game.strategy.targetZoom = 55;
	game.strategy.Clamp();
	game.Draw();
	// Open only one side. Production should resume there with no extra cost.
	for (auto i=start;i<m.buildings.size();++i)
		if (m.buildings[i].point.x==center.x-8) m.DamageBuilding(i,999);
	FastProduce(m,0,2);
	assert(army.plastik==paid && site.queue.size()==8);
	assert(m.roster[4].Alive() && m.roster[4].Position().x<=center.x-8);
	assert(m.roster[4].order.goal==site.rally);
	game.Draw();

	// A vehicle also waits behind sealed walls. Open only the rear
	// and verify that the tank leaves without a second charge.
	const Vec3 garage{34,0,110};
	m.Construct(0,Structure::Garage,garage);
	auto& shop = army.Site(Facility::Garage);
	const auto wall = m.buildings.size();
	for (int x=-2;x<=2;++x) for (int z=-2;z<=2;++z)
		if (std::max(std::abs(x),std::abs(z))==2)
			m.Construct(0,Structure::Wall,garage+Vec3{4.f*float(x),0,4.f*float(z)});
	m.RefreshRoutes();
	assert(m.Purchase(0,VehicleKind::Tank,{34,0,84}));
	const int balance = army.plastik;
	FastProduce(m,0,50);
	assert(shop.queue.size()==1 && army.plastik==balance && m.map.tanks.size()==4);
	for (auto i=wall;i<m.buildings.size();++i)
		if (m.buildings[i].point.z==garage.z+8) m.DamageBuilding(i,999);
	FastProduce(m,0,2);
	assert(shop.queue.empty() && m.map.tanks.size()==5 && army.plastik==balance);
	assert(m.map.tanks.back().actor->patrol.position.z>garage.z);

	// A new building may also occupy Sarge's original return point.
	auto& sarge = m.roster[0];
	const auto spawn = sarge.soldier->spawn;
	auto& animation = sarge.soldier->animation;
	const auto phase = animation.phase_offset;
	animation.current = Motion::Running;
	animation.aiming = true;
	animation.replyAt = 0;
	sarge.soldier->Kill();
	Step(game,1);
	m.Construct(0,Structure::Depot,spawn);
	m.RefreshRoutes();
	army.sargeWait = .01f;
	Step(game,1);
	assert(sarge.Alive() && sarge.Position()!=spawn);
	assert(animation.current==Motion::Standing && !animation.aiming && animation.replyAt<0);
	assert(animation.phase_offset==phase && animation.changed>0);
	assert(!m.map.navigation.blocked[unsigned(m.map.navigation.Index(sarge.Position()))]);

	// One drag can reserve a continuous 20-cell wall.
	m.Deploy(0,{VehicleKind::Bulldozer},{-30,0,76},{-30,0,76});
	game.SelectGroup(7);
	game.wallStart = Vec3{-38,0,90};
	const auto line = game.WallPlan({38,0,90});
	assert(line.sections==20);
	assert(m.Build(0,line.point,line.type,false,{},line.turns,line.sections));
	assert((Command{Action::Wall,20,0}.Valid()));
	assert((!Command{Action::Wall,10000,0}.Valid()));
}

static void Foundations(Game& game)
{
	auto& m = game.mission;
	auto& force = m.armies[0];
	const Vec3 start{-16,0,90}, site{-14,0,106};
	m.Deploy(0,{VehicleKind::Bulldozer},start,start);
	game.SelectGroup(7);
	auto& worker = m.roster[4];
	auto work = [&](int ticks) {
		worker.tank->patrol.position = worker.order.goal;
		while (ticks--) m.Work();
	};
	Plastik balance(m);
	const auto initial = m.buildings.size();
	const int depots = force.depotsBuilt;
	assert(m.Build(0,site,Structure::Depot));
	const int id = worker.work;
	const auto& job = m.projects.at(id);
	assert(!job.Health() && m.buildings.size()==initial);
	work(int(job.SetupTicks())-1);
	assert(!job.progress && job.building<0 && worker.work==id);
	work(1);
	assert(!worker.work);
	const auto index = unsigned(job.building);
	const auto body = m.buildings[index].body;
	const auto at = job.point;
	auto shoot = [&](Team team,Weapon gun) {
		// Cross the very top of the finished hitbox, well above the stain.
		Shot shot{at+Vec3{8,12.9f,0},{-1,0,0},team,false,gun};
		const auto blender = m.buildings[index].DepotParts()[0];
		assert(std::abs(shot.AimPoint(m).x-blender.center.x-blender.half.x)<.01f);
		game.shot_effects.Add(shot);
		for (int i=0;i<12;++i) game.shot_effects.Update(m,1.f/60);
	};
	assert(job.Health()==1 && !m.buildings[index].Ready() && force.depotsBuilt==depots);
	assert(m.tracks.blocked[unsigned(m.tracks.Index(at))]);
	shoot(Team::Green,Weapon::Rifle);
	assert(job.Health()==1);
	work(job.Duration()/2-1);
	assert(job.Fraction()==.5f && job.Health()==18 && m.buildings[index].health==18);
	game.strategy.center = at;
	game.strategy.zoom = game.strategy.targetZoom = 35;
	game.strategy.Clamp();
	// An explicit attack order must work on the same target index as a
	// finished building, even while it is only partially visible.
	auto& enemy = m.roster[Mission::teamSize+1];
	enemy.soldier->character.respawn(at+Vec3{12,0,0});
	m.UpdateVision();
	game.Formation(1,{Action::Move,-1,int(index),2,at.x,at.z});
	m.Act(Mission::teamSize+1);
	assert(enemy.order.structure==int(index) && !m.map.shots.empty());
	enemy.soldier->character.respawn(enemy.soldier->spawn);
	game.selectedProject = id;
	m.noticeTime = 0;
	game.Draw();
	shoot(Team::Tan,Weapon::Rifle);
	assert(job.Health()==17 && job.progress==job.Required()/2-job.Duration());
	game.Submit({Action::Hold});
	m.Strike(Team::Blue,{},at+Vec3{3,1,0},24,4);
	assert(!worker.work && job.Health()==11 && m.buildings[index].health==11);
	balance.Check(m);
	assert(job.missing==97 && balance.clumps==97 && force.plastik==1500);
	game.Draw();
	game.selectedProject = 0;
	assert(!m.Assign(0,id,1ULL<<4));
	// Seven lost HP cost exactly 350 extra construction ticks at this depot.
	work(1249);
	assert(!worker.work && !m.buildings[index].Ready());
	work(1);
	assert(!worker.work && m.buildings[index].Ready() && m.buildings[index].body==body);
	assert(m.buildings[index].health==36 && force.depotsBuilt==depots+1);
	balance.Check(m);
	assert(force.plastik==1403);

	// Destruction frees the target, skips the lost job and retains the paid queue.
	const Vec3 tower{12,0,108};
	assert(m.Build(0,tower,Structure::Tower));
	const int lost = worker.work;
	assert(m.Build(0,{-4,0,116},Structure::Clinic,false,{},0,1,true));
	const int next = worker.buildQueue.front(), funds = force.plastik;
	work(int(m.projects.at(lost).SetupTicks())+11);
	const auto gun = unsigned(m.projects.at(lost).building);
	assert(!m.TakeDefense(m.Local(),gun));
	const auto roof = m.buildings[gun].point+Vec3{0,9,0};
	std::optional<std::size_t> hit;
	assert(m.map.physics.cast_ray(roof+Vec3{6,0,0},{-7,0,0},&hit) && hit==m.buildings[gun].body);
	m.Strike(Team::Tan,hit,roof,24,0);
	assert(!m.projects.contains(lost) && worker.work==next && worker.buildQueue.empty());
	assert(!m.buildings[gun].health && force.plastik==funds && m.map.remains.empty());
	assert(!m.map.physics.cast_ray(roof+Vec3{6,0,0},{-7,0,0}));
	assert(!m.tracks.blocked[unsigned(m.tracks.Index(tower))]);
	work(int(m.projects.at(next).SetupTicks())+14);
	const auto clinic = unsigned(m.projects.at(next).building);
	game.Submit({Action::CancelSite,next});
	assert(!m.buildings[clinic].health && !worker.work && force.plastik==funds+Cost(Structure::Clinic));

	// A fallen wall section leaves a gap without cancelling the line.
	assert(m.Build(0,{6,0,106},Structure::Wall,false,{},0,2));
	const int line = worker.work;
	const auto following = m.projects.at(line).Section(game.map,1);
	const auto section = m.nextProject;
	work(int(m.projects.at(line).SetupTicks()));
	const auto segment = unsigned(m.projects.at(section).building);
	worker.LeaveWork();
	work(89);
	assert(m.buildings[segment].health==16);
	m.DamageBuilding(segment,16);
	assert(!m.buildings[segment].health && m.projects.at(line).sections==1);
	assert(!m.projects.at(line).progress && m.Assign(0,line,1ULL<<4));
	work(int(m.projects.at(line).SetupTicks())+179);
	assert(!worker.work && m.buildings.back().Ready() && m.buildings.back().point==following);

	balance.Check(m);
}

// A map uploads only the reusable meshes its deposits actually reference.
static void CheckPickups(const Yard& yard, int expected)
{
	int count = 0;
	for (unsigned i=0;i<yard.resourceModels.size();++i)
	{
		const auto same = [i](const Resource& r) { return r.model==i; };
		const bool used = std::ranges::any_of(yard.resources,same) || std::ranges::any_of(yard.decorations,same);
		assert(bool(yard.resourceModels[i].mesh)==used);
		count += used;
	}
	assert(count==expected);
}

static void Conservation(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	auto& map = m.map;
	Plastik totals(m);
	totals.Print(0);
	// All four map layers must survive import. Only the 19 solid scenery
	// markers should block the yard after the pickups have been cleared.
	assert(map.yard.ground && map.yard.props && map.yard.scenery.size()==19);
	CheckPickups(map.yard,8);
	assert(map.yard.resources.size()==20 && totals.sources==42000 && totals.banks==8000);
	assert(totals.Energy()==19200 && totals.energySources==15200 && totals.energyBanks==4000);
	assert(totals.buildings==3600 && totals.infantry==400 && totals.vehicles==600 && totals.Total()==54600);
	const auto step = [&](int count) {
		while (count--)
		{
			game.MissionStep(1.f/60);
			totals.Check(m);
		}
	};
	for (auto& body : map.tanks) body.actor->haul.automatic = false;

	// Alternate a human and a computer-controlled Sarge. Count the ragdoll
	// and let it expire, so a free respawn cannot become a source of income.
	for (int life=0;life<4;++life)
	{
		if (life%2) m.Take(m.Local(),0);
		m.roster[0].Actor().Kill();
		step(1);
		assert(army.sargeWait>0 && map.remains.size()==1 && !map.remains.front().worth);
		step(1810);
		assert(m.roster[0].Alive() && map.remains.empty() && map.deposits.empty());
	}

	// Pay for both dozers through production. Pin them at their assigned
	// work positions to isolate construction from steering and combat.
	for (unsigned i=0;i<2;++i)
	{
		auto& hq = army.Site(Facility::HQ);
		army.Enqueue(hq,{VehicleKind::Bulldozer});
		totals.Check(m);
		FastProduce(m,0,60);
		totals.Check(m);
		assert(m.roster[4+i].tank);
		m.roster[4+i].tank->patrol.position = {-16,0,90};
	}
	// Leave exactly two depot prices for the repeated repair cycle.
	army.plastik -= 100;
	m.armies[1].plastik += 100;
	constexpr auto crew = 3ULL<<4;
	assert(m.Build(0,{-14,0,106},Structure::Depot,false,crew));
	const int id = m.roster[4].work;
	auto& job = m.projects.at(id);
	auto work = [&] {
		for (auto i : {4,5})
		{
			auto& u = m.roster[i];
			u.tank->patrol.position = u.tank->patrol.target = u.order.goal;
		}
		m.Work();
		map.StepClumps();
		totals.Check(m);
	};
	for (int i=0;i<int(job.SetupTicks())-1+job.Duration()/2;++i) work();
	assert(!m.roster[4].work && !m.roster[5].work && job.Health()==18 && army.plastik==1000);
	const auto site = unsigned(job.building);
	for (int hit=1;hit<=72;++hit)
	{
		m.DamageBuilding(site,1);
		totals.Check(m);
		assert(totals.clumps==hit*Cost(Structure::Depot)/job.MaxHealth());
		for (int i=0;i<50 && job.progress<job.Required()/2;++i) work();
		assert(job.progress>=job.Required()/2);
		assert(!job.missing && army.plastik==1000-totals.clumps);
	}
	assert(!army.plastik && totals.clumps==1000);
	m.DamageBuilding(site,3);
	const int paused = job.progress;
	for (int i=0;i<60;++i) work();
	assert(job.blocker==Construction::Blocker::Funds && paused==job.progress && job.missing==41);
	m.roster[4].LeaveWork();
	m.roster[5].LeaveWork();
	m.Work();
	assert(!job.assigned && job.missing==41);
	totals.Check(m);

	for (int i=0;i<100 && !map.clumps.empty();++i) map.StepClumps();
	totals.Check(m);
	assert(map.clumps.empty() && !map.deposits.empty() && totals.clumps==1041);

	// A real delivery unblocks the foundation with no crew. Cancel after
	// a fresh hit and refund only the material still in the structure.
	auto& truck = *m.roster[3].tank;
	const auto pile = map.deposits.front();
	truck.patrol.position = truck.patrol.target = pile.origin;
	m.Dispatch(0,8,pile.scrapId,-1);
	for (int i=0;i<3000 && !army.trips;++i) step(1);
	assert(army.plastik==150 && job.missing==41);
	assert(!m.Assign(0,id,crew));
	for (int i=0;i<41;++i) work();
	assert(!job.missing && army.plastik==109);
	m.DamageBuilding(site,3);
	assert(job.Value()==458);
	m.EndProject(id,Mission::ProjectEnd::Cancelled);
	totals.Check(m);
	assert(army.plastik==567 && !m.buildings[site].health);

	// Eliminate a rival with cargo, a paid passenger, a planted mine,
	// a partially built project and money reserved in production.
	auto& rival = m.armies[1];
	const Vec3 yard{0,0,-90};
	const auto deploy = [&](VehicleKind kind) {
		const Recruitment card{kind};
		rival.plastik -= card.Cost();
		rival.energy -= card.Energy();
		rival.spentEnergy += card.Energy();
		m.Deploy(1,card,yard,yard);
		totals.Check(m);
	};
	deploy(VehicleKind::Jeep);
	auto& jeep = m.roster[Mission::teamSize+4];
	m.SetCrew(m.roster[Mission::teamSize+1],jeep.tank);
	assert(m.Plant(jeep));
	deploy(VehicleKind::Bulldozer);
	assert(m.Build(1,{14,0,-106},Structure::Depot,false,1ULL<<5));
	auto& dozer = m.roster[Mission::teamSize+5];
	dozer.tank->patrol.position = dozer.order.goal;
	const int rivalJob = dozer.work;
	for (int i=0;i<120;++i) m.Work();
	assert(!dozer.work);
	m.DamageBuilding(unsigned(m.projects.at(rivalJob).building),3);
	auto& hq = rival.Site(Facility::HQ);
	rival.Enqueue(hq,{VehicleKind::Truck});
	auto& load = m.roster[Mission::teamSize+3].tank->cargo;
	load = 37;
	map.yard.resources.front().remaining -= load;
	totals.Check(m);
	m.DamageBuilding(hq.building,999);
	step(Remains::freeze);
	assert(rival.eliminated && !rival.plastik && m.mines.empty() && !totals.debris);
	totals.Print(m.ticks);
}

static void FlyingPlastik(Game& game)
{
	auto& m = game.mission;
	auto& map = m.map;
	Plastik totals(m);
	const auto depot = std::ranges::find_if(m.buildings,[](const Building& b) {
		return b.type==Structure::Depot && b.side==0;
	});
	const auto hit = depot->point+Vec3{2,1,0};
	m.Strike(Team::Green,depot->body,hit,9,0);
	assert(map.clumps.empty());
	m.Strike(Team::Tan,depot->body,hit,9,0);
	totals.Check(m);
	assert(depot->Salvage()==375 && totals.clumps==125 && map.clumps.size()==3 && map.deposits.empty());
	assert(map.clumps.front().position==hit && map.clumps[0].velocity!=map.clumps[1].velocity);
	map.StepClumps();
	assert(map.clumps.front().position.y>hit.y && map.deposits.empty());

	// Destroy the source in flight. Only the remaining 375 can enter its wreck.
	m.DamageBuilding(std::size_t(depot-m.buildings.begin()),999);
	assert(map.remains.back().worth==375);
	bool rebound = false;
	for (int tick=0;tick<Remains::freeze;++tick)
	{
		map.Step(m.pilots);
		totals.Check(m);
		for (const auto& chip : map.clumps)
			if (chip.bounced && chip.position.y>chip.previous.y) rebound = true;
	}
	assert(rebound && map.clumps.empty() && totals.clumps==500 && totals.debris==0);

	// Integer rounding carries across hits on the same building.
	auto& hq = m.armies[1].Site(Facility::HQ);
	m.DamageBuilding(hq.building,1);
	assert(map.clumps.size()==1 && map.clumps.front().worth==2);
	m.DamageBuilding(hq.building,1);
	totals.Check(m);
	assert(totals.clumps==505);
	for (int i=0;i<100;++i) map.StepClumps();
	totals.Check(m);
	assert(map.clumps.empty() && totals.clumps==505);

	// A barrage can exceed the visual budget. Overflow must settle
	// immediately and no material may reappear during elimination.
	for (int i=0;i<140;++i) m.DamageBuilding(hq.building,1);
	assert(map.clumps.size()==128);
	totals.Check(m);
	m.DamageBuilding(hq.building,100);
	Step(game,Remains::freeze);
	totals.Check(m);
	assert(map.clumps.empty() && m.armies[1].eliminated);
}

static void Salvage(Game& game)
{
	auto& m = game.mission;
	auto& map = m.map;
	auto& truck = *m.roster[3].tank;
	auto& army = m.armies[0];
	for (auto& vehicle : map.tanks) vehicle.actor->haul.automatic = false;
	for (int i=0;i<20;++i)
		map.Fall({-9,0,116},.12f*float(i),Motion::Standing,Team(i%4),{},Rank(i%unsigned(Rank::Sarge)),12);
	Step(game,Remains::freeze-1);
	assert(map.remains.size()==20 && map.deposits.empty());
	Step(game,1);
	assert(map.remains.empty() && map.deposits.size()==1 && map.deposits[0].worth==240);
	const auto pile = map.deposits[0];
	map.Shatter(pile.origin,Team::Tan,Structure::Barracks,0,Cost(Structure::Barracks));
	Step(game,Remains::freeze-2);
	game.SelectGroup(8);
	game.OrderAt(pile.origin);
	assert(truck.haul.assigned==pile.scrapId);
	Step(game,2);
	assert(map.remains.empty() && map.deposits.size()==1 && map.deposits[0].worth==540);
	assert(truck.haul.assigned==pile.scrapId && map.deposits[0].scrapId==pile.scrapId);
	for (int i=0;i<60*160 && army.delivered<540;++i) Step(game,1);
	assert(map.deposits.empty() && army.delivered==540 && army.plastik==2540 && army.recycled==540);
}

static void Gnomes(Game& game)
{
	auto& m = game.mission;
	auto& map = m.map;
	Plastik ledger(m);
	assert(ledger.Total()==54600 && map.yard.resources.size()==20 && map.yard.decorations.size()==4);
	const auto hit = [&](const Resource& site, float x, float y) {
		const Vec3 right{std::cos(site.heading),0,-std::sin(site.heading)};
		const Vec3 back{-right.z,0,right.x};
		const auto from = site.point+right*x+Vec3{0,y,0}+back*6;
		std::optional<std::size_t> body;
		(void)map.physics.cast_ray(from,back*-12,&body);
		return body==site.body;
	};
	// The original gnomes remain solid scenery. The four watches on
	// the hill are the harvestable pickups reachable through its ramps.
	for (const auto& site : map.yard.decorations)
	{
		assert(!site.remaining && map.navigation.Blocked(unsigned(map.navigation.Index(site.point))));
		assert(hit(site,0,.6f) && hit(site,3.8f,6) && hit(site,0,15.4f));
		assert(!hit(site,3,14) && !hit(site,3,3) && !hit(site,0,16.5f));
		game.strategy.center = site.shape.center;
		game.strategy.zoom = game.strategy.targetZoom = 45;
		game.strategy.Orbit(.9f,-.3f);
		Spotter scout(m,0,site.point+Vec3{12,0,0});
		assert(!game.PickStock(game.Project(site.shape.center)));
	}
	const int targets[]{20,19,17,18};
	for (unsigned side=0;side<4;++side)
	{
		const int id = targets[side];
		const auto toy = m.Stock(id);
		assert(toy.amount==800 && toy.kind==ResourceKind::Energy);
		Spotter scout(m,side,toy.point+Vec3{12,0,0});
		m.Dispatch(side,1ULL<<3,id,-1);
		assert(m.roster[side*Mission::teamSize+3].tank->haul.assigned==id);
	}
	for (int tick=0;tick<800*60;++tick)
	{
		Step(game,1);
		ledger.Check(m);
		if (std::ranges::all_of(targets,[&](int id){ return !m.Stock(id).amount; })) break;
	}
	for (unsigned side=0;side<4;++side)
	{
		const auto& site = map.yard.resources[unsigned(targets[side]-1)];
		assert(!site.remaining && m.armies[side].deliveredEnergy>=200);
		assert(!map.navigation.Blocked(unsigned(map.navigation.Index(site.point))));
	}
	game.Draw();
}

static void OrderLines(Game& game)
{
	auto& m = game.mission;
	auto& driver = m.roster[3];
	const auto& haul = driver.tank->haul;
	game.SelectGroup(8);
	const auto toy = std::ranges::find_if(m.map.yard.resources,[](const auto& site) {
		return site.point.x==-14 && site.point.z==160;
	});
	assert(toy!=m.map.yard.resources.end());
	const auto target = toy->shape.center;
	game.strategy.center = (driver.Position()+target)*.5f;
	game.strategy.Orbit(1.45f,-.18f);
	game.strategy.zoom = game.strategy.targetZoom = 42;
	game.strategy.Clamp();
	ClickAt(game,target,SDL_BUTTON_RIGHT);
	assert(haul.assigned && game.OrderTarget(driver)==target);
	Step(game,20);
	assert(haul.source && game.OrderTarget(driver)==target && driver.order.goal!=target);
	game.Draw();
	for (int i=0;i<900 && !haul.progress;++i) Step(game,1);
	assert(haul.progress && game.OrderTarget(driver)==target);
	game.strategy.Orbit(-.6f,-.2f);
	game.Draw();
	const int stock = toy->remaining;
	Step(game,50*Tank::Haul::ticksPerUnit-haul.progress);
	assert(driver.tank->cargo==50 && toy->remaining==stock-50 && !haul.returning);
	Step(game,100*Tank::Haul::ticksPerUnit+1);
	assert(driver.tank->cargo==150 && toy->remaining==stock-150);
	assert(haul.returning && haul.stop>=0);
	assert(game.OrderTarget(driver)==m.buildings[unsigned(haul.stop)].point);
	game.OrderAt({10,0,104});
	assert(!haul.automatic && game.OrderTarget(driver)==driver.order.goal);
}

// Start from the unmodified home roster. All purchases, including those
// ultimately destroyed or cancelled, must balance both resources.
static void Melt(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	army.Site(Facility::HQ).level = 2;
	for (auto& body : m.map.tanks) body.actor->haul.automatic = false;
	Plastik ledger(m);
	assert(!m.MeltBuilding(0,army.Headquarters().building));
	assert(!m.MeltBuilding(1,0) && !m.MeltBuilding(0,m.buildings.size()));
	m.buildings[0].passage.slot = 3;
	assert(!m.MeltBuilding(0,0));
	m.buildings[0].passage = {};
	game.factories = {&army.Headquarters()};
	assert(!game.SelectedMelt());
	auto& builder = TrainBuilder(game);
	builder.autoRepair = false;
	const Vec3 point{-14,0,106};
	assert(m.Build(0,point,Structure::Radar));
	for (int i=0;i<2500 && !m.projects.empty();++i)
	{
		Step(game,1);
		if (!m.projects.empty() && m.projects.begin()->second.building>=0)
			assert(!m.MeltBuilding(0,unsigned(m.projects.begin()->second.building)));
		ledger.Check(m);
	}
	const auto radar = m.buildings.size()-1;
	const auto& b = m.buildings[radar];
	assert(b.Ready() && b.installedEnergy==150 && army.spentEnergy==150);
	m.DamageBuilding(radar,b.MaxHealth()/2);
	const auto budget = army.plastik;
	assert(!m.MeltBuilding(2,radar));
	game.selectedBuilding = radar;
	const auto offer = game.SelectedMelt();
	assert(offer && offer->plastik==50 && offer->energy==37);
	game.Draw();
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	const auto box = game.MeltButton();
	SDL_Event request{};
	request.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
	request.button.button = SDL_BUTTON_LEFT;
	request.button.x = (box.x+box.width/2)*float(w)/game.Width();
	request.button.y = (box.y+box.height/2)*float(h)/640;
	request.button.clicks = 1;
	game.MissionEvent(request);
	assert(b.Ready());
	request.button.clicks = 2;
	game.MissionEvent(request);
	assert(!b.Ready() && !game.selectedBuilding && !m.MeltBuilding(0,radar));
	assert(army.plastik==budget+50 && army.energy==887 && army.spentEnergy==113);
	assert(m.map.remains.empty() && m.map.explosions.empty());
	ledger.Check(m);
	Step(game,Building::meltDuration/2);
	assert(m.ticks<b.meltUntil);
	game.Draw();
	Step(game,Building::meltDuration);
	ledger.Check(m);

	// The factory pays half the intact shell and finished upgrade. The
	// unshipped tank is still an order and gets a full two-currency refund.
	m.Construct(0,Structure::Garage,{38,0,90});
	army.plastik -= Cost(Structure::Garage);
	auto& site = army.Site(Facility::Garage);
	army.Site(Facility::HQ).level = 3;
	army.plastik -= Recruitment::HQ(3).Cost();
	assert(m.Train(0,site,{.upgrade=true,.upgradeSite=Facility::Garage}));
	m.Deliver(0,site,40);
	assert(m.Train(0,site,{VehicleKind::Tank}));
	game.factories = {&site,&army.Headquarters()};
	assert(!game.SelectedMelt());
	game.factories = {&site};
	const int before = army.plastik;
	const auto id = site.building;
	assert(game.SelectedMelt()->plastik==400);
	ledger.Check(m);
	SDL_Event key{};
	key.type = SDL_EVENT_KEY_DOWN;
	key.key.scancode = SDL_SCANCODE_DELETE;
	key.key.mod = SDL_KMOD_SHIFT;
	game.MissionEvent(key);
	assert(!site.built && !army.SuperGarage() && army.plastik==before+600 && army.energy==887);
	assert(!m.MeltBuilding(0,id));
	Step(game,10);
	game.Draw();
	ledger.Check(m);
}

static void Progression(Game& game)
{
	auto& m = game.mission;
	for (auto& body : game.map.tanks) body.actor->haul.automatic = false;
	auto& army = m.armies[0];
	auto& hq = army.Site(Facility::HQ);
	const auto hq2 = Recruitment::HQ(2), hq3 = Recruitment::HQ(3);
	const Recruitment school{.upgrade=true}, motor{.upgrade=true,.upgradeSite=Facility::Garage};
	const Recruitment mortar{.rank=Rank::Mortar}, tank{VehicleKind::Tank}, heli{VehicleKind::Huey};
	const int slots = army.FreeSlots();
	// Only an active factory has a clickable label. The model itself
	// must remain selectable at every upgrade level and camera angle.
	const auto inspect = [&](const ProductionSite& site) {
		const auto saved = game.strategy;
		game.factories = {&site};
		game.strategy.center = site.point;
		game.strategy.zoom = game.strategy.targetZoom = 30;
		const auto& b = m.buildings[site.building];
		const auto& model = m.map.Model(b.type,site.level);
		const float top = std::max(model.platform.max.y,site.Upgraded() ? model.upgradeBounds.max.y : 0.f);
		for (float pitch : {.23f,.64f})
		{
			game.strategy.Orbit(2.5f-game.strategy.yaw,pitch-game.strategy.pitch);
			const auto box = game.BuildingBox(b,&site);
			const auto tag = game.BuildingLabel(box,site.Name());
			assert(box.y<game.Project(site.point+Vec3{0,top,0}).y);
			assert(tag.y+tag.height<=box.y || tag.y>=box.y+box.height);
			game.mouse = {tag.x+tag.width/2,tag.y+tag.height/2};
			assert(game.SelectFactories(false,SDL_KMOD_NONE) && game.Selected(site));
			game.ClearBuildingSelection();
			assert(game.PickSite(game.mouse)!=&site);
			game.mouse = game.Project(site.point);
			assert(game.SelectFactories(false,SDL_KMOD_NONE) && game.Selected(site));
		}
		game.factories.clear();
		game.strategy = saved;
	};
	inspect(hq);
	assert(army.plastik==2000 && army.energy==1000 && army.HQLevel()==1);
	assert(!m.Train(0,hq,hq2) && !m.Train(0,hq,hq3));
	assert(army.Requirement(Structure::Garage) && army.Requirement(Structure::Radar));
	for (const auto& upgrade : {school,motor,hq2,hq3})
		assert(Recruitment::Decode(upgrade.Code()).Code()==upgrade.Code() && upgrade.Seconds()==40);

	// Provide the later stages with a fixed treasury up front.
	army.plastik = 6000;
	Plastik ledger(m);
	const auto build = [&](Structure type, Vec3 at) {
		assert(!army.Requirement(type));
		m.Construct(0,type,at);
		army.plastik -= Cost(type);
		ledger.Check(m);
	};
	build(Structure::Barracks,{-26,0,94});
	auto& barracks = army.Site(Facility::Barracks);
	assert(!m.Train(0,barracks,school) && !m.Train(0,barracks,mortar));
	assert(m.Train(0,hq,hq2) && !m.Train(0,hq,hq2));
	assert(army.plastik==5300 && army.FreeSlots()==slots);
	m.Deliver(0,hq,39);
	assert(!hq.Upgraded() && !m.Train(0,barracks,school));
	assert(army.Cancel(hq,hq2) && army.plastik==5700);
	assert(m.Train(0,hq,hq2));
	m.Deliver(0,hq,40);
	inspect(hq);
	assert(hq.level==2 && !m.Train(0,hq,hq2) && !m.Train(0,hq,hq3));
	assert(!army.Requirement(Structure::Garage) && !army.Requirement(Structure::Turret));
	assert(army.Requirement(Structure::Airfield) && !army.Requirement(Structure::Pillbox));
	assert(m.Train(0,barracks,school) && !m.Train(0,barracks,mortar));
	m.Deliver(0,barracks,40);
	assert(m.Train(0,barracks,mortar) && army.Cancel(barracks,mortar));
	build(Structure::Barracks,{-48,0,98});
	assert(!m.Train(0,army.sites.back(),mortar)); // Upgrade belongs to one facility.
	build(Structure::Garage,{38,0,90});
	auto& garage = army.Site(Facility::Garage);
	assert(!m.Train(0,garage,motor) && !m.Train(0,garage,heli));
	const int price = army.plastik;
	assert(m.Train(0,hq,hq3) && army.plastik==price-600);
	assert(!m.Train(0,garage,motor));
	m.Deliver(0,hq,40);
	inspect(hq);
	assert(hq.level==3 && hq.Investment()==1000 && !army.Requirement(Structure::Airfield));
	assert(!m.Train(0,hq,hq3) && !m.Train(0,hq,hq2));
	assert(m.Train(0,garage,motor) && !m.Train(0,garage,heli));
	m.Deliver(0,garage,40);
	inspect(garage);
	assert(army.SuperGarage() && !m.Train(0,garage,heli));
	assert(!m.Purchase(0,VehicleKind::Huey,garage.rally,true));
	m.RefreshRoutes();
	ledger.Check(m);
	// A fifth tank must be refused even with plenty of PLASTIK. Cancelling
	// returns both balances, including an order already in production.
	const int before = army.plastik;
	for (int i=0;i<4;++i) assert(m.Train(0,garage,tank));
	assert(!m.Train(0,garage,tank) && army.energy==0 && army.plastik==before-800);
	for (int i=0;i<3;++i) assert(army.Cancel(garage,tank));
	m.Deliver(0,garage,12);
	assert(army.Cancel(garage,tank) && army.plastik==before && army.energy==1000);
	assert(m.Train(0,garage,tank));
	m.Deliver(0,garage,50);
	assert(army.energy==750 && army.spentEnergy==250 && army.trained==1);
	ledger.Check(m);
	assert(m.Train(0,garage,tank));
	m.DamageBuilding(garage.building,1000);
	assert(!army.SuperGarage() && army.energy==750 && army.spentEnergy==250);
	ledger.Check(m);
	m.DamageBuilding(hq.building,1000);
	assert(army.eliminated && !army.energy);
	Step(game,1); // Material from eliminated infantry enters the ragdoll pool on the next physics step.
	ledger.Check(m);
	Step(game,Remains::freeze+1);
	ledger.Check(m);
}

static void Radio(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	auto& hq = army.Site(Facility::HQ);
	const Recruitment radio{.rank=Rank::Radio};
	assert(!m.Recruit(0,Rank::Radio));
	hq.level = 2;
	assert(!hq.Offers(radio));
	hq.level = 3;
	assert(hq.Offers(radio) && !hq.Offers({.rank=Rank::Paratrooper}));
	assert(Recruitment::Decode(radio.Code()).rank==Rank::Radio && radio.Cost()==400 && radio.Seconds()==60);
	assert(!(Command{Action::PrepareCall,3,0}).Valid());
	assert(!(Command{Action::LaunchCall,0,int(m.roster.size())}).Valid(m.armies.size()));
	assert((Command{Action::LaunchCall,0,int(m.roster.size())-1}).Valid(m.armies.size()));
	game.factories = {&hq};
	army.plastik = 5000;
	army.energy = 2000;
	Plastik ledger(m);

	const auto click = [&](int count, int index, Uint8 button=SDL_BUTTON_LEFT) {
		int w,h;
		SDL_GetWindowSize(game.window,&w,&h);
		const auto box = ActionBox(count,index,game.Width());
		SDL_Event event{};
		event.button.button = button;
		event.button.x = (box.x+box.width/2)*float(w)/game.Width();
		event.button.y = (box.y+box.height/2)*float(h)/640;
		event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
		game.MissionEvent(event);
		event.type = SDL_EVENT_MOUSE_BUTTON_UP;
		game.MissionEvent(event);
	};
	const auto key = [&](SDL_Scancode code) {
		SDL_Event event{};
		event.type = SDL_EVENT_KEY_DOWN;
		event.key.scancode = code;
		game.MissionEvent(event);
	};
	const auto menu = ProductionMenu(game.factories);
	assert(menu.count==3 && menu.cards[2].order.rank==Rank::Radio);
	click(3,2);
	assert(army.plastik==4600 && hq.queue.size()==1);
	ledger.Check(m);
	FastProduce(m,0,59);
	assert(hq.queue.size()==1);
	FastProduce(m,0,1);
	assert(hq.queue.empty());
	key(SDL_SCANCODE_Z);
	const int id = game.SelectedOperator();
	assert(id>0 && m.Operator(id));
	ledger.Check(m);
	const auto at = m.Ground({0,0,103});
	m.roster[unsigned(id)].Actor().character.respawn(at);
	m.UpdateVision();
	game.strategy.center = at;
	game.strategy.zoom = game.strategy.targetZoom = 60;
	const int slots = army.FreeSlots();
	constexpr auto drop = RadioPower::Paratroopers;
	constexpr auto lens = RadioPower::Magnifier;
	constexpr auto bombs = RadioPower::BombingRun;
	const auto hidden = game.map.Home(2);
	assert(!m.vision[0].Visible(hidden));

	// Never reserve a sixth soldier or double-charge a repeated click.
	army.strength += slots-4;
	assert(m.PrepareCall(id,drop) && army.calls.empty());
	army.strength -= slots-4;
	click(4,0);
	assert(army.FreeSlots()==slots-5 && army.plastik==4100 && army.energy==1800);
	assert(m.PrepareCall(id,lens) && army.calls.size()==1);
	click(4,0,SDL_BUTTON_RIGHT);
	assert(army.calls.empty() && army.FreeSlots()==slots && army.plastik==4600 && army.energy==2000);
	click(4,0);
	ledger.Check(m);
	assert(m.LaunchCall(id,drop,at));
	m.ticks += 45*60;
	assert(m.LaunchCall(id,drop,hidden) && m.LaunchCall(id,lens,at));
	click(4,0);
	assert(game.targetingCall==id);
	game.Draw();
	ClickAt(game,at);
	assert(game.targetingCall==-1 && !army.PendingCall(id) && army.spentEnergy==200);
	const int launched = m.ticks;
	for (int t=1;t<=300;++t)
	{
		++m.ticks;
		m.UpdateCalls(0);
		const int landed = t<180 ? 0 : (t-180)/30+1;
		assert(army.FreeSlots()==slots-5);
		assert(std::ranges::count_if(m.roster,[](const auto& u) {
			return u.Alive() && u.Actor().rank==Rank::Paratrooper;
		})==landed);
		if (t==155) game.Draw();
		ledger.Check(m);
	}
	assert(army.calls.empty() && m.ticks==launched+300);

	// Aiming on foot uses the same validation and material reservations.
	m.Take(m.Local(),id);
	game.SyncControl();
	assert(m.Local().controlled==id && m.Local().rank==Rank::Radio);
	key(SDL_SCANCODE_2);
	assert(army.PendingCall(id)->power==lens);
	key(SDL_SCANCODE_0);
	assert(army.calls.empty());
	key(SDL_SCANCODE_2);
	m.ticks += 60*60;
	m.Local().pitch = -.23f;
	game.Fire(m.Local(),false);
	assert(!army.PendingCall(id) && army.spentEnergy==500);
	const auto focus = army.calls.front().target;
	assert(GroundDistance(focus,at)>2 && GroundDistance(focus,at)<15);
	game.Draw();
	m.Release(m.Local());
	game.SyncControl();
	auto& enemy = m.roster[Mission::teamSize+1].Actor();
	enemy.character.respawn(focus);
	const int hp = enemy.health;
	for (int t=1;t<=600;++t)
	{
		++m.ticks;
		m.UpdateCalls(0);
		if (t==119) assert(enemy.health==hp);
		if (t==120) { assert(enemy.health<hp); game.Draw(); }
	}
	assert(!enemy.health && army.calls.empty());
	ledger.Check(m);

	assert(!m.PrepareCall(id,bombs));
	m.ticks += 75*60;
	assert(!m.LaunchCall(id,bombs,at));
	const auto count = game.map.explosions.size();
	for (int t=1;t<=264;++t)
	{
		++m.ticks;
		m.UpdateCalls(0);
		if (t==119) assert(game.map.explosions.size()==count);
		if (t==155) game.Draw();
	}
	assert(army.spentEnergy==900 && army.calls.empty() && game.map.explosions.size()==count+18);
	ledger.Check(m);

	// An operator lost during preparation cannot give a recycled slot a free strike.
	assert(!m.PrepareCall(id,drop));
	m.roster[unsigned(id)].Actor().Kill();
	Step(game,1);
	assert(!m.Operator(id) && army.calls.empty() && army.energy==1100);
	ledger.Check(m);
}

static void RadioAI(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	army.Site(Facility::HQ).level = 3;
	army.plastik = 6000;
	army.energy = 4000;
	// A commander protects its supply chain before paying for air support.
	assert(m.Purchase(0,VehicleKind::Bulldozer,army.Headquarters().rally));
	FastProduce(m,0,20);
	const auto p = m.Ground({0,0,103});
	auto* radio = m.Deploy(0,{.rank=Rank::Radio},p,p);
	const int id = int(radio-m.roster.data());
	const int enemy = Mission::teamSize;
	game.Execute(0,{Action::PrepareCall,0,enemy});
	assert(m.armies[1].calls.empty());
	// A remembered base alone is not a valid target.
	m.ticks = 18000;
	m.UpdateVision();
	assert(!m.vision[0].Visible(game.map.Home(1)));
	m.commanders[0].Update(m,0);
	assert(army.PendingCall(id));
	const int ready = army.PendingCall(id)->ready;
	m.ticks = ready;
	m.commanders[0].Update(m,0);
	assert(army.PendingCall(id));
	m.roster[enemy+1].Actor().character.respawn(p+Vec3{4,0,0});
	m.UpdateVision();
	m.ticks += 31*60;
	m.commanders[0].Update(m,0);
	assert(!army.PendingCall(id) && !army.calls.empty());
	assert(m.vision[0].Visible(army.calls.front().target));
	assert(radio->order.focus<0);
	assert(!m.PrepareCall(id,RadioPower::Magnifier));
	Plastik ledger(m);
	m.DamageBuilding(army.Headquarters().building,99999);
	assert(army.eliminated && army.calls.empty());
	Step(game,1);
	ledger.Check(m);
}

// Switch a truck carrying a partial battery load to a PLASTIK order.
// It must unload first and then resume the clicked order automatically.
static void Energy(Game& game)
{
	auto& m = game.mission;
	auto& map = game.map;
	auto& army = m.armies[0];
	auto& driver = m.roster[3];
	auto& truck = *driver.tank;
	for (auto& body : map.tanks) body.actor->haul.automatic = false;
	auto& toys = map.yard.resources;
	const auto battery = std::ranges::find_if(toys,[&](const auto& r) {
		return r.point.x>0 && r.point.z>0 && map.yard.resourceModels[r.model].name=="battery";
	});
	assert(battery!=toys.end() && battery->remaining==1000 && battery->kind==ResourceKind::Energy);
	const int source = int(battery-toys.begin())+1;
	const auto bay = LoadingBay(m.tracks,driver.Position(),m.Stock(source),Access(Team::Green));
	assert(bay);
	truck.patrol.position = truck.patrol.target = truck.patrol.previous = *bay;
	driver.order = {*bay};
	Plastik ledger(m);
	const auto step = [&] {
		game.MissionStep(1.f/60);
		ledger.Check(m);
	};
	m.UpdateVision();
	m.Dispatch(0,8,source,-1);
	for (int t=0;t<600 && truck.cargo<37;++t) step();
	assert(truck.cargo==37 && truck.cargoKind==ResourceKind::Energy && battery->remaining==963);
	const int toy = 3; // The dog bowl next to this battery.
	assert(m.KnownStock(0,toy).amount==5000 && m.Stock(toy).kind==ResourceKind::Plastik);
	m.Dispatch(0,8,toy,-1);
	assert(truck.haul.returning && truck.haul.assigned==toy);
	for (int t=0;t<6000 && !army.trips;++t) step();
	assert(army.trips==1 && army.deliveredEnergy==37 && army.energy==1037 && m.buildings[0].deliveredEnergy==37);
	assert(!army.delivered && army.plastik==2000 && !army.recycled);
	for (int t=0;t<600 && truck.haul.source!=toy;++t) step();
	assert(truck.haul.source==toy && !truck.cargo);
	m.Dispatch(0,8,source,-1);
	for (int t=0;t<6000 && truck.cargo<Tank::capacity;++t) step();
	assert(truck.cargo==150 && truck.cargoKind==ResourceKind::Energy && battery->remaining==813);
	m.KillSelected(0,8);
	ledger.Check(m);
	for (int t=0;t<Remains::freeze+2;++t) step();
	const auto energy = std::ranges::find(map.deposits,ResourceKind::Energy,&Deposit::kind);
	const auto plastik = std::ranges::find(map.deposits,ResourceKind::Plastik,&Deposit::kind);
	assert(energy!=map.deposits.end() && energy->worth==150);
	assert(plastik!=map.deposits.end() && plastik->worth==Recruitment{VehicleKind::Truck}.Cost());
	assert(GroundDistance(energy->origin,plastik->origin)>3);
}

static void Hauling(Game& game)
{
	auto& m = game.mission;
	for (int t=0;t<60*140;++t)
	{
		Step(game,1);
		for (auto& army : m.armies) assert(army.plastik==2000+army.delivered && army.energy==1000+army.deliveredEnergy);
	}
	for (auto& army : m.armies)
	{
		assert(army.delivered>=120);
		std::printf("%d PLASTIK in %d deliveries\n",army.delivered,army.trips);
	}
}

static void Extraction(Game& game)
{
	auto& m = game.mission;
	auto& truck = *m.roster[3].tank;
	auto& piles = m.map.deposits;
	const Vec3 site{-10,0,90};
	truck.patrol.position = truck.patrol.target = site;
	piles.push_back({m.map.nextScrap--,12,site,{}});
	const int source = piles.back().scrapId;
	m.Dispatch(0,8,source,-1);
	constexpr auto rate = Tank::Haul::ticksPerUnit;
	Step(game,rate-1);
	assert(!truck.cargo && m.Stock(source).amount==12);
	Step(game,1);
	assert(truck.cargo==1 && m.Stock(source).amount==11);
	Step(game,11*rate-1);
	assert(truck.cargo==11 && m.Stock(source).amount==1);
	Step(game,1);
	assert(truck.cargo==12 && piles.empty());

	// An interruption keeps every transferred unit. A second truck can
	// share the remainder without either taking the last unit twice.
	piles.push_back({m.map.nextScrap--,20,site,{}});
	const int shared = piles.back().scrapId;
	m.Dispatch(0,8,shared,-1);
	Step(game,3*rate);
	game.SelectGroup(8);
	game.Submit({Action::Hold});
	Step(game,30);
	assert(truck.cargo==15 && m.Stock(shared).amount==17);
	const auto other = site+Vec3{12,0,0};
	m.Deploy(0,{VehicleKind::Truck},other,other);
	piles.back().origin = site+Vec3{6,0,0};
	m.Dispatch(0,8|16,shared,-1);
	Step(game,9*rate);
	const auto& second = *m.roster[4].tank;
	assert(piles.empty() && second.cargo==8 && truck.cargo==24);
	assert(m.armies[0].recycled==32 && !m.armies[0].delivered);
}

static void PickupPriority(Game& game)
{
	auto& m = game.mission;
	auto& driver = m.roster[3];
	auto& truck = *driver.tank;
	const auto pile = [&](int amount, Vec3 at) {
		const int id = m.map.nextScrap--;
		m.map.deposits.push_back({id,amount,m.map.yard.Surface(at),{}});
		m.UpdateVision();
		return id;
	};

	// The biggest pile is right under the truck. The smallest is beside
	// our unloading point, ahead of both the large pile and the yard toys.
	const Vec3 start{-14,0,104};
	truck.patrol.position = truck.patrol.target = start;
	const int large = pile(500,start);
	const int small = pile(1,m.buildings[0].point+Vec3{0,0,-8});
	const int forward = pile(12,{-14,0,96});
	assert(m.FindPickup(truck,true).id==large);
	m.Haul(driver);
	assert(truck.haul.source==small);

	// A closer depot changes the reference point. Explicit source and
	// depot commands still win over the automatic choice.
	m.Construct(0,Structure::Depot,{-14,0,86});
	m.RefreshRoutes();
	m.Dispatch(0,8,0,-1);
	m.Haul(driver);
	assert(truck.haul.source==forward);
	m.Dispatch(0,8,0,0);
	m.Haul(driver);
	assert(truck.haul.source==small);
	m.Dispatch(0,8,large,-1);
	m.Haul(driver);
	assert(truck.haul.source==large);

	m.DamageBuilding(m.buildings.size()-1,100);
	m.Dispatch(0,8,0,-1);
	m.Haul(driver);
	assert(truck.haul.source==small);
	for (int i=0;i<600 && !truck.cargo;++i) Step(game,1);
	assert(truck.cargo==1 && !m.Stock(small).amount && m.Stock(large).amount==500);
}

static void TopUp(Game& game)
{
	auto& m = game.mission;
	auto& driver = m.roster[3];
	auto& truck = *driver.tank;
	auto& army = m.armies[0];
	auto& piles = m.map.deposits;
	const auto pile = [&](int amount, Vec3 at) {
		piles.push_back({m.map.nextScrap--,amount,m.map.yard.Surface(at),{}});
		m.UpdateVision();
		return piles.back().scrapId;
	};
	// Three small piles should take one trip. Only the last one has stock left.
	const Vec3 start{-14,0,90};
	truck.patrol.position = truck.patrol.target = start;
	const int first = pile(12,start);
	const int second = pile(12,{-2,0,90});
	const int third = pile(130,{12,0,90});
	m.Dispatch(0,8,first,-1);
	for (int load : {12,24,150})
	{
		for (int t=0;t<900 && truck.cargo<load;++t) Step(game,1);
		assert(truck.cargo==load && !army.trips && army.plastik==2000);
		assert(truck.haul.returning==(load==150));
	}
	assert(!m.Stock(first).amount && !m.Stock(second).amount && m.Stock(third).amount==4);
	for (int t=0;t<1400 && !army.trips;++t) Step(game,1);
	assert(army.trips==1 && army.delivered==150 && army.plastik==2150 && !truck.cargo);

	Step(game,Passage::departure);
	// The truck can still take the last four home. The other yard objects
	// are too far away, even though they hold enough for a full load.
	m.Dispatch(0,8,third,-1);
	for (int t=0;t<1400 && truck.cargo<4;++t) Step(game,1);
	Step(game,1);
	assert(truck.cargo==4 && truck.haul.returning && !truck.haul.source);
	for (int t=0;t<1400 && army.trips<2;++t) Step(game,1);
	assert(army.delivered==154 && army.recycled==154 && army.plastik==2154);

	Step(game,Passage::departure);
	// A short link through the ramp works until a rival walls it off.
	truck.patrol.position = {0,0,78};
	truck.cargo = 12;
	const int across = pile(40,{0,0,56});
	assert(m.Stock(across).Distance(driver.Position())<=24);
	assert(m.FindPickup(truck,false).id==across);
	for (int x=-14;x<=14;x+=4)
		m.Construct(1,Structure::Wall,{float(x),0,70});
	m.RefreshRoutes();
	assert(!m.FindPickup(truck,false).id);
	const int near = pile(8,{10,0,84});
	m.Dispatch(0,8,0,-1);
	m.Haul(driver);
	assert(truck.haul.source==near && !truck.haul.returning);
	assert(game.OrderTarget(driver)==m.Stock(near).point);
	// Another truck emptied our target before we reached it.
	piles.pop_back();
	m.Haul(driver);
	assert(truck.haul.returning && !truck.haul.source && truck.cargo==12);
}

static float PoseDelta(const simplegl::Mat4& a, const simplegl::Mat4& b)
{
	float d = 0;
	for (unsigned i=0;i<16;++i) d = std::max(d,std::abs(a.values[i]-b.values[i]));
	return d;
}

// Sample the same compact palettes used by the draw and debris paths.
static void Machinery(Game& game)
{
	auto& m = game.mission;
	m.participants = 15;
	for (auto& body : m.map.tanks) body.actor->haul.automatic = false;
	const auto pose = [&](Structure type, MachineTime time, GunPose gun = {}) {
		BuildingModel::Palette result{};
		m.map.Model(type,time.hqLevel).Pose(result,time,gun);
		return result;
	};
	for (int level=1;level<=3;++level)
	{
		const auto& hq = m.map.Model(Structure::HQ,level);
		assert(hq.islands==(level==3 ? 7u : 5u) && hq.attachments.size()==(level==1 ? 4u : 7u));
		const auto joints = [&](float t) { return pose(Structure::HQ,{.seconds=t,.hqLevel=level}); };
		const auto start = joints(0), wind = joints(.37f), flagLoop = joints(1.5f);
		for (unsigned i=0;i<5;++i) assert(PoseDelta(start[i],wind[i])<.001f);
		for (unsigned i=hq.islands;i<hq.islands+4;++i)
		{
			assert(PoseDelta(start[i],wind[i])>.02f);
			assert(PoseDelta(start[i],flagLoop[i])<.001f);
		}
		if (level>=2)
		{
			const auto pumpLoop = joints(1.f);
			const auto pump = hq.islands+4;
			for (unsigned i=pump;i<hq.Joints();++i) assert(PoseDelta(start[i],pumpLoop[i])<.001f);
			assert(flagLoop[pump+1].values[13]>1 && flagLoop[pump+2].values[13]<-1);
			assert(PoseDelta(start[pump],flagLoop[pump])>.5f);
		}
		if (level==3)
		{
			assert(joints(1.25f)[6].values[0]<-.99f && PoseDelta(start[6],joints(2.5f)[6])<.001f);
			assert(PoseDelta(start[5],wind[5])<.001f);
		}
	}
	const auto radar = pose(Structure::Airfield,{.seconds=1.25f});
	assert(radar[2].values[0]<-.99f && PoseDelta(radar[1],{})<.001f);
	// Dish and feed turn together, then separate when the tower breaks.
	// Five sections preserve the random launch sequence for later wrecks.
	assert(m.map.structures[unsigned(Structure::Airfield)].islands==5);
	assert(PoseDelta(radar[4],radar[2])<.001f && PoseDelta(radar[3],{})<.001f);
	const auto sweep = pose(Structure::Radar,{.seconds=1.25f});
	assert(sweep[1].values[0]<-.99f && PoseDelta(sweep[3],sweep[1])<.001f);
	assert(PoseDelta(sweep[0],{})<.001f && PoseDelta(sweep[2],{})<.001f);
	assert(PoseDelta(pose(Structure::Radar,{.seconds=2.5f})[1],{})<.001f);
	const auto aa = pose(Structure::Turret,{.fire=.32f});
	assert(aa[2].values[14]>.4f && aa[3].values[14]>.4f && PoseDelta(aa[1],{})<.001f);

	// Reservoir drain and mold travel meet at delivery. Neither mold can
	// wrap back to its first frame while the unit is still inside.
	for (auto type : {Structure::Garage,Structure::Barracks})
	{
		const bool garage = type==Structure::Garage;
		const auto full = pose(type,{.progress=1});
		const auto opening = pose(type,{.passage=0});
		const auto hold = pose(type,{.passage=garage ? 69.f : 29.f});
		const auto end = pose(type,{.passage=float(garage ? Passage::vehicle : Passage::infantry)});
		assert(full[garage ? 3 : 8].values[13]<-.8f);
		assert(garage ? hold[2].values[13]>3.6f : hold[3].values[2]*hold[7].values[2]<-.1f);
		for (unsigned i=0;i<m.map.structures[unsigned(type)].Joints();++i)
		{
			assert(PoseDelta(full[i],opening[i])<.002f);
			assert(PoseDelta(end[i],{})<.002f);
		}
	}

	// Break at a nontrivial frame, preserving the local poses including
	// the AA gun's rotating parent and the flag's full chain of folds.
	const MachineTime moment{.seconds=.37f,.passage=44,.fire=.32f,.hqLevel=3};
	const GunPose gun{.83f,.28f};
	for (auto type : {Structure::HQ,Structure::Garage,Structure::Turret,Structure::Airfield})
	{
		m.map.Shatter({0,0,96},Team::Green,type,3,0,gun,moment);
		const auto& debris = m.map.remains.back();
		const auto& rig = *debris.building;
		const auto live = pose(type,moment,gun);
		if (type==Structure::Airfield)
		{
			assert(debris.partCount==5);
			for (unsigned i=0;i<5;++i)
				assert(PoseDelta(debris.Pose(i,1),simplegl::translation({0,0,96})*live[i])<.003f);
		}
		assert(debris.attachments.size()==rig.attachments.size());
		for (unsigned i=0;i<rig.attachments.size();++i)
		{
			const auto frozen = debris.Pose(rig.attachments[i],1)*debris.attachments[i];
			assert(PoseDelta(frozen,simplegl::translation({0,0,96})*live[rig.islands+i])<.003f);
		}
	}
	m.map.remains.clear();
	m.map.explosions.clear();

	Plastik balance(m);
	auto& truck = *m.roster[3].tank;
	truck.cargo = Tank::capacity;
	auto& army = m.armies[0];
	army.plastik -= truck.cargo;
	m.Dispatch(0,8,0,0);
	int transfer = 0;
	for (int i=0;i<800 && !army.trips;++i)
	{
		Step(game,1);
		if (!truck.haul.progress || truck.haul.progress>Passage::suctionEnd) continue;
		const auto d = truck.haul.beam-truck.CargoPoint(1);
		assert(d.y>.2f && std::hypot(d.x,d.z)<.6f);
		if (++transfer==60) game.Draw();
	}
	assert(transfer==Passage::suctionEnd && army.trips==1 && army.delivered==Tank::capacity);
	balance.Check(m);
}

// Exercise real 60 Hz movement here. The other production fixtures skip
// directly to the end of the exit animation.
static void Passages(Game& game)
{
	auto& m = game.mission;
	m.participants = 15;
	for (auto& body : m.map.tanks) body.actor->haul.automatic = false;
	auto& army = m.armies[0];
	m.Construct(0,Structure::Barracks,{-10,0,110});
	m.Construct(0,Structure::Garage,{22,0,110});
	m.RefreshRoutes();
	const auto barracks = army.Site(Facility::Barracks).building;
	const auto garage = army.Site(Facility::Garage).building;
	auto& driver = m.roster[3];
	auto& truck = *driver.tank;
	truck.cargo = 67;
	army.plastik -= truck.cargo;
	Plastik balance(m);
	assert(m.Recruit(0));
	m.Produce(0,60);
	auto& first = m.roster[4];
	const auto door = first.Position();
	assert(first.soldier->facility==int(barracks) && m.buildings[barracks].passage.slot==4);
	assert(std::abs(door.x+12.96f)<.1f && door.z>106 && door.z<108);
	Step(game,50);
	assert(first.Position().z<door.z-1 && first.soldier->facility>=0);
	Step(game,42);
	assert(first.Position().z<104 && first.soldier->facility<0 && first.Alive());
	balance.Check(m);

	// A second recruit is still in the mold. The first is outside.
	assert(m.Recruit(0));
	m.Produce(0,60);
	Step(game,28);
	assert(m.buildings[barracks].passage.slot==5);
	m.DamageBuilding(barracks,500);
	assert(!m.roster[5].Alive() && first.Alive());
	Step(game,1);
	assert(!m.roster[5].enlisted && m.roster[5].soldier->facility<0);
	balance.Check(m);

	// The vacated slot can safely become a vehicle under a different press.
	army.Enqueue(army.Site(Facility::Garage),{VehicleKind::Jeep});
	m.Produce(0,60);
	Step(game,32);
	assert(m.roster[5].tank && m.buildings[garage].passage.slot==5);
	m.DamageBuilding(garage,500);
	assert(!m.roster[5].Alive());
	Step(game,1);
	balance.Check(m);

	const int bank = army.plastik;
	m.Dispatch(0,8,0,0);
	for (int t=0;t<600 && !truck.haul.progress;++t) Step(game,1);
	assert(truck.haul.progress==1 && truck.cargo==67);
	Step(game,Passage::unload-2);
	assert(truck.tipping>0 && driver.soldier->facility==0);
	assert(!army.trips && army.plastik==bank && m.buildings[0].passage.slot==3);
	m.DamageBuilding(0,500);
	assert(!driver.Alive() && m.buildings[0].passage.slot<0);
	Step(game,1);
	assert(!army.trips && army.plastik==bank);
	assert(std::ranges::any_of(m.map.remains,[](const auto& wreck) { return wreck.worth==217; }));
	balance.Check(m);
}

// A second truck waits outside until the first clears the deck. Destruction
// after credit must leave only the empty chassis and release a human driver.
static void LoadingLane(Game& game)
{
	auto& m = game.mission;
	m.participants = 15;
	for (auto& body : m.map.tanks) body.actor->haul.automatic = false;
	auto& depot = m.buildings[0];
	auto& army = m.armies[0];
	auto& first = m.roster[3];
	auto& truck = *first.tank;
	const auto start = depot.point+Vec3{20,0,-4};
	auto& next = *m.Deploy(0,{VehicleKind::Truck},start,start);
	truck.cargo = 70;
	next.tank->cargo = 45;
	Plastik balance(m);
	m.Dispatch(0,24,0,0);
	for (int t=0;t<900 && army.trips<2;++t)
	{
		Step(game,1);
		assert(first.soldier->facility<0 || next.soldier->facility<0);
		if (army.trips==1 && first.soldier->facility<0) truck.haul.automatic = false;
	}
	assert(army.trips==2 && army.delivered==115 && army.plastik==2115);
	Step(game,Passage::departure);
	assert(next.Position().x<depot.point.x-8 && depot.passage.slot<0);
	balance.Check(m);

	// Possess the second truck at the opposite ramp and drive the lane in reverse.
	game.ToggleControl(4);
	assert(game.vehicle==next.tank);
	game.vehicle->cargo = Tank::capacity;
	army.plastik -= Tank::capacity;
	Step(game,Passage::approach+Passage::unload);
	assert(depot.passage.slot==4 && army.trips==3 && !game.vehicle->cargo);
	assert(army.plastik==2115 && army.delivered==265);
	m.DamageBuilding(0,500);
	Step(game,1);
	assert(!game.vehicle && m.Strategic() && !next.enlisted && first.Alive());
	assert(std::ranges::any_of(m.map.remains,[](const auto& wreck) { return wreck.worth==150; }));
	balance.Check(m);

	// A rotated depot with a wall covering each ramp has no legal approach.
	// Open one side and the truck has to reverse out through the same gap.
	const auto index = m.buildings.size();
	m.Construct(0,Structure::Depot,{-14,0,106},1);
	const auto ramp = m.buildings[index].point+Vec3{4,0,0};
	m.Construct(0,Structure::Wall,ramp+Vec3{0,0,8});
	m.Construct(0,Structure::Wall,ramp-Vec3{0,0,8});
	m.RefreshRoutes();
	truck.cargo = 10;
	m.Dispatch(0,8,0,int(index));
	m.Haul(first);
	assert(truck.haul.stop<0 && first.soldier->facility<0);
	m.DamageBuilding(index+1,500);
	for (int t=0;t<1400 && army.trips<4;++t) Step(game,1);
	assert(army.trips==4 && army.delivered==275);
	Step(game,Passage::departure);
	assert(first.soldier->facility<0 && first.Position().z>ramp.z+8);
}

// Drive the actual south ramp on King of the Hill, off the center line
// to leave the watch clear. This is also the slowest tank's run-up.
static void Nitro(Game& game)
{
	auto& m = game.mission;
	const auto& yard = game.map.yard;
	constexpr float dt = 1.f/60;
	const auto start = yard.Surface({8,0,88});
	for (auto kind : groundVehicles)
	{
		const auto parking = yard.Surface({110+7*float(kind),0,40});
		auto& rig = game.map.SpawnVehicle(Team::Green,kind,parking);
		m.RefreshRoutes();
		game.map.UpdateCollisions();
		auto& path = rig.patrol;
		auto& d = rig.drive;
		float normalPeak = 0;
		for (bool boost : {false,true})
		{
			d = {};
			path.position = path.previous = start;
			path.heading = std::numbers::pi_v<float>;
			rig.FollowTerrain();
			float peak = 0, topSpeed = 0;
			int air = 0;
			for (int i=0;i<600 && (path.position.z>17 || d.flying);++i)
			{
				const bool jet = boost && path.position.z<81 && path.position.z>51;
				rig.RememberPose();
				m.driving.Drive(m,rig,Player::ForwardKey|(jet ? unsigned(Player::Sprint) : 0u),dt);
				rig.Update(dt);
				topSpeed = std::max(topSpeed,d.speed);
				const float clearance = path.position.y-yard.Surface(path.position).y;
				assert(clearance>=-.001f && path.position.z<path.previous.z);
				if (!d.flying) continue;
				assert(path.position.z<53);
				peak = std::max(peak,clearance);
				++air;
			}
			assert(path.position.z<=17 && !d.flying && air>8 && air<90);
			if (!boost)
			{
				assert(d.charge==GroundDrive::full && peak>.15f);
				normalPeak = peak;
			}
			else
			{
				assert(topSpeed>1.5f*GroundDrive::Cruise(path.speed) && peak>normalPeak && peak<4);
				std::printf("%s jump %.2f m, boosted %.2f m in %d airborne ticks\n",
					rig.spec.name,double(normalPeak),double(peak),air);
			}
		}
		path.position = path.previous = parking;
		d = {};
	}
	GroundDrive drive;
	const auto steer = [&](float throttle, float turn, bool nitro = false) {
		drive.Control(throttle,turn,nitro,14,2,0,true,dt);
		if (drive.boosting || drive.charge<GroundDrive::full) drive.UpdateCharge();
	};
	steer(1,.5f);
	assert(drive.speed>0 && drive.speed<1 && drive.turn>0 && drive.turn<1);
	for (int i=1;i<60;++i) steer(1,.5f);
	assert(drive.speed==14 && drive.turn>.5f && drive.turn<1);
	steer(0,0);
	assert(drive.speed>13 && drive.speed<14);
	for (int i=0;i<45;++i) steer(-1,.5f);
	assert(drive.speed<0 && drive.turn<0);
	drive.Stop();
	for (int i=0;i<150;++i) steer(1,0,true);
	assert(drive.charge==0 && drive.depleted && drive.speed>28);
	for (int i=0;i<150;++i) steer(1,0,true);
	assert(!drive.depleted && !drive.boosting && drive.speed==14);
	for (int i=0;i<300;++i) steer(0,0);
	assert(drive.charge==GroundDrive::full && drive.speed==0);
}

// The planter used to block the front bumper before it even reached
// the white rim. Test both axles and every side, including a steering input.
static void Cliffs(Game& game)
{
	auto& m = game.mission;
	auto& map = game.map;
	constexpr float dt = 1.f/60;
	for (auto kind : groundVehicles)
	{
		const auto parking = map.yard.Surface({110+7*float(kind),0,40});
		auto& rig = map.SpawnVehicle(Team::Green,kind,parking);
		m.RefreshRoutes();
		map.UpdateCollisions();
		auto& p = rig.patrol;
		for (unsigned i=0;i<8;++i)
		{
			const bool corner = i>=4;
			const auto out = corner ? (Front(i)+Front(i+1))*.70710678f : Front(i);
			const auto base = corner ? (Front(i)+Front(i+1))*40 : Front(i)*40+Front(i+1)*23;
			const auto at = [&](float d){ return map.yard.Surface(base+out*d); };
			const auto travel = [&]{ return dot(p.position-base,out); };
			assert(at(corner ? 8 : 11).y>=5 && at(corner ? 18 : 16).y<.5f);
			// The mushrooms limit the run-out beyond the northwest corner.
			const float finish = corner ? 20.f : 23.f;
			for (bool reverse : {false,true})
			{
				p.position = p.previous = at(corner ? 1.f : -13.f);
				rig.drive = {};
				const auto axis = reverse ? out*-1 : out;
				p.heading = std::atan2(axis.x,axis.z);
				rig.FollowTerrain();
				float height = 0;
				int airborne = 0;
				for (int tick=0;tick<520 && (travel()<finish || rig.drive.flying);++tick)
				{
					unsigned input = reverse ? Player::Back : Player::ForwardKey;
					if (travel()>10 && travel()<13) input |= Player::Stick(.08f,0);
					rig.RememberPose();
					m.driving.Drive(m,rig,input,dt);
					rig.Update(dt);
					if (rig.drive.flying)
					{
						++airborne;
						height = std::max(height,p.position.y-map.yard.Surface(p.position).y);
					}
				}
				assert(airborne>8 && height>.25f && !rig.drive.flying && travel()>=finish);
				assert(p.position==map.yard.Surface(p.position));
			}
			// The same edge must remain too steep to climb from below.
			p.position = p.previous = at(corner ? 20.f : 31.f);
			p.heading = std::atan2(-out.x,-out.z);
			rig.drive = {};
			for (int tick=0;tick<160;++tick)
			{
				rig.RememberPose();
				m.driving.Drive(m,rig,Player::ForwardKey|Player::Sprint,dt);
				rig.Update(dt);
				assert(travel()>12);
			}
			// Release the throttle and let any rebound from the face settle.
			for (int tick=0;tick<180 && (rig.drive.flying || rig.drive.speed);++tick)
			{
				rig.RememberPose();
				m.driving.Drive(m,rig,0,dt);
				rig.Update(dt);
			}
			assert(travel()>(corner ? 12 : 15) && !rig.drive.flying && !rig.drive.speed);
		}
		p.position = p.previous = parking;
	}
	std::puts("112 forward and reverse cliff exits, 56 uphill barriers");
}

static void JumpSave(Game& game)
{
	auto& m = game.mission;
	m.participants = 1;
	const auto start = game.map.yard.Surface({8,0,88});
	auto& driver = *m.Deploy(0,{VehicleKind::Jeep},start,start);
	driver.tank->patrol.heading = std::numbers::pi_v<float>;
	game.ToggleControl(int(&driver-m.roster.data()));
	assert(game.vehicle==driver.tank);
	m.Local().buttons = Player::ForwardKey|Player::Sprint;
	for (int i=0;i<185 && !game.vehicle->drive.flying;++i) Step(game,1);
	Step(game,8);
	assert(game.vehicle->drive.flying && game.vehicle->drive.boosting);
	Checkpoint file;
	assert(file.Capture(game));
	game.session.save.pending = file;
	auto copy = std::make_unique<Game>(game.session);
	assert(copy->Start(file.info.seed) && copy->Restore());
	copy->mission.phase = Mission::Phase::Live;
	assert(copy->vehicle && copy->vehicle->drive.flying);
	assert(Multiplayer::Checksum(game)==Multiplayer::Checksum(*copy));

	// One player brakes and steers midair. The other returns to command.
	// Neither can cancel momentum or alter the landing point.
	auto& free = *copy->vehicle;
	copy->ToggleControl();
	assert(copy->mission.Strategic() && free.drive.flying);
	m.Local().buttons = Player::Back|Player::Right;
	for (int i=0;i<90 && free.drive.flying;++i)
	{
		Step(game,1);
		Step(*copy,1);
		assert(game.vehicle->patrol.position==free.patrol.position);
		assert(game.vehicle->drive.flying==free.drive.flying);
	}
	assert(!free.drive.flying && free.drive.speed==0 && free.patrol.position.z<30);
	assert(free.patrol.position==copy->map.yard.Surface(free.patrol.position));
	assert(free.mount && game.vehicle->mount);
}

static void DriveDepot(Game& game)
{
	auto& m = game.mission;
	m.participants = 15;
	auto& driver = m.roster[3];
	auto& truck = *driver.tank;
	game.ToggleControl(3);
	assert(game.vehicle==&truck);
	auto& pilot = m.Local();
	const auto drive = [&](Vec3 start,Vec3 direction,int ticks) {
		auto& path = game.vehicle->patrol;
		game.vehicle->drive.Stop();
		path.position = path.previous = m.map.yard.Surface(start);
		path.heading = path.previous_heading = std::atan2(direction.x,direction.z);
		m.map.UpdateCollisions();
		pilot.buttons = Player::ForwardKey;
		float high = 0;
		for (int i=0;i<ticks;++i)
		{
			game.DriveTank(pilot,*game.vehicle,1.f/60);
			high = std::max(high,path.position.y-m.map.yard.Surface(path.position).y);
		}
		pilot.buttons = 0;
		return high;
	};
	for (unsigned turn=0;turn<4;++turn)
	{
		m.Construct(0,Structure::Depot,{2,0,98},turn);
		m.RefreshRoutes();
		auto& b = m.buildings.back();
		const auto front = Front(b.facing), right = Front(b.facing+1);
		const auto deck = b.point+front*Passage::lane;
		for (float sign : {-1.f,1.f})
		{
			const auto direction = right*sign;
			const float lift = drive(deck-direction*12,direction,180);
			assert(dot(driver.Position()-deck,direction)>11 && lift>.45f);
			// Hit the thin post instead of the invisible edge of a grid cell.
			drive(b.point+front*1.4f-direction*12,direction,100);
			const float edge = dot(b.point-driver.Position(),direction)-truck.parts.hull_center.z-truck.parts.half_extent.z;
			assert(edge>5.25f && edge<5.6f);
		}
		drive(b.point+front*12,front*-1,120);
		const float nose = dot(driver.Position()-b.point,front)-truck.parts.hull_center.z-truck.parts.half_extent.z;
		assert(nose>1.3f && nose<1.55f);
		if (turn!=3) m.DamageBuilding(m.buildings.size()-1,999);
		else
		{
			drive(deck-right*12,right,70);
			truck.cargo = Tank::capacity;
			m.Haul(driver);
			assert(b.passage.slot==3);
			Step(game,Passage::approach+Passage::unload);
			assert(!truck.cargo && m.armies[0].delivered==Tank::capacity);
			Step(game,Passage::departure);
		}
	}
	game.ToggleControl();
	const auto& base = m.buildings.back();
	const auto front = Front(base.facing);
	for (auto kind : {VehicleKind::Tank,VehicleKind::Jeep,VehicleKind::Halftrack,VehicleKind::Medic,
		VehicleKind::Dumdum,VehicleKind::Bulldozer})
	{
		const auto start = m.map.yard.Surface(base.point+front*12);
		// Kinematic poses settle on the next physics step. Spawn parked
		// chassis off the test lane so their old boxes cannot block the next run.
		const auto parking = start+Front(base.facing+1)*30;
		auto& member = *m.Deploy(0,{kind},parking,parking);
		game.ToggleControl(int(&member-m.roster.data()));
		assert(game.vehicle==member.tank);
		drive(start,front*-1,180);
		const auto& model = game.vehicle->parts;
		// The dozer touches with its blade, well ahead of the track box.
		const auto& nose = model.bounds[game.vehicle->Builder() ? 2 : 0];
		const float edge = dot(member.Position()-base.point,front)+nose.min.z;
		assert(std::abs(edge-1.36f)<.01f);
		game.ToggleControl();
		member.tank->patrol.position = parking;
		m.map.UpdateCollisions();
	}
}

static void DriveThroughDoor(Mission& m, const Building& gate, const std::vector<Tank*>& vehicles)
{
	const auto p = gate.point, normal = WallGrid::Direction(gate.facing+2);
	auto& owner = m.roster[1].soldier->character;
	owner.respawn(p+normal);
	m.UpdateDoors();
	assert(gate.door->Open() && gate.door->tick==1);
	owner.respawn(m.map.Home(0));
	const auto from = p-normal*11, to = p+normal*11;
	for (const auto* grid : {&m.map.navigation,&m.tracks})
	{
		assert(grid->ClearSegment(from,to,Access(Team::Green)));
		assert(!grid->ClearSegment(from,to,Access(Team::Gray)));
	}
	// Freeze the open state to isolate the player's driving controls.
	// A hostile driver still hits the lock even when chasing a friendly.
	for (auto* vehicle : vehicles)
		for (float sign : {-1.f,1.f})
			for (auto team : {Team::Gray,Team::Green})
			{
				vehicle->team = team;
				auto& path = vehicle->patrol;
				const auto direction = normal*sign;
				path.heading = std::atan2(direction.x,direction.z);
				path.position = p-direction*11;
				vehicle->drive.Stop();
				for (int i=0;i<300 && dot(path.position-p,direction)<9;++i)
					m.driving.Drive(m,*vehicle,Player::ForwardKey,1.f/60);
				const auto progress = dot(path.position-p,direction);
				assert(team==Team::Green ? progress>=9 : progress<-1 && progress>-6);
				path.position = path.start;
			}
}

static void BuildingContacts(Game& game)
{
	auto& m = game.mission;
	auto& map = game.map;
	std::vector<Tank*> vehicles;
	for (auto kind : {VehicleKind::Jeep,VehicleKind::Tank,VehicleKind::Halftrack,
		VehicleKind::Medic,VehicleKind::Truck,VehicleKind::Dumdum,VehicleKind::Bulldozer})
		vehicles.push_back(&map.SpawnVehicle(Team::Green,kind,{-40,0,60+12*float(vehicles.size())}));

	// Drive straight at each of the four faces in forward and reverse.
	// Measure the gap with the rendered model parts, independently of the
	// routing grid and the collision solver's separating axes.
	unsigned runs = 0;
	float largest = 0;
	for (const auto& model : map.structures)
		for (unsigned turn=0;turn<4;++turn)
		{
			const auto type = model.structure;
			const auto p = map.yard.Surface(Snap({2,0,98},type));
			int index;
			if (type==Structure::Door)
			{
				const auto step = WallGrid::step[turn]*cellSize;
				index = int(m.buildings.size())+1;
				for (float k : {-1.f,0.f,1.f}) m.Construct(0,Structure::Wall,p+step*k);
				m.RefreshRoutes();
				m.Construct(0,type,p);
				assert(m.buildings[unsigned(index)].door);
			}
			else index = m.Place(0,type,p,turn);
			const auto& b = m.buildings[unsigned(index)];
			m.RefreshRoutes();
			for (auto* tank : vehicles)
				for (unsigned face=0;face<4;++face)
					for (bool reverse : {false,true})
					{
						auto& path = tank->patrol;
						const auto normal = b.door ? WallGrid::Direction((b.facing+2*face)%8) : Front(b.facing+face);
						const auto axis = reverse ? normal : normal*-1;
						path.position = p+normal*15;
						tank->drive.Stop();
						path.heading = std::atan2(axis.x,axis.z);
						const auto& box = model.platform;
						const float edges[]{-box.min.z,box.max.x,box.max.z,-box.min.x};
						float edge = edges[face];
						if (type==Structure::Wall) edge = face%2 ? 2.035f : .67f;
						if (b.door) edge = face%2 ? .44f : Door::span*Door::Stretch(turn);
						if (type==Structure::Depot)
						{
							// Aim between the back and the ramp posts on side approaches.
							if (face%2) path.position = path.position-Front(b.facing)*2;
							constexpr float motor[]{1.36f,3.03f,4.68f,3.29f};
							edge = motor[face];
						}
						const auto key = reverse ? Player::Back : Player::ForwardKey;
						for (int tick=0;tick<110;++tick) m.driving.Drive(m,*tank,key,1.f/60);
						float tip = 0;
						for (const auto& part : tank->parts.bounds)
						{
							tip = std::max(tip,reverse ? part.max.z : -part.min.z);
							if (tank->Armed()) break; // The gun can overhang a platform.
						}
						const auto gap = dot(path.position-p,normal)-tip-edge;
						largest = std::max(largest,std::abs(gap));
						assert(gap>=-.001f && gap<.01f);
						const auto stopped = path.position;
						m.driving.Drive(m,*tank,key,1.f/60);
						assert(path.position==stopped);
						// Respond on the first tick, then accelerate clear of the bumper.
						const auto away = reverse ? Player::ForwardKey : Player::Back;
						m.driving.Drive(m,*tank,away,1.f/60);
						assert(dot(path.position-stopped,normal)>0);
						for (int i=1;i<6;++i) m.driving.Drive(m,*tank,away,1.f/60);
						assert(dot(path.position-stopped,normal)>.05f);
						// Keep this isolated as a vehicle vs building measurement.
						// Another driver will use the same approach on the next run.
						path.position = path.start;
						++runs;
					}
			if (b.door) DriveThroughDoor(m,b,vehicles);
			if (type==Structure::HQ || type==Structure::Barracks || type==Structure::Garage)
			{
				// Aim at a face on the slant. Pressing forward should continue
				// to slide the jeep along the visible edge in either direction.
				auto& jeep = *vehicles.front();
				auto& path = jeep.patrol;
				const auto& box = jeep.parts.bounds.front();
				const auto normal = Front(b.facing);
				for (float sign : {-1.f,1.f})
					for (float sine : {.3f,.5f,.7f})
					{
						const auto tangent = Front(b.facing+1)*sign;
						const auto axis = tangent*sine-normal*std::sqrt(1-sine*sine);
						const Vec3 across{axis.z,0,-axis.x};
						float nose = 0;
						for (float x : {box.min.x,box.max.x})
							for (float z : {box.min.z,box.max.z})
								nose = std::max(nose,dot(across*x+axis*z,normal));
						const float contact = nose-model.platform.min.z;
						path.heading = std::atan2(axis.x,axis.z);
						path.position = p+normal*(contact+1)-tangent*1.5f;
						jeep.drive.speed = path.speed;
						for (int tick=0;tick<20;++tick)
						{
							m.driving.Drive(m,jeep,Player::ForwardKey,1.f/60);
							const auto delta = path.position-path.previous;
							assert(jeep.drive.speed>=path.speed);
							assert(std::abs(dot(delta,tangent)-jeep.drive.speed*sine/60)<.0001f);
							const float gap = dot(path.position-p,normal)-contact;
							assert(gap>=-.001f && (tick<10 || gap<.01f));
						}
						for (int tick=0;tick<42;++tick) m.driving.Drive(m,jeep,Player::Back,1.f/60);
						assert(dot(path.position-path.previous,normal)>.1f);
						path.position = path.start;
					}
			}
			m.RemoveFoundation(index);
			assert(std::ranges::find(m.driving.Nearby(p),unsigned(index))==m.driving.Nearby(p).end());
		}
	// The front wheels straddle several joins on a long run. With a
	// separate collision at each midpoint the jeep can lose all side motion.
	auto& jeep = *vehicles.front();
	auto& path = jeep.patrol;
	const auto p = map.yard.Surface({2,0,98});
	for (float sign : {-1.f,1.f})
	{
		const auto before = m.buildings.size();
		const Vec3 half{20,0,sign*20};
		const auto line = m.PlanWall(0,p-half,p+half);
		for (unsigned i=0;i<line.sections;++i) m.Construct(0,line.type,line.Section(game.map,i),line.turns);
		m.RefreshRoutes();
		const Vec3 tangent{.70710678f,0,sign*.70710678f}, normal{.70710678f,0,-sign*.70710678f};
		for (float sine : {.05f,.15f,.3f,.5f,.7f,.92f})
		{
			const float cosine = std::sqrt(1-sine*sine);
			const auto axis = tangent*sine-normal*cosine;
			const auto contact = WallLayout::halfWidth+cosine*jeep.parts.half_extent.z+sine*jeep.parts.half_extent.x;
			path.position = p+normal*(contact+.4f)-tangent*10;
			path.heading = std::atan2(axis.x,axis.z);
			// Reach cruising speed before measuring the seams.
			jeep.drive.speed = GroundDrive::Cruise(path.speed);
			const float slide = jeep.drive.speed*sine/60;
			for (int i=0;i<int(20/slide);++i)
			{
				m.driving.Drive(m,jeep,Player::ForwardKey,1.f/60);
				assert(std::abs(dot(path.position-path.previous,tangent)-slide)<.0001f);
				assert(dot(path.position-p,normal)>=contact-.001f);
			}
		}
		for (auto i=before;i<m.buildings.size();++i) m.RemoveFoundation(int(i));
	}
	std::printf("%u building approaches, maximum gap %.4f m, 72 glancing approaches, 12 wall runs and 112 door passes\n",runs,double(largest));
}

static void Ramps(Game& game)
{
	auto& m = game.mission;
	for (auto& body : m.map.tanks) body.actor->haul.automatic = false;
	const auto park = [](SquadMember& u,Vec3 at) {
		auto& path = u.tank->patrol;
		path.position = path.previous = path.target = at;
		u.order = {at};
	};
	Plastik total(m);
	// Both approaches must work at every home, including mirrored lanes.
	for (unsigned side=0;side<4;++side)
	{
		const auto& depot = m.buildings[side];
		auto& driver = m.roster[side*Mission::teamSize+3];
		auto& truck = *driver.tank;
		const auto deck = depot.point+Front(depot.facing)*4;
		for (float sign : {-1.f,1.f})
		{
			const auto along = Front(depot.facing+1)*sign;
			park(driver,m.Ground(deck+along*16,true));
			truck.cargo = 10;
			m.armies[side].plastik -= truck.cargo;
			m.Dispatch(side,8,0,int(side));
			m.Haul(driver);
			assert(dot(truck.haul.entry-deck,along)>8 && dot(truck.haul.exit-deck,along)<-8);
			const int trips = m.armies[side].trips;
			for (int t=0;t<600 && m.armies[side].trips==trips;++t) Step(game,1);
			assert(m.armies[side].trips==trips+1 && truck.cargo==0);
			Step(game,Passage::departure);
			truck.haul.automatic = false;
			assert(driver.soldier->facility<0 && dot(driver.Position()-deck,along)<-8);
			total.Check(m);
		}
	}

	const int site = int(m.buildings.size());
	m.Construct(0,Structure::Depot,{2,0,98});
	m.RefreshRoutes();
	const auto& depot = m.buildings[unsigned(site)];
	const auto deck = depot.point+Front(depot.facing)*4;
	auto& first = m.roster[3];
	auto& truck = *first.tank;
	truck.cargo = 70;
	const Vec3 start = deck+Vec3{-4,0,-24};
	park(first,start);
	m.Dispatch(0,8,0,site);
	m.Haul(first);
	assert(truck.haul.entry.x<deck.x);
	// A long barrier across the nearer approach makes the other ramp
	// quicker. Both ramps are still open and the same order is active.
	m.tracks.Block(deck+Vec3{-14,0,-10},{17,0,2},0);
	++m.tracks.version;
	m.tracks.fields.clear();
	m.Haul(first);
	assert(truck.haul.entry.x>deck.x && truck.haul.exit.x<deck.x);
	m.RefreshRoutes();
	m.Haul(first);
	assert(truck.haul.entry.x<deck.x);

	// Two arrivals at opposite ramps. One crosses the deck while the
	// second holds clear of the exit and then enters from that side.
	park(first,deck+Vec3{12,0,0});
	const auto far = deck-Vec3{12,0,0};
	auto& next = *m.Deploy(0,{VehicleKind::Truck},far,far);
	next.tank->cargo = 45;
	Plastik pair(m);
	m.Dispatch(0,24,0,site);
	const auto& army = m.armies[0];
	const auto initial = army.delivered;
	Step(game,1);
	assert(first.soldier->facility==site && next.tank->haul.entry==depot.passage.end);
	assert(next.order.goal!=next.tank->haul.entry);
	bool reverse = false;
	for (int i=0;i<900 && army.delivered<initial+115;++i)
	{
		Step(game,1);
		assert(first.soldier->facility<0 || next.soldier->facility<0);
		if (first.soldier->facility<0) truck.haul.automatic = false;
		if (next.soldier->facility==site) reverse = depot.passage.start.x<deck.x;
		pair.Check(m);
	}
	assert(reverse && army.delivered==initial+115);
	Step(game,Passage::departure);
	assert(depot.passage.slot<0 && next.Position().x>deck.x+8);
}

static void Depots(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	auto& driver = m.roster[3];
	auto& truck = *driver.tank;
	const auto hq = army.Site(Facility::HQ).building;
	const auto home = m.buildings[hq].point;
	const auto depot = m.buildings[0].point;
	truck.cargo = 15;
	game.SelectGroup(8);
	game.OrderAt(home);
	assert(truck.haul.stop<0 && truck.haul.automatic);
	game.Submit({Action::Haul,0,int(hq)});
	game.Submit({Action::Haul,0,1}); // Enemy depot.
	assert(truck.haul.stop<0 && !truck.haul.returning);
	game.OrderAt(depot);
	assert(truck.haul.stop==0 && truck.haul.returning);

	// Lose the only depot on approach. Neither automatic nor possessed
	// trucks can transfer cargo to the HQ.
	m.Haul(driver);
	truck.patrol.position = driver.order.goal;
	m.Haul(driver);
	assert(driver.soldier->facility==0 && !truck.haul.progress);
	m.DamageBuilding(0,100);
	truck.patrol.position = home+Vec3{0,0,10};
	Step(game,240);
	assert(driver.Alive() && !army.trips && truck.cargo==15 && truck.haul.stop<0 && !truck.haul.progress);
	assert(!m.buildings[army.Headquarters().building].AcceptsCargo(0));
	m.Take(m.Local(),3);
	assert(driver.pilot);
	Step(game,150);
	assert(!army.trips && truck.cargo==15);
	m.Release(m.Local());
	// The nearby toy tops up the original 15 while no depot is available.
	// A full truck must wait with all 150 until a new depot opens.
	for (int i=0;i<800 && truck.cargo<Tank::capacity;++i) Step(game,1);
	Step(game,120);
	assert(truck.cargo==150 && !army.trips && truck.haul.stop<0);
	m.Construct(0,Structure::Depot,{-14,0,106});
	m.RefreshRoutes();
	for (int i=0;i<1200 && !army.trips;++i) Step(game,1);
	assert(army.trips==1 && army.delivered==150 && !truck.cargo && army.plastik==2150);

	Step(game,Passage::departure);
	// An AI with exactly the replacement price must rebuild before expanding.
	m.Deploy(0,{VehicleKind::Bulldozer},{-16,0,90},{-16,0,90});
	m.DamageBuilding(m.buildings.size()-1,100);
	army.plastik = Cost(Structure::Depot);
	m.participants = 14;
	m.ticks = 60*90;
	m.commanders[0].Update(m,0);
	assert(!army.plastik && m.roster[4].work && m.projects.at(m.roster[4].work).type==Structure::Depot);
}

// Exercise real drifting wrecks plus the full border, corners and creek.
static void SalvageBounds(Game& game)
{
	auto& map = game.map;
	auto& m = game.mission;
	const auto truck = m.Position(3);
	int expected = 0;
	const float limit = map.yard.extent;
	const int span = int(limit)+40;
	for (int edge=-span;edge<=span;edge+=8)
		for (float end : {-limit-45,limit+45})
			for (auto point : {Vec3{end,0,float(edge)}, Vec3{float(edge),0,end}})
			{
				map.Spill(point,50,{});
				expected += 50;
			}
	if (game.session.level==Battlefield::Hose)
	{
		map.Spill({},75,{});
		expected += 75;
	}
	map.Fall({limit-4,10,60},0,Motion::Standing,Team::Green,{22,0,0},Rank::Grunt,12);
	const Vec3 edge{limit-1,8,-60};
	map.clumps.push_back({edge,edge,{26,1,0},{},1,0,15});
	for (int i=0;i<Remains::freeze-1;++i) map.Step(m.pilots);
	assert(!game.map.yard.Contains(map.remains.front().bodies->center(0)));
	map.Step(m.pilots);
	expected += 27;
	assert(map.remains.empty() && map.clumps.empty());
	int total = 0;
	for (const auto& pile : map.deposits)
	{
		assert(game.map.yard.Contains(pile.origin,3) && pile.origin.y>=map.yard.waterline);
		assert(LoadingBay(m.tracks,truck,m.Stock(pile.scrapId),Access(Team::Green)));
		total += pile.worth;
	}
	assert(total==expected);
	std::printf("%zu truck-accessible piles, all %d plastik inside the yard\n",map.deposits.size(),total);

	// Pick up an isolated spill beyond the home edge, then drive it back.
	map.deposits.clear();
	for (auto& vehicle : map.tanks) vehicle.actor->haul.automatic = false;
	auto edgePoint = truck;
	edgePoint.z = std::copysign(game.map.yard.extent+50,truck.z);
	map.Spill(edgePoint,Tank::capacity,{});
	m.Dispatch(0,8,map.deposits.front().scrapId,-1);
	for (int i=0;i<60*150 && !m.armies[0].delivered;++i) Step(game,1);
	assert(map.deposits.empty() && m.armies[0].delivered==Tank::capacity && m.armies[0].plastik==2000+Tank::capacity);
}

static void TruckWreck(Game& game)
{
	auto& m = game.mission;
	auto& map = m.map;
	auto& army = m.armies[0];
	for (auto& vehicle : map.tanks) vehicle.actor->haul.automatic = false;
	auto& truck = *m.roster[3].tank;
	const Vec3 site{-10,0,90};
	truck.patrol.position = truck.patrol.target = site;
	map.deposits.push_back({map.nextScrap--,150,site,{}});
	m.Dispatch(0,8,map.deposits.back().scrapId,-1);
	Step(game,Tank::capacity*Tank::Haul::ticksPerUnit-1);
	assert(truck.cargo==149 && map.deposits.back().worth==1);
	Step(game,1);
	assert(truck.cargo==150 && map.deposits.empty());
	m.HitVehicle(truck,Team::Tan,100);
	Step(game,Remains::freeze-1);
	assert(map.remains.size()==1 && map.remains.back().worth==300 && !army.trips);
	Step(game,1);
	assert(map.remains.empty() && map.deposits.size()==1 && map.deposits[0].worth==300);
	const auto pile = map.deposits[0];

	// Recover the entire spill and the chassis in two trips.
	m.Deploy(0,{VehicleKind::Truck},site,site);
	m.Dispatch(0,8,pile.scrapId,-1);
	for (int i=0;i<3600 && army.delivered<300;++i) Step(game,1);
	assert(army.delivered==300 && army.trips==2 && army.plastik==2300 && map.deposits.empty());

	Step(game,Passage::departure);
	// A partially loaded wreck can also melt into an existing pile.
	auto& second = *m.roster[3].tank;
	map.deposits.push_back({map.nextScrap--,19,second.patrol.position,{}});
	m.Dispatch(0,8,map.deposits.back().scrapId,-1);
	Step(game,7*Tank::Haul::ticksPerUnit);
	assert(second.cargo==7 && map.deposits.back().worth==12);
	m.HitVehicle(second,Team::Tan,100);
	Step(game,Remains::freeze-1);
	assert(map.remains.size()==1 && map.remains.back().worth==157);
	const auto chassis = map.remains.back().bodies->transform(0).values;
	map.deposits.back().origin = map.yard.Surface({chassis[12],0,chassis[14]});
	Step(game,1);
	assert(map.deposits.size()==1 && map.deposits[0].worth==169 && army.plastik==2300);
}

// A lost depot can strand all income in the beds of waiting trucks.
// Cancel a queued grunt before touching an almost completed upgrade.
static void Rescue(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	auto& treasury = army.plastik;
	m.participants = 14;
	m.difficulty = Difficulty::Normal;
	m.ticks = 90*60;
	army.Site(Facility::HQ).level = 2;
	Plastik total(m);
	m.Construct(0,Structure::Barracks,{22,0,118});
	treasury -= Cost(Structure::Barracks);
	auto& factory = army.Site(Facility::Barracks);
	assert(m.Train(0,factory,{.upgrade=true}) && m.Train(0,factory,{}));
	m.Produce(0,37);
	const Vec3 at{-14,0,100};
	auto& crew = *m.Deploy(0,{VehicleKind::Bulldozer},at,at);
	treasury -= Recruitment{VehicleKind::Bulldozer}.Cost();
	assert(m.Build(0,{26,0,86},Structure::Tower));
	const auto tower = crew.work;
	const int reserve = Cost(Structure::Depot)-Spec(Rank::Grunt).price;
	m.armies[2].plastik += treasury-reserve;
	treasury = reserve;
	m.DamageBuilding(0,999);
	total.Check(m);
	m.commanders[0].Update(m,0);
	assert(!treasury && !army.depotsBuilt);
	assert(m.projects.contains(tower) && crew.work!=tower && m.projects.at(crew.work).type==Structure::Depot);
	assert(factory.Upgrading() && factory.queue.size()==1 && factory.production==3);
	total.Check(m);
	for (int tick=0;tick<140*60 && (!army.trips || m.projects.contains(tower));++tick)
	{
		Step(game,1);
		total.Check(m);
	}
	assert(army.trips && army.depotsBuilt && factory.Upgraded() && !m.projects.contains(tower));
	assert(std::ranges::any_of(m.buildings,[](const Building& b){
		return !b.side && b.Ready() && b.type==Structure::Tower;
	}));
}

// Gray needs money, Green holds the summit and Blue has fallen across
// the map. A successful order has to come back through a real depot.
static void SalvageAI(Game& game)
{
	auto& m = game.mission;
	auto& gray = m.armies[3];
	auto& driver = m.roster[3*Mission::teamSize+3];
	auto& truck = *driver.tank;
	Plastik balance(m);
	assert(balance.Total()==54600);
	auto& bank = m.armies[0].plastik;
	// Exhaust the map toys without creating or losing any material.
	for (auto& site : m.map.yard.resources)
	{
		(site.kind==ResourceKind::Energy ? m.armies[0].energy : bank) += site.remaining;
		site.remaining = 0;
		m.map.physics.remove_kinematic_box(site.body);
	}
	for (auto& body : m.map.tanks) body.actor->haul.automatic = body.actor==&truck;
	m.ticks = 300*60;
	m.RefreshRoutes();
	for (int i=0;i<14;++i)
	{
		const auto at = m.Ground({float(i%4)*5-8,0,float(i/4)*5-6});
		assert(m.Deploy(0,{},at,at));
		bank -= Spec(Rank::Grunt).price;
	}
	m.map.Spill(driver.Position(),1,TeamColor(Team::Gray));
	--bank;
	const int crumb = m.map.deposits.back().scrapId;
	m.DamageBuilding(m.armies[2].Site(Facility::HQ).building,10000);
	assert(m.armies[2].eliminated);

	// Scout the abandoned base and keep a lookout on the hostile road.
	// The truck must remember the PLASTIK once its scout has moved on.
	m.UpdateVision();
	assert(!m.vision[3].bases[game.map.starts[2]].Vacant());
	{ Spotter scout(m,3,m.map.Home(2)); }
	Spotter lookout(m,3,m.Ground({45,0,0}));
	assert(m.vision[3].bases[game.map.starts[2]].Vacant());
	assert(!m.vision[3].Visible(m.map.Home(2)));
	// Wealthy commanders and player-owned trucks keep depot priority.
	m.participants = 7;
	assert(m.FindPickup(truck,false).id==crumb);
	bank += gray.plastik-20;
	gray.plastik = 20;
	m.participants = 15;
	assert(m.FindPickup(truck,false).id==crumb);
	m.participants = 7;
	// A sealed road leaves the small local pickup as the best option.
	m.tracks.Block({-90,0,0},{4,0,220},0);
	m.tracks.fields.clear();
	assert(m.FindPickup(truck,false).id==crumb && truck.haul.course.empty());
	m.RefreshRoutes();
	m.Dispatch(3,8,crumb,-1);
	m.Haul(driver);
	assert(truck.haul.source==crumb && truck.haul.course.empty());
	m.Dispatch(3,8,0,-1);

	bool outbound = false, loaded = false, returning = false;
	for (int i=0;i<150*60 && !gray.trips;++i)
	{
		Step(game,1);
		balance.Check(m);
		assert(driver.Alive() && driver.tank==&truck && truck.armor==truck.spec.armor);
		const auto at = driver.Position();
		if (std::abs(at.x)<20)
		{
			assert(std::abs(at.z)>50);
			if (truck.cargo) returning = true;
			else outbound = true;
		}
		if (at.x<-90 && truck.cargo==Tank::capacity) loaded = true;
	}
	assert(outbound && loaded && returning);
	assert(gray.trips==1 && gray.delivered==Tank::capacity && !truck.cargo);
}

static void Recovery(Game& game)
{
	auto& m = game.mission;
	auto& driver = m.roster[3];
	auto& truck = *driver.tank;
	auto& job = truck.haul;
	m.Haul(driver);
	const int first = job.source;
	assert(job.source && job.lastArmor==truck.armor);
	truck.Damage(1);
	m.Haul(driver);
	assert(job.avoid==first && !job.source && job.escort==first && job.retry>m.ticks);
	m.Dispatch(0,8,first,-1);
	m.Haul(driver);
	truck.Damage(1);
	m.Haul(driver);
	assert(job.source==first && job.assigned==first && !job.escort);
	auto& army = m.armies[0];
	army.plastik = fleet[unsigned(VehicleKind::Truck)].price;
	m.participants = 14;
	m.ticks = 60*90;
	m.commanders[0].Update(m,0);
	assert(army.plastik==fleet[unsigned(VehicleKind::Truck)].price);
	truck.Damage(100);
	m.Casualty(3);
	m.commanders[0].Update(m,0);
	const auto& orders = army.Site(Facility::HQ).queue;
	assert(!army.plastik && orders.size()==1 && orders[0].vehicle==VehicleKind::Truck);
}

// Freeze the camera and animation clock so a changed uniform or gun shows
// up in the framebuffer even if the simulation still reports the same rank.
static auto Portrait(Game& game, const Marksman& unit)
{
	using namespace simplegl;
	const auto size = game.renderer.framebuffer_size();
	std::vector<Color> pixels(std::size_t(size.width)*size.height);
	const Vec3 eye{2,1.5f,-2};
	const auto vp = perspective(.9f,float(size.width)/float(size.height),.05f,6)*look_at(eye,{0,1,0});
	const PhongLighting light{.ambient=.9f};
	game.renderer.begin({0,0,0});
	SoldierAnimation pose;
	pose.current = unit.motion;
	pose.Draw({game.scene,vp,eye,light,1,{},10},unit.model,{},TeamColor(unit.team),
		unit.equipped_weapon,unit.motion,unit.rank,unit.shotAge);
	game.renderer.read_pixels(pixels);
	game.renderer.end();
	assert(std::ranges::count_if(pixels,[](Color c) { return c.g>20; })>100);
	return pixels;
}

// Every alternate weapon follows its own rig. Match both palms, including
// the mortar shell in the left hand, through every frame of the action.
static void CaptainGrips(const Uniform& captain, const Uniform& kit)
{
	using namespace simplegl;
	assert(kit.gear && kit.captainFit.size()==captain.Bind().size());
	std::array<Mat4,max_skin_joints> fitted;
	const auto check = [&](const AnimationClip& clip) {
		for (std::size_t i=0;i<clip.frames.size();i+=clip.joint_count)
		{
			const auto pose = std::span(clip.frames).subspan(i,clip.joint_count);
			kit.CaptainPose(fitted,pose);
			unsigned hands = 0;
			for (const auto& hand : captain.anchors)
			{
				if (!hand.wrist) continue;
				const auto source = kit.captainFit[hand.joint].source;
				const auto grip = std::ranges::find(kit.anchors,source,&Uniform::Anchor::joint);
				assert(grip!=kit.anchors.end() && grip->wrist && grip->target.x==hand.target.x);
				const auto actual = fitted[hand.joint]*translation(hand.center);
				const auto expected = pose[source]*translation(grip->center);
				for (int k=12;k<15;++k) assert(std::abs(actual.values[k]-expected.values[k])<.001f);
				++hands;
			}
			assert(hands==2);
		}
	};
	for (const auto* clip : {&kit.rest,&kit.move,&kit.raise,&kit.fire,&kit.lower}) check(*clip);
	for (const auto& clip : kit.melee) check(clip);
	for (const auto& clip : kit.alternate) if (clip.joint_count) check(clip);
	for (const auto& clip : kit.idles) check(clip);
}

static void SoldierClips(Game& game)
{
	using View = SoldierAnimation::View;
	unsigned gestures = 0;
	for (unsigned i=0;i<std::size(infantry);++i)
	{
		const auto& u = game.map.soldier.uniforms[i];
		const auto weapon = infantry[i].weapon;
		SoldierAnimation actor;
		std::vector<simplegl::Mat4> pose(u.Bind().size()), reference(pose.size());
		const auto matches = [&](const simplegl::AnimationClip& clip, float t) {
			clip.sample_clamped(t,reference);
			for (unsigned j=0;j<pose.size();++j)
				for (unsigned k=0;k<16;++k)
					if (std::abs(pose[j].values[k]-reference[j].values[k])>.0001f) return false;
			return true;
		};
		assert(u.idles.size()>=(Rank(i)==Rank::Paratrooper ? 1u : 3u));
		for (unsigned j=0;j<u.idles.size();++j)
		{
			const auto& clip = u.idles[j];
			const float middle = clip.duration*.5f;
			actor.Sample(u,pose,j*17.+middle,Motion::Standing,30,View::World,weapon);
			assert(matches(clip,middle));
			++gestures;
		}
		// A newly stopped soldier waits for a full gesture. The first-person
		// body never inherits a full-body gesture or a third-person weapon pose.
		actor.changed = 17.5;
		actor.Sample(u,pose,18,Motion::Standing,30,View::World,weapon);
		assert(matches(u.rest,float(std::fmod(18.,u.rest.duration))));
		actor.Sample(u,pose,18,Motion::Standing,.1f,View::FirstPerson,weapon);
		assert(matches(u.rest,float(std::fmod(18.,u.rest.duration))));
		const auto rank = Rank(i);
		if (rank<Rank::Sarge && weapon!=Weapon::None)
			CaptainGrips(game.map.soldier.uniforms[unsigned(Rank::Sarge)],u);
		else assert(u.captainFit.empty());
		const bool responds = rank==Rank::Grunt || rank==Rank::Sarge || rank==Rank::Scorch;
		assert(u.replies.size()==(responds ? 2u : rank==Rank::Radio ? 1u : 0u));
		for (unsigned j=0;j<u.replies.size();++j)
		{
			actor.reply = j;
			actor.replyAt = 18;
			actor.Sample(u,pose,18.5,Motion::Standing,30,View::World,weapon);
			assert(matches(u.replies[j],.5f));
			actor.Sample(u,pose,18.5,Motion::Standing,.1f,View::World,weapon);
			if (weapon!=Weapon::None) assert(matches(u.fire,.1f));
			actor.Sample(u,pose,18.5,Motion::Standing,30,View::FirstPerson,weapon);
			assert(matches(u.rest,float(std::fmod(18.5,u.rest.duration))));
		}
		actor.replyAt = -1;
		if (weapon==Weapon::None) continue;
		actor.aimChanged = 17;
		actor.Sample(u,pose,18,Motion::Standing,10,View::Aiming,weapon);
		assert(matches(u.raise,u.raise.duration));
		actor.Sample(u,pose,18,Motion::Standing,.1f,View::Aiming,weapon);
		assert(matches(u.fire,.1f));
		actor.Sample(u,pose,19,Motion::Standing,1.9f,View::Aiming,weapon);
		assert(matches(u.fire,u.fire.duration));
		actor.Sample(u,pose,19,Motion::Standing,std::max(.42f,u.fire.duration)+.1f,View::World,weapon);
		assert(matches(u.lower,.1f));

		// Kneeling weapon clips must leave the moving hips and feet alone.
		// Compare the weapon pose with a clean stride at the same two times.
		for (auto motion : {Motion::Walking,Motion::Running})
		{
			const auto sample = [&](double now) {
				actor.Sample(u,reference,now,motion,30,View::FirstPerson,weapon);
				actor.Sample(u,pose,now,motion,.1f,View::Aiming,weapon);
				float action = 0;
				for (unsigned j=0;j<pose.size();++j)
				{
					if (!u.bones[j] || u.bones[j]>=4) assert(pose[j].values==reference[j].values);
					else action = std::max(action,PoseDelta(pose[j],reference[j]));
				}
				assert(action>.01f);
				const auto pivot = simplegl::translation(u.waistCenter);
				const auto walking = reference[u.waistJoint]*pivot;
				const auto firing = pose[u.waistJoint]*pivot;
				for (int k=12;k<15;++k) assert(std::abs(walking.values[k]-firing.values[k])<.0001f);
			};
			sample(18.);
			const auto before = pose;
			sample(18.15);
			float leg = 0;
			for (unsigned j=0;j<pose.size();++j)
				if (u.bones[j]>=4) leg = std::max(leg,PoseDelta(pose[j],before[j]));
			assert(leg>.03f);
		}
	}
	assert(gestures==36);

	// Only direct clicks acknowledge. Selecting the whole squad, issuing
	// repeated clicks or taking control should never restart a gesture.
	auto& m = game.mission;
	auto& sarge = *m.roster[0].soldier;
	const auto point = game.map.yard.Surface({0,0,105});
	sarge.character.respawn(point);
	game.strategy.center = point;
	game.strategy.zoom = game.strategy.targetZoom = 45;
	game.SelectGroup(0);
	assert(sarge.animation.replyAt<0);
	m.ticks = 60;
	ClickAt(game,point);
	assert(m.roster[0].selected && sarge.animation.replyAt==1 && !sarge.animation.reply);
	m.ticks += 30;
	ClickAt(game,point);
	assert(sarge.animation.replyAt==1 && !sarge.animation.reply);
	m.ticks = 360;
	ClickAt(game,point);
	assert(sarge.animation.replyAt==6 && sarge.animation.reply==1);
	game.ToggleControl(0);
	assert(m.Local().animation.replyAt<0);
	game.ToggleControl();
	assert(sarge.animation.replyAt<0);
}

static void Specialists(Game& game)
{
	auto& m = game.mission;
	auto& force = m.armies[0];
	auto& barracks = force.Site(Facility::Barracks);
	assert(!m.Recruit(0) && !m.Upgrade(0));
	m.Construct(0,Structure::Barracks,{-10,0,110});
	m.RefreshRoutes();
	force.Site(Facility::HQ).level = 2;
	force.plastik = 1600;
	game.factories = {&game.mission.armies[0].Site(Facility::Barracks)};
	assert(!m.Recruit(0,Rank::Bazooka) && !m.Recruit(0,Rank::Scorch) && !m.Recruit(0,Rank::Sarge) && game.ActionCount()==4);
	game.Train(game.TrainingOption(3));
	assert(barracks.Upgrading() && force.plastik==1200 && !m.Upgrade(0));
	FastProduce(m,0,40);
	assert(barracks.Upgraded() && game.ActionCount()==int(Rank::Sarge));
	int budget = 1200;
	for (unsigned i=0;i<unsigned(Rank::Sarge);++i)
	{
		const auto rank = Rank(i);
		const auto& spec = Spec(rank);
		game.factories = {&game.mission.armies[0].Site(Facility::Barracks)};
		game.Train(game.TrainingOption(int(i)));
		budget -= spec.price;
		assert(force.plastik==budget);
		FastProduce(m,0,40);
		auto& member = m.roster[4+i];
		auto& unit = *member.soldier;
		assert(unit.rank==rank && unit.equipped_weapon==spec.weapon && unit.health==spec.health);
		const auto before = Portrait(game,unit);
		const auto phase = unit.animation.phase_offset;
		game.ToggleControl(4+int(i));
		assert(m.Local().rank==rank && m.Local().equipped_weapon==spec.weapon);
		assert(m.Local().animation.phase_offset==phase);
		// Exercise both local number keys and commands from a remote peer.
		for (int slot=0;slot<int(std::size(arsenal));++slot)
		{
			SDL_Event key{.type=SDL_EVENT_KEY_DOWN};
			key.key.scancode = slot ? SDL_Scancode(SDL_SCANCODE_1+slot-1) : SDL_SCANCODE_0;
			game.MissionEvent(key);
			game.Execute(0,{Action::Equip,slot});
			assert(m.Local().equipped_weapon==spec.weapon && m.Local().rounds==Spec(spec.weapon).capacity);
		}
		game.Draw();
		game.ToggleControl();
		assert(unit.rank==rank && member.Alive() && unit.equipped_weapon==spec.weapon);
		assert(unit.animation.phase_offset==phase);
		assert(Portrait(game,unit)==before);
		const float range = rank==Rank::Grenadier ? 21.f : 49.f;
		const auto shot = unit.FireRifle({0,1.6f,0},{0,-.6f,-range},true,m.map.rifle_random,true);
		assert(bool(shot)==(rank!=Rank::Sweeper));
		if (shot && Spec(shot->weapon).gravity)
		{
			const auto& gun = Spec(shot->weapon);
			const float t = (-range-shot->origin.z)/(gun.speed*shot->direction.z);
			const float y = shot->origin.y+t*shot->direction.y*gun.speed-.5f*gun.gravity*t*t;
			assert(std::abs(y-1)<.02f && t<gun.range/gun.speed);
		}
	}
	auto& sarge = *m.roster[0].soldier;
	const auto pistol = Portrait(game,sarge);
	// Exercise the first-person kit, then render the visible world model
	// after handing control back. Only the two M16 modes share a rig.
	std::vector<simplegl::Color> empty, rifle;
	for (int slot=0;slot<int(std::size(arsenal));++slot)
	{
		game.ToggleControl(0);
		game.Execute(0,{Action::Equip,slot});
		game.Draw();
		game.ToggleControl();
		const auto weapon = Weapon(slot);
		assert(sarge.rank==Rank::Sarge && sarge.equipped_weapon==weapon);
		const auto view = Portrait(game,sarge);
		if (weapon==Weapon::None) empty = view;
		else assert(view!=empty);
		if (weapon==Weapon::Rifle) rifle = view;
		else if (weapon==Weapon::Auto) assert(view==rifle);
		assert((view==pistol)==(weapon==Weapon::Sidearm));
	}
	game.ToggleControl(0);
	SDL_Event key{.type=SDL_EVENT_KEY_DOWN};
	key.key.scancode = SDL_SCANCODE_3;
	game.MissionEvent(key);
	game.ToggleControl();
	assert(sarge.rank==Rank::Sarge && sarge.equipped_weapon==Weapon::Bazooka);
	const auto armed = Portrait(game,sarge);
	assert(armed!=pistol);

	// The driver has a fixed seated pose. Dismounting must restore the
	// articulated uniform and the same two-handed bazooka pose.
	for (auto kind : {VehicleKind::Jeep,VehicleKind::Medic})
	{
		const auto pad = m.map.yard.Surface({kind==VehicleKind::Jeep ? -10.f : 10.f,0,99});
		auto& driver = *m.Deploy(0,{kind},pad,pad);
		auto* car = driver.tank;
		game.ToggleControl(int(&driver-m.roster.data()));
		game.Execute(0,{Action::Board});
		game.ToggleControl();
		assert(!car->crew[0]);
		game.ToggleControl(0);
		m.Local().character.respawn(pad+Vec3{3,0,0});
		game.Execute(0,{Action::Board});
		assert(game.vehicle==car && car->crew[0]==&m.roster[0]);
		game.Draw();
		game.Execute(0,{Action::Board});
		game.ToggleControl();
		assert(!car->crew[0] && Portrait(game,sarge)==armed);
	}
}

static void Scorch(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	army.Site(Facility::HQ).level = 2;
	m.Construct(0,Structure::Barracks,{-22,0,118});
	m.Construct(0,Structure::Barracks,{22,0,118});
	m.RefreshRoutes();
	auto& basic = army.Site(Facility::Barracks);
	auto& super = army.sites.back();
	const Recruitment card{.rank=Rank::Scorch};
	assert(!m.Train(0,basic,card));
	assert(m.Train(0,super,{.upgrade=true}) && !m.Train(0,super,card));
	FastProduce(m,0,40);
	const auto before = army.plastik;
	game.factories = {&basic,&super};
	game.Train(card,true);
	assert(army.plastik==before-card.Cost() && basic.queue.empty() && super.queue.size()==1);
	FastProduce(m,0,float(card.Seconds()));
	auto& member = m.roster[4];
	auto& unit = *member.soldier;
	assert(member.Alive() && unit.rank==Rank::Scorch && unit.equipped_weapon==Weapon::Flame);
	assert(unit.material==card.Cost() && unit.health==Spec(Rank::Scorch).health);
	assert(SoldierModel::Equipment(Rank::Sarge,Weapon::Flame)==unsigned(Rank::Scorch));

	// Approach from outside the hose's reach. A close pair should both be
	// hit by the same stream, without hurting the ally between them.
	const Vec3 start{-14,0,95}, end{6,0,95};
	unit.character.respawn(start);
	member.order = {start};
	const Recruitment observer{.rank=Rank::Sweeper};
	auto& opponent = *m.Deploy(1,observer,end,end);
	auto& neighbor = *m.Deploy(1,observer,end+Vec3{0,0,1},end+Vec3{0,0,1});
	// Keep the sweepers two metres apart and on Hold. Otherwise they
	// can step into melee and finish the fight before the flame arrives.
	auto& ally = *m.Deploy(0,observer,end-Vec3{2,0,0},end-Vec3{2,0,0});
	ally.order.hold = opponent.order.hold = neighbor.order.hold = true;
	Plastik total(m);
	Step(game,30);
	assert(unit.rounds==Spec(Weapon::Flame).capacity);
	game.ClearBuildingSelection();
	for (auto& u : m.roster) u.selected = &u==&member;
	game.OrderAt(end,Mission::teamSize+4);
	for (int i=0;i<270 && (opponent.Alive() || neighbor.Alive());++i)
	{
		Step(game,1);
		assert(m.blows.empty());
		total.Check(m);
	}
	assert(!opponent.Alive() && !neighbor.Alive() && ally.Alive() && ally.soldier->health==ally.soldier->MaxHealth());
	assert(unit.rounds<Spec(Weapon::Flame).capacity && unit.rounds>0);
	const int fuel = unit.rounds;
	game.ToggleControl(4);
	game.Execute(0,{Action::Equip,int(Weapon::Bazooka)});
	assert(m.Local().rank==Rank::Scorch && m.Local().equipped_weapon==Weapon::Flame);
	game.Draw();
	game.ToggleControl();
	assert(unit.rounds==fuel && unit.equipped_weapon==Weapon::Flame);
	unit.Kill();
	Step(game,1);
	total.Check(m);
	assert(game.map.remains.back().rank==Rank::Scorch && game.map.remains.back().worth==card.Cost());
}

// Real production commands, including grouped orders and out-of-date LAN
// selections. A completed upgrade belongs only to the surviving factory.
static void Workshop(Game& game)
{
	auto& m = game.mission;
	m.participants = 15;
	auto& army = m.armies[0];
	m.Construct(0,Structure::Garage,{30,0,134});
	m.Construct(0,Structure::Airfield,{-28,0,132});
	m.Construct(0,Structure::Barracks,{-10,0,118});
	m.Construct(0,Structure::Garage,{-36,0,108});
	m.RefreshRoutes();
	auto& basic = army.Site(Facility::Garage);
	auto& garage = army.sites.back();
	auto& strip = army.Site(Facility::Airfield);
	auto& barracks = army.Site(Facility::Barracks);
	assert(&basic!=&garage && garage.type==Facility::Garage);
	const Recruitment upgrade{.upgrade=true,.upgradeSite=Facility::Garage};
	const Recruitment bot{VehicleKind::Dumdum}, half{VehicleKind::Halftrack}, heli{VehicleKind::Huey};
	const Recruitment specialist{.rank=Rank::Bazooka};
	army.Site(Facility::HQ).level = 3;
	army.plastik = 1500;
	Plastik budget(m);
	game.factories = {&garage};
	assert(game.TrainingOption(4).Code()==upgrade.Code());
	assert(!m.Train(0,garage,bot) && !m.Train(0,strip,heli) && !m.Train(0,barracks,upgrade));
	assert(!m.Purchase(0,VehicleKind::Dumdum,basic.rally,true));
	assert(!m.Purchase(0,VehicleKind::Huey,strip.rally,true));
	assert(!m.Train(0,barracks,specialist));
	game.Train(upgrade);
	assert(garage.Upgrading() && !m.Train(0,garage,upgrade) && !m.Train(0,garage,bot));
	game.FactoryOrder(Action::Cancel,upgrade.Code());
	assert(!garage.Upgrading() && army.plastik==1500);
	game.Train(upgrade);
	FastProduce(m,0,39);
	assert(!army.SuperGarage() && !m.Train(0,strip,heli));
	FastProduce(m,0,1);
	assert(army.SuperGarage() && !basic.Upgraded() && !m.Train(0,basic,bot));
	assert(m.Purchase(0,VehicleKind::Dumdum,garage.rally,true));
	assert(!m.Train(0,barracks,specialist) && m.Train(0,strip,heli));
	assert(army.Cancel(strip,heli));
	// Neither garage accepts aircraft, even if a LAN peer targets it
	// directly. A grouped order trains exactly once per airfield.
	assert(heli.Site()==Facility::Airfield && !basic.Offers(heli) && !garage.Offers(heli));
	assert(!m.Train(0,garage,heli));
	game.Submit({Action::Train,heli.Code(),int(garage.building)});
	assert(garage.queue.empty());
	const ProductionMenu garageOnly(game.factories);
	for (int i=0;i<garageOnly.count;++i) assert(garageOnly.cards[unsigned(i)].order.Code()!=heli.Code());
	game.factories = {&basic,&garage,&barracks,&strip};
	game.Train(heli,true);
	assert(strip.queue.size()==1 && strip.queue.front().Code()==heli.Code());
	assert(basic.queue.empty() && garage.queue.empty() && army.Cancel(strip,heli));
	game.Train(bot,true);
	assert(garage.queue.size()==1 && basic.queue.empty());
	assert(m.Train(0,basic,half));
	budget.Check(m);
	FastProduce(m,0,40);
	auto& gun = m.roster[4];
	auto& robot = m.roster[5];
	assert(gun.tank && gun.tank->kind==VehicleKind::Halftrack && gun.tank->Seats()==2);
	assert(gun.tank->parts.tracks && gun.tank->parts.wheels && gun.tank->parts.wheelRadius>.5f);
	assert(robot.tank && robot.tank->Robot() && !robot.tank->Seats() && robot.soldier->parked);
	game.Draw();
	game.ToggleControl(5);
	assert(game.vehicle==robot.tank && !game.HasGunControl());
	m.Board(m.Local());
	assert(m.Local().mounted);
	m.Local().trigger = true;
	Step(game,1);
	assert(robot.tank->fuse>0 && robot.Alive());
	Step(game,18);
	assert(m.Strategic() && !game.vehicle && !robot.enlisted && gun.Alive());
	budget.Check(m);

	// Orders paid before the last Super garage falls can still be cancelled.
	assert(m.Train(0,strip,heli));
	m.DamageBuilding(garage.building,999);
	const auto& wreck = m.map.remains.back();
	assert(wreck.building && wreck.building->upgrade && wreck.partCount==wreck.building->islands+1);
	game.Draw();
	assert(!army.SuperGarage() && !m.Train(0,strip,heli) && army.Cancel(strip,heli));
	assert(!m.Train(0,garage,bot));
	budget.Check(m);
}

static void DemolitionRobot(Game& game)
{
	auto& m = game.mission;
	m.participants = 15;
	// Isolate blast damage from small arms at the nearby human base.
	for (auto& u : m.roster) if (u.enlisted) u.soldier->brain.cooldown = 3;
	// Ground defenses, armor and a friendly vehicle share the blast zone.
	const Vec3 at{0,0,98};
	auto& bot = *m.Deploy(0,{VehicleKind::Dumdum},at,at);
	auto& friendTruck = *m.Deploy(0,{VehicleKind::Truck},at+Vec3{-6,0,0},at);
	auto& enemy = *m.Deploy(1,{VehicleKind::Tank},at+Vec3{6,0,0},at);
	auto& air = *m.Deploy(1,{VehicleKind::Huey},at+Vec3{0,9,2},at);
	// Keep the two targets from destroying the bot during the fuse.
	enemy.tank->cooldown = air.tank->cooldown = 2;
	m.Construct(1,Structure::Garage,at+Vec3{0,0,11});
	auto& building = m.buildings.back();
	m.RefreshRoutes();
	Plastik budget(m);
	Step(game,6);
	assert(bot.Alive() && bot.tank->fuse);
	Step(game,18);
	assert(!bot.enlisted && building.health==building.MaxHealth()-55);
	assert(enemy.Alive() && enemy.tank->armor==4 && air.Alive() && air.tank->armor==air.tank->spec.armor);
	assert(friendTruck.tank->armor==friendTruck.tank->spec.armor);
	assert(m.armies[0].kills==0);
	budget.Check(m);
	// Auto-targeting prioritizes an aircraft even when armor is closer.
	const Vec3 p{0,0,82};
	auto& half = *m.Deploy(0,{VehicleKind::Halftrack},p,p);
	m.Act(int(&half-m.roster.data()));
	assert(!m.map.shots.empty() && half.tank->pitch>.2f);
}

static void VehicleMotion(Game& game)
{
	auto& m = game.mission;
	for (auto kind : groundVehicles)
	{
		const auto& rig = kind==VehicleKind::Tank ? m.map.tank : *m.map.models[unsigned(kind)-1];
		const auto& [left,right] = rig.nitro;
		assert(left.x<0 && right.x>0 && left.y>0 && left.z>0);
		assert(left.z==right.z && left.y==right.y && left.x==-right.x);
		assert(left.z<=rig.chassis.max.z+.1f && left.z>=rig.chassis.max.z-.25f);
	}
	const auto breakApart = [&](const Tank& v) {
		const auto live = v.PartTransforms(1);
		m.map.Wreck(v);
		const auto& wreck = m.map.remains.back();
		assert(wreck.partCount==3);
		// The chassis supplies the eventual PLASTIK pickup. A moving cab
		// or rocking fuselage must never move the physical landing point.
		const auto& box = v.parts.bounds[0];
		const auto body = v.Hull(1)*simplegl::translation((box.min+box.max)*.5f);
		assert(PoseDelta(wreck.bodies->transform(0),body)<.001f);
		assert(PoseDelta(wreck.Pose(0,1),live[0])<.003f);
		assert(wreck.attachments.size()==(v.Robot() ? 3u : 0u));
		for (unsigned i=0;i<wreck.attachments.size();++i)
			assert(PoseDelta(wreck.Pose(0,1)*wreck.attachments[i],live[i+3])<.003f);
		m.map.remains.clear();
		m.map.explosions.clear();
	};
	int x = -16;
	for (auto kind : {VehicleKind::Dumdum,VehicleKind::Bulldozer,VehicleKind::Truck,VehicleKind::Medic,VehicleKind::Jeep})
	{
		const auto at = m.map.yard.Surface({float(x),0,100});
		x += 8;
		auto& v = *m.Deploy(0,{kind},at,at)->tank;
		auto& path = v.patrol;
		assert(v.parts.motion.name=="move" && v.parts.motion.joint_count==(v.Robot() ? 6u : 3u));
		const auto drive = [&](int sign, int ticks) {
			for (int i=0;i<ticks;++i)
			{
				path.previous = path.position;
				path.position.z -= float(sign)*path.speed/60;
				v.Update(1.f/60);
			}
		};
		drive(1,13);
		const auto parts = v.PartTransforms(1);
		assert(v.moving==1 && v.phase>0 && PoseDelta(parts[0],v.Hull(1))>.001f);
		if (v.Builder()) assert(PoseDelta(parts[0],parts[2])>.04f);
		if (v.Robot())
			assert(PoseDelta(parts[1],parts[2])>.1f && PoseDelta(parts[4],parts[5])>.2f);
		breakApart(v);
		drive(-1,13);
		assert(std::abs(v.phase)<.001f);
		drive(1,12);
		const float stopped = v.phase;
		drive(0,12);
		assert(v.phase==stopped && v.moving==0 && PoseDelta(v.PartTransforms(1)[0],v.Hull(1))<.001f);
		if (v.Collector())
		{
			const auto rest = v.PartTransforms(1)[1];
			v.RememberPose();
			v.tipping = .12f;
			assert(PoseDelta(rest,v.PartTransforms(0)[1])<.0001f);
			const auto midway = v.PartTransforms(.5f)[1];
			assert(PoseDelta(rest,midway)>.02f && PoseDelta(midway,v.PartTransforms(1)[1])>.02f);
		}
		if (kind==VehicleKind::Jeep)
		{
			const auto straight = v.WheelPose(1);
			path.previous_heading = path.heading;
			path.heading += .05f;
			v.Update(1.f/60);
			const auto midway = v.WheelPose(.5f);
			assert(PoseDelta(straight[0],v.WheelPose(0)[0])<.0001f);
			assert(PoseDelta(straight[0],midway[0])>.01f && PoseDelta(midway[0],v.WheelPose(1)[0])>.01f);
			assert(PoseDelta(straight[2],midway[2])<.0001f);
		}
	}

	// The original helicopter rocks once and spins both rotors twice per
	// second. The nose sight is stabilized independently of all three.
	const Vec3 pad{0,12,112};
	auto& heli = *m.Deploy(0,{VehicleKind::Huey},pad,pad)->tank;
	const auto initial = heli.PartTransforms(1);
	const auto sight = heli.Shell();
	for (int tick=1;tick<=60;++tick)
	{
		heli.Update(1.f/60);
		const auto pose = heli.PartTransforms(1);
		if (tick==15)
		{
			assert(PoseDelta(pose[0],initial[0])>.01f);
			assert(PoseDelta(pose[1],initial[1])>1.9f && PoseDelta(pose[2],initial[2])>1.9f);
			breakApart(heli);
		}
		if (tick==60)
			for (unsigned i=0;i<3;++i) assert(PoseDelta(pose[i],initial[i])<.002f);
		assert(sight.origin==heli.Shell().origin && sight.direction==heli.Shell().direction);
	}
	// At 0.2x there are five draws per physics step. A propeller must
	// keep turning between them, including when its angle wraps.
	const auto runway = pad+Vec3{17,6,0};
	auto& plane = *m.Deploy(0,{VehicleKind::Plane},runway,runway)->tank;
	assert(plane.parts.bodyParts.size()==3);
	auto previous = plane.PartTransforms(1)[1];
	for (int tick=0;tick<30;++tick)
	{
		plane.Update(1.f/60);
		assert(PoseDelta(previous,plane.PartTransforms(0)[1])<.0001f);
		const auto middle = plane.PartTransforms(.5f)[1];
		assert(PoseDelta(previous,middle)>.1f);
		previous = plane.PartTransforms(1)[1];
		assert(PoseDelta(previous,middle)>.1f);
	}
	game.Draw();
}

static void Recoil(Game& game)
{
	auto& m = game.mission;
	auto& map = m.map;
	const auto length = [](Vec3 p) { return std::sqrt(dot(p,p)); };
	const auto at = [](const simplegl::Mat4& matrix,Vec3 p) {
		const auto v = (matrix*simplegl::translation(p)).values;
		return Vec3{v[12],v[13],v[14]};
	};
	unsigned index = 0;
	for (auto kind : {VehicleKind::Tank,VehicleKind::Jeep,VehicleKind::Huey,VehicleKind::Halftrack})
	{
		// Test recoil on the ramp and the lower ground, clear of the vertical rim.
		auto origin = map.yard.Surface({8.f+13*float(index++),0,kind==VehicleKind::Tank ? 54.f : 86.f});
		if (kind==VehicleKind::Huey) origin.y += 12;
		auto& tank = *m.Deploy(0,{kind},origin,origin)->tank;
		for (float angle : {0.f,std::numbers::pi_v<float>*.5f})
		{
			for (int i=0;i<40;++i) tank.Update(1.f/60);
			const auto before = at(tank.Hull(1),{});
			const float heading = tank.patrol.heading+angle;
			auto shot = tank.AimCannon(heading,.03f,true,false);
			assert(shot && tank.mount && !tank.AimCannon(heading,.03f,true,false));
			float recoil = 0, travel = 0, stroke = 0, rocking = 0;
			auto lastBarrel = tank.PartTransforms(1)[tank.BarrelIndex()];
			for (int i=0;i<150;++i)
			{
				tank.RememberPose();
				tank.Update(1.f/60);
				map.UpdateCollisions();
				map.Step(m.pilots);
				const auto delta = at(tank.Hull(1),{})-before;
				recoil = std::max(recoil,-dot(delta,shot->direction));
				travel = std::max(travel,length(delta));
				assert(tank.patrol.position==origin);
				const auto ray = tank.Shell();
				const auto poses = tank.PartTransforms(1);
				const auto& cannon = poses[tank.BarrelIndex()];
				if (i<25 && (kind==VehicleKind::Tank || kind==VehicleKind::Halftrack))
					assert(PoseDelta(lastBarrel,tank.PartTransforms(0)[tank.BarrelIndex()])<.001f);
				lastBarrel = cannon;
				assert(length(at(cannon,tank.parts.muzzle)-ray.origin)<.001f);
				assert(std::abs(1-length(ray.direction))<.001f);
				stroke = std::max(stroke,dot(shot->origin-ray.origin,shot->direction));
				rocking = std::max(rocking,PoseDelta(poses[0],tank.Hull(1)));
			}
			assert(recoil>.0005f && !tank.mount && travel<.4f);
			if (kind==VehicleKind::Tank || kind==VehicleKind::Halftrack)
			{
				assert(rocking>.01f && stroke>(kind==VehicleKind::Tank ? .6f : .12f));
				assert(length(tank.Shell().origin-shot->origin)<.001f);
			}
		}
	}
}

// Give Gray the other teams' starting banks, keeping the mission's fixed
// plastik total. Its depot has particularly little room for the left ramp.
static void Expansion(Game& game)
{
	auto& m = game.mission;
	m.participants = 7;
	m.difficulty = Difficulty::Normal;
	auto& army = m.armies[3];
	Plastik balance(m);
	for (unsigned side=0;side<3;++side)
	{
		army.plastik += m.armies[side].plastik;
		m.armies[side].plastik = 0;
	}
	int infantryLines = 0, vehicleLines = 0, parallel = 0;
	for (int tick=0;tick<420*60;++tick)
	{
		Step(game,1);
		balance.Check(m);
		if (tick%60) continue;
		int training = 0, assembling = 0, building = 0;
		for (const auto& site : army.sites)
		{
			if (!site.built || site.queue.empty() || site.Upgrading()) continue;
			if (site.type==Facility::Barracks) ++training;
			if (site.type==Facility::Garage) ++assembling;
		}
		for (const auto& [id,job] : m.projects)
			if (job.side==3 && job.assigned) ++building;
		infantryLines = std::max(infantryLines,training);
		vehicleLines = std::max(vehicleLines,assembling);
		parallel = std::max(parallel,building);
		assert(army.plastik>=0 && army.strength<=Mission::teamSize);
	}
	std::printf("Gray at 420s %d barracks, %d garages, %d projects in parallel, %d trained, %d trips, %d PLASTIK\n",
		infantryLines,vehicleLines,parallel,army.trained,army.trips,army.plastik);
	assert(infantryLines>=2 && vehicleLines>=2 && parallel>=2);
	assert(army.trained>=22 && army.trips>=7 && army.plastik<1000);
}

// A helicopter approaching from the right and infantry on the left need
// different guns. Count paid sites before they acquire collision boxes.
static void Perimeter(Game& game)
{
	auto& m = game.mission;
	m.armies[0].Site(Facility::HQ).level = 2;
	Plastik balance(m);
	m.participants = 14;
	m.difficulty = Difficulty::Normal;
	m.ticks = 100*60;
	auto& bank = m.armies[0].plastik;
	for (const auto post : {Vec3{-6,0,86},Vec3{6,0,86}})
	{
		assert(m.Deploy(0,{VehicleKind::Bulldozer},post,post));
		bank -= Recruitment{VehicleKind::Bulldozer}.Cost();
	}
	auto& infantryman = m.roster[Mission::teamSize+1];
	const auto spawn = infantryman.Position();
	infantryman.Actor().character.respawn({-54,0,130});
	const Vec3 patrol{94,12,130};
	auto& aircraft = *m.Deploy(1,{VehicleKind::Huey},patrol,patrol);
	m.armies[1].plastik -= Recruitment{VehicleKind::Huey}.Cost();
	const int truck = Recruitment{VehicleKind::Truck}.Cost();
	const int budget = truck+Cost(Structure::Turret)+Cost(Structure::Tower);
	m.armies[2].plastik += bank-budget;
	bank = budget;
	auto& bot = m.commanders[0];
	bot.nextBuild = m.ticks+60*60;
	m.UpdateVision();
	assert(!ArmyReport(m,0).flanks[1].air);
	Spotter scout(m,0,{44,0,130});
	bot.Update(m,0);
	assert(m.projects.size()==1 && bank==budget-Cost(Structure::Turret));
	const auto& gun = m.projects.begin()->second;
	assert(gun.type==Structure::Turret && gun.point.x>0);
	bot.Update(m,0);
	assert(m.projects.size()==2 && bank==truck);
	const auto& tower = m.projects.rbegin()->second;
	assert(tower.type==Structure::Tower && tower.point.x<0);
	balance.Check(m);

	// Withdraw the raiders and verify both crews can still reach the road.
	m.participants = 15;
	infantryman.Actor().character.respawn(spawn);
	aircraft.order = {{18,12,-122}};
	for (int i=0;i<60*45 && !m.projects.empty();++i)
	{
		Step(game,1);
		balance.Check(m);
	}
	assert(m.projects.empty());
	const auto& routes = m.tracks.Distances(m.tracks.Index(m.Ground({0,0,82},true)));
	for (int slot : {4,5})
	{
		const auto cell = m.tracks.Index(m.Ground(m.Position(slot),true));
		assert(routes[unsigned(cell)]<10000);
	}
}

// A debug wall can surround the whole base before its first dozer exists.
// Charge the fixture to the other banks so the opening ledger still balances.
static void Encircled(Game& game, unsigned side, bool diagonal, bool hostile, bool broke)
{
	auto& m = game.mission;
	Plastik balance(m);
	const auto home = game.map.Home(side);
	const auto f = Front(game.map.Facing(side,0)), r = Front(game.map.Facing(side,1));
	const auto owner = hostile ? side^1 : side;
	std::optional<Spotter> scout;
	if (hostile) scout.emplace(m,owner,home);
	// Start with the nearby toys exhausted. A successful trip must
	// collect outside and return through the new door.
	for (auto& source : game.map.yard.resources)
		if (dot(source.point-home,source.point-home)<65*65)
		{
			auto& recipient = m.armies[side^1];
			(source.kind==ResourceKind::Energy ? recipient.energy : recipient.plastik) += source.remaining;
			source.remaining = 0;
			game.map.physics.remove_kinematic_box(source.body);
		}
	const auto center = home+r*2;
	const std::array<Vec3,4> corners = diagonal ?
		std::array<Vec3,4>{center+f*36,center+r*36,center-f*32,center-r*36} :
		std::array<Vec3,4>{center+f*28+r*32,center+f*28-r*32,center-f*24-r*32,center-f*24+r*32};
	unsigned donor = 0;
	for (unsigned i=0;i<4;++i)
	{
		const auto run = m.PlanWall(owner,corners[i],corners[(i+1)%4]);
		for (unsigned j=0;j<run.sections;++j)
		{
			const auto at = run.Section(game.map,j);
			while (donor==side || m.armies.at(donor).plastik<2*Cost(Structure::Wall)) ++donor;
			m.armies[donor].plastik -= Cost(Structure::Wall);
			assert(!m.FootprintError(int(owner),at,Structure::Wall));
			m.Construct(owner,Structure::Wall,at,run.turns);
		}
	}
	scout.reset();
	m.RefreshRoutes();
	auto& army = m.armies[side];
	if (broke)
	{
		m.armies[side^1].plastik += army.plastik;
		army.plastik = 0;
	}
	balance.Check(m);
	const auto connected = [&] {
		const auto pass = Access(Team(side));
		auto& grid = m.tracks;
		const auto inside = grid.Index(grid.NearestOpen(home+f*6,pass));
		return grid.Distances(inside,pass)[unsigned(grid.Index(f*-78))]<10000;
	};
	assert(!connected());
	m.participants = 15u^(1u<<side);
	m.difficulty = Difficulty::Normal;
	int ordered = 0, opened = 0;
	bool crossed = false, focused = false;
	for (int i=0;i<60*160;++i)
	{
		Step(game,1);
		balance.Check(m);
		const auto jobs = std::ranges::count_if(m.projects,[](const auto& item){ return item.second.type==Structure::Door; });
		assert(jobs+m.doors.size()<=1);
		if (jobs && !ordered) ordered = m.ticks;
		if (!opened && m.ticks%30==0 && connected()) opened = m.ticks;
		for (const auto& u : std::span(m.roster).subspan(side*Mission::teamSize,Mission::teamSize))
		{
			if (!u.Alive()) continue;
			if (u.order.structure>=0 && m.buildings[unsigned(u.order.structure)].type==Structure::Wall) focused = true;
			if (u.tank && u.tank->Collector() && dot(u.Position()-home,u.Position()-home)>48*48) crossed = true;
		}
		if (opened && (hostile || broke || (crossed && army.trips))) break;
	}
	std::fprintf(stderr,"Side %u order %d exit %d doors %zu focused %d crossed %d trips %d\n",
		side,ordered,opened,m.doors.size(),focused,crossed,army.trips);
	assert(opened);
	if (hostile || broke)
	{
		assert(!ordered && m.doors.empty() && (!hostile || focused));
		if (broke) assert(std::ranges::count_if(m.buildings,[](auto& b){return !b.health;})<=3);
		return;
	}
	assert(ordered && m.doors.size()==1 && crossed && army.trips);
	const auto& gate = m.buildings[m.doors.begin()->first];
	assert(unsigned(gate.side)==side && bool(gate.facing%2)==diagonal);
	game.Draw();
}

// An open perimeter is not an emergency. Keep a short barricade intact,
// and buy a shortcut through a long detour only after securing supplies.
static void Shortcut(Game& game)
{
	auto& m = game.mission;
	Plastik balance(m);
	auto& army = m.armies[0];
	auto& bank = army.plastik;
	m.participants = 14;
	auto& bot = m.commanders[0];
	auto& other = m.armies[1].plastik;
	auto build = [&](Vec3 p, Structure type) {
		assert(m.CanBuild(0,p,type));
		m.Construct(0,type,p);
		bank -= Cost(type);
	};
	for (auto& body : m.map.tanks) body.actor->haul.automatic = false;
	const Vec3 start{0,0,120};
	auto& worker = *m.Deploy(0,{VehicleKind::Bulldozer},start,start);
	bank -= Recruitment{VehicleKind::Bulldozer}.Cost();
	build({-18,0,114},Structure::Barracks);
	for (int x=-2;x<=6;x+=4) build({float(x),0,98},Structure::Wall);
	m.RefreshRoutes();
	const auto check = [&] {
		ExitPlan exit;
		return RestoreExit(m,0,ArmyReport(m,0),exit);
	};
	assert(bank>=200 && !check());
	for (int x=-34;x<=34;x+=4)
		if (x<-2 || x>6) build({float(x),0,98},Structure::Wall);
	m.RefreshRoutes();
	other += bank-199;
	bank = 199;
	assert(bank<200 && !check() && !worker.work);
	other -= 200;
	bank += 200;
	m.ticks = 10*60;
	const int before = bank;
	bot.Update(m,0);
	const auto id = worker.work;
	assert(id && m.projects.at(id).type==Structure::Door && bank==before-Cost(Structure::Door));
	worker.LeaveWork();
	assert(check() && worker.work==id && bank==before-Cost(Structure::Door));
	m.participants = 15;
	for (int i=0;i<1200 && !m.projects.empty();++i)
	{
		Step(game,1);
		balance.Check(m);
	}
	assert(m.doors.size()==1 && !check() && m.projects.empty());
}

// Bracket a low gun with two separate paid wings. Unlike the tower,
// the pillbox must have an unobstructed line at ground level.
static void GunCover(Game& game)
{
	auto& m = game.mission;
	m.armies[0].Site(Facility::HQ).level = 2;
	Plastik ledger(m);
	m.ticks = 200*60;
	for (auto& body : game.map.tanks) body.actor->haul.automatic = false;
	const auto home = m.map.Home(0), f = Front(game.map.Facing(0,0)), r = Front(game.map.Facing(0,1));
	const auto yard = m.Ground(home+f*12,true);
	assert(m.Deploy(0,{VehicleKind::Bulldozer},yard,yard));
	const auto at = Snap(home+r*44+f*12,Structure::Pillbox);
	assert(m.CanBuild(0,at,Structure::Pillbox));
	const auto id = m.buildings.size();
	m.Construct(0,Structure::Pillbox,at);
	auto& bank = m.armies[0].plastik;
	bank -= Recruitment{VehicleKind::Bulldozer}.Cost()+Cost(Structure::Pillbox);
	m.RefreshRoutes();
	for (float flank : {1.f,-1.f})
	{
		m.participants = 0;
		const int saved = bank;
		if (flank<0)
		{
			assert(!Fortify(m,m.buildings[id],119,false));
			assert(!Fortify(m,m.buildings[id],120,true));
		}
		assert(Fortify(m,m.buildings[id],120,false));
		const auto& job = m.projects.begin()->second;
		assert(job.sections==3 && bank==saved-job.Value());
		for (auto p : job.wallPath)
			assert(dot(p-at,r)*flank>=6 && dot(p-at,f)>=6);
		m.participants = 15;
		for (int t=0;t<3600 && !m.projects.empty();++t)
		{
			Step(game,1);
			ledger.Check(m);
		}
		assert(m.projects.empty());
	}
	m.participants = 0;
	const auto& gun = m.buildings[id];
	assert(!Fortify(m,gun,bank,false));
	const auto eye = gun.SightOrigin();
	for (auto lane : {f,r,r*-1})
	{
		// On Hill the road rises above a horizontal ray before 20 m.
		const auto chest = m.map.yard.Surface(at+lane*20)+Vec3{0,1.2f,0};
		assert(!m.map.physics.cast_ray(eye,chest-eye,nullptr,{&gun.body,1}));
	}
}

// Reuse one clear site to isolate the choice of layout from terrain.
// Pay and cancel through the regular construction API on every trial.
static void WallPatterns(Game& game)
{
	auto& m = game.mission;
	Plastik balance(m);
	m.participants = 0;
	m.difficulty = Difficulty::Hard;
	m.ticks = 180*60;
	const auto home = m.map.Home(0);
	const auto f = Front(game.map.Facing(0,0)), r = Front(game.map.Facing(0,1));
	const auto yard = m.Ground(home+f*12,true);
	assert(m.Deploy(0,{VehicleKind::Bulldozer},yard,yard));
	const auto at = Snap(home-r*26+f*26,Structure::Tower);
	assert(m.CanBuild(0,at,Structure::Tower));
	m.Construct(0,Structure::Tower,at);
	const auto& gun = m.buildings.back();
	m.RefreshRoutes();
	auto& bank = m.armies[0].plastik;
	bank -= Recruitment{VehicleKind::Bulldozer}.Cost()+Cost(Structure::Tower);
	const auto saved = bank;
	auto& bot = m.commanders[0];
	const auto layout = [&](unsigned plan) {
		bot.layout = plan;
		assert(Fortify(m,gun,bank,false));
		const auto& [id,job] = *m.projects.begin();
		assert(job.side==0 && job.sections==5 && job.type==Structure::Wall);
		assert(bank==saved-5*Cost(Structure::Wall));
		assert(!Fortify(m,gun,bank,false) && m.projects.size()==1);
		balance.Check(m);
		auto points = job.wallPath;
		m.EndProject(id,Mission::ProjectEnd::Cancelled);
		assert(bank==saved);
		balance.Check(m);
		return points;
	};
	std::vector<std::vector<Vec3>> profiles;
	std::vector<Vec3> starts;
	for (unsigned plan=0;plan<64;++plan)
	{
		const auto line = layout(plan);
		assert(line==layout(plan));
		if (std::ranges::find(starts,line.front())==starts.end()) starts.push_back(line.front());
		std::vector<Vec3> shape;
		for (unsigned i=0;i<line.size();++i)
		{
			assert(dot(line[i]-gun.point,f)>=10);
			if (!i) continue;
			const auto d = line[i]-line[i-1];
			assert(dot(d,r)==-cellSize && std::abs(dot(d,f))<=cellSize);
			shape.push_back({d.x,0,d.z});
		}
		if (std::ranges::find(profiles,shape)==profiles.end()) profiles.push_back(shape);
	}
	assert(profiles.size()>=6 && starts.size()>=4);

	// Only a confirmed live bearing should turn a new wall toward the
	// outside flank. The same plan faces the road again after expiry.
	auto& report = bot.contact;
	report.enemy = 1;
	report.origin = gun.point-r*90;
	report.impact = gun.point;
	report.until = m.ticks+60;
	const auto road = layout(0);
	report.confirmed = true;
	const auto flank = layout(0);
	assert(flank!=road);
	for (auto p : flank) assert(dot(p-gun.point,r)<0);
	report.until = m.ticks;
	assert(layout(0)==road);

	// A legal cell can still be the last way to load a stain. Keep the
	// working route and build the screen one row closer to the tower.
	const auto block = m.PlanWall(0,road.front(),road.front());
	assert(SuitableSite(m,block) && PreservesAccess(m,block));
	bank -= 30;
	m.map.Spill(block.point,30,{});
	m.UpdateVision();
	const auto stain = m.Stock(m.map.deposits.back().scrapId);
	const auto lane = DepotLane(m.tracks,m.map.navigation,m.buildings[0],yard);
	assert(lane && LoadingBay(m.tracks,lane->entry,stain,Access(Team::Green)));
	assert(SuitableSite(m,block) && !PreservesAccess(m,block));
	assert(Fortify(m,gun,bank,false));
	const auto& alternative = m.projects.begin()->second;
	assert(std::ranges::find(alternative.wallPath,block.point)==alternative.wallPath.end());
	balance.Check(m);
}

// Build in all four home orientations. Test the real tower and sandbags,
// including an interior breach that costs just one replacement section.
static void TowerCover(Game& game)
{
	auto& m = game.mission;
	Plastik balance(m);
	m.difficulty = Difficulty::Hard;
	m.ticks = 160*60;
	for (auto& body : game.map.tanks) body.actor->haul.automatic = false;
	std::array<Vec3,4> breach{};
	std::array<unsigned,4> tower{};
	const auto order = [&](unsigned side) {
		// Isolate construction from production. No other facility or
		// reinforcement is due during this decision.
		ArmyReport report(m,side);
		report.bases.fill(2);
		report.fighters = 8;
		report.trucks = report.dozers = 2;
		auto& bot = m.commanders[side];
		bot.nextBuild = 0;
		ProduceArmy(m,bot,side,Strategy{.reaction=2,.construction=9,.trucks=2},report,m.ticks/60);
	};
	const auto finish = [&] {
		m.participants = 15;
		for (int i=0;i<45*60 && !m.projects.empty();++i)
		{
			Step(game,1);
			balance.Check(m);
		}
		assert(m.projects.empty());
	};
	m.participants = 0;
	for (unsigned side=0;side<4;++side)
	{
		const auto home = game.map.Home(side);
		const auto f = Front(game.map.Facing(side,0)), r = Front(game.map.Facing(side,1));
		const auto post = m.Ground(home+f*12,true);
		assert(m.Deploy(side,{VehicleKind::Bulldozer},post,post));
		auto& bank = m.armies[side].plastik;
		bank -= Recruitment{VehicleKind::Bulldozer}.Cost();
		// A pickup on Hose occupies Blue's first choice.
		auto gun = Snap(home-r*26+f*26,Structure::Tower);
		if (!m.CanBuild(int(side),gun,Structure::Tower)) gun = gun+f*cellSize;
		assert(m.CanBuild(int(side),gun,Structure::Tower));
		tower[side] = unsigned(m.buildings.size());
		m.Construct(side,Structure::Tower,gun);
		bank -= Cost(Structure::Tower);
		m.RefreshRoutes();
		const int initial = bank;
		order(side);
		assert(m.projects.size()==side+1);
		const auto& job = m.projects.rbegin()->second;
		assert(job.side==side && job.type==Structure::Wall && job.sections==5);
		assert(bank==initial-job.Value() && bank>=Recruitment{VehicleKind::Truck}.Cost());
		breach[side] = job.Section(game.map,2);
		for (unsigned k=0;k<job.sections;++k)
			assert(dot(job.Section(game.map,k)-home,r)<=-14 && dot(job.Section(game.map,k)-gun,f)>0);
	}
	finish();

	m.participants = 0;
	for (unsigned side=0;side<4;++side)
	{
		const auto f = Front(game.map.Facing(side,0)), home = game.map.Home(side);
		const auto pass = Access(Team(side));
		const auto& field = m.tracks.Distances(m.tracks.Index(m.tracks.NearestOpen(home+f*6,pass)),pass);
		for (auto point : BaseRoads(game.map,side))
		{
			assert(game.map.yard.Contains(point));
			assert(field[unsigned(m.tracks.Index(m.tracks.NearestOpen(point,pass)))]<10000);
	}
		const auto wall = std::ranges::find_if(m.buildings,[&](const auto& b) {
			return b.Ready() && b.type==Structure::Wall && b.point==breach[side];
		});
		assert(wall!=m.buildings.end());
		const auto& gun = m.buildings[tower[side]];
		const auto low = wall->point+Vec3{0,1.2f,0};
		std::optional<std::size_t> hit;
		assert(m.map.physics.cast_ray(low-f*4,f*8,&hit) && hit==wall->body);
		const auto eye = gun.SightOrigin();
		const auto target = m.map.yard.Surface(wall->point+f*16)+Vec3{0,1.2f,0};
		assert(!m.map.physics.cast_ray(eye,target-eye,nullptr,{&gun.body,1}));
		m.DamageBuilding(unsigned(wall-m.buildings.begin()),10000);
		const int initial = m.armies[side].plastik;
		order(side);
		assert(m.projects.size()==side+1);
		const auto& patch = m.projects.rbegin()->second;
		assert(patch.type==Structure::Wall && patch.sections==1 && patch.point==breach[side]);
		assert(m.armies[side].plastik==initial-Cost(Structure::Wall));
	}
	finish();
	for (unsigned side=0;side<4;++side) assert(m.walls.Friendly(breach[side],side));

	// Once the frontal screen is repaired, the same crew can wire an
	// exposed flank. The post must actually connect after construction.
	m.participants = 0;
	for (unsigned side=0;side<4;++side)
	{
		const auto& gun = m.buildings[tower[side]];
		assert(!Fortify(m,gun,Cost(Structure::WirePost),false));
		if (!Fortify(m,gun,250,false)) continue;
		const auto& job = m.projects.rbegin()->second;
		assert(job.type==Structure::WirePost && m.CanLink(gun.point,job.point));
		assert(!Fortify(m,gun,250,false));
	}
	const auto placed = m.projects.size();
	assert(placed>=2);
	finish();
	assert(m.wires.size()==placed);
}

// Isolate the last investment of a well-equipped base. Give the planner
// a full production report but use actual funds, builders and terrain.
static void Flanks(Game& game)
{
	auto& m = game.mission;
	for (auto& army : m.armies) army.Site(Facility::HQ).level = 2;
	Plastik balance(m);
	m.difficulty = Difficulty::Normal;
	m.ticks = 200*60;
	for (auto& body : game.map.tanks) body.actor->haul.automatic = false;
	for (unsigned flank : {0u,1u})
	{
		m.participants = 0;
		for (unsigned side=0;side<4;++side)
		{
			const auto f = Front(game.map.Facing(side,0)), r = Front(game.map.Facing(side,1));
			if (!flank)
			{
				const auto post = game.map.Home(side)+f*35;
				assert(m.Deploy(side,{VehicleKind::Bulldozer},post,post));
				m.armies[side].plastik -= Recruitment{VehicleKind::Bulldozer}.Cost();
			}
			// Move each gun off the default layout. One flank is reacting
			// to a raid before the normal fortification window.
			const auto outward = r*(flank ? 1.f : -1.f);
			const auto gun = Snap(game.map.Home(side)+outward*36+f*16,Structure::Pillbox);
			assert(m.CanBuild(int(side),gun,Structure::Pillbox));
			m.Construct(side,Structure::Pillbox,gun);
			m.armies[side].plastik -= Cost(Structure::Pillbox);
			m.RefreshRoutes();
			ArmyReport report(m,side);
			report.bases.fill(2);
			report.trucks = report.dozers = 2;
			report.fighters = 8;
			for (auto& wing : report.flanks) wing.pillbox = wing.tower = 1;
			if (flank) report.flanks[flank].danger = 2;
			const auto budget = m.armies[side].plastik;
			ProduceArmy(m,m.commanders[side],side,Strategy{.reaction=4,.construction=14,.trucks=2,.reserve=budget-220},report,flank ? 100 : 200);
			assert(m.projects.size()==side+1);
			const auto& job = m.projects.rbegin()->second;
			assert(job.side==side && job.type==Structure::Wall && job.sections==3);
			assert(m.armies[side].plastik==budget-job.Value());
			const auto run = job.Section(game.map,2)-job.Section(game.map,0);
			assert(dot(run,f)==2*cellSize && dot(run,r)==(flank ? -cellSize : cellSize));
			for (unsigned i=0;i<job.sections;++i)
			{
				const auto at = job.Section(game.map,i)-gun;
				assert(dot(at,f)>=6 && dot(at,outward)>=6 && dot(at,at)<22*22);
			}
		}
		m.participants = 15;
		for (int i=0;i<2500 && !m.projects.empty();++i)
		{
			Step(game,1);
			balance.Check(m);
		}
		assert(m.projects.empty());
	}
	assert(std::ranges::count_if(m.buildings,[](const auto& b) {
		return b.type==Structure::Wall && b.Ready();
	})==24);
}

// An idle neighbor gives the squad a clear approach, so reaching it is a
// reproducible check of the orders, movement and actual combat together.
static void Raid(Game& game)
{
	auto& m = game.mission;
	m.participants = 14;
	m.difficulty = Difficulty::Normal;
	auto& raid = m.commanders[0].raid;
	Plastik balance(m);
	bool gathered = false, arrived = false, attacked = false;
	for (int i=0;i<60*275 && !m.Finished();++i)
	{
		Step(game,1);
		balance.Check(m);
		if (arrived && attacked && (m.armies[2].eliminated || m.armies[3].eliminated)) break;
		if (!raid.units) continue;
		assert(raid.start==2 || raid.start==3);
		const auto target = game.map.yard.homes[unsigned(raid.start)];
		for (unsigned slot=0;slot<Mission::teamSize;++slot)
		{
			if (!raid.units.Contains(unsigned(slot))) continue;
			auto& u = m.roster[slot];
			if (!u.Alive()) continue;
			assert(!u.tank || u.tank->Combat());
			gathered |= raid.gather>m.ticks && u.order.structure<0;
			const auto delta = u.Position()-target;
			arrived |= dot(delta,delta)<60*60;
			attacked |= u.order.structure>=0;
		}
	}
	assert(gathered && arrived && attacked);
	assert(m.armies[0].kills || std::ranges::any_of(m.buildings,[](const auto& b){
		return b.side && b.health<b.MaxHealth();
	}));
}

static void CommanderCare(Game& game)
{
	auto& m = game.mission;
	m.participants = 14;
	for (auto& v : m.map.tanks) v.actor->haul.automatic = false;
	auto& army = m.armies[0];
	auto& bot = m.commanders[0];
	const Vec3 post{-14,0,90};
	auto& worker = *m.Deploy(0,{VehicleKind::Bulldozer},post,post);
	auto& patient = m.roster[1].Actor();
	patient.health = 1;
	m.ticks = 45*60;
	const int truck = fleet[unsigned(VehicleKind::Truck)].price;
	army.plastik = truck+Cost(Structure::Clinic);
	Plastik balance(m);
	// Every level can buy a clinic with exactly the truck reserve left.
	for (unsigned level=0;level<std::size(difficulties);++level)
	{
		m.difficulty = Difficulty(level);
		bot = {};
		bot.Update(m,0);
		assert(army.plastik==truck && worker.work && m.projects.at(worker.work).type==Structure::Clinic);
		balance.Check(m);
		if (level+1<std::size(difficulties)) m.EndProject(worker.work,Mission::ProjectEnd::Cancelled);
	}
	bool routed = false;
	for (int i=0;i<3000 && patient.health<patient.MaxHealth();++i)
	{
		Step(game,1);
		routed |= m.roster[1].clinicGoal.has_value();
		balance.Check(m);
	}
	assert(routed && patient.health==patient.MaxHealth() && !worker.work);

	// Both structures are beyond the local radius. The farther HQ takes
	// priority over the depot, then the same crew can restore the depot.
	const auto hq = army.Site(Facility::HQ).building;
	const auto far = m.Ground({-24,0,84},true);
	auto& path = worker.tank->patrol;
	path.position = path.previous = path.target = far;
	worker.order = {far};
	army.plastik += 205;
	m.armies[1].plastik -= 205;
	m.DamageBuilding(0,9);
	m.DamageBuilding(hq,30);
	bot.Update(m,0);
	assert(worker.order.repair==int(hq) && army.plastik==truck+205);
	for (int i=0;i<3000 && army.plastik>truck;++i)
	{
		Step(game,1);
		balance.Check(m);
	}
	assert(m.buildings[hq].health==150 && m.buildings[0].health==36 && army.plastik==truck);

	// An available medic should choose a wounded soldier over a healthy escort.
	const Vec3 yard{0,0,90};
	auto& medic = *m.Deploy(0,{VehicleKind::Medic},yard,yard);
	patient.health = 1;
	bot.nextSquads = 0;
	bot.Update(m,0);
	assert(medic.order.escort==1);
}

static void Medic(Game& game)
{
	auto& m = game.mission;
	auto& force = m.armies[0];
	auto& map = game.map;
	m.Construct(0,Structure::Garage,{30,0,134});
	m.RefreshRoutes();
	game.factories = {&game.mission.armies[0].Site(Facility::Garage)};
	assert(game.ActionCount()==5);
	game.Train(game.TrainingOption(2));
	auto& garage = force.Site(Facility::Garage);
	assert(garage.queue.size()==1 && garage.queue[0].vehicle==VehicleKind::Medic);
	assert(force.plastik==2000-fleet[unsigned(VehicleKind::Medic)].price);
	FastProduce(m,0,30);
	auto& u = m.roster[4];
	auto& jeep = *u.tank;
	assert(jeep.Medic() && !jeep.Armed() && jeep.crew[0]==&u && jeep.Seats()==1);
	auto& infantryman = *m.roster[1].soldier;
	auto& rival = *m.roster[Mission::teamSize+1].soldier;
	auto& truck = *m.roster[3].tank;
	auto& hq = m.buildings[force.Site(Facility::HQ).building];
	auto park = [&](Tank& vehicle, Vec3 at) {
		vehicle.patrol.target = vehicle.patrol.position = vehicle.patrol.previous = at;
		for (auto id : vehicle.colliders) map.physics.set_kinematic_pose(id,at+Vec3{0,1,0},vehicle.patrol.heading);
	};
	park(jeep,{0,0,100});
	park(truck,{10,0,100});
	infantryman.character.respawn({-10,0,100});
	rival.character.respawn({0,0,94});
	rival.health = infantryman.health = 1;
	const auto obstacle = map.physics.add_kinematic_box({-5,2,100},{1,3,3});
	m.Assist(jeep);
	assert(infantryman.health==1 && rival.health==1 && !jeep.aidUntil);
	map.physics.remove_kinematic_box(obstacle);
	jeep.Damage(5);
	m.Assist(jeep);
	assert(infantryman.health==2 && rival.health==1 && jeep.aidUntil==35);
	truck.Damage(9);
	m.Assist(jeep);
	assert(truck.armor==5 && infantryman.health==2 && jeep.armor==6);
	rival.character.respawn(rival.spawn);
	park(jeep,{9,0,124});
	Plastik balance(m);
	m.DamageBuilding(force.Site(Facility::HQ).building,7);
	jeep.aidUntil = 0;
	m.Assist(jeep);
	assert(hq.health==hq.MaxHealth()-7 && !jeep.aidUntil);
	balance.Check(m);
	game.SelectGroup(9);
	assert(u.selected);
	game.ToggleControl();
	assert(game.vehicle==&jeep && !game.HasGunControl());
	Step(game,90);
	assert(hq.health==hq.MaxHealth()-7);
	balance.Check(m);
	game.Draw();
	game.ToggleControl();
	park(jeep,{8,0,100});
	u.order = {u.Position()};
	m.roster[3].order = {truck.patrol.position};
	truck.haul.automatic = false;
	game.SelectGroup(9);
	game.Submit({Action::Escort,3});
	assert(u.order.escort==3 && !m.Escort(0,16,Mission::teamSize));
	game.SelectGroup(8);
	game.OrderAt({-18,0,90});
	Step(game,600);
	assert(u.order.escort==3 && u.Position().x<0 && truck.armor==truck.spec.armor);
	truck.Damage(100);
	Step(game,1);
	assert(u.order.escort<0);

	// A damaged HQ must not pull the AI medic away from the field.
	m.ticks = 60*60;
	m.commanders[0].Update(m,0);
	assert(u.order.escort>=0 && m.roster[unsigned(u.order.escort)].Alive());
}

static void ArcFire(Game& game)
{
	auto& m = game.mission;
	game.ToggleControl(0);
	auto& p = m.Local();
	p.character.respawn({0,0,117});
	p.yaw = 0;
	p.buttons = Player::Aim;
	auto& shots = game.shot_effects;
	for (auto weapon : {Weapon::Frag,Weapon::Mortar})
	{
		p.Tick(2.f);
		p.Equip(weapon);
		p.cooldown = p.recoil = p.reload = 0;
		p.pitch = .35f;
		const int before = p.rounds;
		const auto slot = shots.projectiles.size();
		game.Fire(p,true);
		assert(p.rounds==before && slot==shots.projectiles.size());
		const auto eye = p.View(1).eye;
		const float distance = weapon==Weapon::Frag ? 19.f : 43.f;
		p.pitch = -std::atan2(eye.y,distance);
		const auto target = p.ArcTarget(m);
		const auto arc = p.Launch(eye,target-eye,true,0,0,true);
		assert(arc && std::abs(target.z-(117-distance))<.1f);
		const Trajectory guide(m,*arc);
		const auto predicted = guide.points[guide.count-1];
		const auto error = target-predicted;
		assert(dot(error,error)<.03f);
		// An overhang cuts the arc while leaving the line of sight clear.
		const auto roof = game.map.physics.add_kinematic_box({0,2.16f,114},{3,.2f,4});
		const Trajectory shortPath(m,*arc);
		assert(shortPath.seconds<guide.seconds && p.ArcTarget(m)==target);
		game.map.physics.remove_kinematic_box(roof);
		const auto random = game.random;
		game.Draw();
		assert(game.random==random && p.rounds==before);
		game.Fire(p,true);
		assert(shots.projectiles[slot].direction==arc->direction);
		int ticks = 0;
		do { shots.Update(m,1.f/60); ++ticks; }
		while (!shots.projectiles.empty() && ticks<320);
		assert(shots.impacts.size()==1 && std::abs(float(ticks)/60-guide.seconds)<.03f);
		const auto delta = shots.impacts[0].position-predicted;
		assert(dot(delta,delta)<.03f);
	}
}

// Real driving and four successive pours. Destroy the only builder
// while all four sites are growing, then check the final HP and price.
static void TowerQueue(Game& game)
{
	auto& m = game.mission;
	m.participants = 15;
	for (auto& v : m.map.tanks) v.actor->haul.automatic = false;
	const Vec3 start{-9,0,80};
	auto& worker = *m.Deploy(0,{VehicleKind::Bulldozer},start,start);
	m.UpdateVision();
	game.SelectGroup(7);
	Plastik ledger(m);
	const auto first = m.nextProject;
	const auto before = m.buildings.size();
	const auto bank = m.armies[0].plastik;
	for (Vec3 point : {Vec3{-14,0,94},{0,0,96},{12,0,102},{6,0,114}})
		assert(m.Build(0,point,Structure::Tower,false,{},0,1,true));
	const auto step = [&] { game.MissionStep(1.f/60); ledger.Check(m); };
	const auto& site = m.projects.at(first);
	for (int i=0;i<600 && !site.setup;++i) step();
	assert(site.setup==1 && !site.Started());
	const int arrival = m.ticks;
	for (unsigned i=1;i<site.SetupTicks();++i)
	{
		assert(!site.Started() && m.buildings.size()==before);
		assert(worker.tank->bladeCycle==site.SetupFraction());
		if (i==20)
		{
			const auto lifted = worker.tank->PartTransforms(1);
			worker.tank->bladeCycle = 0;
			const auto idle = worker.tank->PartTransforms(1);
			assert(PoseDelta(lifted[0],idle[0])<.001f && PoseDelta(lifted[2],idle[2])>.1f);
			worker.tank->bladeCycle = site.SetupFraction();
		}
		step();
	}
	assert(site.Started() && site.Health()==1 && worker.work==first+1);
	assert(m.ticks==arrival+int(site.SetupTicks())-1 && worker.tank->bladeCycle==0);
	for (int i=0;i<900 && worker.work;++i) step();
	assert(!worker.work && m.projects.size()==4);
	for (const auto& [id,job] : m.projects) assert(job.Started() && !job.assigned);
	const int last = m.ticks, duration = site.Duration();
	m.KillSelected(0,UnitMask::One(4));
	assert(!worker.Alive());
	for (int i=0;i<=duration && !m.projects.empty();++i) step();
	assert(m.projects.empty() && m.ticks==last+duration-1);
	assert(m.armies[0].plastik==bank-4*Cost(Structure::Tower) && m.buildings.size()==before+4);
	for (const auto& tower : std::span(m.buildings).subspan(before))
		assert(tower.Ready() && tower.type==Structure::Tower && tower.health==tower.MaxHealth());
}

// Draw only the effects pass. Check actual pixels so an invisible material,
// a misplaced socket or a hidden source cannot pass on a draw count alone.
static void IndustryEffects(Game& game)
{
	using namespace simplegl;
	auto& m = game.mission;
	auto& renderer = game.renderer;
	const auto size = renderer.framebuffer_size();
	auto cam = game.strategy;
	const Vec3 center{0,0,96};
	cam.center = center;
	cam.zoom = 23;
	cam.Orbit(-cam.yaw,.71f-cam.pitch);
	const auto vp = cam.Projection(game.Width());
	const PhongLighting sun{};
	DrawContext view{game.scene,vp,cam.View().eye,sun,1,{},2.17};
	const auto render = [&] {
		std::vector<Color> pixels(unsigned(size.width*size.height));
		renderer.begin({0,0,0});
		game.map.industry.Draw(view,m);
		renderer.read_pixels(pixels);
		renderer.end();
		return pixels;
	};
	const auto empty = render();
	assert(std::ranges::none_of(empty,[](Color c){return c.r || c.g || c.b;}));
	auto& dozer = *m.Deploy(0,{VehicleKind::Bulldozer},center,center)->tank;
	const auto exhaust = render();
	assert(exhaust!=empty && render()==exhaust);
	view.seconds += .23;
	assert(render()!=exhaust);
	dozer.armor = 0;
	assert(render()==empty);

	auto& truck = *m.Deploy(0,{VehicleKind::Truck},center,center)->tank;
	const auto idle = render();
	assert(idle!=empty);
	truck.cargo = 100;
	const auto loaded = render();
	assert(loaded!=idle);
	truck.haul.progress = 65;
	truck.haul.beam = center+Vec3{8,1,0};
	const auto gathering = render();
	assert(gathering!=loaded);
	Vision sight;
	sight.Initialize(200);
	view.sight = &sight;
	assert(render()==empty);
	sight.Reveal(center,5);
	sight.Resolve();
	assert(render()==loaded);
	view.sight = nullptr;
	truck.cargoKind = ResourceKind::Energy;
	const auto electricity = render();
	assert(electricity!=gathering);
	truck.haul.progress = 0;
	assert(render()!=electricity);
	truck.cargo = 0;
	assert(render()==idle);
	truck.armor = 0;

	// The blade stroke only reveals a pool to the owner. The first
	// pour turns it into a visible, damageable site subject to fog.
	auto& job = m.projects[m.nextProject++];
	job = {Structure::Tower,center};
	job.setup = job.SetupTicks()/3;
	assert(render()==empty);
	job.setup = job.SetupTicks()-1;
	assert(render()!=empty);
	job.side = 1;
	assert(render()==empty);
	job.setup = 0;
	job.progress = job.Required()/2;
	const auto bubbles = render();
	assert(bubbles!=empty && render()==bubbles);
	view.seconds += .28;
	assert(render()!=bubbles);
	Vision hidden;
	hidden.Initialize(200);
	view.sight = &hidden;
	assert(render()==empty);
	view.sight = nullptr;
	job.blocker = Construction::Blocker::Funds;
	assert(render()==empty);
	m.projects.clear();

	for (const auto kind : {Structure::Barracks,Structure::Garage})
	{
		m.Construct(0,kind,center);
		const auto foam = render();
		assert(foam!=empty);
		view.seconds += .31;
		assert(render()!=foam);
		auto& b = m.buildings.back();
		b.project = 1;
		assert(render()==empty);
		b.project = b.health = 0;
		assert(render()==empty);
	}
}

static void Effects(Game& game)
{
	auto& fx = game.shot_effects;
	fx.Add({{-16,5,100},{.957826f,-.287348f,0},Team::Green,false,Weapon::Bazooka});
	int ticks = 0;
	while (!fx.projectiles.empty() && ticks++<300) fx.Update(game.mission,1.f/60);
	assert(ticks==24 && fx.impacts.size()==1 && fx.impacts[0].blast==6 && fx.nextBurst==1);
	assert(std::abs(fx.impacts[0].position.y)<.001f);
	assert(fx.projectiles.empty() && std::abs(fx.impacts[0].position.x-2.f/3)<.001f);
	for (int i=0;i<100;++i)
	{
		if (i==3 || i==12 || i==35 || i==68) game.Draw();
		fx.Update(game.mission,1.f/60);
		assert(fx.impacts.empty());
	}
	assert(fx.bursts[0].blast.radius==0);
	// The crater has an independent, bounded lifetime. Recycling effects
	// during mass demolition must never create new damage events.
	const auto seed = game.map.rifle_random;
	const auto balance = Plastik(game.mission).Total();
	for (unsigned i=0;i<90;++i)
	{
		const auto kind = i%3==0 ? Explosion::Vehicle : i%3==1 ? Explosion::Building : Explosion::Demolition;
		fx.Explode({{float(i%10)*8-40,.045f,82+float(i/10)*8},6,kind});
	}
	for (int i=0;i<220;++i)
	{
		if (i==1 || i==50 || i==105 || i==173) game.Draw();
		fx.Update(game.mission,1.f/60);
	}
	for (const auto& burst : fx.bursts) assert(!burst.blast.radius);
	for (const auto& mark : fx.marks) assert(mark.life>26);
	fx.Update(game.mission,27.f);
	for (const auto& mark : fx.marks) assert(mark.life<=0);
	assert(game.map.rifle_random==seed && Plastik(game.mission).Total()==balance);
}

static void Mines(Game& game)
{
	auto& m = game.mission;
	auto& force = m.armies[0];
	const Vec3 start{0,0,92};
	m.Deploy(0,{VehicleKind::Jeep},start,start);
	game.SelectGroup(4);
	assert(m.roster[4].selected);
	SDL_Event key{.type=SDL_EVENT_KEY_DOWN};
	key.key.scancode = SDL_SCANCODE_X;
	game.MissionEvent(key);
	game.MissionEvent(key);
	assert(m.mines.size()==1 && force.plastik==2000-Spec(Trap::Mine).plastik);
	const auto target = m.mines[0].point;
	assert(m.mines[0].Visible(0) && !m.mines[0].Visible(1));
	auto& enemy = *m.roster[Mission::teamSize+1].soldier;
	enemy.character.respawn(target);
	m.Sweep();
	assert(m.mines.size()==1 && enemy.health==4);
	m.ticks = Mine::armTicks;
	enemy.character.respawn(target+Vec3{8,0,0});
	m.Deploy(1,{.rank=Rank::Sweeper},target+Vec3{15,0,0},target);
	auto& scout = *m.roster[Mission::teamSize+4].soldier;
	m.Sweep();
	assert(m.mines.size()==1 && m.mines[0].Visible(1) && !m.mines[0].Visible(2));
	enemy.character.respawn(target);
	scout.character.respawn(target+Vec3{6,0,0});
	m.Sweep();
	assert(m.mines.empty() && enemy.health==4);
	assert(Plastik(m).clumps==Spec(Trap::Mine).plastik);
	scout.character.respawn(target+Vec3{50,0,0});
	m.ticks = 480;
	game.ToggleControl(4);
	game.MissionEvent(key);
	assert(m.mines.size()==1 && force.plastik==2000-Spec(Trap::Mine).plastik*2);
	m.ticks += Mine::armTicks;
	m.roster[1].soldier->character.respawn(target+Vec3{0,0,1});
	enemy.character.respawn(target+Vec3{10,0,0});
	m.Sweep();
	assert(m.mines.size()==1);
	enemy.character.respawn(target);
	m.Sweep();
	assert(m.mines.empty() && !enemy.health && m.roster[1].Actor().health==4);
	assert(Plastik(m).clumps==2*Spec(Trap::Mine).plastik);
	assert(m.armies[1].mineAlert>m.ticks && m.map.explosions.size()==1);
	Step(game,1);
	assert(game.shot_effects.nextBurst==1 && force.plastik==2000-Spec(Trap::Mine).plastik*2);
	game.Draw();
}

static void SpecialTraps(Game& game)
{
	auto& m = game.mission;
	auto& force = m.armies[0];
	const auto at = m.Ground({0,0,100});
	auto& layer = *m.Deploy(0,{VehicleKind::Jeep},at,at);
	auto& armor = *m.Deploy(1,{VehicleKind::Tank},at+Vec3{11,0,0},at);
	auto& sky = *m.Deploy(1,{VehicleKind::Huey},at+Vec3{0,12,0},at);
	auto& victim = m.roster[Mission::teamSize+1].Actor();
	Plastik ledger(m);
	const auto key = [&](SDL_Keymod mod) {
		SDL_Event event{.type=SDL_EVENT_KEY_DOWN};
		event.key.scancode = SDL_SCANCODE_X;
		event.key.mod = mod;
		game.MissionEvent(event);
	};
	game.SelectGroup(4);
	assert(layer.selected && !(Command{Action::Plant,3}).Valid());
	key(SDL_KMOD_SHIFT);
	assert(m.mines.size()==1 && m.mines.front().kind==Trap::Glue && force.plastik==1900);
	const auto target = m.mines.front().point;
	victim.character.respawn(target);
	m.ticks = Mine::armTicks;
	game.strategy.center = target;
	m.UpdateVision();
	game.Draw();
	m.Sweep();
	assert(m.mines.empty() && victim.glue.Stuck() && armor.tank->glue.Stuck());
	assert(!layer.tank->glue.ticks && !sky.tank->glue.ticks);
	assert(!armor.tank->AimCannon(0,0,true,false));
	const auto old = armor.tank->patrol.position;
	m.driving.Drive(m,*armor.tank,Player::ForwardKey,.1f);
	assert(old==armor.tank->patrol.position);
	game.Draw();
	Player player(game.map.physics,Team::Tan);
	m.Take(player,Mission::teamSize+1);
	assert(player.controlled==Mission::teamSize+1 && player.glue.Stuck());
	assert(!player.FireRifle(target,{1,0,0},false,game.random));
	m.Release(player);
	assert(victim.glue.Stuck());
	for (int i=0;i<Glue::duration;++i)
	{
		victim.Tick(1.f/60);
		armor.tank->Update(1.f/60);
		if (i==Glue::duration-91) assert(std::abs(victim.glue.Speed()-.5f)<.01f);
	}
	assert(victim.glue.Speed()==1 && !armor.tank->glue.ticks);
	ledger.Check(m);

	m.ticks += Glue::duration;
	force.energy -= 801;
	assert(!m.Plant(layer,Trap::Tacks) && force.plastik==1900);
	force.energy += 801;
	game.ToggleControl(4);
	key(SDL_KMOD_CTRL);
	assert(m.mines.size()==1 && m.mines.front().kind==Trap::Tacks);
	assert(force.plastik==1800 && force.energy==800 && force.spentEnergy==200);
	m.ticks += Mine::armTicks;
	m.Sweep();
	assert(victim.health==victim.MaxHealth() && armor.tank->armor==armor.tank->spec.armor);
	armor.tank->patrol.position = target;
	m.Sweep();
	assert(!armor.tank->armor && m.mines.size()==1 && m.mines.front().Visible(1));
	assert(layer.tank->armor && sky.tank->armor);
	auto* sweeper = m.Deploy(1,{.rank=Rank::Sweeper},target+Vec3{5,0,0},at);
	assert(sweeper);
	ledger = Plastik(m);
	m.Sweep();
	assert(m.mines.empty());
	ledger.Check(m);
}

static void Audio(Game& game)
{
	simplegl::AudioEngine offline({.device=false});
	auto& bank = game.battlefield;
	assert(!bank.enabled);
	game.LoadAudio(offline);
	const auto check = [&](simplegl::Sound& sound, bool audible=true) {
		assert(sound && sound.duration_seconds()>.1);
		std::array<float,4096> samples;
		float peak = 0;
		sound.play();
		for (int i=0;i<20;++i)
		{
			offline.render(samples);
			for (float sample : samples)
			{
				assert(std::isfinite(sample));
				peak = std::max(std::abs(sample),peak);
			}
		}
		assert(audible ? peak>.002f : peak<.00001f);
		sound.stop();
	};
	for (auto& track : bank.clips) { check(track.clear[0]); check(track.muffled[0]); }
	for (auto& track : bank.voices) check(track);
	for (auto& track : game.impacts) check(track.clear[0]);
	for (auto& track : game.hurts) check(track.clear[0]);
	assert(game.session.volume.music==0 && game.session.volume.sfx==100);
	game.ApplyVolume();
	check(game.music,false);
	for (int gain : {0,100})
	{
		game.session.volume = {gain,100-gain};
		game.ApplyVolume();
		check(game.music,gain==0);
		check(bank.voices[0],gain!=0);
	}
	game.session.volume = {};
	game.ApplyVolume();
	game.music = {};
	game.Submit({Action::Move,-1,-1,2,4,115});
	assert(bank.voices[Soundscape::Move].is_playing());
	game.mission.sounds.push_back({Mission::SoundEvent::Complete,game.Listener().eye-Vec3{0,1,0}});
	game.PlayEvents();
	assert(bank.clips[Soundscape::Complete].next_clear);
	for (int i=0;i<8;++i) game.mission.sounds.push_back({Mission::SoundEvent::Refill,game.Listener().eye-Vec3{0,1,0}});
	game.PlayEvents();
	assert(bank.clips[Soundscape::Refill].next_clear==1);
	game.mission.sounds.clear();
	auto& m = game.mission;
	m.HitVehicle(*m.roster[Mission::teamSize+3].tank,Team::Green,1);
	assert(m.alarm.Best(m.ticks)<0);
	m.HitVehicle(*m.roster[3].tank,Team::Tan,1);
	game.PlayEvents();
	assert(bank.voices[Soundscape::TruckHit].is_playing() && m.alarm.reports[unsigned(m.alarm.Best(m.ticks))].kind==Alarm::Truck);
	m.HitVehicle(*m.roster[3].tank,Team::Tan,1);
	assert(!m.alarm.call);
	const auto& hq = m.buildings[m.armies[0].Site(Facility::HQ).building];
	m.Strike(Team::Gray,hq.body,hq.point,1,0);
	game.PlayEvents();
	assert(bank.voices[Soundscape::BaseHit].is_playing());
	m.HitVehicle(*m.roster[3].tank,Team::Tan,1);
	const auto& priority = m.alarm.reports[unsigned(m.alarm.Best(m.ticks))];
	assert(priority.kind==Alarm::Home && priority.point==hq.point && !m.alarm.call);
	SDL_Event key{};
	key.type = SDL_EVENT_KEY_DOWN;
	key.key.scancode = SDL_SCANCODE_F7;
	game.MissionEvent(key);
	assert(game.strategy.center.x==hq.point.x && game.strategy.center.z==hq.point.z);
	game.Draw();
	game.AddShot({game.Listener().eye,{1,0,0},Team::Green,true});
	assert(bank.clips[Soundscape::Cannon].next_clear);
}

// A disconnected loading bay may stay unnoticed for several full games.
// Check every start before a truck can remove the first obstacle.
static void Hose(Game& game)
{
	auto& m = game.mission;
	auto& map = game.map;
	Plastik ledger(m);
	CheckPickups(map.yard,5);
	assert(map.yard.resources.size()==14 && ledger.sources==34000 && ledger.Total()==46600 && ledger.energySources==34000 && ledger.Energy()==37200);
	assert(map.yard.Surface({}).y<map.yard.waterline);
	assert(!m.CanBuild(0,{},Structure::Wall));
	assert(m.tracks.blocked[unsigned(m.tracks.Index({}))]);
	assert(!map.navigation.blocked[unsigned(map.navigation.Index({}))]);
	// A route that detours through the opposite ford would exceed 500 m.
	for (float x : {-156.f,156.f})
	{
		const auto north = m.tracks.NearestOpen({x,0,-44});
		const auto south = m.tracks.NearestOpen({x,0,44});
		const auto& trips = m.tracks.Distances(m.tracks.Index(north));
		assert(trips[unsigned(m.tracks.Index(south))]*m.tracks.step<160);
	}
	for (unsigned side=0;side<4;++side)
	{
		const auto pass = Access(Team(side));
		const auto& hq = m.buildings[m.armies[side].Headquarters().building];
		assert(hq.point==map.Headquarters(Team(side)));
		const auto home = map.Home(side);
		assert(std::abs(home.x)>100 && std::abs(home.z)>100);
		const auto truck = m.Position(int(side)*Mission::teamSize+3);
		assert(DepotLane(m.tracks,map.navigation,m.buildings[side],truck));
		for (unsigned i=0;i<map.yard.resources.size();++i)
		{
			const auto toy = m.Stock(int(i)+1);
			assert(toy.amount>0 && LoadingBay(m.tracks,truck,toy,pass));
		}
		const auto& paths = map.navigation.Distances(map.navigation.Index(home),pass);
		for (unsigned other=0;other<4;++other)
			assert(paths[unsigned(map.navigation.Index(map.Home(other)))]<=anyRoute);
	}
	game.Draw();
	for (int tick=0;tick<60*120;++tick)
	{
		Step(game,1);
		ledger.Check(m);
	}
	for (const auto& army : m.armies) assert(army.delivered>=300);
	game.Draw();
	std::puts("Four bases, 56 truck routes, opening deliveries and PLASTIK conservation passed");
}

static void Starts(Game& game)
{
	auto& map = game.map;
	auto& m = game.mission;
	auto slots = map.starts;
	std::ranges::sort(slots);
	assert((slots==std::vector<unsigned>{0,1,2,3}));
	constexpr int plastik[]{54600,46600}, energy[]{19200,37200};
	const Plastik budget(m);
	assert(budget.Total()==plastik[unsigned(game.session.level)] && budget.Energy()==energy[unsigned(game.session.level)]);
	for (unsigned side=0;side<4;++side)
	{
		const auto home = map.Home(side);
		const auto front = Front(map.Facing(side,0));
		const auto enemy = m.commanders[side].OpeningTarget(m,side);
		assert(enemy!=map.starts[side] && (map.starts[side]^1u)!=enemy);
		assert(dot(home,front)<0);
		const auto& hq = m.buildings[m.armies[side].Headquarters().building];
		assert(hq.point==map.Headquarters(Team(side)) && hq.facing==map.Facing(side,0));
		const auto& depot = m.buildings[side];
		assert(depot.side==int(side) && depot.facing==hq.facing);
		for (const auto& source : map.yard.resources)
		{
			const auto d = depot.point-source.shape.center;
			const auto gap = std::max(std::abs(d.x)-source.shape.half.x,std::abs(d.z)-source.shape.half.z);
			assert(gap>=HalfFootprint(Structure::Depot)+fleet[unsigned(VehicleKind::Truck)].clearance);
		}
		const int first = int(side)*Mission::teamSize;
		const auto lane = DepotLane(m.tracks,map.navigation,depot,m.Position(first+3));
		assert(lane && lane->entry!=lane->exit);
		for (int i=0;i<4;++i)
			assert(GroundDistance(m.Position(first+i),home)<20);
		if (side==m.Side()) assert(GroundDistance(game.strategy.center,home+front*8)<.1f);
	}
	std::printf("Starts %u%u%u%u\n",map.starts[0],map.starts[1],map.starts[2],map.starts[3]);
	game.Draw();
}

bool YardCheck(Game& game, std::string_view name)
{
	if (name=="starts") Starts(game);
	else if (name=="progression") Progression(game);
	else if (name=="melt") Melt(game);
	else if (name=="energy") Energy(game);
	else if (name=="radio") Radio(game);
	else if (name=="radioai") RadioAI(game);
	else if (name=="hose") Hose(game);
	else if (name=="conquest" || name=="draw") Conquest(game,name=="draw");
	else if (name=="gnomes") Gnomes(game);
	else if (name=="pursuit") Pursuit(game);
	else if (name=="routes") Routes(game);
	else if (name=="workerlanes") WorkerLanes(game);
	else if (name=="workergap") WorkerGap(game);
	else if (name=="unitgaps") UnitGaps(game);
	else if (name=="truckqueue") TruckQueue(game);
	else if (name=="wallslots") WallSlots(game);
	else if (name=="hairpin") Hairpin(game);
	else if (name=="junction") Junction(game);
	else if (name=="passing") Passing(game);
	else if (name=="narrowcolumn") NarrowColumn(game);
	else if (name=="minimap") Chart(game);
	else if (name=="wires") Wires(game);
	else if (name=="walls") Walls(game);
	else if (name=="joins") Joins(game);
	else if (name=="doors") Doors(game);
	else if (name=="grid") OpenGrid(game);
	else if (name=="repair") AutoRepair(game);
	else if (name=="autobuild") AutoBuild(game);
	else if (name=="builders") Builders(game);
	else if (name=="teams") DebugTeams(game);
	else if (name=="boarding") AutoBoard(game);
	else if (name=="clinic") ClinicPulse(game);
	else if (name=="radar") Radar(game);
	else if (name=="tents") Tents(game);
	else if (name=="retreat") Retreat(game);
	else if (name=="ammo") AmmoRuns(game);
	else if (name=="clearance") Clearance(game);
	else if (name=="factories") Factories(game);
	else if (name=="groups") FactoryGroups(game);
	else if (name=="exits") Exits(game);
	else if (name=="foundations") Foundations(game);
	else if (name=="conservation") Conservation(game);
	else if (name=="clumps") FlyingPlastik(game);
	else if (name=="salvage") Salvage(game);
	else if (name=="lines") OrderLines(game);
	else if (name=="hauling") Hauling(game);
	else if (name=="extraction") Extraction(game);
	else if (name=="priority") PickupPriority(game);
	else if (name=="topup") TopUp(game);
	else if (name=="machinery") Machinery(game);
	else if (name=="passages") Passages(game);
	else if (name=="lane") LoadingLane(game);
	else if (name=="driving") DriveDepot(game);
	else if (name=="nitro") Nitro(game);
	else if (name=="cliffs") Cliffs(game);
	else if (name=="jumpsave") JumpSave(game);
	else if (name=="contacts") BuildingContacts(game);
	else if (name=="ramps") Ramps(game);
	else if (name=="depots") Depots(game);
	else if (name=="bounds") SalvageBounds(game);
	else if (name=="spill") TruckWreck(game);
	else if (name=="salvageai") SalvageAI(game);
	else if (name=="recovery") Recovery(game);
	else if (name=="rescue") Rescue(game);
	else if (name=="soldiers") SoldierClips(game);
	else if (name=="specialists") Specialists(game);
	else if (name=="scorch") Scorch(game);
	else if (name=="mines") Mines(game);
	else if (name=="traps") SpecialTraps(game);
	else if (name=="workshop") Workshop(game);
	else if (name=="dumdum") DemolitionRobot(game);
	else if (name=="motors") VehicleMotion(game);
	else if (name=="recoil") Recoil(game);
	else if (name=="expansion") Expansion(game);
	else if (name=="perimeter") Perimeter(game);
	else if (name=="encircled") Encircled(game,1,false,false,false);
	else if (name=="diamond") Encircled(game,3,true,false,false);
	else if (name=="blockade") Encircled(game,2,false,true,false);
	else if (name=="breakout") Encircled(game,0,false,false,true);
	else if (name=="shortcut") Shortcut(game);
	else if (name=="flanks") Flanks(game);
	else if (name=="wallpatterns") WallPatterns(game);
	else if (name=="guncover") GunCover(game);
	else if (name=="towercover") TowerCover(game);
	else if (name=="raid") Raid(game);
	else if (name=="care") CommanderCare(game);
	else if (name=="medic") Medic(game);
	else if (name=="arcs") ArcFire(game);
	else if (name=="effects") Effects(game);
	else if (name=="pour") TowerQueue(game);
	else if (name=="industry") IndustryEffects(game);
	else if (name=="audio") Audio(game);
	else return false;
	std::printf("%.*s passed\n",int(name.size()),name.data());
	return true;
}
