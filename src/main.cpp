#include "game.hpp"

#include <SDL3/SDL_video.h>

#include <charconv>
#include <cstdio>
#include <exception>
#include <string_view>

int main(int argc, char** argv)
{
	MultiplayerOptions options;
	constexpr const char* usage = "Usage: plastik_army [--mute] [--cheats | --lan [host-ip] [--coop] [--port port]]";
	// Audio is independent of game mode and may be disabled anywhere on the command line.
	bool mute = false, cheats = false;
	int count = 1;
	for (int i = 1; i < argc; ++i)
	{
		if (std::string_view(argv[i]) == "--mute") mute = true;
		else if (std::string_view(argv[i]) == "--cheats") cheats = true;
		else if (std::string_view(argv[i])=="--coop") options.coop = true;
		else argv[count++] = argv[i];
	}
	argc = count;
	if (argc > 1)
	{
		const std::string_view command = argv[1];
		if (command == "--help")
		{
			std::puts(usage);
			return 0;
		}
		if (command != "--lan" || cheats)
		{
			std::fprintf(stderr, "%s\n", usage);
			return 2;
		}
		options.mode = MultiplayerOptions::Mode::Host;
		int next = 2;
		if (next < argc && !std::string_view(argv[next]).starts_with("--"))
		{
			options.mode = MultiplayerOptions::Mode::Join;
			options.address = argv[next++];
		}
		if (next < argc)
		{
			if (argc - next != 2 || std::string_view(argv[next]) != "--port")
			{
				std::fprintf(stderr, "%s\n", usage);
				return 2;
			}
			const std::string_view port = argv[next + 1];
			const auto result = std::from_chars(port.begin(), port.end(), options.port);
			if (result.ec != std::errc{} || result.ptr != port.end() || options.port == 0)
			{
				std::fputs("LAN port must be between 1 and 65535.\n", stderr);
				return 2;
			}
		}
	}
	if (options.coop && options.mode!=MultiplayerOptions::Mode::Host)
	{
		std::fputs("--coop requires a LAN host. Clients inherit the team layout.\n",stderr);
		return 2;
	}
	try
	{
		Difficulty difficulty = Difficulty::Normal;
		Battlefield level = Battlefield::Hill;
		bool fullscreen = false;
		for (;;)
		{
			GameSession session(options,mute);
			session.level = level;
			session.difficulty = difficulty;
			if (fullscreen) SDL_SetWindowFullscreen(session.window,true);
			if (options.mode == MultiplayerOptions::Mode::Host)
				std::printf("LAN host listening on UDP port %u for up to %zu players.\n",
					static_cast<unsigned>(options.port), Multiplayer::capacity);
			if (!session.Menu()) break;
			Game game(session);
			game.cheats = cheats;
			if (!game.Start(session.multiplayer.seed)) break;
			game.Run();
			if (!game.restart) break;
			level = session.level;
			difficulty = session.difficulty;
			fullscreen = (SDL_GetWindowFlags(session.window) & SDL_WINDOW_FULLSCREEN)!=0;
		}
	}
	catch (const std::exception& error)
	{
		std::fprintf(stderr, "%s\n", error.what());
		return 1;
	}
}
