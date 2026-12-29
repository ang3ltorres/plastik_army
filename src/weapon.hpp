#pragma once

#include <simplegl/mesh3d.hpp>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include "team.hpp"

struct DrawContext;
struct Mission;

enum class Weapon { None, Rifle, Auto, Bazooka, Frag, Flame, Mortar, M60, Sniper, Sidearm, Missile, AntiAir };

struct WeaponSpec
{
	const char* name;
	int capacity;
	bool automatic;
	float interval, speed, range, gravity{}, radius{};
	constexpr bool FiresInArc() const { return gravity!=0; }
};

inline constexpr WeaponSpec arsenal[]{
	{"Unarmed", 0, false, 0, 0, 0},
	{"M16 Semi-Rifle", 30, false, .16f, 80, 80},
	{"M16 Auto-Rifle", 30, true, .10f, 80, 80},
	{"M1 Bazooka", 1, false, .8f, 45, 120, 0, 6},
	{"FRAG Grenade", 1, false, .6f, 20, 65, 14, 7},
	{"Flamethrower", 60, true, .06f, 27, 14, 0, 3.2f},
	{"Mortar", 1, false, 1, 36, 180, 15, 9},
	{"M-60", 60, true, .13f, 95, 105},
	{"Sniper rifle", 5, false, 1.65f, 155, 140},
	{"Sarge pistol", 12, false, .23f, 96, 85}
};

// Mounted rounds stay outside the handheld inventory and Equip command.
inline constexpr WeaponSpec planeMissile{"Missiles",12,true,.42f,96,110,0,3.6f};
inline constexpr WeaponSpec antiAirRound{"AA gun",0,true,10.f/60,120,120};
static_assert(unsigned(Weapon::Missile)==std::size(arsenal));
constexpr const WeaponSpec& Spec(Weapon id)
{
	if (id==Weapon::AntiAir) return antiAirRound;
	return id==Weapon::Missile ? planeMissile : arsenal[unsigned(id)];
}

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
	enum class Control : std::uint8_t { Direct, Autonomous };
	// Acquisition and direct-control limits are independent of flight
	// after an autonomous gunner has picked a target.
	static constexpr float vehicleReach = 56.f, towerReach = vehicleReach+4.f;
	static constexpr float shellRange = 100.f, towerRange = 320.f;
	static constexpr WeaponSpec cannon{"Tank cannon",12,true,1.2f,80,shellRange,9.81f,4.2f};
	simplegl::Vec3 origin{};
	simplegl::Vec3 direction{};
	Team team = Team::Green;
	bool shell{};
	Weapon weapon = Weapon::Rifle;
	ShotSource source{};
	bool tower{};
	Control control = Control::Direct;
	float targetDistance{}; // Intended ground range, used only to recognize strays.
	std::uint8_t witnesses{}; // Teams that saw the muzzle when this shot was launched.

	// Scorch sprays a short jet of burning fuel.
	[[nodiscard]] bool CrossesYard() const { return control==Control::Autonomous && weapon!=Weapon::Flame; }
	[[nodiscard]] const WeaponSpec& Ballistics() const { return shell ? cannon : Spec(weapon); }
	[[nodiscard]] float Range(float extent = 200) const;
	[[nodiscard]] std::optional<simplegl::Vec3> SightHit(Mission& mission, float distance) const;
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
	bool flame;
	unsigned variant{};
	float blast{};
};

struct Ordnance
{
	Ordnance(simplegl::Renderer3D& renderer, const std::string& directory);
	simplegl::Mesh3D rocket, grenade, shell, tracer, dome, ring, smoke, flame, flare, jet;
	simplegl::Mesh3D fireball, spikes, shock, crater, ember, chip;
};

struct Explosion
{
	simplegl::Vec3 point;
	float radius;
	enum Kind { Impact, Vehicle, Building, Demolition } kind = Impact;
	// The wreck that emitted this burst already has its own launch velocity.
	std::size_t source = std::size_t(-1);
	float Lifetime() const { return kind==Impact ? 1.55f : kind==Vehicle ? 2.5f : 3.5f; }
};

struct ShotEffects
{
	explicit ShotEffects(float half = 200) : extent(half) {}
	float extent;
	void Add(const Shot& shot);
	void Update(Mission& mission, float seconds);
	void Draw(const DrawContext& context, const Ordnance& art) const;
	void Explode(Explosion event);
	void Strike(simplegl::Vec3 point, simplegl::Vec3 direction, Team team);

	struct Projectile : Shot
	{
		simplegl::Vec3 previous{};
		simplegl::Vec3 position{};
		float remaining{};
		float age{};
	};
	// Visuals are expendable under load. Recycling one never cancels a
	// projectile in flight or changes gameplay random numbers.
	struct Burst { Explosion blast; float age{}; float angle{}; };
	struct Flash { simplegl::Vec3 point; float life{}, size{}; };
	// Temporary flakes of team color. Collectible PLASTIK remains in the
	// economy and is never allocated or depleted by rendering a strike.
	struct Clash
	{
		static constexpr float duration = .36f;
		simplegl::Vec3 point, direction;
		Team team;
		float life{}, phase{};
	};
	std::array<Clash,32> clashes{};
	std::size_t nextClash{};
	std::array<Burst,64> bursts{};
	// A scorch mark outlives the burst without reserving a particle slot.
	struct Scorch { simplegl::Vec3 point; float radius{}, life{}; };
	std::array<Scorch,32> marks{};
	std::size_t nextMark{};
	std::array<Flash,192> flashes{};
	std::size_t nextBurst{}, nextFlash{};
	// Keep live rounds in launch order. A long flight must survive even
	// when an entire army fires a second volley before the first lands.
	std::vector<Projectile> projectiles;
	std::vector<Impact> impacts;
};
