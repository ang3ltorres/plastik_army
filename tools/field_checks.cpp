#include "game.hpp"
#include "plastik.hpp"
#include "simulation.hpp"
#include "spotter.hpp"
#include <numbers>

#include <SDL3/SDL.h>
#include <algorithm>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <cmath>
#include <cstdio>
#include <string_view>

using simplegl::Vec3;
static constexpr int tanStart = Mission::teamSize;

static void Stand(Mission& m, int index, Vec3 p)
{
	auto& member = m.roster[unsigned(index)];
	p = m.map.yard.Surface(p);
	member.Actor().character.respawn(p);
	member.soldier->brain = {};
	member.order = {p};
}

static void Advance(Game& game, int ticks)
{
	for (int i=0;i<ticks;++i) game.MissionStep(1.f/60);
}

static void Pedestrians(Game& game)
{
	auto& m = game.mission;
	auto& unit = m.roster[1];
	for (auto& other : m.roster)
		if (other.tank) other.tank->haul.automatic = false;

	// Bring each vehicle to the same crossing. The walker must pass it
	// without borrowing it or changing its orders.
	const Vec3 post{};
	const auto pass = [&](VehicleKind kind, float lane, float heading) {
		auto& vehicle = game.map.SpawnVehicle(Team::Tan,kind,post);
		vehicle.haul.automatic = false;
		vehicle.patrol.heading = vehicle.patrol.previous_heading = heading;
		game.map.UpdateCollisions();
		const Vec3 goal{lane,0,13};
		Stand(m,1,{lane,0,-13});
		unit.selected = unit.order.commanded = true;
		unit.order.goal = goal;
		for (int i=0;i<1100;++i)
		{
			Advance(game,1);
			if (std::hypot(unit.Position().x-lane,unit.Position().z-goal.z)<1.25f) break;
		}
		assert(unit.Alive() && unit.order.goal==goal);
		assert(std::hypot(unit.Position().x-lane,unit.Position().z-goal.z)<1.25f);
		assert(vehicle.patrol.position==post && !vehicle.crew[0]);
		vehicle.patrol.previous = vehicle.patrol.position = vehicle.patrol.target = {48,0,12.f*int(kind)};
	};
	for (auto kind : groundVehicles) pass(kind,0,.4f);
	pass(VehicleKind::Huey,0,0);
	// Approach between the tail and wing of a parked plane.
	pass(VehicleKind::Plane,-2.5f,4.1887902f);
}

static void WorkerTraffic(Game& game)
{
	auto& m = game.mission;
	const Vec3 post{-76,0,-152};
	const auto start = post-Vec3{0,0,8}, goal = post+Vec3{0,0,48};
	auto& dozer = *m.Deploy(0,{VehicleKind::Bulldozer},start,start);
	auto& guard = *m.Deploy(0,{VehicleKind::Tank},post,post);
	const auto station = post+Vec3{0,0,12};
	Stand(m,0,station);
	Stand(m,1,post+Vec3{0,0,24});
	game.map.UpdateCollisions();
	game.SelectGroup(7);
	game.OrderAt(goal);
	assert(dozer.order.goal==goal);
	float gap = 100, swing = 0;
	bool yielding = false, captainMoved = false;
	for (int tick=0;tick<780;++tick)
	{
		Advance(game,1);
		const auto at = dozer.Position(), delta = guard.Position()-at;
		// No sideways detour, even when the tank has to turn on the spot.
		assert(std::abs(at.x-post.x)<.01f);
		gap = std::min(gap,std::hypot(delta.x,delta.z));
		swing = std::max(swing,std::abs(guard.Position().x-post.x));
		yielding |= m.roster[1].order.Yielding();
		captainMoved |= std::abs(m.roster[0].Position().x-post.x)>3;
	}
	assert(dozer.Position().z>goal.z-1 && gap>=7.5f && swing>8 && yielding);
	assert(!guard.order.Yielding() && guard.order.goal==post);
	assert(GroundDistance(guard.Position(),post)<1);
	// An idle human captain normally skips AI movement. The return to
	// his station still needs steering until he actually stops.
	const auto& captain = m.roster[0];
	assert(captainMoved && !captain.order.Yielding() && !captain.order.commanded);
	assert(captain.soldier->brain.velocity==Vec3{});
	assert(GroundDistance(captain.Position(),station)<1);

	// The towers leave an 8 m pull-off on either side. A fixed 10 m
	// sidestep fails here. The truck's center ray also misses the tank.
	const Vec3 lane{-64,0,120};
	const auto bay = lane+Vec3{3.5f,0,0};
	for (float x : {-16.f,16.f}) m.Construct(0,Structure::Tower,lane+Vec3{x,0,0});
	m.RefreshRoutes();
	const Vec3 approach = lane+Vec3{0,0,-16};
	auto& truck = *m.Deploy(0,{VehicleKind::Truck},approach,approach);
	auto& parked = *m.Deploy(0,{VehicleKind::Tank},bay,bay);
	game.map.UpdateCollisions();
	dozer.selected = false;
	truck.selected = true;
	game.OrderAt(lane+Vec3{0,0,36});
	gap = 100;
	swing = 0;
	for (int tick=0;tick<720;++tick)
	{
		Advance(game,1);
		const auto d = truck.Position()-parked.Position();
		assert(std::abs(truck.Position().x-lane.x)<.01f);
		gap = std::min(gap,std::hypot(d.x,d.z));
		swing = std::max(swing,parked.Position().x-lane.x);
	}
	assert(truck.Position().z>=lane.z+35 && gap>7 && swing>7 && swing<=8);
	assert(!parked.order.Yielding() && parked.order.goal==bay);
	assert(std::abs(parked.Position().x-bay.x)<1);
}

static void WorkSites(Game& game)
{
	auto& m = game.mission;
	const Vec3 site{-72,0,-120};
	const auto start = site+Vec3{-12,0,-38};
	auto& u = *m.Deploy(0,{VehicleKind::Bulldozer},start,start);
	auto& dozer = *u.tank;
	game.SelectGroup(7);
	m.UpdateVision();
	assert(m.Build(0,site,Structure::Tower));
	const int project = u.work;
	const auto approach = u.order.goal;
	assert(approach.x==site.x && approach.z<site.z);

	// A second crew closes the way to the north face. The spot itself is
	// still free. Driving to the west face costs much less than circling.
	const auto first = m.buildings.size();
	for (int z=-62;z<=-6;z+=4) m.Construct(0,Structure::Wall,site+Vec3{-6,0,float(z)});
	m.RefreshRoutes();
	const unsigned pass = dozer.RoutePass();
	assert(!m.tracks.Blocked(unsigned(m.tracks.Index(approach)),pass));
	assert(!m.tracks.ClearSegment(start,approach,pass));
	Plastik ledger(m);
	Advance(game,6);
	// The near end of the west face fits alongside the sandbags. A worker
	// can use that direct approach while a tank still needs a wider turn.
	const auto goal = u.order.goal;
	assert(u.work==project && goal==site+Vec3(-10,0,-6));
	assert(m.tracks.ClearSegment(start,goal,pass));
	assert(m.tracks.Blocked(unsigned(m.tracks.Index(goal)),Access(Team::Green)));
	for (int i=0;i<260 && !m.projects.at(project).progress;++i)
	{
		assert(u.Position().x+dozer.parts.TurnRadius()<site.x-6-WallLayout::halfWidth);
		Advance(game,1);
	}
	const auto& job = m.projects.at(project);
	assert(job.progress && job.building>=0);
	const int tower = job.building;
	Advance(game,job.Duration());
	assert(!u.work && m.buildings[unsigned(tower)].Ready());
	ledger.Check(m);

	game.SelectGroup(7);
	game.OrderAt(start);
	Advance(game,300);
	assert(std::hypot(u.Position().x-start.x,u.Position().z-start.z)<1);
	m.DamageBuilding(unsigned(tower),3);
	assert(m.SendToRepair(u,tower) && u.order.goal.x<site.x-6);
	Advance(game,300);
	assert(m.buildings[unsigned(tower)].health==m.buildings[unsigned(tower)].MaxHealth());
	ledger.Check(m);

	// Open a direct road after the first turn has already been chosen.
	game.OrderAt(start);
	Advance(game,300);
	const auto across = site+Vec3{16,0,-38};
	game.OrderAt(across);
	Advance(game,6);
	assert(dozer.patrol.target!=across);
	for (unsigned i=4;i<=8;++i) m.DamageBuilding(unsigned(first+i),1000);
	Advance(game,6);
	assert(dozer.patrol.target==across);
	Advance(game,240);
	assert(std::hypot(u.Position().x-across.x,u.Position().z-across.z)<1);
	ledger.Check(m);

	// The closest idle dozer is across a long wall. Dispatch the one
	// with the shorter drive, unless the commander picked a specific crew.
	m.SetParticipants(0);
	const Vec3 near{-80,0,140}, clear{-24,0,140}, jobSite{-60,0,140};
	auto& behind = *m.Deploy(0,{VehicleKind::Bulldozer},near,near);
	auto& free = *m.Deploy(0,{VehicleKind::Bulldozer},clear,clear);
	for (int z=-54;z<=54;z+=4) m.Construct(0,Structure::Wall,{-74,0,jobSite.z+float(z)});
	m.RefreshRoutes();
	m.UpdateVision();
	Plastik costs(m);
	assert(m.Build(0,jobSite,Structure::Tower));
	assert(free.work && !behind.work && !u.work);
	m.EndProject(free.work,Mission::ProjectEnd::Cancelled);
	const auto chosen = UnitMask::One(unsigned(&behind-m.roster.data()));
	assert(m.Build(0,jobSite,Structure::Tower,false,chosen));
	assert(behind.work && !free.work && !u.work);
	costs.Check(m);
}

static void DropSites(Game& game)
{
	auto& m = game.mission;
	Plastik ledger(m);
	m.ticks = FieldDrop::first-1;
	m.UpdateDrops();
	for (const auto& drop : m.drops) assert(!drop.Present(m.ticks));
	for (int wave=0;wave<12;++wave)
	{
		m.ticks = FieldDrop::first+wave*FieldDrop::interval;
		m.UpdateDrops();
		int arrivals = 0;
		for (const auto& drop : m.drops)
		{
			if (drop.arrival!=m.ticks+FieldDrop::fall) continue;
			++arrivals;
			assert(drop.Present(m.ticks) && !drop.Available(m.ticks));
			assert(!drop.Available(drop.arrival-1) && drop.Available(drop.arrival));
			assert(drop.Available(drop.arrival+FieldDrop::lifetime-1));
			assert(!drop.Present(drop.arrival+FieldDrop::lifetime));
			assert(drop.kind==Kit(wave%3));
			const auto cell = unsigned(m.tracks.Index(drop.point));
			assert(!m.tracks.blocked[cell] && !m.map.salvageBlocked[cell]);
			assert(m.map.yard.Contains(drop.point,6) && drop.point.y>=m.map.yard.waterline);
			for (const auto start : m.map.yard.homes)
				assert(std::hypot(start.x-drop.point.x,start.z-drop.point.z)>55);
			if (wave<6) std::printf("Wave %d   %-11s   %5.1f %5.1f\n",wave,Spec(drop.kind).name,drop.point.x,drop.point.z);
		}
		assert(arrivals==2);
		ledger.Check(m);
	}
}

static void Pickups(Game& game)
{
	auto& m = game.mission;
	Plastik ledger(m);
	auto& army = m.armies[0];
	auto& kits = army.supplies;
	auto& box = m.drops[0];
	const auto site = m.Ground({0,0,100},true);
	Stand(m,0,site+Vec3{1,0,0});
	Stand(m,tanStart,site-Vec3{1,0,0});
	m.ticks = 6;
	box = {site,Kit::DoubleTime,12};
	m.UpdateDrops();
	assert(!box.taken && !box.contested);
	m.ticks = 12;
	m.UpdateDrops();
	assert(!box.taken && box.contested && !kits.collected);
	Stand(m,tanStart,m.map.Home(1));
	// A barrier across a lane stops collection, even within the radius.
	Stand(m,0,site+Vec3{3.4f,0,0});
	auto& cell = m.map.navigation.blocked[unsigned(m.map.navigation.Index(site+Vec3{2,0,0}))];
	cell = 1;
	m.UpdateDrops();
	assert(!box.taken);
	cell = 0;
	m.UpdateDrops();
	assert(box.taken==12 && !box.contested && kits.collected==1);
	assert(kits.Rates(12).move==1.3f && kits.Rates(12).fire==1);
	assert(kits.Rates(12+FieldSupplies::duration-1).move==1.3f && kits.Rates(12+FieldSupplies::duration).move==1);
	m.UpdateDrops();
	assert(kits.collected==1 && m.armies[1].supplies.collected==0);
	game.Execute(0,{Action::Take,0});
	auto& player = m.Local();
	assert(player.controlled==0);
	auto& truck = *m.roster[3].tank;
	auto& hurt = m.roster[1].Actor();
	auto& enemy = m.roster[tanStart].Actor();
	hurt.health = player.health = enemy.health = truck.armor = 1;
	m.roster[1].clinicGoal = site;
	hurt.rounds = 2;
	auto& hq = m.buildings[army.Headquarters().building];
	m.DamageBuilding(army.Headquarters().building,1);
	const int hqHP = hq.health;
	box = {site,Kit::FirstAid,12};
	m.UpdateDrops();
	assert(kits.collected==2 && player.health==player.MaxHealth() && enemy.health==1);
	assert(hurt.health==hurt.MaxHealth() && hurt.rounds==2);
	assert(truck.armor==truck.spec.armor && hq.health==hqHP);
	ledger.Check(m);
	box = {site,Kit::RapidFire,12};
	m.UpdateDrops();
	player.cooldown = hurt.cooldown = truck.cooldown = 1;
	auto& rival = m.roster[tanStart+1].Actor();
	rival.cooldown = 1;
	Advance(game,30);
	for (float cooldown : {player.cooldown,hurt.cooldown,truck.cooldown}) assert(std::abs(cooldown-.325f)<.001f);
	assert(std::abs(rival.cooldown-.5f)<.001f);
	assert(!m.roster[1].clinicGoal);
	assert(player.rates.move==1.3f && hurt.rates.move==1.3f && truck.rates.move==1.3f && rival.rates.move==1);
	assert(kits.Rates(kits.rapidUntil).fire==1);
	ledger.Check(m);
}

