#pragma once

#include <simplegl/mesh3d.hpp>
#include <array>
#include <span>
#include "team.hpp"

struct DrawContext;
class Map;
class Player;

enum class Weapon { None = 0, Rifle = 1 };

struct Shot
{
	static constexpr float range = 80.0f;
	static constexpr float speed = 80.0f;
	simplegl::Vec3 origin{};
	simplegl::Vec3 direction{};
	Team team = Team::Green;
	bool shell{};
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
		std::span<const PlayerTarget> remotes);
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
	void Draw(simplegl::Renderer& renderer, simplegl::Renderer3D& scene, Weapon equipped, float aspect,
		bool aiming, simplegl::Vec3 sway, float recoil) const;
	void DrawHeld(const DrawContext& context, Weapon equipped, const simplegl::Mat4& body) const;

	simplegl::Mesh3D rifle;
};
