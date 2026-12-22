// Exercise the real fixed-step loop with no render pacing. See docs/TESTING.md.
#include "game.hpp"
#include <SDL3/SDL.h>
#include <cassert>
#include <cstdio>
#include <cmath>
#include <string_view>

static void checks(Game& game)
{
	auto& m = *game.mission;
	for (auto* flag : game.map.flags)
	{
		const auto point = game.Unproject(game.Project(flag->home));
		assert(simplegl::dot(point-flag->home,point-flag->home)<0.001f);
		const auto& field = game.map.navigation.Distances(game.map.navigation.Index(flag->home));
		for (auto& u : m.roster) assert(field[unsigned(game.map.navigation.Index(u.soldier->spawn))]<300);
	}
	assert(game.map.tanks.empty() && m.buildings.size()==8);
	for (unsigned i=0;i<m.roster.size();++i)
	{
		const auto& member = m.roster[i];
		const auto slot = i%Mission::squad;
		assert(member.enlisted==(slot<3) && member.soldier->sarge==(slot==0));
		assert(member.soldier->health==(slot ? 4 : 12));
		if (!slot)
		{
			const auto side = i/Mission::squad;
			assert(m.armies[side].strength==3 && m.armies[side].plants==1);
			assert(m.buildings[side].type==Structure::Generator && unsigned(m.buildings[side].side)==side);
			assert(member.soldier->equipped_weapon==Weapon::M60);
		}
	}
	game.ToggleControl(0);
	assert(game.player.sarge && game.player.health==12);
	game.player.Hit();
	game.player.Equip(Weapon::None);
	game.ToggleControl();
	for (int i=0;i<12;++i) game.MissionStep(1.f/60);
	assert(m.roster[0].soldier->equipped_weapon==Weapon::None);
	assert(m.roster[0].soldier->health==11);
	game.SelectGroup(1,false);
	game.OrderAt({0,0,-36});
	auto& unit = *m.roster[1].soldier;
	auto& other = *m.roster[2].soldier;
	const auto start = other.character.feet();
	unit.health = 3;
	unit.rounds = 9;
	game.ToggleControl();
	assert(m.controlled==1 && !unit.Active() && game.player.health==3 && game.player.rounds==9);
	game.Fire();
	assert(game.player.rounds==8 && !Spec(Weapon::Rifle).automatic);
	for (int id=2; id<=7; ++id)
	{
		game.player.Equip(Weapon(id));
		assert(game.player.rounds==arsenal[id].capacity);
		game.player.Tick(2);
		const auto shot = game.player.FireRifle({0,1,0},{0,0,-10},false,game.map.rifle_random);
		assert(shot && shot->weapon==Weapon(id) && shot->direction.z<0);
		game.player.Tick(2);
		game.Draw();
	}
	game.player.Equip(Weapon::Rifle);
	assert(game.player.rounds==8);
	for (int i=0;i<90;++i) game.MissionStep(1.f/60);
	assert(other.character.feet()!=start);
	game.ToggleControl();
	assert(unit.Active() && unit.rounds==8 && unit.health==3 && m.Strategic());
	m.Take(1);
	for (int i=0;i<4;++i) game.player.Hit();
	game.MissionStep(1.f/60);
	assert(m.Strategic() && !unit.Active());
	m.Recruit(0);
	assert(m.armies[0].plastik==60);
	for (int i=0;i<750;++i) game.MissionStep(1.f/60);
	assert(!unit.Active() && m.armies[0].strength==4);
	for (int i=0;i<1120;++i) game.MissionStep(1.f/60);
	assert(unit.Active() && unit.health==4);
	m.armies[0].plastik = 85;
	assert(!m.Build(0,{140,0,100}) && !m.Build(0,{-121,0,100}));
	assert(!m.Buy(0,{0,0,0}) && !m.Buy(0,{-150,0,100}));
	assert(m.Buy(0,{-150,0,60}) && !m.Buy(1,{-150,0,60}));
	assert(m.Build(0,{-150,0,60}) && m.armies[0].plastik==0 && m.buildings.size()==9);
	m.armies[0].plastik = 45;
	assert(!m.Build(0,{0,0,0},Structure::Depot));
	assert(m.Build(0,{-140,0,100},Structure::Depot) && !m.armies[0].plastik);
	unit.character.respawn({-145,0,100});
	unit.health = 2;
	unit.magazines = 1;
	m.ServiceDepots();
	assert(unit.health==3 && unit.magazines==2);
	auto* flag = game.map.flags[2];
	unit.character.respawn(flag->home);
	m.Capture();
	assert(flag->carrier==1 && !m.armies[0].score);
	m.Take(1);
	game.player.character.respawn(game.map.flags[0]->home);
	m.Capture();
	assert(!flag->carrier && m.armies[0].score==1);
	m.Release();
	unit.character.respawn(flag->home);
	m.Capture();
	unit.health=0;
	m.Capture();
	assert(!flag->carrier && flag->position==flag->home && m.armies[0].score==1);
	m.ticks = Mission::limit*60-1;
	m.armies[1].score = 1;
	game.MissionStep(1.f/60);
	assert(m.phase==Mission::Phase::Draw);
	m.phase = Mission::Phase::Live;
	m.ticks = Mission::limit*60-1;
	m.armies[3].score = 2;
	game.MissionStep(1.f/60);
	assert(m.phase==Mission::Phase::Defeat);
	m.phase = Mission::Phase::Live;
	m.ticks = 0;
	m.armies[0].score = Mission::target-1;
	auto& runner = *m.roster[2].soldier;
	runner.character.respawn(flag->home);
	m.Capture();
	assert(flag->carrier==2);
	runner.character.respawn(game.map.flags[0]->home);
	game.MissionStep(1.f/60);
	assert(m.phase==Mission::Phase::Victory && m.armies[0].score==Mission::target);
	game.Draw();
	SDL_Event enter{};
	enter.type = SDL_EVENT_KEY_DOWN;
	enter.key.scancode = SDL_SCANCODE_RETURN;
	game.MissionEvent(enter);
	assert(game.restart);
	std::puts("routes, possession, shots, simultaneous orders, Sarge, recovery, casting, land, depots, flags, draw, defeat, victory and restart passed");
}

