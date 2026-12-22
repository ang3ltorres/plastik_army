#pragma once

#include "armymen.hpp"
#include "map.hpp"
#include "sfx.hpp"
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
	[[nodiscard]] bool IsAiming() const;
	void Draw();
	void DrawHud(simplegl::Vec3 feet);
	void DrawOverview(simplegl::Vec3 feet);
	void UpdateMultiplayer();
	void Fire();
	void PlayImpact(const Impact& impact);
	void AddShot(const Shot& shot);
	void ReadControls(float advance, float strafe);
	void Reload();
	void RequestSeat(bool gunner);
	void UpdateCrew(float seconds);
	void SyncSeat();
	void DrawStatus();
	[[nodiscard]] Tank* Nearby() const;
	[[nodiscard]] Tank* Occupied(unsigned id) const;
	[[nodiscard]] ActorPose Command() const;
	[[nodiscard]] PlayerView Camera(float interpolation) const;

	Tank* vehicle{};
	bool gunner{};
	unsigned request{}, controls{};
	Uint64 request_until{}, trigger_until{}, reload_until{};

	Multiplayer multiplayer;
	Multiplayer::Snapshot network_view;
	simplegl::Renderer renderer;
	simplegl::Renderer3D scene;
	Map map;
	simplegl::Texture overview;
	Player player;
	std::array<std::optional<simplegl::Character>, Multiplayer::capacity> remote_characters;
	std::array<SoldierAnimation, Multiplayer::capacity> remote_animations;
	simplegl::Font hud_font;
	SDL_Window* window;
	simplegl::Sound music;
	SpatialEffect gunshot;
	std::array<SpatialEffect, Impact::variants> impacts, hurts;
	std::minstd_rand sound_random{std::random_device{}()};
	ShotEffects shot_effects;
	std::minstd_rand random{std::random_device{}()};

	Uint64 frame_start{};
	Uint64 fps_elapsed_ns{};
	unsigned fps_frames{};
	double fps{};
	double accumulated{};
	bool minimized{};
	bool shot_requested{};

	std::optional<simplegl::Vec3> hud_feet;
	double hud_fps{};
	std::array<char, 160> hud_text{};
};
