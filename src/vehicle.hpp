#pragma once

#include "mines.hpp"
#include "resources.hpp"
#include "world.hpp"
#include <simplegl/physics.hpp>
#include <simplegl/height_field.hpp>
#include <vector>

struct SquadMember;

class Vehicle : public WorldEntity
{
public:
	Vehicle(simplegl::Vec3 position, float speed, float turn_speed);

	Patrol patrol;
	Team team = Team::Green;
};

enum class VehicleKind { Tank, Jeep, Huey, Plane, Bulldozer, Truck, Medic, Halftrack, Dumdum };

// One vehicle grid serves all chassis. Ignore only the bits for other
// models. A team pass can open a door but never override a size restriction.
inline constexpr std::array groundVehicles{VehicleKind::Tank,VehicleKind::Jeep,VehicleKind::Bulldozer,
	VehicleKind::Truck,VehicleKind::Medic,VehicleKind::Halftrack,VehicleKind::Dumdum};
constexpr unsigned ChassisBit(VehicleKind kind) { return 1u<<(1+maxArmies+unsigned(kind)); }
inline constexpr unsigned chassisBits = [] {
	unsigned bits = 0;
	for (auto kind : groundVehicles) bits |= ChassisBit(kind);
	return bits;
}();
// A road that needs alignment is for through traffic. Reserve open
// ground for deployment, aircraft landings and shared formation slots.
inline constexpr unsigned narrowRoad = ChassisBit(VehicleKind::Dumdum)<<1;
constexpr unsigned VehicleAccess(Team team, VehicleKind kind)
{
	const auto bit = ChassisBit(kind);
	return Access(team) | ((bit & chassisBits) ? ((chassisBits ^ bit) | narrowRoad) : 0u);
}
constexpr unsigned TruckAccess(Team team) { return VehicleAccess(team,VehicleKind::Truck); }

struct TankModel
{
	TankModel(simplegl::Renderer3D& renderer, const char* path, VehicleKind kind);

	// Three wreck sections. Dumdum adds its torso and arms on the first.
	using Palette = std::array<simplegl::Mat4,6>;
	simplegl::AnimationClip motion;
	void LoadRig(simplegl::Renderer3D& renderer, const char* path, VehicleKind kind);
	void LoadWheels(simplegl::Renderer3D& renderer, simplegl::MeshData& gear);
	static constexpr float scale = 1.0f;
	simplegl::Vec3 hull_center;
	simplegl::Vec3 half_extent;
	simplegl::Vec3 turret_center;
	simplegl::Vec3 turret_half_extent;
	std::vector<simplegl::ColliderBox> bodyParts;
	std::array<simplegl::Vec3,2> nitro{};
	simplegl::Vec3 exhaust{}, intake{};
	simplegl::Mesh3D base;
	simplegl::Mesh3D turret;
	simplegl::Mesh3D cannon, chinGun, wheels, tracks, load;
	std::array<simplegl::Vec3,4> hub{};
	float wheelRadius{};
	simplegl::Mat4 cannon_rest;
	simplegl::Vec3 turret_pivot;
	simplegl::Vec3 cannon_pivot, muzzle;
	std::array<simplegl::Bounds3D,3> bounds;
	// The same footprint drives manual contacts and automatic navigation.
	simplegl::Bounds3D chassis;
	[[nodiscard]] float TurnRadius() const;
};

struct VehicleSpec
{
	const char* name;
	float speed, altitude;
	int armor, capacity;
	float interval;
	int price, energy, seconds;
	float clearance;
	int sight;
};
inline constexpr VehicleSpec fleet[]{
	// Speed, altitude, armor, magazine, cadence, PLASTIK, energy, seconds, clearance, sight.
	{"Tank",       12, 0,20,Shot::cannon.capacity,Shot::cannon.interval,200,250,50,6,65},
	{"Jeep",       20, 0, 9,50,.13f, 100,100,30,3,65},
	{"Helicopter", 24,12,12,48,.17f, 150,250,40,8,65},
	{"Plane",      38,18,10,planeMissile.capacity,planeMissile.interval,200,300,50,6,81},
	{"Bulldozer",  14, 0,14, 0,0,    200,  0,20,3,57},
	{"Dump truck", 16, 0,12, 0,0,    150,  0,20,3.5f,57},
	{"Medic jeep", 18, 0,11, 0,0,    100,150,30,3,65},
	{"Half-track", 16, 0,15,64,.115f,100,150,40,4,65},
	{"Dumdum",     22, 0, 7, 0,0,     50,150,15,2,65}
};
static_assert(std::size(fleet)==unsigned(VehicleKind::Dumdum)+1);

// The chassis stays kinematic for Jolt, navigation and riders. Only the
// driver needs a throttle, yaw rate and momentum along the terrain.
struct GroundDrive
{
	static constexpr int full = 450; // 2.5 s of boost, 7.5 s to refill at 60 Hz.
	float speed{}, turn{}, vertical{};
	int charge = full;
	bool flying{}, boosting{}, depleted{};

	static float Cruise(float patrolSpeed) { return std::min(17.6f,patrolSpeed*1.32f); }
	void Control(float throttle, float steer, bool nitro, float cruise, float steering,
		float grade, bool wheeled, float dt);
	void UpdateCharge();
	void Stop() { speed = turn = vertical = 0; boosting = flying = false; }
};