static void demolition(Game& game)
{
	auto& m = *game.mission;
	auto& force = m.armies[0];
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	const auto select = [&](simplegl::Vec3 point) {
		const auto p = game.Project(point);
		SDL_Event e{};
		e.button.button = SDL_BUTTON_LEFT;
		e.button.x = p.x*float(w)/game.Width();
		e.button.y = p.y*float(h)/640;
		e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
		game.MissionEvent(e);
		e.type = SDL_EVENT_MOUSE_BUTTON_UP;
		game.MissionEvent(e);
	};
	SDL_Event del{};
	del.type=SDL_EVENT_KEY_DOWN;
	del.key.scancode=SDL_SCANCODE_DELETE;
	game.MissionEvent(del);
	game.MissionStep(1.f/60);
	assert(m.roster[0].Alive() && !m.roster[1].Alive() && !m.roster[2].Alive());
	assert(game.map.remains.size()==2 && !force.kills);
	const auto plant = m.buildings[0].point;
	select(plant);
	assert(game.selectedBuilding==0);
	game.MissionEvent(del);
	assert(!m.buildings[0].health && !force.plants && !m.GeneratorCount(plant));
	assert(m.owners[unsigned(m.Tile(plant))]==-1 && m.Buy(0,plant));
	assert(game.map.remains.back().building && game.map.remains.back().bodies);
	force.plastik=2000;
	assert(m.Buy(0,{-130,0,60}));
	for (float x : {-137.f,-130.f})
		for (float z : {53.f,60.f}) assert(m.Build(0,{x,0,z}));
	const simplegl::Vec3 extra{-123,0,60};
	assert(m.GeneratorCount(extra)==4 && !m.Build(0,extra,Structure::Generator,true));
	assert(!m.Build(0,extra) && force.plants==4);
	select({-137,0,53});
	assert(game.selectedBuilding);
	game.MissionEvent(del);
	assert(m.GeneratorCount(extra)==3 && m.owners[unsigned(m.Tile(extra))]==0);
	assert(m.Build(0,extra));
	select(Map::Barracks(Team::Green));
	assert(game.selectedSite);
	game.MissionEvent(del);
	assert(!force.sites[0].built && m.owners[unsigned(m.Tile(Map::Barracks(Team::Green)))]==-1);
	assert(!game.map.physics.cast_ray(Map::Barracks(Team::Green)+simplegl::Vec3{0,8,0},{0,-7,0}));
	game.Draw();
	// A distant AI unit has no infantry target and attacks the generator.
	auto& attacker = m.roster[Mission::squad+1];
	attacker.soldier->character.respawn({-100,0,60});
	attacker.order = {attacker.Position()};
	auto& target = m.buildings.back();
	const auto before = target.health;
	for (int i=0;i<120;++i) game.MissionStep(1.f/60);
	assert(target.health<before);
	for (int i=0;i<3;++i) game.shot_effects.Add({{-112,1,60},{-1,0,0},Team::Tan,false,Weapon::Bazooka});
	for (int i=0;i<30;++i) game.MissionStep(1.f/60);
	assert(!target.health && m.GeneratorCount(extra)==3);
	std::puts("Supr, shared plots, generator limit, collision removal, AI gunfire and explosive damage passed");
}