static void Runners(Game& game)
{
	auto& m = game.mission;
	Plastik ledger(m);
	auto& army = m.armies[0];
	auto& box = m.drops[0];
	const auto site = m.Ground({0,0,100},true);
	m.ticks = 60;
	box = {site,Kit::RapidFire,60};
	m.participants = 14;
	m.commanders[0].nextThink = 2000;
	assert(!m.vision[0].Visible(site));
	m.FindRunner(0);
	assert(army.supplies.runner<0);
	Stand(m,1,site+Vec3{12,0,0});
	Stand(m,2,site+Vec3{14,0,0});
	auto& unit = m.roster[1];
	const auto original = unit.order.goal = site+Vec3{28,0,0};
	// The stale vision mask must forbid even a nearby AI soldier.
	m.FindRunner(0);
	assert(army.supplies.runner<0);
	m.UpdateVision();
	m.FindRunner(0);
	assert(army.supplies.runner==1 && m.Detour(1)==site && !m.Detour(2));
	m.SetParticipants(15);
	assert(!m.Detour(1));
	m.SetParticipants(14);
	m.FindRunner(0);
	assert(m.Detour(1)==site);
	for (int i=0;i<650 && !box.taken;++i) game.MissionStep(1.f/60);
	assert(box.taken && army.supplies.collected==1 && !m.Detour(1));
	assert(unit.order.goal==original);
	Advance(game,180);
	assert(unit.Position().x>site.x+4 && unit.order.goal==original);
	ledger.Check(m);
}

static void Signals(Game& game)
{
	auto& m = game.mission;
	auto& box = m.drops[0];
	const auto site = m.Ground({0,0,100},true);
	m.ticks = 120;
	box = {site,Kit::DoubleTime,120};
	game.strategy.center = site;
	game.strategy.zoom = game.strategy.targetZoom = 110;
	game.strategy.Clamp();
	const auto eye = game.strategy.View().eye;
	const auto vp = game.strategy.Projection(game.Width());
	const simplegl::PhongLighting flat{.ambient=1,.diffuse=0,.specular=0};
	DrawContext context{game.scene,vp,eye,flat,1,{},2};
	context.sight = &m.vision[0];
	// Opening the fog switches field picking, minimap targeting and the
	// actual GLES draw together. Scouting never leaves a stale pin.
	const auto check = [&](bool visible) {
		m.UpdateVision();
		assert(bool(game.PickKit(game.Project(site)))==visible);
		assert(bool(m.DropAt(0,site))==visible);
		game.renderer.begin({0,0,0});
		game.map.DrawKits(context,m.drops,m.ticks);
		game.renderer.end();
		assert((game.renderer.stats().triangles>0)==visible);
	};
	check(false);
	const auto start = m.roster[1].Position();
	Stand(m,1,site+Vec3{8,0,0});
	check(true);
	Stand(m,1,start);
	check(false);

	simplegl::AudioEngine mixer({.device=false});
	game.battlefield.Load(mixer,game.session.assets.sound);
	std::array<float,38400> samples;
	const auto signal = [&](unsigned side, int volume, bool replay) {
		game.session.volume.sfx = volume;
		game.ApplyVolume();
		game.restoring = replay;
		box = {site,Kit::DoubleTime,++m.ticks};
		m.Claim(box,side);
		game.PlayEvents();
		mixer.render(samples);
		float peak = 0;
		for (float value : samples)
		{
			assert(std::isfinite(value));
			peak = std::max(peak,std::abs(value));
		}
		return peak;
	};
	assert(signal(1,100,false)==0 && signal(0,100,true)==0);
	assert(signal(0,0,false)==0);
	const auto peak = signal(0,100,false);
	assert(peak>.12f && peak<.7f);
	assert(std::abs(signal(0,25,false)-peak*.25f)<.01f);
}

static void Convoy(Game& game)
{
	auto& m = game.mission;
	auto& box = m.drops[0];
	const auto site = m.Ground({0,0,100},true);
	m.ticks = 120;
	box = {site,Kit::RapidFire,120};
	for (auto& u : m.roster) u.selected = false;
	for (int i=0;i<2;++i)
	{
		const auto at = site+Vec3{20.f,0,float(i*12)};
		auto* v = m.Deploy(0,{VehicleKind::Jeep},at,at);
		assert(v && v->tank);
		v->selected = true;
	}
	m.UpdateVision();
	game.ChartOrder(game.minimap.Plot(site));
	assert(std::ranges::count_if(m.roster,[&](const auto& unit){
		return unit.selected && unit.tank && unit.order.goal==site;
	})==1);
	Plastik ledger(m);
	for (int i=0;i<480 && !box.taken;++i) game.MissionStep(1.f/60);
	assert(box.taken && m.armies[0].supplies.collected==1);
	ledger.Check(m);
}

static void AttackMove(Game& game)
{
	auto& m = game.mission;
	Plastik ledger(m);
	auto& u = m.roster[1];
	for (auto& unit : m.roster) unit.selected = false;
	u.selected = true;
	const auto key = [&](SDL_Scancode scancode) {
		SDL_Event event{};
		event.type = SDL_EVENT_KEY_DOWN;
		event.key.scancode = scancode;
		assert(game.MissionEvent(event));
	};
	const auto press = [&](int button) {
		int w,h;
		SDL_GetWindowSize(game.window,&w,&h);
		const auto box = ActionBox(game.ActionCount(),button,game.Width());
		SDL_Event e{};
		e.button.button = SDL_BUTTON_LEFT;
		e.button.x = (box.x+box.width/2)*float(w)/game.Width();
		e.button.y = (box.y+box.height/2)*float(h)/640;
		e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
		game.MissionEvent(e);
		e.type = SDL_EVENT_MOUSE_BUTTON_UP;
		game.MissionEvent(e);
	};

	assert(!(Command{Action::AttackMove,tanStart}.Valid()));
	assert(!(Command{Action::AttackMove,-1,0}.Valid()));
	assert(game.ActionCount()==5);
	press(0);
	assert(game.groundOrder==Action::AttackMove);
	key(SDL_SCANCODE_ESCAPE);
	assert(!game.pauseOpen && game.groundOrder==Action::Move);
	key(SDL_SCANCODE_F);
	key(SDL_SCANCODE_P);
	assert(game.groundOrder==Action::Patrol);
	key(SDL_SCANCODE_P);
	assert(game.groundOrder==Action::Move);

	const Vec3 from{96,0,100}, target{96,0,122}, destination{96,0,168};
	Stand(m,1,from);
	Stand(m,tanStart,target);
	auto& grunt = *u.soldier;
	const int loaded = grunt.rounds;
	key(SDL_SCANCODE_F);
	game.OrderAt(destination);
	assert(u.order.attackMove && u.order.commanded && game.groundOrder==Action::Move);
	// The enemy is within weapon range but has not been seen yet.
	assert(!m.Spotted(0,m.roster[tanStart]));
	m.Act(1);
	assert(!grunt.brain.aiming && grunt.brain.velocity.z>0);
	m.UpdateVision();
	assert(m.Spotted(0,m.roster[tanStart]));
	Advance(game,12);
	assert(grunt.rounds<loaded && grunt.brain.aiming && grunt.brain.velocity==Vec3{});
	assert(u.Position().z<101 && u.order.focus<0);
	Stand(m,tanStart,m.map.Home(1));
	m.UpdateVision();
	Advance(game,90);
	assert(u.Position().z>105 && u.order.attackMove && !grunt.brain.aiming);
	std::printf("Advance resumed at %.1f after %d rounds\n",u.Position().z,loaded-grunt.rounds);

	// Move can still cross a fight. An advance through a minimap contact
	// must not lock onto the enemy or track it into the fog.
	Stand(m,1,from);
	Stand(m,tanStart,target);
	m.UpdateVision();
	game.OrderAt(destination);
	m.Act(1);
	assert(!u.order.attackMove && grunt.brain.aiming && grunt.brain.velocity.z>0);
	press(0);
	game.ChartOrder(game.minimap.Plot(target));
	assert(u.order.attackMove && u.order.focus<0 && u.order.structure<0);
	m.Act(1);
	assert(grunt.brain.velocity==Vec3{});
	press(2);
	assert(!u.order.attackMove && u.order.hold);
	// Sarge needs explicit permission to fight on the way.
	u.selected = false;
	auto& captain = m.roster[0];
	Stand(m,0,{101,0,100});
	m.UpdateVision();
	captain.selected = true;
	game.OrderAt(destination);
	m.Act(0);
	assert(!captain.soldier->brain.aiming);
	key(SDL_SCANCODE_F);
	game.OrderAt(target,tanStart);
	m.Act(0);
	assert(captain.order.attackMove && captain.order.focus<0 && captain.soldier->brain.aiming);
	// Sarge can carry a grenade whose arc is shorter than his sight.
	captain.Actor().Equip(Weapon::Frag);
	Stand(m,tanStart,{101,0,138});
	m.UpdateVision();
	m.Act(0);
	assert(!captain.soldier->brain.aiming && captain.soldier->brain.velocity.z>0);
	Stand(m,tanStart,{101,0,122});
	m.UpdateVision();
	m.Act(0);
	assert(captain.soldier->brain.aiming && captain.soldier->brain.velocity==Vec3{});
	captain.selected = false;
	ledger.Check(m);
	const auto at = m.Ground({40,0,100},true);
	auto* builder = m.Deploy(0,{VehicleKind::Bulldozer},at,at);
	assert(builder && builder->tank && builder->tank->Builder());
	builder->selected = true;
	const bool original = builder->autoRepair;
	key(SDL_SCANCODE_F);
	assert(game.groundOrder==Action::Move && builder->autoRepair!=original);
}

static void FireLane(Game& game)
{
	auto& m = game.mission;
	for (auto& u : m.roster) u.selected = false;
	auto& member = m.roster[1];
	member.selected = true;
	auto& unit = *member.soldier;
	const auto advance = [&](Vec3 goal) {
		m.UpdateVision();
		game.ChooseTactic(Game::Tactic::Advance);
		game.OrderAt(goal);
		m.Act(1);
	};
	// One friendly strand and a pair of enemy posts. Only the hostile
	// wire crosses a northbound advance. No unit has a target ID.
	Stand(m,1,{-68,0,94});
	for (float x : {-76.f,-60.f}) m.Construct(0,Structure::WirePost,{x,0,102});
	advance({-68,0,140});
	assert(!unit.brain.aiming && unit.brain.velocity.z>0);
	const auto first = m.buildings.size();
	for (float x : {-76.f,-60.f}) m.Construct(1,Structure::WirePost,{x,0,114});
	assert(m.wires.size()==2);
	advance({-38,0,94});
	assert(!unit.brain.aiming && unit.brain.velocity.x>0);
	advance({-68,0,106});
	assert(!unit.brain.aiming && unit.brain.velocity.z>0);
	advance({-68,0,140});
	assert(unit.brain.aiming && unit.brain.velocity==Vec3{} && member.order.structure<0);

	Plastik ledger(m);
	for (int tick=0;tick<1200 && member.Position().z<121;++tick) game.MissionStep(1.f/60);
	const auto hp = m.buildings[first].health+m.buildings[first+1].health;
	std::printf("Wire passage, remaining HP %d, Z %.1f\n",hp,member.Position().z);
	assert(hp==20 && m.wires.size()==1 && member.Position().z>=121);
	ledger.Check(m);

	// A solid wall across the order is a valid target. Turning to a
	// parallel route immediately releases it.
	m.Construct(1,Structure::Wall,{-68,0,134});
	advance({-68,0,164});
	assert(unit.brain.aiming && unit.brain.velocity==Vec3{});
	advance({-42,0,122});
	assert(!unit.brain.aiming && unit.brain.velocity.x>0);
}

