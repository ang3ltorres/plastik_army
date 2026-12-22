// Exercise actual UDP delivery and fixed ticks without waiting for vsync.
#include "game.hpp"

#include <SDL3/SDL.h>
#include <cassert>
#include <cstdio>
#include <cstdlib>

static void Commands(Game& game)
{
	auto& m = game.mission;
	const auto first = game.First();
	const auto home = game.map.flags[m.Side()].home;
	const bool leader = m.localSlot<4;
	switch (m.ticks)
	{
	case 20:
		if (leader) game.Submit({Action::Train,int(VehicleKind::Bulldozer)});
		// A commander cannot possess another team or demolish its generator.
		game.Submit({Action::Take,(first+Mission::squad)%int(m.roster.size())});
		game.Submit({Action::Demolish,int((m.Side()+1)%4)});
		break;
	case 150:
		assert(m.Strategic());
		game.ToggleControl(first);
		break;
	case 270:
		assert(m.roster[unsigned(first)].pilot);
		game.Submit({Action::Input,Player::ForwardKey|Player::Fire,-1,0,home.x<0 ? 1.57f : -1.57f,0});
		break;
	case 420:
		assert(m.roster[unsigned(first)].Actor().rounds<60);
		game.Submit({Action::Release});
		break;
	case 850:
		assert(m.Strategic() && m.armies[m.Side()].builders==1);
		if (leader)
		{
			game.SelectGroup(64,false);
			game.Submit({Action::Build,int(Structure::Barracks),-1,0,home.x<0 ? -127.f : 127.f,home.z<0 ? -99.f : 99.f});
		}
		break;
	case 2300:
		assert(m.armies[m.Side()].sites[0].built);
		if (leader) game.Submit({Action::Train});
		break;
	case 3250:
		assert(m.armies[m.Side()].strength==5);
		if (leader)
		{
			game.SelectGroup(1,false);
			game.OrderAt({0,0,0});
		}
		break;
	}
}

int main(int argc,char** argv)
{
	MultiplayerOptions options;
	options.mode = argc==1 ? MultiplayerOptions::Mode::Host : MultiplayerOptions::Mode::Join;
	options.address = "127.0.0.1";
	options.port = argc==1 ? 0 : std::uint16_t(std::atoi(argv[1]));
	Game game(options,true);
	auto& lan = game.multiplayer;
	auto& m = game.mission;
	if (!lan.Client())
	{
		std::printf("%u\n",unsigned(lan.transport->port()));
		std::fflush(stdout);
	}
	const auto deadline = SDL_GetTicks()+60000;
	constexpr int finish = 7201;
	while (m.ticks<finish)
	{
		assert(SDL_GetTicks()<deadline);
		lan.Poll(game);
		if (!lan.Client() && !lan.started && lan.connected==255) game.Start(lan.seed);
		const auto limit = lan.Client() ? int(lan.through) : std::min(finish,m.ticks+4);
		while (lan.started && m.ticks<limit)
		{
			Commands(game);
			lan.Step(game);
			game.MissionStep(1.f/60);
		}
		lan.Publish(game);
		SDL_Delay(lan.Client() ? 1 : 3);
	}
	for (const auto& army : m.armies) assert(army.strength==5 && army.plants==1);
	if (!lan.Client())
		while (lan.connected!=1 && SDL_GetTicks()<deadline)
		{
			lan.Poll(game);
			SDL_Delay(lan.Client() ? 1 : 3);
		}
	std::printf("slot %u passed %d ticks\n",m.localSlot+1,m.ticks);
}
