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
	assert(game.map.tanks.size()==16);
	for (unsigned i=0;i<4;++i)
	{
		auto* tank = game.map.tanks[i].actor;
		assert(tank->driver && unsigned(tank->kind)==i);
		assert(tank->AimCannon(0,0,true,false));
		assert(tank->shells==tank->spec.capacity-1);
	}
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
	game.ToggleControl(0);
	assert(game.vehicle && game.vehicle->driver);
	m.Board();
	assert(!game.vehicle->driver && !game.player.mounted);
	m.Board();
	assert(game.vehicle->driver && game.player.mounted);
	game.ToggleControl();
	m.Take(1);
	for (int i=0;i<4;++i) game.player.Hit();
	game.MissionStep(1.f/60);
	assert(m.Strategic() && !unit.Active());
	m.Recruit(0);
	m.Recruit(0);
	assert(m.armies[0].plastik==60);
	for (int i=0;i<750;++i) game.MissionStep(1.f/60);
	assert(unit.Active() && m.armies[0].strength==11);
	m.armies[0].plastik = 85;
	assert(!m.Build(0,{140,0,100}) && !m.Build(0,{-121,0,100}));
	assert(!m.Buy(0,{0,0,0}) && !m.Buy(0,{-150,0,100}));
	assert(m.Buy(0,{-150,0,60}) && !m.Buy(1,{-150,0,60}));
	assert(m.Build(0,{-150,0,60}) && m.armies[0].plastik==0 && m.buildings.size()==1);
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
	std::puts("routes, possession, shots, simultaneous orders, seats, recovery, casting, land, depots, flags, draw, defeat, victory and restart passed");
}

static void vehicleShop(Game& game)
{
	auto& m = *game.mission;
	auto& force = m.armies[0];
	const simplegl::Vec3 first{-150,0,100};
	for (unsigned type=0; type<std::size(fleet); ++type)
		assert(m.Purchase(0,VehicleKind(type),first,true));
	assert(force.plastik==100 && force.purchases==0 && game.map.tanks.size()==16);
	assert(!m.Purchase(0,VehicleKind::Jeep,{150,0,100}));
	assert(!m.Purchase(0,VehicleKind::Jeep,game.map.flags[0]->home));
	assert(m.Purchase(0,VehicleKind::Plane,first));
	assert(!force.plastik && !m.Purchase(0,VehicleKind::Jeep,{-130,0,100}));
	force.plastik=1000;
	assert(!m.Purchase(0,VehicleKind::Tank,first));
	assert(!m.Build(0,first));
	m.Recruit(0);
	assert(m.Buy(0,{-150,0,60}));
	assert(m.Buy(0,{-150,0,40}));
	assert(m.Buy(0,{-150,0,20}));
	for (unsigned type=0; type<3; ++type)
	{
		const int before = force.plastik;
		assert(m.Purchase(0,VehicleKind(type),{-150,0,60-20*float(type)}));
		assert(force.plastik==before-fleet[type].price);
		auto& member = m.roster[unsigned(force.strength-1)];
		assert(member.selected && member.Alive() && member.tank->driver==member.soldier);
		game.ToggleControl();
		assert(game.vehicle==member.tank);
		game.Draw();
		game.ToggleControl();
	}
	assert(force.purchases==4 && !m.Purchase(0,VehicleKind::Jeep,{-130,0,100}));
	game.SelectGroup(4,false);
	game.OrderAt({-80,0,40});
	assert(m.roster[0].selected && m.roster[11].selected);
	assert(m.roster[0].order.goal!=m.roster[11].order.goal);
	// Fast-forward strategic spending to the first eligible wave.
	for (int side=1; side<4; ++side)
	{
		auto& enemy = m.armies[unsigned(side)];
		enemy.plastik = 500;
		enemy.plants = 2;
		m.Recruit(side);
		enemy.production = .01f;
		game.MissionStep(1.f/60);
		m.Recruit(side);
		enemy.production = .01f;
		game.MissionStep(1.f/60);
	}
	m.ticks = m.nextWave*60-1;
	game.MissionStep(1.f/60);
	for (unsigned side=1; side<4; ++side)
	{
		const auto& crew = m.roster[side*Mission::squad+12];
		assert(m.armies[side].purchases==1 && crew.tank && crew.order.goal!=crew.Position());
	}
	for (int tick=0; tick<500; ++tick) game.MissionStep(1.f/60);
	assert(force.strength==15 && !m.roster[14].tank);
	m.Recruit(0);
	for (int tick=0; tick<500; ++tick) game.MissionStep(1.f/60);
	assert(force.strength==Mission::squad);
	assert(game.map.tanks.size()==23);
	game.Draw();
	std::puts("vehicle prices, ownership, crews, formations, AI orders and independent recruitment passed");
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

	for (int i : {7,8,9})
	{
		game.ToggleControl(i);
		assert(game.vehicle && game.vehicle==map.tanks[unsigned(i-6)].actor);
		const auto start = game.vehicle->patrol.position;
		game.ReadControls(1,0);
		for (int tick=0; tick<130; ++tick) game.DriveTank(1.f/60);
		const auto now = game.vehicle->patrol.position;
		assert(now.x>start.x+10);
		if (i!=7)
		{
			assert(now.y>=game.vehicle->spec.altitude);
			m.Board();
			assert(game.player.mounted);
		}
		game.Draw();
		game.ToggleControl();
	}
	auto* heli = map.tanks[2].actor;
	auto* plane = map.tanks[3].actor;
	for (auto* air : {heli,plane})
	{
		for (int i=0; i<600; ++i) air->Approach({},1.f/60);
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
	if (std::string_view(argv[1])=="shop") { vehicleShop(game); return 0; }
	if (std::string_view(argv[1])=="arsenal") { arsenalChecks(game); return 0; }
	if (std::string_view(argv[1])=="destruction") { destruction(game); return 0; }
	if (std::string_view(argv[1])=="traffic")
	{
		// Keep combat away from the route so casualties cannot mask a blockage.
		for (unsigned i=Mission::squad; i<m.roster.size(); ++i)
			m.roster[i].order = {m.roster[i].Position()};
		game.SelectGroup(1,false);
		for (int i=1; i<=3; ++i)
			m.roster[unsigned(i)].soldier->character.respawn({-132,0,90+float(i)*2});
		game.OrderAt({-86,0,94});
		const auto guard = m.roster[0].order.goal;
		float clearance = 0;
		for (int tick=0; tick<480; ++tick)
		{
			game.MissionStep(1.f/60);
			clearance = std::max(clearance,std::abs(m.Position(0).z-guard.z));
		}
		assert(clearance>7 && m.roster[0].order.goal==guard);
		assert(!m.roster[0].order.yieldUntil && std::abs(m.Position(0).z-guard.z)<1);
		for (int i=1; i<=3; ++i)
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
			else if (army.strength < 12) m.Recruit(0);
			else if (!army.boost) m.Supply(0);
			for (unsigned i=0; i<Mission::squad; ++i)
			{
				auto& u = m.roster[i];
				if (!u.enlisted || m.Carrying(int(i))) continue;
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