static void Waypoints(Game& game)
{
	auto& m = game.mission;
	const auto select = [&](int index) {
		for (auto& u : m.roster) u.selected = false;
		m.roster[unsigned(index)].selected = true;
	};
	assert(!(Command{Action::QueueMove,1}.Valid()));
	assert(!(Command{Action::QueueAttackMove,-1,0}.Valid()));
	Stand(m,1,{0,0,100});
	select(1);
	auto& runner = m.roster[1];
	const auto& order = runner.order;
	game.OrderAt({20,0,100});
	SDL_SetModState(SDL_KMOD_LSHIFT);
	game.ChooseTactic(Game::Tactic::Advance);
	game.ChartOrder(game.minimap.Plot({20,0,158}));
	game.OrderAt({-15,0,158});
	SDL_SetModState(SDL_KMOD_NONE);
	assert(order.waypoints.size()==2 && !order.attackMove && order.waypoints[0].attackMove && !order.waypoints[1].attackMove);
	const auto last = order.waypoints.back().goal;
	game.strategy.center = {0,0,130};
	game.strategy.zoom = game.strategy.targetZoom = 110;
	game.strategy.Clamp();
	game.Draw();
	for (int i=0;i<600 && order.waypoints.size()==2;++i) Advance(game,1);
	assert(order.attackMove && order.waypoints.size()==1 && runner.Position().x>17);
	Stand(m,tanStart,{20,0,122});
	m.UpdateVision();
	Advance(game,18);
	assert(runner.soldier->brain.aiming && order.attackMove && order.waypoints.size()==1);
	Stand(m,tanStart,m.map.Home(1));
	// A detour has its own goal. Making a stop for medical care cannot
	// consume the next waypoint, even if it temporarily coincides.
	runner.clinicGoal = runner.Position();
	m.Act(1);
	assert(order.waypoints.size()==1);
	runner.clinicGoal.reset();
	m.UpdateVision();
	bool turned = false;
	for (int i=0;i<1800;++i)
	{
		Advance(game,1);
		if (order.waypoints.empty() && !turned)
		{
			assert(runner.Position().z>155 && std::abs(runner.Position().x-20)<2);
			turned = true;
		}
	}
	assert(turned && !order.attackMove && order.goal==last && simplegl::dot(runner.Position()-last,runner.Position()-last)<1);
	// Overflow does not erase the front of the route. H and a plain
	// ground order each discard every future stop.
	for (int i=0;i<12;++i) game.Submit({Action::QueueMove,-1,-1,{},float(i*4),110});
	assert(order.waypoints.size()==Order::maxWaypoints && order.waypoints.front().goal.x==0);
	game.Submit({Action::Hold});
	assert(order.waypoints.empty() && order.hold);
	game.Submit({Action::QueueMove,-1,-1,{},20,120});
	game.Submit({Action::QueueAttackMove,-1,-1,{},30,152});
	assert(order.waypoints.size()==1 && order.waypoints.front().attackMove);
	game.OrderAt({24,0,120});
	assert(order.waypoints.empty() && !order.hold);
	// A friendly obstacle placed after the order was issued must not
	// trap a captain inside a blocked waypoint.
	Stand(m,0,{-40,0,110});
	select(0);
	game.OrderAt({-20,0,110});
	game.Submit({Action::QueueMove,-1,-1,{},0,110});
	auto& sarge = m.roster[0];
	m.Construct(0,Structure::Clinic,sarge.order.goal);
	m.RefreshRoutes();
	assert(m.map.navigation.Blocked(unsigned(m.map.navigation.Index(sarge.order.goal))));
	Advance(game,1100);
	assert(!sarge.order.commanded && sarge.order.waypoints.empty() && sarge.Position().x>-1);
}

// Start off bearing. One target crosses the nose, while the other
// is a durable structure that requires multiple attack passes.
static void Sortie(Game& game, bool moving)
{
	auto& m = game.mission;
	auto& map = m.map;
	m.participants = 15;
	for (auto& body : map.tanks) body.actor->haul.automatic = false;
	auto& enemy = m.roster[tanStart+3];
	auto& truck = *enemy.tank;
	const auto point = moving ? Vec3{-24,0,83} : Vec3{-46,0,82};
	if (moving)
	{
		truck.patrol.heading = truck.patrol.previous_heading = -1.5708f;
		truck.patrol.position = truck.patrol.previous = map.yard.Surface(point);
		truck.patrol.target = {-68,0,83};
		enemy.order = {truck.patrol.target};
		enemy.order.commanded = true;
	}
	else
	{
		Spotter scout(m,1,map.yard.Surface(point));
		assert(m.CanBuild(1,point,Structure::Barracks));
		m.Construct(1,Structure::Barracks,point);
	}
	const auto start = map.yard.Surface({-59,0,38})+Vec3{0,18,0};
	auto& crew = *m.Deploy(0,{VehicleKind::Plane},start,start);
	auto& plane = *crew.tank;
	plane.patrol.heading = plane.patrol.previous_heading = -1.5708f;
	crew.order = {point};
	crew.order.commanded = true;
	const int target = int(m.buildings.size())-1;
	if (moving) crew.order.focus = tanStart+3;
	else crew.order.structure = target;
	m.RefreshRoutes();
	map.UpdateCollisions();
	m.UpdateVision();

	const auto health = [&]{ return moving ? truck.armor : m.buildings[unsigned(target)].health; };
	int launches = 0, hits = 0, passes = 0;
	for (int i=0;i<45*60 && health()>0;++i)
	{
		const int hp = health();
		const auto before = plane.patrol.heading;
		const bool turningAway = plane.fighter.breakTicks>0;
		Advance(game,1);
		assert(plane.armor && plane.patrol.position.y>=map.yard.Surface(plane.patrol.position).y+7.9f);
		if (plane.fighter.breakTicks && !turningAway) ++passes;
		for (const auto& shot : map.shots)
		{
			if (shot.weapon!=Weapon::Missile) continue;
			// The old pilot could fire directly through its own tail.
			const auto d = shot.direction;
			assert(d.x*std::sin(before)+d.z*std::cos(before)>.81f*std::hypot(d.x,d.z));
			assert(!turningAway && plane.fighter.intercept);
			++launches;
		}
		if (hp>health()) ++hits;
	}
	std::printf("Fighter vs %s, %d shots, %d hits, %d flyovers\n",
		moving ? "moving truck" : "barracks",launches,hits,passes);
	assert(!health() && hits>=3 && hits*4>=launches*3);
	if (moving) assert(GroundDistance(truck.patrol.position,point)>10);
	else assert(passes>=2);
}

static void Fighter(Game& game)
{
	auto& m = game.mission;
	m.participants = 1;
	const auto start = game.map.yard.Surface({-75,0,93});
	auto& driver = *m.Deploy(0,{VehicleKind::Plane},start,start);
	auto& plane = *driver.tank;
	auto& path = plane.patrol;
	auto& state = plane.fighter;
	path.heading = path.previous_heading = std::numbers::pi_v<float>;
	game.ToggleControl(int(&driver-m.roster.data()));
	assert(game.vehicle==&plane);
	auto& pilot = m.Local();
	pilot.buttons = Player::ForwardKey;
	Advance(game,130);
	assert(state.speed>30 && path.position.y>=plane.spec.altitude);
	pilot.buttons |= Player::Right;
	Advance(game,1);
	assert(plane.slope.z<0 && plane.slope.z>-.1f);
	Advance(game,25);
	assert(plane.slope.z<-.92f && game.Camera(1).bank<-.15f);
	assert(game.Camera(0).bank>game.Camera(1).bank);
	const float fastTurn = std::abs(path.heading-path.previous_heading);

	// An in-flight snapshot keeps both the bank and speed. Restore it
	// during a turn and continue with identical input in each instance.
	Checkpoint file;
	assert(file.Capture(game));
	game.session.save.pending = file;
	auto copy = std::make_unique<Game>(game.session);
	assert(copy->Start(file.info.seed) && copy->Restore());
	copy->mission.phase = Mission::Phase::Live;
	assert(copy->vehicle && copy->vehicle->slope==plane.slope);
	assert(copy->vehicle->fighter.speed==state.speed);
	pilot.buttons = copy->mission.Local().buttons = Player::Right|Player::Back;
	for (int tick=0;tick<65;++tick)
	{
		Advance(game,1);
		Advance(*copy,1);
		assert(path.position==copy->vehicle->patrol.position && plane.slope==copy->vehicle->slope);
	}
	const float slowTurn = std::abs(path.heading-path.previous_heading);
	assert(state.speed<11 && slowTurn>1.5f*fastTurn);
	assert(Multiplayer::Checksum(game)==Multiplayer::Checksum(*copy));

	pilot.buttons = Player::Climb;
	Advance(game,100);
	assert(std::abs(plane.slope.z)<.002f && path.position.y>33);
	pilot.buttons = 0;
	Advance(game,36);
	assert(std::abs(plane.slope.x)<.04f);
	const float altitude = path.position.y;
	pilot.buttons = Player::Land;
	Advance(game,30);
	assert(path.position.y<altitude-3 && plane.slope.x<-.4f);
	game.Draw();

	// Cross several boundaries without steering. A clamp alone leaves
	// the plane pressed against the rim and moving sideways.
	pilot.buttons = Player::ForwardKey;
	int recoveries = 0;
	for (int i=0;i<2700;++i)
	{
		const int previous = state.recovery;
		Advance(game,1);
		if (state.recovery && !previous) ++recoveries;
		assert(std::abs(path.position.x)<=plane.flightLimit.x && std::abs(path.position.z)<=plane.flightLimit.y);
		assert(GroundDistance(path.previous,path.position)>.25f);
		assert(path.position.y-game.map.yard.Surface(path.position).y>=7.99f);
	}
	assert(recoveries>=2);
	std::printf("Fighter fast turn %.2f, braking turn %.2f rad/s, %d edge recoveries\n",
		double(fastTurn)*60,double(slowTurn)*60,recoveries);

	// A service flight can turn toward the closest cell from any heading.
	// Even a cell on the outside edge has to put the plane in the ring.
	const Vec3 pad{24,0,98}, clinic{24+Mission::tentRadius-1,0,98};
	for (float distance : {3.f,24.f,58.f})
		for (int i=0;i<16;++i)
		{
			state = {};
			state.speed = 33;
			plane.slope = {};
			path.position = pad+Vec3{-distance,18,0};
			path.heading = float(i)*std::numbers::pi_v<float>/8;
			for (int tick=0;tick<1200 && path.position.y>0;++tick)
				plane.Approach(pad,1.f/60,0,false,true);
			assert(GroundDistance(path.position,pad)<1 && path.position.y==0);
			assert(GroundDistance(path.position,clinic)<=Mission::tentRadius);
		}
}

static void FlightPlan(Game& game)
{
	auto& m = game.mission;
	for (auto& member : m.roster) member.selected = false;
	constexpr VehicleKind fleetTest[]{VehicleKind::Tank,VehicleKind::Jeep,VehicleKind::Plane,
		VehicleKind::Huey,VehicleKind::Bulldozer,VehicleKind::Truck,VehicleKind::Halftrack};
	auto& worker = m.roster[3];
	worker.selected = true;
	game.Submit({Action::QueueMove,-1,-1,{},70,100});
	assert(worker.tank->haul.automatic && worker.order.waypoints.empty());
	worker.selected = false;
	for (unsigned i=0;i<std::size(fleetTest);++i)
	{
		const float x = -102+float(i)*34;
		const auto from = m.Ground({x,0,80},true);
		assert(m.Deploy(0,{fleetTest[i]},from,from));
		auto& unit = m.roster[4+i];
		unit.selected = true;
		game.OrderAt({x,0,140});
		game.Submit({Action::QueueMove,-1,-1,{},x+12,170});
		assert(unit.order.waypoints.size()==1);
		unit.selected = false;
	}
	Advance(game,1250);
	for (unsigned i=0;i<std::size(fleetTest);++i)
	{
		auto& unit = m.roster[4+i];
		const auto gap = unit.Position()-unit.order.goal;
		assert(unit.order.waypoints.empty());
		const bool plane = fleetTest[i]==VehicleKind::Plane;
		std::printf("%s final stop gap %.2f\n",unit.tank->spec.name,std::hypot(gap.x,gap.z));
		assert(std::hypot(gap.x,gap.z)<(plane ? 24.f : 1.5f));
	}
}

