#pragma once

#include "world.hpp"

#include <simplegl/height_field.hpp>
#include <simplegl/physics.hpp>

#include <array>
#include <string>

struct NavigationGrid;

struct Obstacle
{
	simplegl::Vec3 center, half;
};

struct Resource
{
	unsigned model;
	simplegl::Vec3 point;
	float heading;
	int remaining;
	Obstacle shape;
	std::size_t body{};
};

// Geometry and placement come from a local 4koth.x conversion. Rendering,
// navigation, ground vehicles and Jolt use the same triangle elevations.
struct Yard
{
	static constexpr float extent = 200;
	static bool Contains(simplegl::Vec3 point, float half = 0)
	{
		return point.x>=-extent+half && point.x<=extent-half &&
			point.z>=-extent+half && point.z<=extent-half;
	}
	bool TouchesFence(simplegl::Vec3 point, float half) const;
	static constexpr simplegl::Vec3 summit{0,5,0};
	explicit Yard(const std::string& directory);
	void Load(simplegl::Renderer3D& renderer, simplegl::PhysicsWorld& physics, const std::string& directory);
	void Draw(const DrawContext& context) const;
	void Open(simplegl::PhysicsWorld& physics);
	void Block(NavigationGrid& grid, float margin) const;
	simplegl::Vec3 Surface(simplegl::Vec3 p) const { return {p.x,field.height(p.x,p.z),p.z}; }

	std::vector<Obstacle> scenery;
	std::vector<Resource> resources;
	simplegl::HeightField field;
	std::vector<std::size_t> barriers;
	std::array<simplegl::Mesh3D,7> salvage;
	simplegl::Mesh3D ground, props, gates;
};
