#pragma once

#include "armymen.hpp"

enum class Structure { Generator, Depot, Garage, Airfield, Barracks, HQ };

// Rigid mesh islands share one GPU mesh and its original texture set.
struct BuildingModel
{
	simplegl::Mesh3D mesh;
	std::array<simplegl::Bounds3D,7> bounds{};
	unsigned islands{};
	struct Block
	{
		simplegl::Vec3 offset, size;
		simplegl::Color tint;
		bool rotor{};
	};
	std::vector<Block> blocks;
	void Load(simplegl::Renderer3D& renderer, const std::string& path);
	void Draw(const DrawContext& context, const simplegl::Mesh3D& cube, simplegl::Vec3 point,
		simplegl::Color color, int ticks, bool ghost) const;
};

class Map;
struct TankModel;

// The mesh outlives its actor's respawn. Only the first ten seconds need Jolt.
struct Remains
{
	static constexpr int rate = simplegl::PhysicsWorld::ticks_per_second;
	static constexpr int freeze = 10*rate, fade = 60*rate, expire = 63*rate;
	int age{};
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