// Sample the actual masks around terrain, on the banks and at all map
// boundaries. A valid position for one member may be taken by the next.
static void Ranks(Game& game)
{
	auto& m = game.mission;
	const float extent = m.map.yard.extent;
	std::minstd_rand random(731);
	std::uniform_real_distribution<float> coordinate(-extent,extent);
	for (int i=0;i<124;++i)
	{
		const auto p = m.Ground({coordinate(random),0,coordinate(random)},true);
		const auto order = i<64 ? Recruitment{VehicleKind::Tank} : Recruitment{};
		assert(m.Deploy(0,order,p,p));
	}
	const auto radius = [](const SquadMember& unit) { return unit.tank ? unit.tank->spec.clearance : 1.f; };
	for (int vehicles : {4,16,32,64})
	{
		UnitMask selection;
		for (unsigned i=0;i<64;++i) selection.Add(i<unsigned(vehicles) ? 4+i : 68+i-unsigned(vehicles));
		assert(selection.Count()==64);
		for (int j=0;j<120;++j)
		{
			Vec3 target{coordinate(random),0,coordinate(random)};
			if (j%5==0) target.x = extent;
			if (j%6==0) target.z = -extent;
			if (j%7==0) target.x = -extent;
			if (j%11==0) target.z = extent;
			if (j<4) target = m.map.Home(unsigned(j));
			if (j==4) target = {-39.1f,0,-55.3f};
			game.Formation(0,{Action::Move,-1,-1,selection,target.x,target.z});
			for (auto bits=selection;bits;bits.DropFirst())
			{
				const auto& u = m.roster[bits.First()];
				const auto& grid = u.tank ? m.tracks : m.map.navigation;
				const auto goal = u.order.goal;
				assert(u.order.commanded && grid.Contains(goal));
				assert(!grid.Blocked(unsigned(grid.Index(goal)),Access(Team::Green)));
				// A shared approach may go through a narrow opening. The
				// final parking slot above still needs room to turn around.
				assert(u.order.approach>=0 && grid.ClearSegment(grid.Position(u.order.approach),goal,u.RoutePass()));
				auto rest = bits;
				rest.DropFirst();
				for (;rest;rest.DropFirst())
				{
					const auto& v = m.roster[rest.First()];
					const auto d = v.order.goal-goal;
					assert(std::hypot(d.x,d.z)>=radius(u)+radius(v));
				}
			}
		}
	}
	std::puts("480 formations across slopes, cover, map edges and busy bases have clear slots");
}

static void ArmoredColumn(Game& game)
{
	auto& m = game.mission;
	for (auto& u : m.roster) u.selected = false;
	const auto destination = m.map.yard.Surface({0,0,-120});
	Vec3 sum{};
	for (int i=0;i<64;++i)
	{
		const auto from = m.map.yard.Surface({-42.f+float(i%8)*12,0,-100.f+float(i/8)*12});
		auto* member = m.Deploy(0,{i%2 ? VehicleKind::Tank : VehicleKind::Jeep},from,from);
		assert(member);
		member->selected = true;
	}
	game.OrderAt(destination);
	const auto column = std::span(m.roster).subspan(4,64);
	for (const auto& unit : column)
	{
		const auto delta = unit.order.goal-destination;
		assert(std::hypot(delta.x,delta.z)<74);
		sum = sum+delta;
	}
	assert(std::hypot(sum.x,sum.z)<64);
	Advance(game,2400);
	for (const auto& unit : column)
	{
		const auto gap = unit.Position()-unit.order.goal;
		assert(std::hypot(gap.x,gap.z)<1.2f);
	}
	// An aircraft's normal flight boundary is inside the ground grid.
	// A route to the corner must advance to the next stop.
	for (auto& u : m.roster) u.selected = false;
	const auto edge = m.map.yard.extent;
	const auto start = m.Ground({edge-35,0,edge-35},true);
	auto* helo = m.Deploy(0,{VehicleKind::Huey},start,start);
	assert(helo);
	helo->selected = true;
	game.OrderAt({edge,0,edge});
	assert(helo->order.goal.x<=edge-8 && helo->order.goal.z<=edge-8);
	game.Submit({Action::QueueMove,-1,-1,{},edge-65,edge-85});
	Advance(game,1050);
	assert(helo->order.waypoints.empty() && helo->Position().x<edge-62);
}

static void CloseIn(Game& game)
{
	auto& m = game.mission;
	// Simulate an outer slot arriving behind a gun line. An explicit
	// assault should continue until the short weapon can reach its mark.
	const Vec3 site{80,0,82};
	m.Construct(1,Structure::Barracks,site);
	m.RefreshRoutes();
	const int barracks = int(m.buildings.size())-1;
	const auto shortStop = site+Vec3{0,0,22};
	auto* flanker = m.Deploy(0,{.rank=Rank::Scorch},shortStop,shortStop);
	assert(flanker);
	m.UpdateVision();
	auto& order = flanker->order;
	order.commanded = true;
	order.structure = barracks;
	order.approach = game.map.navigation.Index(shortStop);
	m.Act(int(flanker-m.roster.data()));
	assert(order.approach==-1 && order.structure==barracks && order.goal.z<shortStop.z-4);
	order = {shortStop};
	order.hold = true;

	// Keep a moving target alive long enough for the entire rear rank
	// to cross a double row of tanks. Its radio cannot shoot back.
	const Vec3 target{0,0,85};
	auto* enemy = m.Deploy(1,{.rank=Rank::Radio},target,target);
	assert(enemy);
	enemy->soldier->health = 20000;
	enemy->order = {target+Vec3{22,0,-12},target,-1,true,true};
	UnitMask attack;
	std::array<SquadMember*,56> rear;
	for (int i=0;i<64;++i)
	{
		const Vec3 offset = i<8 ? Vec3{float(i%4)*14-21,0,26+float(i/4)*14} :
			Vec3{float(i%8)*5-17.5f,0,60+float(i/8)*4};
		const auto point = game.map.yard.Surface(target+offset);
		auto* unit = m.Deploy(0,i<8 ? Recruitment{VehicleKind::Tank} : Recruitment{.rank=Rank::Scorch},point,point);
		assert(unit);
		attack.Add(unsigned(unit-m.roster.data()));
		if (i>=8) rear[unsigned(i-8)] = unit;
	}
	m.UpdateVision();
	game.Formation(0,{Action::Move,int(enemy-m.roster.data()),-1,attack,target.x,target.z});
	assert(rear.back()->order.commanded);
	Plastik ledger(m);
	std::array<bool,56> fired{};
	for (int i=0;i<23*60;++i)
	{
		game.MissionStep(1.f/60);
		for (unsigned j=0;j<rear.size();++j)
			if (rear[j]->soldier->shotAge<.2f) fired[j] = true;
	}
	const auto count = std::ranges::count(fired,true);
	std::printf("%d of 56 short-range soldiers fired past eight tanks.\n",int(count));
	assert(count>=45 && enemy->Alive() && enemy->soldier->health<20000);
	assert(order.hold && std::abs(flanker->Position().z-shortStop.z)<1);
	ledger.Check(m);
}

static void CtrlClick(Game& game, simplegl::Vec2 p, bool add, int clicks = 1)
{
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	SDL_SetModState(add ? SDL_KMOD_LCTRL|SDL_KMOD_LSHIFT : SDL_KMOD_LCTRL);
	SDL_Event event{};
	event.button.button = SDL_BUTTON_LEFT;
	event.button.clicks = Uint8(clicks);
	event.button.x = p.x*float(w)/game.Width();
	event.button.y = p.y*float(h)/640;
	event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
	game.MissionEvent(event);
	event.type = SDL_EVENT_MOUSE_BUTTON_UP;
	game.MissionEvent(event);
	SDL_SetModState(SDL_KMOD_NONE);
}

static void Producers(Game& game)
{
	auto& m = game.mission;
	auto& army = m.armies[0];
	auto& camera = game.strategy;
	m.SetParticipants(15);
	game.SelectGroup(1);
	const auto troops = game.Selection();
	const auto select = [&](SDL_Scancode key, bool extend = false) {
		SDL_Event event{};
		event.type = SDL_EVENT_KEY_DOWN;
		event.key.scancode = key;
		event.key.mod = extend ? SDL_KMOD_LCTRL|SDL_KMOD_LSHIFT : SDL_KMOD_LCTRL;
		assert(game.MissionEvent(event));
	};
	select(SDL_SCANCODE_N);
	assert(troops && game.Selection()==troops && game.factories.empty());

	m.Construct(0,Structure::Barracks,{-28,0,114});
	auto& left = army.Site(Facility::Barracks);
	m.Construct(0,Structure::Barracks,{28,0,114});
	auto& right = army.sites.back();
	m.Construct(0,Structure::Barracks,{-290,0,75});
	auto& remote = army.sites.back();
	m.Construct(0,Structure::Garage,{22,0,78});
	m.Construct(0,Structure::Airfield,{202,0,112});
	m.Construct(1,Structure::Barracks,{-29,0,77});
	m.RefreshRoutes();
	m.UpdateVision();
	camera.center = {0,0,100};
	camera.zoom = camera.targetZoom = 150;
	camera.Clamp();
	const auto front = camera.center;
	const auto before = Multiplayer::Checksum(game);
	const auto click = [&](const ProductionSite& site,bool add) {
		const auto p = game.Project(site.point);
		assert(game.PickSite(p)==&site);
		CtrlClick(game,p,add);
	};
	click(left,false);
	assert(!game.Selection() && game.factories.size()==2 && game.Selected(left) && game.Selected(right));
	click(army.Site(Facility::Garage),true);
	assert(game.factories.size()==3 && !game.Selected(remote));
	select(SDL_SCANCODE_Y,true);
	select(SDL_SCANCODE_V,true);
	assert(game.factories.size()==4 && game.Selected(army.Site(Facility::Airfield)));
	game.Draw();

	// Remote selection can feed several fronts from a single order without
	// interrupting a rally already assigned to another production line.
	select(SDL_SCANCODE_N);
	select(SDL_SCANCODE_N,true);
	assert(game.factories.size()==3 && game.Selected(remote) && camera.center==front);
	assert(Multiplayer::Checksum(game)==before);
	Plastik budget(m);
	game.Train({},true);
	assert(left.queue.size()==1 && right.queue.size()==1 && remote.queue.size()==1);
	assert(m.armies[1].Site(Facility::Barracks).queue.empty());
	game.Submit({Action::Demolish,int(right.building)});
	Advance(game,2);
	select(SDL_SCANCODE_N);
	assert(!right.built && game.factories.size()==2 && !game.Selected(right));
	select(SDL_SCANCODE_H,true);
	assert(game.factories.size()==3 && game.Selected(army.Headquarters()) && camera.center==front);
	select(SDL_SCANCODE_H);
	assert(game.factories.size()==1 && game.Selected(army.Headquarters()) && camera.center!=front);
	game.Draw();
	budget.Check(m);
}

static void Muster(Game& game)
{
	auto& m = game.mission;
	auto& camera = game.strategy;
	camera.center = {0,0,100};
	camera.zoom = camera.targetZoom = 150;
	camera.Clamp();
	const auto deploy = [&](Recruitment role, float x, float z, unsigned side = 0u) {
		const Vec3 p = game.map.yard.Surface({x,0,z});
		auto* member = m.Deploy(side,role,p,p);
		assert(member);
		return member;
	};
	auto* scout = deploy({.rank=Rank::Sniper},-37,70);
	auto* partner = deploy({.rank=Rank::Sniper},34,135);
	auto* distant = deploy({.rank=Rank::Sniper},-290,75);
	auto* tank = deploy({VehicleKind::Tank},22,110);
	auto* second = deploy({VehicleKind::Tank},14,82);
	auto* jeep = deploy({VehicleKind::Jeep},-27,85);
	auto* other = deploy({.rank=Rank::Sniper},0,94,1);
	const auto click = [&](const SquadMember* unit, bool add, int clicks = 1) {
		const auto p = game.Project(unit->Position());
		assert(game.Pick(p,0)==int(unit-m.roster.data()));
		CtrlClick(game,p,add,clicks);
	};
	const auto group = [&](SDL_Scancode key, bool save = false) {
		SDL_Event event{};
		event.type = SDL_EVENT_KEY_DOWN;
		event.key.scancode = key;
		event.key.mod = save ? SDL_KMOD_CTRL : SDL_KMOD_NONE;
		assert(game.MissionEvent(event));
	};
	click(scout,false);
	assert(game.Selection().Count()==2 && scout->selected && partner->selected && !other->selected && !distant->selected);
	click(tank,true,2);
	assert(m.Strategic() && tank->selected && second->selected && !jeep->selected && game.Selection().Count()==4);
	click(tank,true);
	assert(game.Selection().Count()==4);
	group(SDL_SCANCODE_5,true);
	click(jeep,false);
	assert(game.Selection().Count()==1 && jeep->selected);
	camera.center = {150,0,170};
	group(SDL_SCANCODE_5);
	assert(game.Selection().Count()==4 && camera.center.x==150);
	group(SDL_SCANCODE_5);
	assert(std::abs(camera.center.x)<20 && camera.targetZoom>65);
	camera.zoom = camera.targetZoom;
	for (auto* unit : {tank,second,scout,partner})
	{
		const auto p = game.Project(unit->Position());
		assert(p.x>0 && p.x<game.Width() && p.y>57 && p.y<536);
	}

	// Ctrl-clicking a high slot in a crowd must include the clicked unit.
	SquadMember* last = nullptr;
	for (int i=0;i<72;++i)
		last = deploy({.rank=Rank::Grenadier},float(-24+5*(i%9)),float(80+5*(i/9)));
	camera.center = {0,0,100};
	camera.Clamp();
	camera.zoom = camera.targetZoom = 90;
	click(last,false);
	assert(game.Selection().Count()==64 && last->selected);
	const auto full = game.Selection();
	click(tank,true);
	assert(game.Selection()==full && !tank->selected);
	group(SDL_SCANCODE_2);
	const auto first = game.Selection();
	assert(first.Count()==64);
	const auto center = camera.center;
	group(SDL_SCANCODE_2);
	assert(game.Selection()!=first && camera.center==center);
	game.Draw();
}

