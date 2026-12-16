#pragma once

#include "armymen.hpp"
#include "map.hpp"
#include "multiplayer.hpp"

#include <simplegl/audio.hpp>
#include <simplegl/font.hpp>

#include <array>
#include <optional>

class Game
{
public:
	explicit Game(const MultiplayerOptions& options = {});
	void Run();

	[[nodiscard]] bool Update();
	[[nodiscard]] bool PollEvents();
	void Draw();
	void DrawHud(simplegl::Vec3 feet);
	void UpdateMultiplayer();

	Multiplayer multiplayer;
	Multiplayer::Snapshot network_view;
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

	std::optional<simplegl::Vec3> hud_feet;
	double hud_fps{};
	std::array<char, 160> hud_text{};
};