class Tank final : public Vehicle
{
public:
	Tank(simplegl::PhysicsWorld& physics, const simplegl::HeightField& terrain, const TankModel& parts, simplegl::Vec3 position, VehicleKind type = VehicleKind::Tank);
	simplegl::PhysicsWorld& physics;
	const simplegl::HeightField& terrain;
	simplegl::Vec2 flightLimit{192,192};
	struct Fighter
	{
		float speed{};
		int breakTicks{};
		int recovery{}; // Keep the turn direction until clear of a field edge.
		// Refreshed from the pilot's visible firing solution every decision.
		std::optional<simplegl::Vec3> intercept;
	} fighter;
	GroundDrive drive;
	simplegl::Vec3 slope{}, previousSlope{}; // nose pitch, suspension height, side roll
	void FollowTerrain();
	[[nodiscard]] simplegl::Mat4 Tilt(float interpolation) const;
	struct Suspension
	{
		Suspension(simplegl::PhysicsWorld& world, simplegl::Vec3 extent, float mass, float frequency) :
			spring(world,extent,mass,frequency,.44f) {}
		simplegl::SpringBody spring;
		simplegl::Mat4 previous, current;
	};
	// A parked or cruising vehicle has no dynamic body. The first kick wakes it.
	std::unique_ptr<Suspension> mount;
	void MountSuspension();
	void Impulse(simplegl::Vec3 impulse, simplegl::Vec3 contact);
	[[nodiscard]] simplegl::Mat4 Hull(float interpolation) const;
	VehicleKind kind;
	const VehicleSpec& spec;
	float roll{}, previousRoll{}, steering{}, previousSteering{};
	// Ground rigs cycle with travel. Aircraft use elapsed time for their
	// rotors and propellers, including while hovering or parked with crew.
	float phase{}, previousPhase{}, moving{}, previousMoving{};
	Glue glue;
	UnitRates rates;
	int cargo{}, nextMine{}, fuse{};
	ResourceKind cargoKind{};
	static constexpr int capacity = 150;
	float tipping{}, previousTipping{};
	float bladeCycle{}; // Cosmetic pose derived from the foundation's setup clock.
	struct Haul
	{
		// Positive IDs are fixed yard props. Negative IDs identify settled wrecks.
		int source{}, assigned{}, stop = -1, progress{}, retry{};
		int escort{}, avoid{}, avoidUntil{}, lastArmor{};
		bool Avoids(int id, int ticks) const { return id==avoid && ticks<avoidUntil; }
		unsigned routeVersion{};
		bool automatic = true, returning{};
		simplegl::Vec3 beam{};
		static constexpr int ticksPerUnit = simplegl::PhysicsWorld::ticks_per_second/30;
		simplegl::Vec3 entry{}, exit{};
		// An AI recovery trip can take the outer road on both legs.
		int salvageBase = -1;
		bool outpost{};
		bool AvoidThreats() const { return salvageBase>=0 || outpost; }
		std::vector<simplegl::Vec3> course{};
	} haul;
	float CargoScale() const;
	simplegl::Vec3 CargoPoint(float interpolation) const;
	std::array<simplegl::Mat4,4> WheelPose(float interpolation) const;
	// Occupied slots form a prefix. Human pilots take precedence over bots.
	std::array<SquadMember*,4> crew{};
	unsigned Seats() const { return Remote() ? 0u : Collector() || Medic() ? 1u : kind==VehicleKind::Huey ? 4u : 2u; }
	void ArrangeCrew();
	bool Builder() const { return kind==VehicleKind::Bulldozer; }
	bool Robot() const { return kind==VehicleKind::Dumdum; }
	bool Remote() const { return Builder() || Robot(); }
	bool Combat() const { return Armed() || Robot(); }
	bool Collector() const { return kind==VehicleKind::Truck; }
	bool Worker() const { return Builder() || Collector(); }
	unsigned RoutePass() const { return Airborne() ? Access(team) : VehicleAccess(team,kind); }
	unsigned roadVersion{};
	simplegl::Vec3 trafficSample{};
	std::vector<simplegl::Vec3> bends;
	bool Medic() const { return kind==VehicleKind::Medic; }
	static constexpr float serviceRadius = 15;
	simplegl::Vec3 aidPoint{};
	int aidUntil{};
	bool Armed() const { return spec.capacity>0; }
	bool Airborne() const { return spec.altitude > 0; }
	float MinPitch() const;
	float MaxPitch() const { return kind==VehicleKind::Halftrack ? 1.38f : .95f; }
	void Fly(float seconds, float climb, float floor);
	void PilotPlane(simplegl::Vec2 stick, bool climb, bool descend, bool clear, float dt);
	bool LineUp(simplegl::Vec3 aim, float range, bool attack);
	void Approach(simplegl::Vec3 goal, float seconds, float floor = 0, bool rearming = false, bool landing = false);
	void Update(float seconds) override;
	void Draw(const DrawContext& context) const override;

	[[nodiscard]] TankModel::Palette PartTransforms(float interpolation) const;
	void RememberPose();
	void Damage(int amount);
	[[nodiscard]] std::optional<Shot> AimCannon(float yaw, float elevation, bool fire, bool reload_requested);
	[[nodiscard]] unsigned BarrelIndex() const { return kind==VehicleKind::Huey ? 3u : 2u; }
	[[nodiscard]] simplegl::Mat4 BarrelPose(const simplegl::Mat4& sweep, float interpolation) const;
	[[nodiscard]] Shot Shell() const;

	Team attacker{};
	int armor = 20;
	static constexpr int reserves = 3;
	int shells = 12, magazines = reserves;
	void Reload();
	float reload{};
	float cooldown{}, previousCooldown{};
	float pitch{}, previousPitch{}, turret_yaw{}, previous_yaw{};

	std::array<std::size_t,2> colliders{};
	const TankModel& parts;
};
