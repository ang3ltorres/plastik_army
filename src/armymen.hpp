#pragma once

#include "world.hpp"
#include "ai.hpp"

#include <simplegl/physics.hpp>

#include <array>
#include <optional>

class Tank;

struct SoldierModel
{
	SoldierModel(simplegl::Renderer3D& renderer, const char* path);
	simplegl::AnimatedMesh asset;
	simplegl::Mesh3D body, arms;
	std::array<std::size_t, 5> clips;
	std::size_t grip;
	std::array<simplegl::Mat4,10> seated;
};

struct SoldierAnimation
{
	void Draw(const DrawContext& context, const SoldierModel& model, const simplegl::Mat4& body,
		simplegl::Color tint, Weapon equipped, Motion motion, float kick, bool local = false);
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

	ArmyMen(simplegl::PhysicsWorld& world, simplegl::Vec3 start, Team assigned_team) :
		character(world, start, StanceFor(Motion::Standing).capsule), team(assigned_team), spawn(start) {}
	[[nodiscard]] static Stance StanceFor(Motion motion) noexcept;
	[[nodiscard]] bool TrySetMotion(Motion next);

	Motion motion = Motion::Standing;

	simplegl::Character character;
	Team team;
	Team attacker{};
	bool sarge{};
	float pace = 1;
	int MaxHealth() const { return sarge ? 3*full_health : full_health; }
	struct Ammo { int rounds = -1, magazines = 4; };
	std::array<Ammo,std::size(arsenal)> inventory{};
	void Equip(Weapon weapon);
	Weapon equipped_weapon = Weapon::Rifle;
	simplegl::Vec3 spawn;
	static constexpr int full_health = 4, capacity = 30, reserves = 4;
	int health = full_health, rounds = capacity, magazines = reserves;
	float reload{}, cooldown{}, recoil{};
	bool jump_requested{};
	std::optional<simplegl::Vec3> fallen;
	simplegl::Vec3 lastHit{};

	void ToggleStance(Motion stance);
	void RequestJump() noexcept;
	virtual void Hit();
	virtual void Kill();
	void Reload();
	void ResetAt(simplegl::Vec3 point);
	void Tick(float seconds);
	[[nodiscard]] std::optional<Shot> FireRifle(simplegl::Vec3 eye, simplegl::Vec3 aim,
		bool aiming, std::minstd_rand& random);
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
	Player(simplegl::PhysicsWorld& world, WeaponView& view, Team team);

	void Move(float advance, float strafe, bool running);
	void ClearInput() noexcept;
	[[nodiscard]] PlayerView View(float interpolation) const;
	void DrawFirstPerson(const SoldierModel& model, simplegl::Renderer& renderer, simplegl::Renderer3D& scene, float aspect, bool aiming) const;

	void Update(float seconds) override;
	void Draw(const DrawContext& context) const override;

	[[nodiscard]] simplegl::Vec3 Forward() const;

	bool mounted{};
	WeaponView& weapon_view;
	int controlled = -1;
	// Keep a building index because new construction can move the vector.
	std::optional<std::size_t> defense;
	bool InControl() const { return controlled>=0 || defense.has_value(); }
	enum Button : unsigned { ForwardKey=1, Back=2, Left=4, Right=8, Sprint=16, Aim=32, Fire=64, Climb=128, Land=256 };
	unsigned buttons{};
	bool trigger{}, reloadRequested{};
	SoldierAnimation animation;
	simplegl::Vec3 walk_velocity{};
	float breath{}, stride{};
	float yaw{};
	float pitch = -0.055f;
};

class Marksman final : public ArmyMen
{
public:
	Marksman(simplegl::PhysicsWorld& world, const SoldierModel& model, Team assigned_team,
		simplegl::Vec3 position);

	void Update(float seconds) override;
	void Draw(const DrawContext& context) const override;

	const SoldierModel& model;
	mutable SoldierAnimation animation;
	Agent brain;
	bool parked{}; // Reserve, crew member or currently under direct control.
	float heading{};
	[[nodiscard]] bool Active() const;
	void Kill() override;
	void Hit() override;
};
