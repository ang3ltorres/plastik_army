#pragma once

#include "armymen.hpp"
#include "map.hpp"

#include <simplegl/audio.hpp>
#include <simplegl/font.hpp>

class Game
{
public:
	Game();
	void Run();

	[[nodiscard]] bool Update();
	void Draw();

	simplegl::Renderer renderer;
	simplegl::Renderer3D scene;
	Map map;
	Player player;
	simplegl::Font hud_font;
	SDL_Window* window;
	simplegl::Sound music;
	std::minstd_rand random{std::random_device{}()};

	Uint64 frame_start{};
	Uint64 fps_elapsed_ns{};
	unsigned fps_frames{};
	double fps{};
	double accumulated{};
	bool minimized{};
};