static void barracksControls(Game& game)
{
	auto& m = *game.mission;
	auto& green = m.armies[0];
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	const auto click = [&](simplegl::Vec2 at, Uint8 button=SDL_BUTTON_LEFT) {
		SDL_Event event{};
		event.button.x = at.x*float(w)/game.Width();
		event.button.y = at.y*float(h)/640;
		event.button.button = button;
		event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
		game.MissionEvent(event);
		event.type = SDL_EVENT_MOUSE_BUTTON_UP;
		game.MissionEvent(event);
	};
	SDL_Event r{};
	r.type = SDL_EVENT_KEY_DOWN;
	r.key.scancode = SDL_SCANCODE_R;
	game.MissionEvent(r);
	auto& barracks = green.Site(Facility::Barracks);
	assert(!barracks.production && green.plastik==100);
	click(game.Project(Map::Barracks(Team::Tan)));
	assert(!game.selectedSite);
	click(game.Project(Map::Barracks(Team::Green)));
	assert(game.selectedSite==Facility::Barracks && !m.roster[1].selected && game.ActionCount()==1);
	const simplegl::Vec3 goal{-110,0,64};
	click(game.Project(goal),SDL_BUTTON_RIGHT);
	game.MissionEvent(r);
	assert(barracks.production==12 && green.plastik==60);
	game.Train({VehicleKind::Jeep});
	assert(barracks.queue.size()==1 && green.plastik==60);
	game.Draw();
	click(game.Project(m.Position(1)));
	assert(!game.selectedSite && m.roster[1].selected);
	green.plastik = 1000;
	for (int i=0;i<2;++i)
	{
		game.SelectGroup(1,false);
		click({game.Width()*(6.5f+float(i))/9,600});
		const simplegl::Vec3 base{-126,0,i ? 99.f : 78.f};
		click(game.Project(base));
		assert(game.selectedSite==Facility(i+1) && game.ActionCount()==2);
		game.SelectGroup(1,false);
		assert(!game.selectedSite);
		click(game.Project(base));
		assert(game.selectedSite==Facility(i+1));
		game.MissionEvent(r);
		game.Train({i ? VehicleKind::Jeep : VehicleKind::Plane});
		assert(barracks.queue.size()==1 && green.sites[unsigned(i+1)].queue.empty());
		click({game.Width()*.75f,600});
		game.Draw();
	}
	assert(green.plastik==1000-70-90-55-100);
	game.SelectGroup(1,false);
	m.Produce(0,13);
	assert(m.roster[3].order.goal==m.tracks.Position(m.tracks.Index(goal)));
	assert(green.sites[1].production==3 && green.sites[2].production==11);
	m.Produce(0,4);
	assert(m.roster[4].tank && m.roster[4].tank->kind==VehicleKind::Jeep);
	m.Produce(0,8);
	assert(m.roster[5].tank && m.roster[5].tank->kind==VehicleKind::Plane);
	assert(m.roster[4].order.goal!=m.roster[5].order.goal);
	for (int i=0;i<6;++i) m.Recruit(0);
	assert(barracks.Full() && green.plastik==485);
	std::puts("three production buildings, selection, hotkey gating, independent queues and rally orders passed");
}

static void factories(Mission& m)
{
	m.armies[0].plastik=260;
	assert(!m.Purchase(0,VehicleKind::Tank,{-90,0,78}));
	assert(!m.Build(0,{126,0,78},Structure::Garage));
	assert(m.Build(0,{-126,0,78},Structure::Garage));
	assert(!m.Purchase(0,VehicleKind::Plane,{-90,0,78}));
	assert(m.Build(0,{-126,0,99},Structure::Airfield));
	assert(m.armies[0].plastik==100);
}

