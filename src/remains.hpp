#pragma once

#include "resources.hpp"
#include "armymen.hpp"
#include <optional>
#include <vector>

std::vector<unsigned> MeshIslands(const simplegl::MeshData& mesh);

enum class Structure { Depot, Clinic, AmmoTent, Wall, Door, Turret, Tower, Pillbox, Radar, WirePost, Garage, Airfield, Barracks, HQ };

constexpr const char* StructureName(Structure type)
{
	constexpr const char* names[]{
		"Depot","Medical tent","Ammo tent","Wall","Door","AA gun","Guard tower",
		"Pillbox","Radar","Wire post","Garage","Airfield","Barracks","HQ"
	};
	static_assert(std::size(names)==unsigned(Structure::HQ)+1);
	return names[unsigned(type)];
}

// Clockwise quarter-turns from east. Each army starts facing inward.
constexpr simplegl::Vec3 Front(unsigned facing)
{
	constexpr simplegl::Vec3 axes[]{{1,0,0},{0,0,1},{-1,0,0},{0,0,-1}};
	return axes[facing%4];
}

struct DefenseSpec
{
	const char* name;
	int health, interval;
	float range, height, muzzleHeight, barrel;
	Weapon weapon = Weapon::Auto;
};

inline const DefenseSpec* Defense(Structure type)
{
	static constexpr DefenseSpec guns[]{
		{StructureName(Structure::Turret),55,10,72,3.3f,2.83f,4.07f,Weapon::AntiAir},
		{StructureName(Structure::Tower),40,30,Shot::towerReach,10,7.9f,2.59f},
		{StructureName(Structure::Pillbox),85,16,26,2.4f,1.82f,3.6f}
	};
	return type>=Structure::Turret && type<=Structure::Pillbox ? &guns[unsigned(type)-unsigned(Structure::Turret)] : nullptr;
}

struct GunPose
{
	float yaw{}, pitch{};
};

// Read from the simulation when drawing or breaking a structure.
struct MachineTime
{
	float seconds{}, progress{};
	float passage = -1; // Occupant's tick, including the opening frame.
	float fire = -1;    // Normalized recoil time.
	int hqLevel = 1;
};

// Rigid mesh islands share one GPU mesh and its original texture set.
struct BuildingModel
{
	simplegl::Mesh3D mesh, marking, upgrade;
	simplegl::Bounds3D upgradeBounds{}, platform{};
	void DrawUpgrade(const DrawContext& context, simplegl::Vec3 point, simplegl::Color color,
		unsigned facing, float progress, bool ghost = false) const;
	Structure structure{};
	simplegl::Mat4 PartPose(unsigned part, GunPose gun) const;
	static constexpr unsigned maxParts = 9;
	static constexpr unsigned maxJoints = 14;
	using Palette = std::array<simplegl::Mat4,maxJoints>;
	std::array<simplegl::Bounds3D,maxParts> bounds{};
	unsigned islands{};
	// Detailed joints (flag folds and pistons) stay with a larger wreck part.
	std::vector<unsigned> attachments;
	unsigned Joints() const { return islands+unsigned(attachments.size()); }
	simplegl::AnimationClip idle, process, open, close, recoil;
	float RoofHeight() const;
	void LoadMachine(simplegl::Renderer3D& renderer, const std::string& path);
	void Pose(Palette& pose, MachineTime time, GunPose gun = {}) const;
	simplegl::Vec3 Intake(float passage) const;
	void Load(simplegl::Renderer3D& renderer, const std::string& path, Structure type);
	void Draw(const DrawContext& context, simplegl::Vec3 point,
		simplegl::Color color, unsigned facing, bool ghost, GunPose gun = {}, float rise = 1, MachineTime time = {}) const;
};

class Map;
struct TankModel;

// The persistent resource needs neither physics nor a skinning palette.
// Existing IDs stay valid when other wrecks melt into the same deposit.
struct Deposit
{
	int scrapId, worth;
	simplegl::Vec3 origin;
	simplegl::Color tint;
	ResourceKind kind{};
	float Width() const;
	unsigned Model() const;
};

// Small chips follow a ballistic arc and bounce once. Only settled
// material gets a pickup ID, so trucks never target a moving object.
struct FlyingClump
{
	simplegl::Vec3 previous, position, velocity;
	simplegl::Color tint;
	float size, spin;
	int worth, age{};
	bool bounced{};
};

// The detailed mesh and rigid bodies live for the first ten seconds only.
struct Remains
{
	static constexpr int rate = simplegl::PhysicsWorld::ticks_per_second;
	static constexpr int freeze = 10*rate;
	int age{}, worth{}, energyCargo{};
	Rank rank{};
	const TankModel* vehicle{};
	const BuildingModel* building{};
	unsigned partCount = 10;
	simplegl::Color tint;
	simplegl::Vec3 origin;
	// Resolved by the LAN host on the final tick before the pickup forms.
	std::optional<simplegl::Vec2> landing;
	std::unique_ptr<simplegl::Debris> bodies;
	// Bind-space transforms for the active Jolt parts.
	std::array<simplegl::Mat4,10> transforms;
	std::vector<simplegl::Mat4> attachments;

	void Draw(const Map& map, const DrawContext& context) const;
	[[nodiscard]] float Dissolve() const;
	[[nodiscard]] simplegl::Mat4 Pose(unsigned part, float interpolation) const;
};
