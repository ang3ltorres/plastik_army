#pragma once

#include "mines.hpp"
#include "world.hpp"
#include "ai.hpp"

#include <simplegl/physics.hpp>

#include <array>
#include <optional>
#include <string>

class Tank;

enum class Rank { Grunt, Grenadier, Sweeper, Bazooka, Gunner, Sniper, Mortar, Scorch, Sarge, Radio, Paratrooper };

struct InfantrySpec
{
	const char* name;
	const char* asset;
	Weapon weapon;
	int price, seconds, health;
	float reach;
	int sight;
};

inline constexpr InfantrySpec infantry[]{
	{"Grunt",          "grunt",         Weapon::Rifle,  50, 10,  4, 34, 65},
	{"Grenadier",      "grenadier",     Weapon::Frag,   75, 15,  4, 24, 65},
	{"Mine sweeper",   "minesweeper",   Weapon::None,   50, 10,  5,  0, 57},
	{"Bazooka man",    "bazooka",       Weapon::Bazooka,125,30,  5, 51, 65},
	{"Machine gunner", "machinegunner", Weapon::M60,   100, 20,  6, 38, 65},
	{"Sniper",         "sniper",        Weapon::Sniper,250, 40,  3, 76, 89},
	{"Mortar man",     "mortar",        Weapon::Mortar,150, 30,  4, 68, 65},
	{"Scorch",         "scorch",        Weapon::Flame, 150, 25,  7, 13, 65},
	{"Sarge",          "sarge",         Weapon::Sidearm, 0,  0, 12, 43, 73},
	{"Radio operator", "radio",         Weapon::None,  400, 60,  4,  0, 65},
	{"Paratrooper",    "paratroop",     Weapon::M60,    60,  0,  5, 38, 57}
};
constexpr const InfantrySpec& Spec(Rank rank) { return infantry[unsigned(rank)]; }
static_assert(std::size(infantry)==unsigned(Rank::Paratrooper)+1);

// Ages are simulation ticks. The weapon comes back on guard a little
// before the next swing is allowed. A miss uses the same recovery.
struct Swing
{
	static constexpr int contact = 18, duration = 42, interval = 60;
	// Body reach includes the opposing capsule. A solid surface has no
	// such allowance, so walk a little closer when bashing a barricade.
	static constexpr float reach = 1.55f, surface = 1.25f;
	int age = interval;
	bool hit{}, second{};
	bool Busy() const { return age<duration; }
	bool Ready() const { return age>=interval; }
	float Time(float interpolation) const;
	static float Blend(float time);
};

// Each original model carries its own equipment, skeleton and action clips.
// Drivers and fallen soldiers follow the same compact ten-body physics rig.
struct Uniform
{
	using Pose = std::array<simplegl::Mat4,10>;
	Pose crouching, prone;
	const Pose& Stance(Motion motion) const { return motion==Motion::Crouch ? crouching : prone; }
	void BuildPoses(const std::array<simplegl::Vec3,10>& centers, bool captain);
	simplegl::Mesh3D mesh, body, hands, emptyHands, unarmed, gear, driver;
	simplegl::AnimationClip rest, move, raise, fire, lower;
	std::array<simplegl::AnimationClip,2> melee, alternate;
	const simplegl::AnimationClip& Strike(Weapon weapon, bool second) const
	{
		const bool special = alternate[0].joint_count && (weapon==Weapon::Auto || weapon==Weapon::None);
		return (special ? alternate : melee)[second];
	}
	std::vector<simplegl::AnimationClip> idles, replies;
	struct JointFit { unsigned source; simplegl::Mat4 offset; };
	std::vector<JointFit> captainFit;
	void FitCaptain(const Uniform& leader, const simplegl::AnimatedMeshData& captain,
		const simplegl::AnimatedMeshData& specialist);
	void CaptainPose(std::span<simplegl::Mat4> result, std::span<const simplegl::Mat4> pose) const;
	auto Bind() const { return std::span(rest.frames).first(rest.joint_count); }
	simplegl::Vec3 Wrist(std::span<const simplegl::Mat4> pose, bool left = false) const;
	struct Anchor { unsigned joint; simplegl::Vec3 center, target; bool wrist; };
	std::vector<Anchor> anchors;
	struct Forearm
	{
		unsigned elbow{}, wrist{};
		simplegl::Vec3 pivot{};
		simplegl::Mat4 local;
		float length{};
	};
	std::array<Forearm,2> sleeves{};
	void FitSleeves(const simplegl::AnimatedMeshData& source);
	void PoseSleeves(std::span<simplegl::Mat4> pose) const;
	// A separate hand may be holding a shell, handset or grenade.
	std::array<bool,simplegl::max_skin_joints> offhand{};
	unsigned waistJoint = simplegl::max_skin_joints;
	simplegl::Vec3 waistCenter{};
	void UpperBody(std::span<simplegl::Mat4> stride, const simplegl::AnimationClip& action,
		float seconds, float weight) const;
	static simplegl::Color Tint(simplegl::Color team);
	std::array<unsigned,simplegl::max_skin_joints> bones{};
	void Split(simplegl::Renderer3D& renderer, const simplegl::MeshData& source,
		std::span<const std::string> joints, std::span<const simplegl::Mat4> seated, bool captain);
	void Load(simplegl::Renderer3D& renderer, simplegl::AnimatedMeshData& asset, Rank rank);
	void DrawPose(const DrawContext& context, const simplegl::Mat4& root, simplegl::Color tint,
		std::span<const simplegl::Mat4,10> physics, float dissolve = 0) const;
};

