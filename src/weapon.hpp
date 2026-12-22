#pragma once

#include <simplegl/mesh3d.hpp>
#include <array>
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

struct ShotEffects
{
	void Add(const Shot& shot);
	void Update(Map& map, float seconds, bool apply_damage, Player& player);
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
	std::array<Projectile, 192> projectiles{};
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