static void vehicleShop(Game& game)
{
	auto& m = *game.mission;
	auto& force = m.armies[0];
	factories(m);
	const simplegl::Vec3 rally{-80,0,78};
	assert(m.Purchase(0,VehicleKind::Plane,rally,true));
	assert(!m.Purchase(0,VehicleKind::Jeep,Map::Barracks(Team::Green)));
	assert(!m.Purchase(0,VehicleKind::Jeep,{161,0,0}));
	assert(force.plastik==100 && !force.sites[0].production && game.map.tanks.empty());
	force.plastik=1000;
	for (unsigned type=0; type<std::size(fleet); ++type)
	{
		const int before = force.plastik;
		assert(m.Purchase(0,VehicleKind(type),rally));
		assert(force.plastik==before-fleet[type].price);
		m.Produce(0,15);
		assert(game.map.tanks.size()==type);
		m.Produce(0,10);
		if (type%2)
		{
			// An occupied exit delays delivery without charging a second time.
			assert(force.sites[type/2+1].production>0 && game.map.tanks.size()==type);
			auto& path = game.map.tanks.back().actor->patrol;
			path.position = path.previous = path.target = {-90,0,20*float(type)};
			m.Produce(0,2);
		}
		auto& member = m.roster[3+type];
		assert(member.Alive() && member.tank && member.tank->driver==member.soldier);
		assert(member.Position()==force.sites[type/2+1].yard && member.tank->kind==VehicleKind(type));
		assert(member.tank->AimCannon(0,0,true,false));
		game.ToggleControl(int(3+type));
		assert(game.vehicle==member.tank);
		m.Board();
		assert(!game.vehicle->driver && !game.player.mounted);
		m.Board();
		assert(game.vehicle->driver && game.player.mounted);
		game.Draw();
		game.ToggleControl();
	}
	assert(force.purchases==4 && !m.Purchase(0,VehicleKind::Jeep,rally));
	auto& first = *game.map.tanks[0].actor;
	auto& second = *game.map.tanks[1].actor;
	first.Damage(50);
	second.Damage(50);
	first.repair = second.repair = .01f;
	m.Tick(1.f/60);
	assert(first.armor && !second.armor);
	first.patrol.position = {-64,0,0};
	second.repair = .01f;
	m.Tick(1.f/60);
	assert(second.armor && second.patrol.position==second.patrol.start);
	m.Recruit(0);
	m.Produce(0,13);
	assert(force.strength==8 && m.roster[7].Alive() && !m.roster[7].tank);
	for (int side=1; side<4; ++side)
	{
		m.armies[unsigned(side)].plastik = 500;
		for (int i=0;i<2;++i)
		{
			m.Recruit(side);
			m.Produce(unsigned(side),13);
		}
	}
	m.ticks = m.nextWave*60-1;
	game.MissionStep(1.f/60);
	for (unsigned side=1; side<4; ++side)
	{
		assert(!m.armies[side].sites[side/2+1].queue.empty());
		m.Produce(side,25);
		const auto& crew = m.roster[side*Mission::squad+5];
		assert(m.armies[side].purchases==1 && crew.tank && crew.order.goal!=crew.Position());
	}
	game.Draw();
	std::puts("vehicle queues, prices, blocked exit, crews, seats, AI orders and recruitment passed");
}

