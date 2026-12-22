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
	simplegl::Vec3 cannon_pivot;
};

class Tank final : public Vehicle
{
public:
	Tank(const TankModel& parts, simplegl::Vec3 position, simplegl::Vec3 destination);
	void Update(float seconds, std::minstd_rand& random) override;
	void Draw(const DrawContext& context) const override;
	[[nodiscard]] ActorPose NetworkPose() const override;
	void SetNetworkPose(const ActorPose& pose) override;

	[[nodiscard]] static float TurretYaw(float phase);

	const TankModel& parts;
	float previous_sweep_phase;
	float sweep_phase;
};
