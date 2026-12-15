#pragma once

#include "object.hpp"

namespace simplegl { class PhysicsWorld; }

class ArmyMen : public WorldEntity
{
public:
	enum class Team { Ally, Enemy };

	explicit ArmyMen(Team assigned_team) : team(assigned_team) {}

	Team team;
};

struct PlayerView
{
	simplegl::Vec3 feet;
	simplegl::Vec3 eye;
	simplegl::Vec3 direction;
};

class Player final : public ArmyMen
{
public:
	explicit Player(simplegl::PhysicsWorld& world);

	void Look(float mouse_x, float mouse_y);
	void Move(float advance, float strafe, bool running);
	void RequestJump() noexcept;
	void ClearInput() noexcept;
	[[nodiscard]] PlayerView View(float interpolation) const;

	void Update(float seconds, std::minstd_rand& random) override;
	void Draw(const DrawContext& context) const override;

	[[nodiscard]] simplegl::Vec3 Forward() const;

	simplegl::PhysicsWorld& physics;
	simplegl::Vec3 walk_velocity{};
	float yaw{};
	float pitch = -0.055f;
	bool jump_requested{};
};

class Marksman final : public ArmyMen
{
public:
	Marksman(const simplegl::Mesh3D& model, Team assigned_team, simplegl::Vec3 position, PatrolArea area);

	void Update(float seconds, std::minstd_rand& random) override;
	void Draw(const DrawContext& context) const override;

	const simplegl::Mesh3D& mesh;
	Patrol patrol;
};
