#pragma once

#include <simplegl/mesh3d.hpp>
#include <array>
#include <optional>
#include <span>
#include <string>
#include "team.hpp"

struct DrawContext;
struct Mission;
class Player;
struct SoldierModel;

enum class Weapon { None, Rifle, Auto, Bazooka, Frag, Flame, Mortar, M60, Sniper, Sidearm };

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
	{"M-60", "m60", 60, true, .13f, 95, 105},
	{"Sniper rifle", "rifle", 5, false, 1.65f, 155, 140},
	{"Sarge pistol", "rifle", 12, false, .23f, 96, 85}
};

constexpr const WeaponSpec& Spec(Weapon id) { return arsenal[unsigned(id)]; }

// A round can outlive its gun. Keep only the collision handles of the
// firing platform, which stay unique for the lifetime of the physics world.
struct ShotSource
{
	std::array<std::size_t,2> bodies{};
	unsigned count{};
	ShotSource() = default;
	bool operator==(const ShotSource&) const = default;
	ShotSource(std::size_t emplacement) : bodies{emplacement}, count(1) {}
	ShotSource(std::array<std::size_t,2> vehicle) : bodies(vehicle), count(2) {}
	std::span<const std::size_t> Excluded() const { return std::span(bodies).first(count); }
};

struct Shot
{
	static constexpr float range = 80.0f;
	static constexpr float speed = 80.0f;
	simplegl::Vec3 origin{};
	simplegl::Vec3 direction{};
	Team team = Team::Green;
	bool shell{};
	Weapon weapon = Weapon::Rifle;
	ShotSource source{};

	[[nodiscard]] float Range() const { return shell ? 300.f : Spec(weapon).range; }
	[[nodiscard]] simplegl::Vec3 AimPoint(Mission& mission) const;
};

// Six physics steps per sample, up to the five-second mortar flight.
struct Trajectory
{
	std::array<simplegl::Vec3,51> points;
	std::size_t count{};
	float seconds{};
	explicit Trajectory(Mission& mission, const Shot& shot);
};

struct Impact
{
	static constexpr unsigned variants = 3;
	simplegl::Vec3 position;
	bool hurt;
	bool shell;
	unsigned variant{};
	float blast{};
};

struct Ordnance
{
	Ordnance(simplegl::Renderer3D& renderer, const std::string& directory);
	simplegl::Mesh3D rocket, grenade, shell, tracer, dome, ring, smoke, flame, flare, jet;
};

struct Explosion
{
	simplegl::Vec3 point;
	float radius;
};

struct ShotEffects
{
	void Add(const Shot& shot);
	void Update(Mission& mission, float seconds);
	void Draw(const DrawContext& context, const Ordnance& art) const;
	void Explode(Explosion event);

	struct Projectile
	{
		simplegl::Vec3 previous{};
		simplegl::Vec3 position{};
		simplegl::Vec3 direction{};
		float remaining{};
		float age{};
		Team team{};
		bool shell{};
		Weapon weapon = Weapon::Rifle;
		ShotSource source{};
	};
	// Visuals are expendable under load. Recycling one never cancels a
	// projectile in flight or changes gameplay random numbers.
	struct Burst { Explosion blast; float age{}; float angle{}; };
	struct Flash { simplegl::Vec3 point; float life{}, size{}; };
	std::array<Burst,64> bursts{};
	std::array<Flash,192> flashes{};
	std::size_t nextBurst{}, nextFlash{};
	static constexpr std::size_t capacity = 512;
	std::array<Projectile, capacity> projectiles{};
	// A projectile can produce at most one contact per tick.
	std::array<Impact, capacity> impacts{};
	std::size_t impact_count{};
	std::size_t next{};
};

struct WeaponView
{
	WeaponView(simplegl::Renderer3D& scene, const char* rifle_path);
	void Draw(simplegl::Renderer& renderer, simplegl::Renderer3D& scene, const SoldierModel& model,
		const Player& user, float aspect, bool aiming) const;
	void DrawHeld(const DrawContext& context, Weapon equipped, simplegl::Color tint, const simplegl::Mat4& body) const;

	std::array<simplegl::Mesh3D,std::size(arsenal)> meshes;
};