// Use the same squad buttons as the command view. Number keys and
// mouse clicks must keep one assignment across production and losses.
static void SquadButtons(Game& game)
{
	auto& m = game.mission;
	m.SetParticipants(15);
	const auto initial = game.Selection();
	assert(initial.Count()==2 && game.ShowGroups());
	const auto click = [&](unsigned key, SDL_Keymod mods = SDL_KMOD_NONE, bool right = false) {
		const simplegl::Vec2 at{game.minimap.Left()+18+54*float((key-1)%3),Minimap::top-74+24*float((key-1)/3)};
		assert(game.GroupAt(at)==key);
		int w,h;
		SDL_GetWindowSize(game.window,&w,&h);
		SDL_SetModState(mods);
		SDL_Event e{};
		e.button.button = right ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
		e.button.x = at.x*float(w)/game.Width();
		e.button.y = at.y*float(h)/640;
		e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
		assert(game.MissionEvent(e));
		e.type = SDL_EVENT_MOUSE_BUTTON_UP;
		assert(game.MissionEvent(e));
		SDL_SetModState(SDL_KMOD_NONE);
		assert(!game.dragging && !game.strategy.rightDown && !game.minimap.dragging);
	};
	const auto deploy = [&](Recruitment role) {
		const auto p = m.Ground({0,0,90});
		auto* u = m.Deploy(0,role,p,p);
		assert(u);
		return unsigned(u-m.roster.data());
	};
	const auto hash = Multiplayer::Checksum(game);
	click(2,SDL_KMOD_CTRL);
	assert(m.savedGroups[0]==GroupBit(2));
	assert(Multiplayer::Checksum(game)==hash);
	const auto later = deploy({});
	assert(!m.roster[later].groups && m.roster[later].automaticGroup==GroupBit(2));
	assert(m.notice.find("Group 2")==std::string::npos);
	click(8);
	assert(game.Selection().Count()==1 && m.roster[game.Selection().First()].tank->Collector());
	const auto truck = game.Selection();
	click(2,SDL_KMOD_SHIFT);
	assert(game.Selection()==(initial|truck));
	game.strategy.center = {};
	click(2,SDL_KMOD_NONE,true);
	assert(game.Selection()==initial && game.strategy.center!=Vec3{});
	game.GroupShortcut(8,SDL_KMOD_CTRL);
	game.ChooseTactic(Game::Tactic::Trucks);
	assert(game.Selection()==truck);
	click(8);
	assert(game.Selection()==initial);
	click(8,SDL_KMOD_CTRL,true);
	click(8);
	assert(game.Selection()==truck);

	// A death frees a slot, not a place in the hand-picked squad.
	m.KillSelected(0,UnitMask::One(initial.First()));
	Advance(game,3);
	assert(deploy({})==initial.First());
	click(2);
	assert(game.Selection().Count()==1 && !game.Selection().Contains(initial.First()));
	click(2,SDL_KMOD_CTRL,true);
	click(2);
	assert(game.Selection().Count()==2 && game.Selection().Contains(initial.First()) &&
		game.Selection().Contains(later));
	for (int i=0;i<65;++i) deploy({});
	click(8);
	click(2,SDL_KMOD_SHIFT);
	assert(game.Selection().Count()==Mission::squadLimit && (game.Selection() & truck));
	game.Draw();
	game.minimap.enabled = false;
	assert(!game.GroupAt({game.minimap.Left()+18,Minimap::top-74}));
	game.minimap.enabled = true;
	game.placement = Structure::Wall;
	assert(!game.ShowGroups());
	game.placement.reset();
	m.SetParticipants(0);
	assert(m.Observing() && !game.ShowGroups());
}

static void Reinforcements(Game& game)
{
	auto& m = game.mission;
	m.SetParticipants(15);
	auto& army = m.armies[0];
	m.Construct(0,Structure::Barracks,{-28,0,114});
	m.Construct(0,Structure::Barracks,{28,0,114});
	m.RefreshRoutes();
	auto& left = army.Site(Facility::Barracks);
	auto& right = army.sites.back();
	auto& hq = army.Headquarters();
	game.factories = {&left,&hq,&right};
	assert(&left!=&right && right.type==Facility::Barracks);
	Plastik ledger(m);
	game.strategy.center = {0,0,100};
	game.strategy.zoom = game.strategy.targetZoom = 150;
	game.strategy.Clamp();
	Stand(m,0,{0,0,82});
	m.UpdateVision();
	const auto lead = m.roster[0].Position();
	const auto flag = Vec3{0,0,104};
	game.FactoryOrder(Action::Rally,0,flag);
	assert(hq.rally==flag && left.rally==flag && right.rally==flag);
	game.FactoryOrder(Action::Reinforce,tanStart);
	assert(left.rallyLeader<0 && right.rallyLeader<0);
	// The wire format fits eight armies. A well-formed index from a
	// larger map is still ineligible on this field.
	constexpr int capacity = int(maxArmies)*Mission::teamSize;
	assert((Command{Action::Reinforce,capacity-1,0}.Valid()));
	assert((!Command{Action::Reinforce,capacity,0}.Valid()));
	assert((!Command{Action::Reinforce,int(m.roster.size()),0}.Valid(m.armies.size())));
	assert(!m.CanLead(0,int(m.roster.size())));
	game.FactoryOrder(Action::Reinforce,int(m.roster.size()));
	assert(left.rallyLeader<0 && right.rallyLeader<0);

	// A mixed workshop selection can share a ground flag without
	// diverting trucks and bulldozers when a commander calls for backup.
	const auto click = [&](Vec3 point) {
		const auto p = game.Project(point);
		int w,h;
		SDL_GetWindowSize(game.window,&w,&h);
		SDL_Event event{};
		event.button.button = SDL_BUTTON_RIGHT;
		event.button.x = p.x*float(w)/game.Width();
		event.button.y = p.y*float(h)/640;
		event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
		game.MissionEvent(event);
		event.type = SDL_EVENT_MOUSE_BUTTON_UP;
		game.MissionEvent(event);
	};
	click(lead);
	assert(left.rallyLeader==0 && right.rallyLeader==0 && hq.rallyLeader<0);
	assert(game.RallyPoint(left)==lead && game.RallyPoint(hq)==flag);
	game.Train({},true);
	assert(left.queue.size()==1 && right.queue.size()==1);
	Advance(game,60*18);
	const auto escorts = [&] {
		UnitMask mask;
		for (unsigned i=1;i<Mission::teamSize;++i)
			if (m.roster[i].order.escort==0 && m.roster[i].Alive()) mask.Add(i);
		return mask;
	};
	auto mask = escorts();
	assert(mask.Count()==2);
	const auto first = mask.First();
	mask.DropFirst();
	const auto second = mask.First();
	assert(m.roster[first].order.escortSlot!=m.roster[second].order.escortSlot);
	const auto place = m.roster[first].order.escortSlot;
	Stand(m,0,{8,0,80});
	m.Take(m.Local(),0);
	assert(!m.Strategic());
	Advance(game,60*20);
	m.Release(m.Local());
	const auto& leader = m.roster[0];
	for (auto slot : {first,second})
	{
		const auto& guard = m.roster[slot];
		const auto delta = guard.Position()-leader.Position();
		assert(guard.order.escort==0 && std::hypot(delta.x,delta.z)<8);
	}

	// The new recruit takes the casualty's free place. Replacing
	// Sarge himself must never silently give the new leader an escort.
	m.KillSelected(0,UnitMask::One(first));
	Advance(game,3);
	game.factories = {&left};
	game.Train({});
	Advance(game,60*(Recruitment{}.Seconds()+2));
	assert(escorts().Count()==2 && m.roster[first].order.escortSlot==place);
	game.FactoryOrder(Action::Reinforce,int(first));
	assert(left.rallyLeader==0);
	m.KillSelected(0,UnitMask::One(0));
	Advance(game,3);
	assert(left.rallyLeader<0 && right.rallyLeader<0 && !escorts());
	assert(game.RallyPoint(left)==flag && !left.attackRally);

	// F works both on the field and on the chart. Ctrl forces a
	// fixed flag when a unit is standing over the desired terrain.
	game.factories = {&left,&right,&hq};
	SDL_Event key{};
	key.type = SDL_EVENT_KEY_DOWN;
	key.key.scancode = SDL_SCANCODE_F;
	game.MissionEvent(key);
	assert(game.groundOrder==Action::AttackMove);
	click({0,0,66});
	assert(left.attackRally && right.attackRally && !hq.attackRally && hq.rally==flag);
	game.factories = {&left};
	game.Train({});
	Advance(game,60*(Recruitment{}.Seconds()+2));
	assert(std::ranges::count_if(m.roster,[](const auto& u){ return u.order.attackMove; })==1);
	game.ChartOrder(game.minimap.Plot(m.roster[second].Position()));
	assert(left.rallyLeader==int(second) && !left.attackRally);
	SDL_SetModState(SDL_KMOD_LCTRL);
	game.ChartOrder(game.minimap.Plot(m.roster[second].Position()));
	SDL_SetModState(SDL_KMOD_NONE);
	assert(left.rallyLeader<0 && !left.attackRally);
	game.MissionEvent(key);
	game.ChartOrder(game.minimap.Plot({4,0,92}));
	assert(left.attackRally && left.rally==Vec3(4,0,92));
	Advance(game,60*30);
	assert(leader.Alive() && !escorts());
	ledger.Check(m);

	// Let two motorized lines reinforce one soldier. Their deployment
	// must preserve seats, the larger spacing and both resource ledgers.
	m.Construct(0,Structure::Garage,{-56,0,114});
	m.Construct(0,Structure::Airfield,{56,0,114});
	m.RefreshRoutes();
	Plastik fleetLedger(m);
	auto& garage = army.Site(Facility::Garage);
	auto& air = army.Site(Facility::Airfield);
	game.factories = {&garage,&air};
	game.FactoryOrder(Action::Reinforce,0);
	game.Train({VehicleKind::Plane});
	game.Train({VehicleKind::Jeep});
	assert(garage.queue.size()==1 && air.queue.size()==1);
	FastProduce(m,0,60);
	assert(escorts().Count()==2);
	UnitMask used;
	for (auto slots=escorts();slots;slots.DropFirst())
	{
		const auto& member = m.roster[slots.First()];
		assert(member.tank && !member.Passenger() && !used.Contains(member.order.escortSlot));
		assert(simplegl::dot(member.order.anchor,member.order.anchor)>80);
		used.Add(member.order.escortSlot);
	}
	m.DamageBuilding(garage.building,9999);
	Advance(game,1);
	assert(game.factories.size()==1 && air.rallyLeader==0);
	fleetLedger.Check(m);
	game.Draw();
}

