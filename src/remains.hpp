#pragma once

#include "armymen.hpp"

enum class Structure { Depot, Clinic, Wall, Turret, Tower, Pillbox, Garage, Airfield, Barracks, HQ };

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
		{"Guard tower",75,40,30,42,10,7.9f,2.59f},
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
	simplegl::Mesh3D mesh;
	Structure structure{};
	simplegl::Mat4 PartPose(unsigned part, GunPose gun) const;
	std::array<simplegl::Bounds3D,7> bounds{};
	unsigned islands{};
	struct Block
	{
		simplegl::Vec3 offset, size;
		simplegl::Color tint;
	};
	std::vector<Block> blocks;
	void Load(simplegl::Renderer3D& renderer, const std::string& path, Structure type);
	void Draw(const DrawContext& context, const simplegl::Mesh3D& cube, simplegl::Vec3 point,
		simplegl::Color color, unsigned facing, bool ghost, GunPose gun = {}, float rise = 1) const;
};

class Map;
struct TankModel;

// The mesh outlives its actor's respawn. Only the first five seconds need Jolt.
struct Remains
{
	static constexpr int rate = simplegl::PhysicsWorld::ticks_per_second;
	static constexpr int freeze = 5*rate, fade = 60*rate, expire = 63*rate;
	int age{}, scrapId{}, worth{};
	bool Recyclable() const { return !bodies && worth>0; }
	Rank rank{};
	const TankModel* vehicle{};
	const BuildingModel* building{};
	unsigned partCount = 10;
	simplegl::Color tint;
	simplegl::Vec3 origin;
	std::unique_ptr<simplegl::Debris> bodies;
	// While moving these map mesh coordinates into rigid body space. Once
	// frozen they contain final skin matrices or individual part transforms.
	std::array<simplegl::Mat4,10> transforms;

	void Update();
	void Draw(const Map& map, const DrawContext& context) const;
	[[nodiscard]] float Dissolve() const;
	[[nodiscard]] simplegl::Mat4 Pose(unsigned part, float interpolation) const;
};
