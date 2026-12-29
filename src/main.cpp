#include "game.hpp"
#include "platform.hpp"

#include <simplegl/application.hpp>
#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_log.h>

#include <cstdio>
#include <exception>
#include <memory>
#include <string_view>
#include <utility>

using simplegl::NextFrame;

// Keep the lobby alive across matches. Only the current world owns 3D
// resources, and each call returns to the platform before the next frame.
struct PlastikArmy final : simplegl::Application
{
	PlastikArmy(bool mute, bool debug) : session({},mute,debug) {}

	GameSession session;
	std::unique_ptr<Game> game;
	bool deploying{};

	NextFrame Lobby(std::string message = {}, bool restart = false)
	{
		game.reset();
		deploying = false;
		session.ResetLobby(restart);
		session.error = std::move(message);
		return NextFrame::animate;
	}

	NextFrame Step()
	{
		if (!game)
		{
			if (!deploying)
			{
				if (!session.MenuFrame()) return NextFrame::quit;
				if (!session.launch) return session.multiplayer.Online() ? NextFrame::poll : NextFrame::on_event;
				deploying = true;
			}
			if (!platform::PrepareMap(battlefields[unsigned(session.level)].asset,session.mute))
				return NextFrame::poll;
			game = std::make_unique<Game>(session);
			deploying = false;
			if (!game->Start(session.multiplayer.seed))
				return game->disconnect ? Lobby(game->saveNotice) : NextFrame::quit;
			if (!session.multiplayer.Online() && session.save.pending && !game->Restore())
				return game->exitRequested ? NextFrame::quit : Lobby(game->saveNotice);
		}
		if (session.multiplayer.loading)
		{
			if (!game->PollLoading()) return game->disconnect ? Lobby(game->saveNotice) : NextFrame::quit;
			if (session.multiplayer.loading) return NextFrame::poll;
		}
		if (!game->Update())
			return game->restart || game->disconnect ?
				Lobby(session.multiplayer.hostLeft ? "Lost connection to host" : "",game->restart) : NextFrame::quit;
		game->Draw();
		if (session.multiplayer.Online() || game->mission.phase==Mission::Phase::Live)
			return NextFrame::animate;

		// A paused frame never contributes time to the simulation.
		game->frame_start = 0;
		return NextFrame::on_event;
	}

	NextFrame frame() override
	{
		try
		{
			const auto next = Step();
			// After the OS replaces the surface, the first swap can still
			// target its old buffers. Present once more before going idle.
			if (std::exchange(session.presentAgain,false))
			{
				session.redraw = true;
				if (next==NextFrame::on_event) return NextFrame::animate;
			}
			if (next==NextFrame::quit) platform::OnExit();
			return next;
		}
		catch (const std::exception& e)
		{
			if (!deploying && !session.multiplayer.Online())
			{
				platform::OnExit(e.what());
				throw;
			}
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"%s",e.what());
			session.save.pending.reset();
			return Lobby(e.what());
		}
	}
};

int main(int argc, char** argv)
{
	constexpr const char* usage = "Usage: plastik_army [--mute] [--debug]";
	bool mute = false, debugMode = false;
	for (int i=1;i<argc;++i)
	{
		const std::string_view arg(argv[i]);
		if (arg=="--mute") mute = true;
		else if (arg=="--debug") debugMode = true;
		else
		{
			const bool help = arg=="--help";
			std::fprintf(help ? stdout : stderr,"%s\n",usage);
			return help ? 0 : 2;
		}
	}

	try
	{
		SDL_SetHint(SDL_HINT_ORIENTATIONS,"LandscapeLeft LandscapeRight");
		SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON,"1");
		simplegl::run(std::make_unique<PlastikArmy>(mute,debugMode));
		return 0;
	}
	catch (const std::exception& error)
	{
		platform::OnExit(error.what());
		std::fprintf(stderr,"%s\n",error.what());
		return 1;
	}
}