static void ContactReports(Game& game)
{
	auto& m = game.mission;
	m.SetParticipants(15);
	auto& alarm = m.alarm;
	const auto key = [&](SDL_Scancode code) {
		SDL_Event event{};
		event.type = SDL_EVENT_KEY_DOWN;
		event.key.scancode = code;
		game.MissionEvent(event);
	};
	const auto best = [&]() -> const Alarm::Incident& {
		const int id = alarm.Best(m.ticks);
		assert(id>=0);
		return alarm.reports[unsigned(id)];
	};
	const auto count = [&] {
		return std::ranges::count_if(alarm.reports,[&](const auto& h) { return h.Active(m.ticks); });
	};
	m.Warn(1,Alarm::Home,{});
	assert(alarm.Best(m.ticks)<0 && !alarm.call);

	// Even a shot from fog gives away only the friendly victim.
	Stand(m,1,{0,0,82});
	m.UpdateVision();
	const auto hurt = m.roster[1].Position();
	const auto unseen = hurt+Vec3{0,1,94};
	assert(!m.InView(unseen));
	const int before = m.roster[1].Actor().health;
	game.shot_effects.Add({.origin=unseen,.direction={0,0,-1},.team=Team::Tan,.control=Shot::Control::Autonomous});
	for (int i=0;i<90;++i) game.shot_effects.Update(m,1.f/60);
	assert(m.roster[1].Actor().health==before-1);
	assert(best().kind==Alarm::Squad && best().point==hurt && !m.InView(unseen));
	assert(!alarm.call && !alarm.nextRadio);
	const auto selection = game.Selection();
	const auto hash = Multiplayer::Checksum(game);
	key(SDL_SCANCODE_F7);
	assert(game.strategy.center.x==hurt.x && game.strategy.center.z==hurt.z);
	assert(game.Selection()==selection && Multiplayer::Checksum(game)==hash);
	assert(!game.AlertAt({game.Width()/2,72})); // already watching this exchange
	m.Warn(0,Alarm::Squad,hurt+Vec3{0,0,10});
	assert(count()==1);

	const Vec3 home{154,0,152}, depot{-156,0,154}, truck{-177,0,-174};
	m.Warn(0,Alarm::Truck,truck);
	assert(alarm.call==Alarm::Truck);
	m.Warn(0,Alarm::Base,depot);
	m.Warn(0,Alarm::Home,home);
	assert(alarm.call==Alarm::Home && best().kind==Alarm::Home && count()==4);
	game.PlayEvents();
	m.Warn(0,Alarm::Home,home);
	m.Warn(0,Alarm::Squad,home);
	assert(!alarm.call && count()==4 && best().kind==Alarm::Home);
	alarm.cycleUntil = 0;
	for (const auto& expected : {home,depot,truck,hurt+Vec3{0,0,10},home})
	{
		key(SDL_SCANCODE_F7);
		assert(game.strategy.center.x==expected.x && game.strategy.center.z==expected.z);
	}
	m.noticeTime = 0;
	game.Draw();
	const auto findTruck = [&] {
		for (float x=0;x<game.Width();x+=3)
		{
			const simplegl::Vec2 at{x,72};
			const auto slot = game.AlertAt(at);
			if (slot && *slot>=0 && alarm.reports[unsigned(*slot)].kind==Alarm::Truck) return at;
		}
		assert(false);
		return simplegl::Vec2{};
	};
	const auto cursor = findTruck();
	game.placement = Structure::Wall;
	assert(!game.AlertAt(cursor));
	game.placement.reset();
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	SDL_Event event{};
	event.button.button = SDL_BUTTON_LEFT;
	event.button.x = cursor.x*float(w)/game.Width();
	event.button.y = cursor.y*float(h)/640;
	event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
	game.MissionEvent(event);
	event.type = SDL_EVENT_MOUSE_BUTTON_UP;
	game.MissionEvent(event);
	assert(game.strategy.center==truck && !game.dragging && game.Selection()==selection);
	assert(Multiplayer::Checksum(game)==hash);

	// A fifth contact replaces the weakest one. The four last positions
	// stay available briefly after their live markers disappear.
	m.Warn(0,Alarm::Dozer,{230,0,-205});
	assert(count()==4 && std::ranges::none_of(alarm.reports,[](const auto& hit) { return hit.kind==Alarm::Squad; }));
	m.ticks += Alarm::lifetime;
	assert(!count() && !game.AlertAt(cursor));
	alarm.cycleUntil = 0;
	key(SDL_SCANCODE_F7);
	assert(m.notice.find("8s ago")!=std::string::npos && m.Side()==0);
	m.ticks += Alarm::memory-Alarm::lifetime;
	assert(alarm.Best(m.ticks)<0);
	m.Warn(0,Alarm::Home,home);
	game.SwitchTeam(1);
	assert(alarm.Best(m.ticks)<0 && !alarm.call);
	game.SwitchTeam(4);
	m.Warn(m.Side(),Alarm::Base,depot);
	assert(m.Observing() && alarm.Best(m.ticks)<0);
}

static void DirectOrders(Game& game)
{
	auto& m = game.mission;
	m.SetParticipants(15);
	auto key = [&](SDL_Scancode code, SDL_Keymod mod = SDL_KMOD_NONE) {
		SDL_Event event{};
		event.type = SDL_EVENT_KEY_DOWN;
		event.key.scancode = code;
		event.key.mod = mod;
		assert(game.MissionEvent(event));
	};
	const auto nearby = [](Vec3 p, Vec3 q) { return std::hypot(p.x-q.x,p.z-q.z)<8; };
	Stand(m,0,{0,0,96});
	Stand(m,1,{-22,0,102});
	Stand(m,2,{24,0,104});
	auto* builder = m.Deploy(0,{VehicleKind::Bulldozer},{68,0,110},{70,0,110});
	auto* radio = m.Deploy(0,{.rank=Rank::Radio},{50,0,118},{50,0,118});
	auto* extra = m.Deploy(0,{}, {0,0,120},{0,0,120});
	assert(builder && radio && extra);
	const auto extraId = unsigned(extra-m.roster.data());
	auto& truck = m.roster[3];
	game.SelectGroup(1);
	assert(m.Escort(0,UnitMask::One(extraId),0));
	truck.selected = builder->selected = radio->selected = true;
	m.UpdateVision();
	game.ToggleControl(0);
	assert(!m.Strategic() && !game.vehicle);
	const auto selected = UnitMask(6) | UnitMask::One(extraId);
	assert(game.FieldSquad()==selected);
	key(SDL_SCANCODE_Q);
	assert(extra->selected && m.roster[1].order.escort==0 && m.roster[2].order.escort==0);
	assert(truck.tank->haul.automatic && truck.order.escort<0 && builder->order.escort<0 && radio->order.escort<0);
	Advance(game,60*10);
	for (auto bits=selected;bits;bits.DropFirst()) assert(nearby(m.Position(int(bits.First())),m.Position(0)));
	key(SDL_SCANCODE_H);
	assert(extra->order.hold && m.roster[1].order.hold && !truck.order.hold && !builder->order.hold);
	assert(!radio->order.hold && !m.roster[0].order.hold);

	// The sky, a blind order from a peer and an obsolete controller
	// cannot redirect the squad. All three cases must preserve Hold.
	game.lookPitch = .6f;
	key(SDL_SCANCODE_F);
	assert(!game.advanceUntil && extra->order.hold);
	game.Execute(0,{Action::Signal,int(FieldOrder::Advance),0,selected,415,400});
	game.Execute(0,{Action::Signal,int(FieldOrder::Follow),1,selected});
	assert(extra->order.hold && m.roster[2].order.hold);
	assert((!Command{Action::Signal,3,0,selected}.Valid()));
	assert((!Command{Action::Signal,0,-1,selected}.Valid()));
	assert((!Command{Action::Signal,0,0,~UnitMask{}}.Valid()));
	const auto rounds = m.Local().rounds;
	game.lookYaw = 0;
	game.lookPitch = -.05f;
	const auto camera = game.Camera(1);
	const auto expected = camera.eye+camera.direction*(-camera.eye.y/camera.direction.y);
	key(SDL_SCANCODE_F);
	assert(game.advanceUntil>m.ticks && nearby(game.advancePoint,expected));
	for (auto bits=selected;bits;bits.DropFirst())
	{
		const auto& order = m.roster[bits.First()].order;
		assert(order.attackMove && order.escort<0 && nearby(order.goal,game.advancePoint));
	}
	assert(m.Local().rounds==rounds && !m.Local().trigger);
	game.Draw();
	Advance(game,60*12);
	assert(nearby(extra->Position(),expected));
	key(SDL_SCANCODE_Q);
	assert(extra->order.escort==0 && !game.advanceUntil);
	key(SDL_SCANCODE_H);
	const auto weapon = m.Local().equipped_weapon;
	key(SDL_SCANCODE_1,SDL_KMOD_ALT);
	assert(m.Local().equipped_weapon==weapon && game.FieldSquad()==UnitMask(6));
	key(SDL_SCANCODE_Q);
	assert(extra->order.hold && m.roster[2].order.escort==0);
	game.ToggleControl();
	assert(m.Strategic() && game.Selection()==UnitMask(6));

	// Taking control of an escort makes it a valid leader. Use the
	// turret's actual ray even if the chase camera is pointed elsewhere.
	game.ToggleControl(1);
	key(SDL_SCANCODE_Q);
	assert(m.roster[2].order.escort==1 && m.roster[1].order.escort<0);
	game.ToggleControl();
	auto* tank = m.Deploy(0,{VehicleKind::Tank},{-46,0,102},{-46,0,102});
	assert(tank && tank->tank);
	const auto id = int(tank-m.roster.data());
	game.ToggleControl(id);
	auto& body = *tank->tank;
	body.patrol.heading = body.turret_yaw = 0;
	body.pitch = -.17f;
	body.RememberPose();
	game.lookYaw = 1;
	game.lookPitch = .55f;
	m.UpdateVision();
	const auto aim = game.VehicleRay().AimPoint(m);
	key(SDL_SCANCODE_F);
	assert(game.advanceUntil>m.ticks && nearby(game.advancePoint,aim));
	assert(m.roster[1].order.attackMove && m.roster[2].order.attackMove);
	key(SDL_SCANCODE_Q);
	assert(m.roster[1].order.escort==id);
	game.Draw();
	game.ToggleControl();
	game.Execute(0,{Action::Signal,int(FieldOrder::Hold),id,UnitMask(6)});
	assert(m.roster[1].order.escort==id);
}

static void Results(Game& game)
{
	auto& report = game.debrief;
	auto& m = game.mission;
	assert(report.samples.size()==1 && report.samples.front().tick==0);
	// Long matches thin their graph without touching the simulation.
	Debrief longGame;
	for (int i=0;i<=5760;++i)
	{
		m.ticks = i*300;
		longGame.Record(m);
		assert(longGame.samples.size()<=512 && longGame.samples.front().tick==0);
	}
	assert(longGame.interval>300);
	m.ticks = 0;
	m.participants = 1;
	Advance(game,615);
	assert(report.samples.size()==3 && report.samples.back().tick==600);
	// Leave one survivor so this tick really ends the match, even when
	// the local player can spectate after losing an army.
	m.DamageBuilding(m.armies[2].Headquarters().building,999);
	m.DamageBuilding(m.armies[3].Headquarters().building,999);
	m.DamageBuilding(m.armies[0].Headquarters().building,999);
	game.MissionStep(1.f/60);
	assert(m.phase==Mission::Phase::Defeat && report.lostAt[0]==616 && report.samples.back().tick==616);
	assert(report.samples.back().values[Debrief::Strength][0]==0);
	// Neither repeated frames nor new ticks can resample the final result.
	const auto frozen = report.samples;
	for (int i=0;i<3600;++i)
	{
		m.ticks = 616+i;
		report.Record(m);
	}
	m.ticks = 616;
	assert(report.samples==frozen && report.interval==300);
	const auto endState = Multiplayer::Checksum(game);
	const auto mouse = [&](int x,int y, bool hover = false) {
		int w,h;
		SDL_GetWindowSize(game.window,&w,&h);
		const float scale = std::min(float(w)/776,float(h)/640);
		SDL_Event event{};
		if (hover)
		{
			event.type = SDL_EVENT_MOUSE_MOTION;
			event.motion.x = float(w)/2+float(x)*scale;
			event.motion.y = float(h)/2+float(y-320)*scale;
		}
		else
		{
			event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
			event.button.button = SDL_BUTTON_LEFT;
			event.button.x = float(w)/2+float(x)*scale;
			event.button.y = float(h)/2+float(y-320)*scale;
		}
		assert(game.MissionEvent(event));
	};
	game.Draw();
	mouse(0,187);
	assert(!game.restart && !game.disconnect && !game.exitRequested);
	mouse(0,322);
	assert(report.metric==Debrief::Plastik);
	mouse(25,397,true);
	assert(report.inspected==1);
	game.Draw();
	mouse(234,322);
	assert(report.metric==Debrief::Energy && report.inspected==-1);
	game.Draw();
	assert(Multiplayer::Checksum(game)==endState);
	mouse(235,550);
	assert(game.exitRequested);
	game.exitRequested = false;
	mouse(0,550);
	assert(game.disconnect);
	game.disconnect = false;
	// A client leaves the session without becoming a host.
	game.multiplayer.mode = Multiplayer::Mode::Join;
	mouse(-236,550);
	assert(!game.restart && game.disconnect);
	game.multiplayer.mode = Multiplayer::Mode::Offline;
	game.disconnect = false;
	mouse(-236,550);
	assert(game.restart && !game.disconnect);
	auto& session = game.session;
	const auto map = session.level;
	const auto setting = session.difficulty;
	const auto team = session.startingTeam;
	session.volume = {65,40};
	session.ResetLobby(game.restart);
	assert(session.volume.sfx==65 && session.volume.music==0);
	assert(session.launch && session.MenuFrame() && session.level==map && session.difficulty==setting &&
		session.startingTeam==team && !session.multiplayer.started);
}

static void Press(Game& game, SDL_Scancode key, SDL_Keymod mods = SDL_KMOD_NONE)
{
	SDL_Event event{};
	event.type = SDL_EVENT_KEY_DOWN;
	event.key.scancode = key;
	event.key.mod = mods;
	assert(game.MissionEvent(event));
}

