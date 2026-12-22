#include "game.hpp"

#include <charconv>
#include <cstdio>
#include <exception>
#include <string_view>

int main(int argc, char** argv)
{
	MultiplayerOptions options;
	constexpr const char* usage = "Usage: plastik_army [--mute] [--skirmish | --lan [host-ip] [--port port]]";
	// Audio is independent of game mode and may be disabled anywhere on the command line.
	bool mute = false;
	int count = 1;
	for (int i = 1; i < argc; ++i)
	{
		if (std::string_view(argv[i]) == "--mute") mute = true;
		else argv[count++] = argv[i];
	}
	argc = count;
	const bool mission = argc == 1;
	if (!mission && !(argc == 2 && std::string_view(argv[1]) == "--skirmish"))
	{
		const std::string_view command = argv[1];
		if (command == "--help")
		{
			std::puts(usage);
			return 0;
		}
		if (command != "--lan")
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
	try
	{
		for (;;)
		{
			Game game(options, mission, mute);
			if (options.mode == MultiplayerOptions::Mode::Host)
				std::printf("LAN host listening on UDP port %u for up to %zu players.\n",
					static_cast<unsigned>(options.port), Multiplayer::capacity);
			game.Run();
			if (!game.restart) break;
		}
	}
	catch (const std::exception& error)
	{
		std::fprintf(stderr, "%s\n", error.what());
		return 1;
	}
}
