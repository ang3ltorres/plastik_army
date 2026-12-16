#pragma once

#include "world.hpp"

#include <simplegl/physics.hpp>

class ArmyMen : public WorldEntity
{
public:
	enum class Team { Ally, Enemy };

	ArmyMen(simplegl::PhysicsWorld& world, simplegl::Vec3 spawn, Team assigned_team) :
		character(world, spawn), team(assigned_team) {}
	static void DrawAvatar(const DrawContext& context, const simplegl::Mesh3D& mesh, const simplegl::Mat4& body,
		simplegl::Vec3 size, simplegl::Color tint, Weapon equipped);

	simplegl::Character character;
	Team team;
	Weapon equipped_weapon = Weapon::Rifle;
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
	Player(simplegl::PhysicsWorld& world, simplegl::Renderer3D& scene, const char* rifle_path);

	void Look(float mouse_x, float mouse_y, bool aiming);
	void Move(float advance, float strafe, bool running);
	void RequestJump() noexcept;
	void ClearInput() noexcept;
	[[nodiscard]] PlayerView View(float interpolation) const;
	void DrawFirstPerson(simplegl::Renderer& renderer, simplegl::Renderer3D& scene, float aspect, bool aiming) const;

	void Update(float seconds, std::minstd_rand& random) override;
	void Draw(const DrawContext& context) const override;

	[[nodiscard]] simplegl::Vec3 Forward() const;

	WeaponView weapon_view;
	simplegl::Vec3 walk_velocity{};
	float yaw{};
	float pitch = -0.055f;
	bool jump_requested{};
};

class Marksman final : public ArmyMen
{
public:
	Marksman(simplegl::PhysicsWorld& world, const simplegl::Mesh3D& model, Team assigned_team,
		simplegl::Vec3 position, PatrolArea bounds);

	void Update(float seconds, std::minstd_rand& random) override;
	void Draw(const DrawContext& context) const override;
	[[nodiscard]] ActorPose NetworkPose() const override;
	void SetNetworkPose(const ActorPose& pose) override;

	const simplegl::Mesh3D& mesh;
	PatrolArea area;
	simplegl::Vec3 target;
	simplegl::Vec3 last_position;
	simplegl::Vec3 walk_velocity{};
	float heading{};
	float decision_time{};
};