static void Marker(Game& game)
{
	auto& m = game.mission;
	const auto& yard = game.map.yard;
	const auto selection = game.Selection();
	assert(!m.TeamMarker());
	const auto before = Multiplayer::Checksum(game);
	game.strategy.center = yard.Surface({0,0,0});
	game.strategy.zoom = 100;
	game.strategy.Clamp();
	game.mouse = {game.Width()/2,320};
	Press(game,SDL_SCANCODE_G,SDL_KMOD_CTRL);
	assert(m.TeamMarker() && *m.TeamMarker()==yard.Surface(*m.TeamMarker()));
	assert(std::abs(m.TeamMarker()->x)<.1f && std::abs(m.TeamMarker()->z)<.1f);
	assert(!m.InView(*m.TeamMarker()) && game.Selection()==selection);
	assert(before!=Multiplayer::Checksum(game));
	game.Draw();
	assert(game.ringCenter==m.armies[0].marker);

	int width,height;
	SDL_GetWindowSize(game.window,&width,&height);
	SDL_Event click{};
	click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
	click.button.button = SDL_BUTTON_LEFT;
	click.button.x = float(width)*.55f;
	click.button.y = float(height)*.5f;
	SDL_SetModState(SDL_KMOD_LALT);
	assert(game.MissionEvent(click));
	click.type = SDL_EVENT_MOUSE_BUTTON_UP;
	game.MissionEvent(click);
	SDL_SetModState(SDL_KMOD_NONE);
	assert(m.TeamMarker()->x>1 && !game.dragging && game.Selection()==selection);

	const auto target = game.map.Home(1);
	game.mouse = game.minimap.Plot(target);
	Press(game,SDL_SCANCODE_G,SDL_KMOD_CTRL);
	const auto point = *m.TeamMarker();
	assert(std::hypot(point.x-target.x,point.z-target.z)<.01f);
	assert(point==yard.Surface(point));
	game.Execute(0,{Action::Mark,1,-1,{},yard.extent+1,0});
	assert(*m.TeamMarker()==point);
	assert((!Command{Action::Mark,2}.Valid()));
	assert((!Command{Action::Mark,1,-1,1}.Valid()));
	assert((!Command{Action::Mark,1,-1,{},NAN,0}.Valid()));
	m.Local().team = Team::Tan;
	assert(!m.TeamMarker());
	m.Local().team = Team::Green;
	Press(game,SDL_SCANCODE_BACKSPACE);
	assert(!m.TeamMarker() && before==Multiplayer::Checksum(game));

	Stand(m,0,{0,0,96});
	m.UpdateVision();
	game.ToggleControl(0);
	game.flight = {};
	game.lookYaw = 0;
	game.lookPitch = -.15f;
	Press(game,SDL_SCANCODE_G);
	assert(m.TeamMarker() && m.TeamMarker()->z<96 && m.TeamMarker()->z>70);
	game.Draw();
	assert(game.ringCenter==m.armies[0].marker);
	game.lookYaw = 3.14f;
	game.Draw();
	Press(game,SDL_SCANCODE_BACKSPACE);
	assert(!m.TeamMarker());
}

static void GuidedOpening(Game& game)
{
	auto& m = game.mission;
	auto& camp = game.lessons[m.Side()];
	auto& army = m.armies[m.Side()];
	Plastik ledger(m);
	const auto before = Multiplayer::Checksum(game);
	assert(!game.session.training);
	Press(game,SDL_SCANCODE_F12);
	assert(game.session.training);
	game.Draw();
	assert(before==Multiplayer::Checksum(game));

	const auto click = [&](simplegl::Vec2 point, bool right = false) {
		SDL_Event event{};
		int w,h;
		assert(SDL_GetWindowSize(game.window,&w,&h));
		event.button.button = right ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
		event.button.x = point.x*float(h)/640;
		event.button.y = point.y*float(h)/640;
		for (auto type : {SDL_EVENT_MOUSE_BUTTON_DOWN,SDL_EVENT_MOUSE_BUTTON_UP})
		{
			event.type = type;
			assert(game.MissionEvent(event));
		}
	};
	const auto marked = [&](BootCamp::Step step) {
		const auto tip = camp.Next(game);
		assert(tip.step==step && tip.highlight.width>0);
		const auto [x,y,w,h] = tip.highlight;
		click({x+w*.5f,y+h*.5f});
	};
	const auto until = [&](auto ready) {
		for (int i=0;i<60*60 && !ready();++i) Advance(game,1);
		assert(ready());
		ledger.Check(m);
	};

	// Use the indicated targets like a new player, including the HQ card.
	marked(BootCamp::Dozer);
	assert(game.Selected(army.Headquarters()));
	marked(BootCamp::Dozer);
	assert(army.Headquarters().queue.front().vehicle==VehicleKind::Bulldozer);
	until([&]{ return army.builders!=0; });
	Press(game,SDL_SCANCODE_7);
	until([&]{ return m.Builder(m.Side())->soldier->facility<0; });
	marked(BootCamp::Barracks);
	assert(game.placement==Structure::Barracks);
	for (int y=185;y<=420 && m.projects.empty();y+=25)
		for (int x=300;x<650 && m.projects.empty();x+=35)
		{
			const simplegl::Vec2 point{float(x),float(y)};
			if (m.Build(int(m.Side()),game.Unproject(point),Structure::Barracks,true)) click(point);
		}
	assert(!m.projects.empty());
	Advance(game,90);
	Press(game,SDL_SCANCODE_H);
	Advance(game,5);
	const auto interrupted = camp.Next(game);
	assert(interrupted.step==BootCamp::Barracks && interrupted.highlight.width);
	click(game.Project(m.projects.begin()->second.point),true);
	until([&]{ return army.HasBarracks(); });
	// Pan away from the finished barracks. The pointer moves to its
	// minimap position and the same click recenters the camera.
	game.strategy.center = {};
	marked(BootCamp::Recruit);
	assert(!game.Selected(army.Site(Facility::Barracks)));
	marked(BootCamp::Recruit);
	assert(game.Selected(army.Site(Facility::Barracks)));
	Press(game,SDL_SCANCODE_R);
	until([&]{ return camp.Next(game).step==BootCamp::Upgrade; });
	// A forward barracks may put HQ off screen. Follow the team button
	// first in that case, then click HQ and its upgrade card.
	for (int i=0;i<3 && !army.Headquarters().Upgrading();++i) marked(BootCamp::Upgrade);
	assert(army.Headquarters().Upgrading());

	// A custom 1 may include the whole army, so never promise it will
	// leave the fresh recruit behind. Restore the default and take the pair.
	assert(camp.Next(game).action[0]=='1');
	game.SelectGroup(0);
	game.SelectGroup(1,Game::GroupAction::Save);
	game.SelectProducers(Facility::HQ,false);
	assert(camp.Next(game).action[0]=='Q');
	game.SelectGroup(1,Game::GroupAction::Reset);
	Press(game,SDL_SCANCODE_1);
	assert(game.Selection().Count()==2 && camp.Next(game).step==BootCamp::Advance);
	Press(game,SDL_SCANCODE_F);
	click({game.Width()/2,186},true);
	assert(camp.advanced && camp.Next(game).step==BootCamp::Lead);
	Press(game,SDL_SCANCODE_C);
	game.flight = {};
	assert(!m.Strategic() && game.FieldSquad());
	Press(game,SDL_SCANCODE_Q);
	assert(camp.led);
	Press(game,SDL_SCANCODE_TAB);
	game.flight = {};
	Press(game,SDL_SCANCODE_7);
	marked(BootCamp::Lead);
	assert(game.placement==Structure::Tower);
	click({game.Width()/2,270},true);
	assert(!game.placement);
	if (m.Side()==0)
	{
		// Check that a reservation silences the prompt, even before the
		// dozer arrives. Other starts deliberately skip this optional step.
		const auto hq = army.Headquarters().point;
		const auto pending = m.projects.size();
		for (int z=-20;z<=20 && m.projects.size()==pending;z+=4)
			for (int x=-20;x<=20 && m.projects.size()==pending;x+=4)
			{
				const auto p = hq+Vec3{float(x),0,float(z)};
				if (m.Build(int(m.Side()),p,Structure::Tower,true))
					game.Submit({Action::Build,int(Structure::Tower),0,{},p.x,p.z});
			}
		assert(m.projects.size()==pending+1 && camp.Next(game).highlight.width==0);
	}
	until([&]{ return army.HQLevel()==2; });
	assert(camp.Next(game).step==BootCamp::Complete);
	game.Draw();
	assert(camp.finished==m.ticks);
	Press(game,SDL_SCANCODE_F12);
	assert(!game.session.training);
}

bool FieldCheck(Game& game, std::string_view name)
{
	if (name=="drops") DropSites(game);
	else if (name=="workertraffic") WorkerTraffic(game);
	else if (name=="pedestrians") Pedestrians(game);
	else if (name=="worksites") WorkSites(game);
	else if (name=="kits") Pickups(game);
	else if (name=="kitsignals") Signals(game);
	else if (name=="kitconvoy") Convoy(game);
	else if (name=="advance") AttackMove(game);
	else if (name=="ranks") Ranks(game);
	else if (name=="muster") Muster(game);
	else if (name=="producers") Producers(game);
	else if (name=="squadbuttons") SquadButtons(game);
	else if (name=="closein") CloseIn(game);
	else if (name=="reinforce") Reinforcements(game);
	else if (name=="alerts") ContactReports(game);
	else if (name=="signals") DirectOrders(game);
	else if (name=="marker") Marker(game);
	else if (name=="bootcamp") GuidedOpening(game);
	else if (name=="debrief") Results(game);
	else if (name=="armoredcolumn") ArmoredColumn(game);
	else if (name=="waypoints") Waypoints(game);
	else if (name=="flightplan") FlightPlan(game);
	else if (name=="fighter") Fighter(game);
	else if (name=="sortie") Sortie(game,false);
	else if (name=="airstrike") Sortie(game,true);
	else if (name=="firelane") FireLane(game);
	else if (name=="runners") Runners(game);
	else return false;
	std::printf("Field exercise %s passed.\n",name.data());
	return true;
}

// Save on the exact tick that work transfers between two paid projects.
// A restored worker must finish the next job without paying a second time.
static void QueuedConstructionSave()
{
	GameSession lobby({},true);
	lobby.multiplayer.seed = 41;
	auto game = std::make_unique<Game>(lobby);
	assert(game->Start(41));
	Plastik budget(game->mission);
	const auto until = [&](auto ready) {
		for (int i=0;i<90*60 && !ready();++i)
		{
			game->MissionStep(1.f/60);
			budget.Check(game->mission);
		}
		assert(ready());
	};

	game->SelectProducers(Facility::HQ,false);
	game->Train({VehicleKind::Bulldozer});
	until([&]{return game->mission.armies[0].builders>0;});
	game->SelectGroup(7);
	until([&]{return game->mission.Builder(0)->soldier->facility<0;});
	const auto order = [&](Structure type, Action action) {
		auto& m = game->mission;
		const auto home = m.armies[0].Headquarters().point;
		for (int x=-5;x<=5;++x)
		for (int z=-5;z<=5;++z)
		{
			const auto p = home+Vec3{float(x*cellSize),0,float(z*cellSize)};
			if (!m.Build(0,p,type,true)) continue;
			const int id = m.nextProject;
			game->Submit({action,int(type),0,{},p.x,p.z});
			assert(m.projects.contains(id));
			return id;
		}
		return 0;
	};
	const auto first = order(Structure::Barracks,Action::Build);
	const auto second = order(Structure::Tower,Action::QueueBuild);
	assert(first && second && game->mission.Builder(0)->work==first);
	// Save the second blade stroke while the first building rises.
	until([&]{return game->mission.projects.at(second).setup==20;});
	assert(game->mission.Builder(0)->work==second);
	game->Submit({Action::Mark,1,-1,{},25,-18});
	assert(game->mission.projects.at(first).Started() && !game->mission.armies[0].HasBarracks() && game->Save());
	const auto change = game->mission.ticks;
	const auto finished = [&] {
		return game->mission.armies[0].HasBarracks() && !game->mission.projects.contains(second) && std::ranges::any_of(game->mission.buildings,[](const auto& b) {
			return b.side==0 && b.type==Structure::Tower && b.Ready();
		});
	};
	until(finished);
	const auto completion = game->mission.ticks;
	const auto expected = Multiplayer::Checksum(*game);

	assert(game->Load());
	game.reset();
	lobby.ResetLobby();
	assert(lobby.MenuFrame());
	game = std::make_unique<Game>(lobby);
	assert(game->Start(lobby.multiplayer.seed) && game->Restore());
	assert(game->mission.ticks==change && game->mission.Builder(0)->work==second);
	const auto& preparing = game->mission.projects.at(second);
	assert(preparing.setup==20 && game->mission.Builder(0)->tank->bladeCycle==preparing.SetupFraction());
	assert(game->mission.TeamMarker() && *game->mission.TeamMarker()==game->map.yard.Surface({25,0,-18}));
	Press(*game,SDL_SCANCODE_ESCAPE);
	until(finished);
	assert(game->mission.ticks==completion && Multiplayer::Checksum(*game)==expected);
	std::printf("Switched at %d and finished construction at %d on both runs.\n",change,completion);
}

