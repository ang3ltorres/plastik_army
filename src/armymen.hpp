#pragma once

#include "world.hpp"
#include "ai.hpp"

#include <simplegl/physics.hpp>

#include <array>

class Tank;

struct SoldierModel
{
	SoldierModel(simplegl::Renderer3D& renderer, const char* path);
	simplegl::AnimatedMesh asset;
	std::array<std::size_t, 5> clips;
	std::size_t grip;
};

struct SoldierAnimation
{
	void Draw(const DrawContext& context, const SoldierModel& model, const simplegl::Mat4& body,
		simplegl::Color tint, Weapon equipped, Motion motion);
	Motion current = Motion::Standing;
	Motion previous = Motion::Standing;
	double changed = -1;
	double phase_offset{};
};

class ArmyMen : public WorldEntity
{
public:

	struct Stance
	{
		simplegl::CharacterCapsule capsule;
		float eye_height;
		float move_speed;
		bool upright;
	};

	ArmyMen(simplegl::PhysicsWorld& world, simplegl::Vec3 spawn, Team assigned_team) :
		character(world, spawn, StanceFor(Motion::Standing).capsule), team(assigned_team) {}
	[[nodiscard]] static Stance StanceFor(Motion motion) noexcept;
	[[nodiscard]] bool TrySetMotion(Motion next);

	Motion motion = Motion::Standing;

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
	void ToggleStance(Motion stance);
	void RequestJump() noexcept;
	void ClearInput() noexcept;
	[[nodiscard]] PlayerView View(float interpolation) const;
	void DrawFirstPerson(simplegl::Renderer& renderer, simplegl::Renderer3D& scene, float aspect, bool aiming) const;

	void Update(float seconds, std::minstd_rand& random) override;
	void Draw(const DrawContext& context) const override;

	[[nodiscard]] simplegl::Vec3 Forward() const;

	simplegl::Vec3 spawn{0,-1,10};
	int health = 4;
	bool mounted{};
	int rounds = 30, magazines = 4;
	float reload{};
	WeaponView weapon_view;
	simplegl::Vec3 walk_velocity{};
	float yaw{};
	float pitch = -0.055f;
	bool jump_requested{};
};

class Marksman final : public ArmyMen
{
public:
	Marksman(simplegl::PhysicsWorld& world, const SoldierModel& model, Team assigned_team,
		simplegl::Vec3 position);

	void Update(float seconds, std::minstd_rand& random) override;
	void Draw(const DrawContext& context) const override;
	[[nodiscard]] ActorPose NetworkPose() const override;
	void SetNetworkPose(const ActorPose& pose) override;

	const SoldierModel& model;
	mutable SoldierAnimation animation;
	Agent brain;
	simplegl::Vec3 spawn;
	float heading{};
	Tank* assignment{};
	int health = 4;
	float recovery{};
	int objective{};
	[[nodiscard]] bool Active() const;
	void Hit() override;
};