static void arsenalChecks(Game& game)
{
	auto& map = game.map;
	auto& m = *game.mission;
	auto* victim = map.units[Mission::squad+1];
	const auto impact = [&](Weapon id, simplegl::Vec3 origin, simplegl::Vec3 axis) {
		ShotEffects shots;
		shots.Add({origin,axis,Team::Green,false,id});
		for (int tick=0; tick<360; ++tick)
		{
			shots.Update(map,1.f/60,true,game.player,{});
			if (shots.impact_count) return shots.impacts[0].position;
		}
		assert(false);
		return simplegl::Vec3{};
	};
	const auto grenade = impact(Weapon::Frag,{0,1,0},{.8f,.6f,0});
	const auto mortar = impact(Weapon::Mortar,{0,1,0},{.6f,.8f,0});
	assert(grenade.x>24 && grenade.x<32 && mortar.x>75 && mortar.x<90);
	const auto fire = impact(Weapon::Flame,{0,1,0},{1,0,0});
	assert(std::abs(fire.x-14)<.1f);
	victim->character.respawn({7,0,0});
	auto* friendly = map.units[1];
	friendly->character.respawn({7,0,1});
	impact(Weapon::Bazooka,{0,1,0},{1,0,0});
	assert(victim->health==0 && friendly->health==ArmyMen::full_health);
	game.MissionStep(1.f/60);
	assert(m.armies[0].kills==1 && m.armies[0].plastik==103);

	factories(m);
	m.armies[0].plastik=999;
	for (int i : {3,4,5})
	{
		assert(m.Purchase(0,VehicleKind(i-2),{-90,0,78}));
		m.Produce(0,25);
		game.ToggleControl(i);
		assert(game.vehicle && game.vehicle==map.tanks[unsigned(i-3)].actor);
		const auto start = game.vehicle->patrol.position;
		game.ReadControls(1,0);
		for (int tick=0; tick<130; ++tick) game.DriveTank(1.f/60);
		const auto now = game.vehicle->patrol.position;
		assert(now.x>start.x+10);
		if (i!=3)
		{
			assert(now.y>=game.vehicle->spec.altitude);
			m.Board();
			assert(game.player.mounted);
		}
		game.Draw();
		game.ToggleControl();
	}
	auto* heli = map.tanks[1].actor;
	auto* plane = map.tanks[2].actor;
	for (auto* air : {heli,plane})
	{
		for (int i=0; i<1400; ++i) air->Approach({},1.f/60);
		const auto start = air->patrol.position;
		for (int i=0; i<60; ++i) air->Approach({},1.f/60);
		const auto delta = air->patrol.position-start;
		assert(air==heli ? delta==simplegl::Vec3{} : simplegl::dot(delta,delta)>100);
	}
	std::puts("blast damage, arcs, flame range, crew control, flight, hover and orbit passed");
}

static void destruction(Game& game)
{
	auto& map = game.map;
	factories(*game.mission);
	assert(game.mission->Purchase(0,VehicleKind::Tank,{-90,0,78}));
	game.mission->Produce(0,25);
	map.debrisRandom.seed(177);
	auto* tank = map.tanks.front().actor;
	auto* victim = map.units[1];
	victim->character.respawn({-45,0,-6});
	victim->health = 1;
	game.shot_effects.Add({{-46,1,-6},{1,0,0},Team::Tan});
	tank->Damage(20);
	game.MissionStep(1.f/60);
	assert(!victim->health && map.remains.size()==2 && tank->wrecked);
	assert(!map.physics.cast_ray(tank->patrol.start+simplegl::Vec3{0,6,0},{0,-5,0}));
	assert(map.remains.front().vehicle);
	game.center = {-51,0,-3};
	game.zoom = 27;
	game.Draw();
	// Follow the same lifetime clock as MissionStep, with no further combat.
	auto& wreck = map.remains[0];
	auto& body = map.remains[1];
	for (int i=2; i<=Remains::freeze; ++i)
	{
		map.Step(game.player);
		if (i==20 || i==57 || i==180 || i==600) game.Draw();
		if (i==57)
		{
			assert(wreck.bodies->transform(1).values[13]>8);
			assert(wreck.bodies->transform(2).values[13]>9);
		}
		if (i==Remains::freeze-1)
		{
			assert(body.bodies && wreck.bodies);
			const auto height = body.bodies->transform(0).values[13];
			assert(height>0 && height<0.7f);
		}
	}
	assert(!body.bodies && !wreck.bodies);
	const auto hip = body.Pose(0,1);
	for (auto& pose : body.transforms)
		for (float value : pose.values) assert(std::isfinite(value));
	for (int i=Remains::freeze; i<Remains::fade; ++i) map.Step(game.player);
	assert(body.Dissolve()==0 && body.Pose(0,1).values==hip.values);
	for (int i=0;i<90;++i) map.Step(game.player);
	assert(body.Dissolve()==0.5f && wreck.Dissolve()==0.5f);
	game.Draw();
	for (int i=0;i<90;++i) map.Step(game.player);
	assert(map.remains.empty());
	game.Draw();
	std::puts("death, launch, terrain collisions, freeze and fade passed");
}