// Exercise both slots in a disposable directory, including a load from a
// newly constructed lobby. Never write the actual player's files.
bool SaveCheck(std::string_view name)
{
	if (name!="savegame" && name!="colorsave" && name!="sandboxsave" && name!="savequeue") return false;
	const bool sandbox = name=="sandboxsave";
	const Team start = sandbox ? Team::Gray : name=="colorsave" ? Team::Blue : Team::Green;
	char folder[] = "/tmp/plastik-checkpoint-XXXXXX";
	assert(mkdtemp(folder));
	assert(SDL_setenv_unsafe("XDG_DATA_HOME",folder,1)==0);
	if (name=="savequeue")
	{
		QueuedConstructionSave();
		std::filesystem::remove_all(folder);
		return true;
	}
	unsigned state{}, later{}, tick{};
	int bank{}, energy{};
	std::size_t structures{}, fleetSize{};
	std::vector<Debrief::Sample> history;
	std::size_t count{};
	{
		GameSession lobby({},true);
		lobby.level = Battlefield::Hose;
		lobby.difficulty = Difficulty::Hard;
		lobby.multiplayer.seed = 100;
		lobby.Show(GameSession::Page::Briefing);
		SDL_Event choose{};
		choose.type = SDL_EVENT_KEY_DOWN;
		for (unsigned i=0;i<4;++i)
		{
			choose.key.scancode = SDL_Scancode(SDL_SCANCODE_1+i);
			assert(lobby.MenuEvent(choose) && unsigned(lobby.startingTeam)==i && !lobby.launch);
		}
		int w,h;
		SDL_GetWindowSize(lobby.window,&w,&h);
		const float scale = std::min(float(w)/940,float(h)/640);
		choose = {};
		choose.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
		choose.button.button = SDL_BUTTON_LEFT;
		choose.button.x = float(w)/2+(float(unsigned(start))-.5f)*150*scale;
		choose.button.y = float(h)/2+44*scale;
		assert(lobby.MenuEvent(choose) && lobby.startingTeam==start && !lobby.launch);
		if (start==Team::Blue)
		{
			// Pick Purple, reserve the SW pad, remove Gray and give Green
			// its own difficulty. Save an actual menu configuration.
			lobby.SetupClick(-80,210,1);
			lobby.SetupClick(-130,400,1);
			lobby.SetupClick(100,210,1);
			lobby.SetupClick(410,260,1);
			lobby.SetupClick(250,110,-1);
			lobby.SetupClick(-220,350,1);
			lobby.SetupClick(-220,401,1);
			assert(lobby.setup.Valid() && lobby.setup.colors[2]==8);
			assert(lobby.setup.starts[2]==0 && lobby.setup.bots[3]==MatchSetup::closed);
		}
		lobby.DrawMenu();
		lobby.StartMatch();
		assert(lobby.launch);
		Game game(lobby);
		assert(game.Start(100));
		auto& m = game.mission;
		if (start==Team::Blue)
		{
			assert(m.armies[2].plastik==2250 && m.armies[2].energy==900);
			assert(m.buildings.size()==6 && m.map.tanks.size()==3);
		}
		assert(m.Local().team==start && m.Human(unsigned(start)) && m.participants==1u<<unsigned(start));
		assert(game.Selection().Count()==2 && m.roster[unsigned(game.First()+1)].selected);
		assert(game.debug.side==unsigned(start));
		for (unsigned i=0;i<m.roster.size();++i)
			if (m.roster[i].selected) assert(i/Mission::teamSize==m.Side());
		auto& slot = lobby.save;
		assert(slot.path.starts_with(folder) && slot.description.empty());
		assert(!game.Load() && !game.disconnect);
		if (sandbox)
		{
			Press(game,SDL_SCANCODE_F5);
			assert(m.Observing());
			Advance(game,120);
			Press(game,SDL_SCANCODE_F2);
			assert(!m.Observing() && m.Side()==1);
			game.Grant(1,false);
			game.Grant(1,true);
			game.debug.open = true;
			game.debug.speed = 6;
			game.debug.tab = DebugMenu::Tab::Buildings;
			game.debug.index = 1;
			game.DebugSpawn({96,0,120});
			game.debug.index = 11;
			game.wallStart = Snap({-76,0,140},Structure::Wall);
			game.DebugSpawn({-52,0,140});
			game.wallStart.reset();
			game.debug.index = 12;
			game.DebugSpawn({-64,0,140});
			game.debug.index = 14;
			game.wallStart = Snap({46,0,148},Structure::WirePost);
			game.DebugSpawn({62,0,164});
			game.wallStart.reset();
			game.debug.tab = DebugMenu::Tab::Fleet;
			game.debug.index = unsigned(VehicleKind::Jeep);
			game.DebugSpawn({20,0,120});
			game.debug.tab = DebugMenu::Tab::Troops;
			game.debug.index = 0;
			game.DebugSpawn({-20,0,120});
			assert(!m.doors.empty() && !m.wires.empty());
			// Keep a selected ally in the lane. If selection changes are
			// missing on restore it will take a four-second detour.
			game.DebugSpawn({-72,0,-148});
			game.DebugSpawn({-70,0,-148});
			const unsigned start = unsigned(game.First());
			unsigned runner = 0, blocker = 0;
			for (unsigned i=start;i<start+Mission::teamSize;++i)
			{
				auto& unit = m.roster[i];
				unit.selected = false;
				if (!unit.Alive()) continue;
				const auto at = unit.Position();
				if (at.z==-148 && at.x==-72) runner = i;
				if (at.z==-148 && at.x==-70) blocker = i;
			}
			assert(runner && blocker);
			m.roster[runner].selected = true;
			game.Submit({Action::Move,-1,-1,{},-54,-148});
			m.roster[runner].selected = false;
			m.roster[blocker].selected = true;
			Advance(game,20);
			assert(!m.roster[blocker].order.Yielding());
			m.roster[blocker].selected = false;
			Advance(game,12);
			assert(m.roster[blocker].order.Yielding());
			game.debug.open = false;
		}
		const int first = game.First();
		game.SelectGroup(0);
		game.SelectGroup(5,Game::GroupAction::Save);
		assert(m.roster[unsigned(first)].groups&16);
		game.Submit({Action::Train,int(VehicleKind::Bulldozer),int(m.armies[m.Side()].Headquarters().building)});
		const auto p = m.map.Home(m.Side())*.72f;
		game.Submit({Action::AttackMove,-1,-1,{},p.x,p.z});
		game.Submit({Action::QueueMove,-1,-1,{},p.x*.9f,p.z*.9f});
		Advance(game,1200);
		game.Submit({Action::Take,first});
		assert(m.Local().controlled==first);
		game.Signal(FieldOrder::Follow);
		assert(m.roster[unsigned(first+1)].order.escort==first);
		game.Submit({Action::Input,Player::ForwardKey,-1,{},.35f,.05f});
		Advance(game,30);
		game.Submit({Action::Shoot});
		game.minimap.enabled = false;
		game.strategy.center = {25,0,-26};
		game.strategy.Orbit(.25f,.05f);
		tick = unsigned(m.ticks);
		state = Multiplayer::Checksum(game);
		history = game.debrief.samples;
		Press(game,SDL_SCANCODE_F9);
		assert(game.saveNotice=="Mission saved" && !slot.description.empty());
		bank = m.armies[m.Side()].plastik;
		energy = m.armies[m.Side()].energy;
		structures = m.buildings.size();
		fleetSize = m.map.tanks.size();
		assert(slot.Read() && slot.Snapshot() && slot.pending->Verified());
		count = slot.pending->packed.size();
		const auto size = std::filesystem::file_size(slot.path);
		assert(size==sizeof(SaveInfo)+count && count<slot.pending->info.rawSize);
		slot.pending.reset();
		Advance(game,300);
		later = Multiplayer::Checksum(game);
		assert(state!=later);

		// Physical truncation, a changed protocol, a bad payload and
		// an invalid starting team must all leave the live match alone.
		std::ifstream input(slot.path,std::ios::binary);
		std::string bytes(size,' ');
		assert(input.read(bytes.data(),std::streamsize(size)));
		input.close();
		const auto replace = [&](const std::string& contents) {
			std::ofstream out(slot.path,std::ios::binary);
			out.write(contents.data(),std::streamsize(contents.size()));
			assert(out);
		};
		auto damaged = bytes;
		damaged.back() ^= 1;
		auto old = bytes;
		old[offsetof(SaveInfo,rules)] ^= 1;
		auto badTeam = bytes;
		badTeam[offsetof(SaveInfo,startingTeam)] = 4;
		for (const auto& bad : {old,badTeam,damaged,bytes.substr(0,size-1),bytes.substr(0,12)})
		{
			replace(bad);
			Press(game,SDL_SCANCODE_F10);
			assert(!game.disconnect && !slot.pending && Multiplayer::Checksum(game)==later);
		}
		replace(bytes);
		SaveSlot shared;
		assert(shared.path==slot.path && shared.Read());
		Press(game,SDL_SCANCODE_F10);
		assert(game.disconnect && slot.pending);
		lobby.ResetLobby();
		assert(lobby.MenuFrame() && lobby.multiplayer.seed==100 && lobby.difficulty==Difficulty::Hard);
	}

	{
		GameSession lobby({},true);
		assert(!lobby.save.description.empty() && !lobby.save.pending);
		SDL_Event key{};
		key.type = SDL_EVENT_KEY_DOWN;
		key.key.scancode = SDL_SCANCODE_F10;
		assert(lobby.MenuEvent(key) && lobby.save.pending);
		assert(lobby.MenuFrame() && lobby.multiplayer.seed==100 && lobby.difficulty==Difficulty::Hard);
		Game game(lobby);
		auto& m = game.mission;
		assert(lobby.startingTeam==(sandbox ? Team::Tan : start) && m.Local().team==lobby.startingTeam);
		assert(m.buildings.empty() && m.map.tanks.empty());
		assert(game.Start(100) && game.Restore());
		if (start==Team::Blue)
		{
			assert(m.map.starts[2]==0 && std::string(teamNames[2])=="Purple");
			assert(m.Skill(0)==Difficulty::Normal && m.Skill(1)==Difficulty::Hard);
			assert(m.armies[3].eliminated && !m.armies[3].strength && !m.armies[3].plastik);
		}
		assert(m.armies[m.Side()].plastik==bank && m.armies[m.Side()].energy==energy);
		assert(m.buildings.size()==structures && m.map.tanks.size()==fleetSize);
		assert(m.Local().team==(sandbox ? Team::Tan : start));
		assert(!lobby.save.pending && game.pauseOpen && unsigned(m.ticks)==tick);
		assert(Multiplayer::Checksum(game)==state);
		assert(game.debrief.samples==history);
		assert(m.Local().controlled==game.First() && m.Local().trigger);
		assert(m.roster[unsigned(game.First()+1)].order.escort==game.First());
		assert(game.lessons[m.Side()].led);
		assert(!game.minimap.enabled && std::abs(game.strategy.center.x-25)<.001f);
		assert(m.roster[unsigned(game.First())].groups&GroupBit(5));
		assert(m.savedGroups[m.Side()] & GroupBit(5));
		assert(game.GameSpeed()==(sandbox ? 5. : 1.));
		Press(game,SDL_SCANCODE_ESCAPE);
		Advance(game,300);
		assert(Multiplayer::Checksum(game)==later);
		game.Submit({Action::Release});
		game.factories.push_back(&m.armies[m.Side()].Headquarters());
		Press(game,SDL_SCANCODE_ESCAPE);
		assert(game.pauseOpen && game.Save());
		assert(lobby.save.Read() && lobby.save.Snapshot());
		lobby.ResetLobby();
		assert(lobby.MenuFrame());
		{
			auto next = std::make_unique<Game>(lobby);
			assert(next->Start(100) && next->Restore() && next->factories.size()==1);
			assert(next->factories.front()==&next->mission.armies[m.Side()].Headquarters());
			assert(Multiplayer::Checksum(*next)==Multiplayer::Checksum(game));
		}
		// Back out of the loading screen. The file is still available
		// and the next trip through the lobby must wait for input.
		assert(lobby.LoadCheckpoint());
		auto abort = std::make_unique<Game>(lobby);
		assert(abort->Start(100));
		key.key.scancode = SDL_SCANCODE_ESCAPE;
		assert(SDL_PushEvent(&key));
		assert(!abort->Restore() && !abort->restoring && !abort->exitRequested);
		assert(abort->saveNotice.empty() && !lobby.save.pending);
		lobby.ResetLobby();
		assert(!lobby.launch && lobby.save.Read());
	}
	std::filesystem::remove_all(folder);
	std::printf("Restored %zu compressed bytes at tick %u and matched the following 300 ticks.\n",count,tick);
	return true;
}
