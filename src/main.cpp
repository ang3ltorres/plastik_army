#include "game.hpp"

#include <SDL3/SDL_video.h>

#include <cstdio>
#include <exception>
#include <string_view>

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
		GameSession session({},mute,debugMode);
		while (session.Menu())
		{
			Game game(session);
			if (!game.Start(session.multiplayer.seed)) break;
			if (session.save.pending && !game.Restore())
			{
				if (game.exitRequested) break;
				session.ResetLobby();
				session.error = game.saveNotice;
				continue;
			}
			game.Run();
			if (!game.restart && !game.disconnect) break;
			const bool network = game.restart && session.multiplayer.Online();
			session.ResetLobby();
			if (network) session.Show(GameSession::Page::Network);
		}
	}
	catch (const std::exception& error)
	{
		std::fprintf(stderr,"%s\n",error.what());
		return 1;
	}
}
