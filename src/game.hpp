#pragma once

#include "armymen.hpp"
#include "map.hpp"
#include "mission.hpp"
#include "sfx.hpp"
#include "multiplayer.hpp"

#include <simplegl/audio.hpp>
#include "hud_font.hpp"

#include <array>
#include <optional>

class Game
{
public:
	explicit Game(const MultiplayerOptions& options = {}, bool desktop = false, bool mute = false);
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

	void MissionStep(float dt);
	bool MissionEvent(const SDL_Event& event);
	void ToggleControl(int index = -1);
	void DrawMission(const DrawContext& context);
	void DrawPanel(const DrawContext& context);
	void DriveTank(float dt);
	void OrderAt(simplegl::Vec3 point, int focus = -1, int structure = -1);
	void SelectGroup(unsigned group, bool save);
	void CommandAction(int button);
	void Train(Recruitment order);
	void ClearBuildingSelection();
	std::optional<std::size_t> PickBuilding(simplegl::Vec2 cursor, bool enemy = false) const;
	std::optional<Facility> PickSite(simplegl::Vec2 cursor) const;
	[[nodiscard]] simplegl::Vec2 Project(simplegl::Vec3 p) const;
	[[nodiscard]] simplegl::Vec3 Unproject(simplegl::Vec2 p) const;
	[[nodiscard]] int Pick(simplegl::Vec2 p, int side) const;
	[[nodiscard]] float Width() const;
	[[nodiscard]] PlayerView CommandView() const;
	[[nodiscard]] simplegl::Mat4 CommandProjection() const;
	bool restart{}, dragging{}, patrolOrder{};
	simplegl::Vec2 dragStart{}, mouse{};
	simplegl::Vec3 center{};
	enum class Placement { None, Land, Generator, Depot, Garage, Airfield, Barracks, HQ };
	std::optional<Facility> selectedSite;
	// Support buildings are append-only. Indices survive vector reallocation.
	std::optional<std::size_t> selectedBuilding;
	Structure PlacementType() const { return Structure(unsigned(placement)-unsigned(Placement::Generator)); }
	int ActionCount() { return !selectedSite ? (mission->Builder(0) ? 8 : 5) :
		*selectedSite==Facility::Barracks || *selectedSite==Facility::HQ ? 1 : 2; }
	Recruitment TrainingOption(int button) const;
	Placement placement{};
	float zoom = 284, damageFlash{};
	[[nodiscard]] PlayerView Listener() const;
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
	std::optional<Mission> mission;
	HudFont label;
	std::array<std::optional<simplegl::Character>, Multiplayer::capacity> remote_characters;
	std::array<SoldierAnimation, Multiplayer::capacity> remote_animations;
	HudFont hud_font;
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
