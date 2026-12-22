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
	for (auto& press : m.presses)
	{
		const auto point = game.Unproject(game.Project(press.point));
		assert(simplegl::dot(point-press.point,point-press.point)<0.001f);
		const auto& field = game.map.navigation.Distances(game.map.navigation.Index(press.point));
		for (auto& u : m.roster) assert(field[unsigned(game.map.navigation.Index(u.soldier->spawn))]<100);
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
	assert(m.armies[0].plastik==10);
	for (int i=0;i<750;++i) game.MissionStep(1.f/60);
	assert(unit.Active() && m.armies[0].strength==8);
	auto& press = m.presses[0];
	press.owner = 0;
	press.control = 1;
	press.contested = false;
	m.armies[0].plastik = 60;
	m.Build();
	assert(press.generator && m.armies[0].plastik==0);
	m.ticks = Mission::limit*60-1;
	m.armies[0].score = 100;
	game.MissionStep(1.f/60);
	assert(m.phase==Mission::Phase::Victory);
	game.Draw();
	SDL_Event enter{};
	enter.type = SDL_EVENT_KEY_DOWN;
	enter.key.scancode = SDL_SCANCODE_RETURN;
	game.MissionEvent(enter);
	assert(game.restart);
	std::puts("routes, possession, shots, simultaneous orders, seats, recovery, casting, generator, victory and restart passed");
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
	assert(!map.physics.cast_ray({-54,6,0},{0,-5,0}));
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
	if (std::string_view(argv[1])=="destruction") { destruction(game); return 0; }
	if (std::string_view(argv[1])=="traffic")
	{
		// Keep combat away from the route so casualties cannot mask a blockage.
		for (unsigned i=Mission::squad; i<m.roster.size(); ++i)
			m.roster[i].order = {m.roster[i].Position()};
		game.SelectGroup(1,false);
		game.OrderAt({-24,0,0});
		const auto guard = m.roster[0].order.goal;
		float clearance = 0;
		for (int tick=0; tick<480; ++tick)
		{
			game.MissionStep(1.f/60);
			clearance = std::max(clearance,std::abs(m.Position(0).z));
		}
		assert(clearance>7 && m.roster[0].order.goal==guard);
		assert(!m.roster[0].order.yieldUntil && std::abs(m.Position(0).z)<1);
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
			if (army.strength < 12) m.Recruit(0);
			else
			{
				if (army.plastik>=60) m.Build();
				if (!army.boost) m.Supply(0);
			}
			// Use ordinary group orders. Reserves join group two.
			for (unsigned group : {1u,2u,4u})
			{
				game.SelectGroup(group,false);
				const int lane = group==1 ? 0 : group==2 ? 2 : 1;
				game.OrderAt(m.presses[unsigned(lane)].point);
			}
		}
		game.MissionStep(1.f/60);
		if (m.ticks%3600 == 0 || m.Finished())
		{
			std::printf("%d sec",m.ticks/60);
			for (auto& team : m.armies) std::printf("  score %d kills %d units %d",team.score,team.kills,team.strength);
			for (auto& press : m.presses) std::printf("  %.1f%s",double(press.control),press.contested?"!":"");
			std::puts("");
			std::fflush(stdout);
		}
	}
	assert(m.phase==(attack ? Mission::Phase::Victory : Mission::Phase::Defeat));
}
