#pragma once

#include "world.hpp"

class Marksman;

class Vehicle : public WorldEntity
{
public:
	void Update(float seconds, std::minstd_rand& random) override;

	Vehicle(const simplegl::Mesh3D& model, simplegl::Vec3 position, simplegl::Vec3 destination, float speed, float turn_speed);

	const simplegl::Mesh3D& mesh;
	Patrol patrol;
	Marksman* driver{};
	Team team = Team::Green;
};

struct TankModel
{
	TankModel(simplegl::Renderer3D& renderer, const char* path);

	static constexpr float scale = 1.0f;
	simplegl::Vec3 hull_center;
	simplegl::Vec3 half_extent;
	simplegl::Vec3 turret_center;
	simplegl::Vec3 turret_half_extent;
	simplegl::Mesh3D base;
	simplegl::Mesh3D turret;
	simplegl::Mesh3D cannon;
	simplegl::Mat4 turret_rest;
	simplegl::Mat4 cannon_rest;
	simplegl::Vec3 turret_pivot;
	simplegl::Vec3 cannon_pivot, muzzle;
	std::array<simplegl::Bounds3D,3> bounds;
};

enum class VehicleKind { Tank, Jeep, Huey, Plane, Bulldozer };
struct VehicleSpec
{
	const char* name;
	float speed, altitude;
	int armor, capacity;
	float interval;
	int price;
	float clearance;
};
inline constexpr VehicleSpec fleet[]{
	{"Tank",12,0,20,12,1.2f,90,6}, {"Jeep",20,0,9,50,.13f,55,3},
	{"Helicopter",24,12,12,48,.17f,85,8}, {"Plane",38,18,10,36,.10f,100,6},
	{"Bulldozer",14,0,14,0,0,50,3}
};

class Tank final : public Vehicle
{
public:
	Tank(const TankModel& parts, simplegl::Vec3 position, simplegl::Vec3 destination, VehicleKind type = VehicleKind::Tank);
	VehicleKind kind;
	const VehicleSpec& spec;
	float rotor{};
	bool Builder() const { return kind==VehicleKind::Bulldozer; }
	bool Airborne() const { return spec.altitude > 0; }
	void Fly(float seconds, float climb);
	void Approach(simplegl::Vec3 goal, float seconds);
	void Update(float seconds, std::minstd_rand& random) override;
	void Draw(const DrawContext& context) const override;
	[[nodiscard]] ActorPose NetworkPose() const override;
	void SetNetworkPose(const ActorPose& pose) override;

	static constexpr float drive_speed = 12.f, steering_speed = 1.5f;
	bool wrecked{};
	[[nodiscard]] std::array<simplegl::Mat4,3> PartTransforms(float interpolation) const;
	bool manual{}; // Mission crews steer and aim explicitly.
	Marksman* ai_gunner{};
	void Damage(int amount);
	[[nodiscard]] std::optional<Shot> AimCannon(float yaw, float elevation, bool fire, bool reload_requested);
	[[nodiscard]] simplegl::Mat4 CannonTransform(const simplegl::Mat4& hull, float yaw) const;
	[[nodiscard]] Shot Shell() const;

	// Zero denotes an available seat. Humans use their LAN slot plus one.
	unsigned human_driver{}, gunner{};
	Team attacker{};
	int armor = 20;
	int shells = 12, magazines = 3;
	float reload{};
	float cooldown{}, repair{};
	void Restore();
	float pitch{}, turret_yaw{}, previous_yaw{};

	const TankModel& parts;
	float sweep_phase;
};
