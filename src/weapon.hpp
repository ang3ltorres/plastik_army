#pragma once

#include <simplegl/mesh3d.hpp>
#include <array>
#include <span>
#include "team.hpp"

struct DrawContext;
class Map;
struct Mission;
class Player;

enum class Weapon { None, Rifle, Auto, Bazooka, Frag, Flame, Mortar, M60 };

struct WeaponSpec
{
	const char* name;
	const char* mesh;
	int capacity;
	bool automatic;
	float interval, speed, range, gravity{}, blast{};
};

inline constexpr WeaponSpec arsenal[]{
	{"Unarmed", "", 0, false, 0, 0, 0},
	{"M16 Semi-Rifle", "rifle", 30, false, .16f, 80, 80},
	{"M16 Auto-Rifle", "rifle", 30, true, .10f, 80, 80},
	{"M1 Bazooka", "bazooka", 1, false, .8f, 45, 120, 0, 6},
	{"FRAG Grenade", "frag", 1, false, .6f, 20, 65, 14, 7},
	{"Flamethrower", "flame", 60, true, .06f, 27, 14, 0, 1.8f},
	{"Mortar", "mortar", 1, false, 1, 36, 180, 15, 9},
	{"M-60", "m60", 60, true, .13f, 95, 105}
};

constexpr const WeaponSpec& Spec(Weapon id) { return arsenal[unsigned(id)]; }

struct Shot
{
	static constexpr float range = 80.0f;
	static constexpr float speed = 80.0f;
	simplegl::Vec3 origin{};
	simplegl::Vec3 direction{};
	Team team = Team::Green;
	bool shell{};
	Weapon weapon = Weapon::Rifle;
};

struct PlayerTarget
{
	Team team;
	simplegl::Vec3 chest;
	simplegl::Vec3 feet;
	std::size_t slot;
	float height;
};

struct Impact
{
	static constexpr unsigned variants = 3;
	simplegl::Vec3 position;
	bool hurt;
	bool shell;
	std::size_t remote_slot{}; // Zero when no client needs to apply damage.
	unsigned variant{};
};

struct ShotEffects
{
	void Add(const Shot& shot);
	void Update(Map& map, float seconds, bool apply_damage, Player& player,
		std::span<const PlayerTarget> remotes, Mission* mission = nullptr);
	void Draw(const DrawContext& context, const simplegl::Mesh3D& cube) const;

	struct Projectile
	{
		simplegl::Vec3 previous{};
		simplegl::Vec3 position{};
		simplegl::Vec3 direction{};
		float remaining{};
		float impact_time{};
		Team team{};
		bool shell{};
		Weapon weapon = Weapon::Rifle;
	};
	static constexpr std::size_t capacity = 192;
	std::array<Projectile, capacity> projectiles{};
	// A projectile can produce at most one contact per tick.
	std::array<Impact, capacity> impacts{};
	std::size_t impact_count{};
	std::size_t next{};
};

struct WeaponView
{
	WeaponView(simplegl::Renderer3D& scene, const char* rifle_path);
	void Draw(simplegl::Renderer& renderer, simplegl::Renderer3D& scene, Weapon equipped, simplegl::Color tint, float aspect,
		bool aiming, simplegl::Vec3 sway, float recoil) const;
	void DrawHeld(const DrawContext& context, Weapon equipped, simplegl::Color tint, const simplegl::Mat4& body) const;

	std::array<simplegl::Mesh3D,std::size(arsenal)> meshes;
};
