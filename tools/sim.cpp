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