int main(int argc, char** argv)
{
	Game game({},true,true);
	assert(!game.music && game.gunshot.clear.empty() && game.impacts[0].clear.empty());
	auto& m = *game.mission;
	m.phase = Mission::Phase::Live;
	game.map.rifle_random.seed(100);
	if (argc==1)
	{
		checks(game);
		return 0;
	}
	if (std::string_view(argv[1])=="demolition") { demolition(game); return 0; }
	if (std::string_view(argv[1])=="controls") { barracksControls(game); return 0; }
	if (std::string_view(argv[1])=="shop") { vehicleShop(game); return 0; }
	if (std::string_view(argv[1])=="arsenal") { arsenalChecks(game); return 0; }
	if (std::string_view(argv[1])=="destruction") { destruction(game); return 0; }
	if (std::string_view(argv[1])=="traffic")
	{
		m.armies[0].plastik=300;
		assert(m.Build(0,{-126,0,78},Structure::Garage));
		assert(m.Purchase(0,VehicleKind::Tank,{-90,0,78}));
		m.Produce(0,25);
		m.Recruit(0);
		m.Produce(0,13);
		auto& tank = *m.roster[3].tank;
		tank.patrol.previous = tank.patrol.position = tank.patrol.target = {-119,0,94};
		m.roster[3].order = {tank.patrol.position};
		tank.wrecked = true;
		game.map.UpdateCollisions(true);
		// Keep combat away from the route so casualties cannot mask a blockage.
		for (unsigned i=Mission::squad; i<m.roster.size(); ++i)
			m.roster[i].order = {m.roster[i].Position()};
		game.SelectGroup(1,false);
		for (int i=1; i<=2; ++i)
			m.roster[unsigned(i)].soldier->character.respawn({-132,0,90+float(i)*2});
		game.OrderAt({-86,0,94});
		const auto guard = m.roster[3].order.goal;
		float clearance = 0;
		for (int tick=0; tick<1100; ++tick)
		{
			game.MissionStep(1.f/60);
			clearance = std::max(clearance,std::abs(m.Position(3).z-guard.z));
		}
		assert(clearance>7 && m.roster[3].order.goal==guard);
		assert(!m.roster[3].order.yieldUntil && std::abs(m.Position(3).z-guard.z)<1);
		for (int i=1; i<=2; ++i)
		{
			const auto gap = m.Position(i)-m.roster[unsigned(i)].order.goal;
			assert(simplegl::dot(gap,gap)<1);
		}
		game.Draw();

		// Recreate a queue on foot. A fresh order must cancel the sidestep.
		auto& blocker = m.roster[4];
		m.roster[1].soldier->character.respawn({-23.5f,0,-2});
		m.roster[1].order = {{-16,0,-2}};
		blocker.order = {{-22,0,-2}};
		blocker.soldier->character.respawn(blocker.order.goal);
		blocker.selected = true;
		m.ClearLane(1,{1,0,0});
		assert(!blocker.order.yieldUntil);
		blocker.selected = false;
		m.ClearLane(1,{1,0,0});
		assert(blocker.order.yieldUntil>m.ticks);
		game.SelectGroup(2,false);
		game.OrderAt({-36,0,0});
		assert(!blocker.order.yieldUntil);
		std::puts("squad passage, tank return, infantry yield, selection and command priority passed");
		return 0;
	}
	const bool attack = std::string_view(argv[1])=="attack";
	while (!m.Finished())
	{
		if (attack && m.ticks%300 == 0)
		{
			auto& army = m.armies[0];
			if (!army.plants) m.Build(0,{-140,0,100});
			else if (army.strength < 12 && !army.sites[0].production) m.Recruit(0);
			else if (!army.boost) m.Supply(0);
			for (unsigned i=0; i<Mission::squad; ++i)
			{
				auto& u = m.roster[i];
				if (!i || !u.enlisted || m.Carrying(int(i))) continue;
				for (auto& member : m.roster) member.selected=false;
				u.selected=true;
				auto goal = game.map.flags[i==6 ? 0 : i==2 || i==8 || i==4 ? 3 : 1]->home;
				if (u.tank) goal.x += goal.x<0 ? 14.f : -14.f;
				game.OrderAt(goal);
			}
		}
		game.MissionStep(1.f/60);
		if (m.ticks%3600 == 0 || m.Finished())
		{
			std::printf("%d sec",m.ticks/60);
			for (auto& team : m.armies) std::printf("  score %d kills %d units %d",team.score,team.kills,team.strength);
			for (auto* flag : game.map.flags) std::printf("  carrier %d",int(flag->carrier.value_or(99)));
			std::puts("");
			std::fflush(stdout);
		}
	}
	assert(m.Finished() && m.ticks<=Mission::limit*60);
}
