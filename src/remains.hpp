#pragma once

#include "armymen.hpp"
#include <vector>

std::vector<unsigned> MeshIslands(const simplegl::MeshData& mesh);

enum class Structure { Depot, Clinic, AmmoTent, Wall, Door, Turret, Tower, Pillbox, Garage, Airfield, Barracks, HQ };

// Clockwise quarter-turns from east. Each army starts facing inward.
constexpr unsigned Facing(unsigned side, unsigned turns) { constexpr unsigned inward[]{3,1,0,2}; return (turns+inward[side])%4; }
constexpr simplegl::Vec3 Front(unsigned facing)
{
	constexpr simplegl::Vec3 axes[]{{1,0,0},{0,0,1},{-1,0,0},{0,0,-1}};
	return axes[facing%4];
}

struct DefenseSpec
{
	const char* name;
	int price, health, interval;
	float range, height, muzzleHeight, barrel;
};

inline const DefenseSpec* Defense(Structure type)
{
	static constexpr DefenseSpec guns[]{
		{"AA gun",85,55,10,48,3.3f,2.83f,4.07f},
		{"Guard tower",75,40,30,Shot::towerReach,10,7.9f,2.59f},
		{"Pillbox",65,85,16,26,2.4f,1.82f,3.6f}
	};
	return type>=Structure::Turret && type<=Structure::Pillbox ? &guns[unsigned(type)-unsigned(Structure::Turret)] : nullptr;
}

struct GunPose
{
	float yaw{}, pitch{};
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
	std::array<simplegl::Bounds3D,maxParts> bounds{};
	unsigned islands{};
	void Load(simplegl::Renderer3D& renderer, const std::string& path, Structure type);
	void Draw(const DrawContext& context, simplegl::Vec3 point,
		simplegl::Color color, unsigned facing, bool ghost, GunPose gun = {}, float rise = 1, float cycle = 0) const;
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

// The detailed mesh and rigid bodies live for the first five seconds only.
struct Remains
{
	static constexpr int rate = simplegl::PhysicsWorld::ticks_per_second;
	static constexpr int freeze = 5*rate;
	int age{}, worth{};
	Rank rank{};
	const TankModel* vehicle{};
	const BuildingModel* building{};
	unsigned partCount = 10;
	simplegl::Color tint;
	simplegl::Vec3 origin;
	std::unique_ptr<simplegl::Debris> bodies;
	// Bind-space transforms for the active Jolt parts.
	std::array<simplegl::Mat4,10> transforms;

	void Draw(const Map& map, const DrawContext& context) const;
	[[nodiscard]] float Dissolve() const;
	[[nodiscard]] simplegl::Mat4 Pose(unsigned part, float interpolation) const;
};