struct SoldierModel
{
	SoldierModel(simplegl::Renderer3D& renderer, const std::string& assets);
	static unsigned Equipment(Rank rank, Weapon weapon);
	std::array<Uniform,std::size(infantry)> uniforms;
};

struct SoldierAnimation
{
	enum class View { World, Aiming, FirstPerson };
	void Draw(const DrawContext& context, const SoldierModel& model, const simplegl::Mat4& body,
		simplegl::Color tint, Weapon equipped, Motion motion, Rank rank, float shotAge, View view = View::World, Swing swing = {});
	void Sample(const Uniform& uniform, std::span<simplegl::Mat4> target, double now,
		Motion state, float shotAge, View view, Weapon equipped) const;
	Motion current = Motion::Standing;
	Motion previous = Motion::Standing;
	double changed{};
	double previousChanged = -1;
	double phase_offset{};
	double aimChanged = -10;
	double hitAt = -1;
	simplegl::Vec3 hitDirection{};
	bool aiming{};
	double replyAt = -1;
	unsigned reply{};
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
		character(world, start, StanceFor(Motion::Standing).capsule), team(assigned_team), spawn(start)
	{
		character.set_collision_groups(Access(team));
	}
	[[nodiscard]] static Stance StanceFor(Motion motion) noexcept;
	[[nodiscard]] bool TrySetMotion(Motion next);

	Motion motion = Motion::Standing;

	simplegl::Character character;
	Team team;
	Team attacker{};
	Rank rank{};
	float shotAge = 10;
	Swing swing;
	mutable SoldierAnimation animation;
	Glue glue;
	UnitRates rates;
	float pace = 1;
	int MaxHealth() const { return Spec(rank).health; }
	struct Ammo { int rounds = -1, magazines = 4; };
	std::array<Ammo,std::size(arsenal)> inventory{};
	void Equip(Weapon weapon);
	Weapon equipped_weapon = Weapon::Rifle;
	simplegl::Vec3 spawn;
	static constexpr int full_health = 4, capacity = 30, reserves = 4;
	int health = full_health, rounds = capacity, magazines = reserves;
	float reload{}, cooldown{}, recoil{};
	bool OutOfAmmo() const { return equipped_weapon!=Weapon::None && !rounds && !magazines && reload<=0; }
	bool jump_requested{};
	// Bundled drivers are included in their vehicle's price. A passenger
	// trained separately keeps their own material through seat changes.
	int material{};
	std::optional<simplegl::Vec3> fallen;
	simplegl::Vec3 lastHit{};

	void ToggleStance(Motion stance);
	void RequestJump() noexcept;
	virtual void Hit();
	virtual void Kill();
	void Reload();
	void ResetAt(simplegl::Vec3 point, double now);
	void Tick(float seconds);
	// The preview and the actual throw share the same muzzle and launch velocity.
	[[nodiscard]] std::optional<Shot> Launch(simplegl::Vec3 eye, simplegl::Vec3 aim, bool aiming,
		float radius, float angle, bool solveArc) const;
	[[nodiscard]] std::optional<Shot> FireRifle(simplegl::Vec3 eye, simplegl::Vec3 aim,
		bool aiming, std::minstd_rand& random, bool solveArc = false);
};

struct PlayerView
{
	simplegl::Vec3 feet;
	simplegl::Vec3 eye;
	simplegl::Vec3 direction;
	float horizontalShift{};
	float bank{};
	[[nodiscard]] simplegl::Mat4 Projection(float fov, float aspect, float farPlane) const;
};

class Player final : public ArmyMen
{
public:
	Player(simplegl::PhysicsWorld& world, Team team);

	void Move(float advance, float strafe, bool running);
	void ClearInput() noexcept;
	[[nodiscard]] PlayerView View(float interpolation) const;
	[[nodiscard]] simplegl::Vec3 ArcTarget(Mission& mission) const;
	void DrawFirstPerson(const SoldierModel& model, simplegl::Renderer& renderer, simplegl::Renderer3D& scene, float aspect, bool aiming, float interpolation = 1) const;

	void Update(float seconds) override;
	void Draw(const DrawContext& context) const override;

	[[nodiscard]] simplegl::Vec3 Forward() const;

	bool mounted{};
	int controlled = -1;
	// Only a casualty requests automatic possession. Tab leaves this empty.
	std::optional<simplegl::Vec3> redeployFrom;
	// Keep a building index because new construction can move the vector.
	std::optional<std::size_t> defense;
	bool InControl() const { return controlled>=0 || defense.has_value(); }
	bool MeleePrimary() const { return rank!=Rank::Radio && (equipped_weapon==Weapon::None || OutOfAmmo()); }
	enum Button : unsigned { ForwardKey=1, Back=2, Left=4, Right=8, Sprint=16, Aim=32, Fire=64, Climb=128, Land=256, Melee=512 };
	// Keep direction bits for actions such as leaving a depot. The same
	// input word carries two optional seven-bit stick magnitudes over LAN.
	static unsigned Stick(float right, float forward);
	static simplegl::Vec2 Movement(unsigned buttons);
	static bool ValidButtons(unsigned buttons);
	unsigned buttons{};
	bool trigger{}, reloadRequested{};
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

	void Respond(double now);
	void Update(float seconds) override;
	void Draw(const DrawContext& context) const override;

	const SoldierModel& model;
	Agent brain;
	int facility = -1; // Owns movement while being released or unloaded.
	bool parked{}; // Reserve, crew member or currently under direct control.
	void Park();
	float heading{};
	[[nodiscard]] bool Active() const;
	void Kill() override;
	void Hit() override;
};
