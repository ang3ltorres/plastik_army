#pragma once

#include "world.hpp"

#include <simplegl/height_field.hpp>
#include <simplegl/physics.hpp>

#include <algorithm>
#include <array>
#include <limits>

namespace simplegl { struct GltfScene; }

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

enum class Battlefield : unsigned { Hill, Hose, Range };
struct MapInfo { const char* title; const char* asset; const char* hint; int extent; };
inline constexpr MapInfo battlefields[]{
	{"King of the Hill","hill.glb","Four ramps lead to the garden gnomes",200},
	{"A Hose Too Far","hose.glb","Infantry can wade   /   Vehicles use the two fords",200},
	{"Test Range","range.glb","Raised bases   /   Open center   /   4x area",400}
};

// Geometry and placement come from one local glTF scene. Rendering,
// navigation, ground vehicles and Jolt use the same triangle elevations.
struct Yard
{
	static constexpr int maxExtent = std::ranges::max(battlefields,{},&MapInfo::extent).extent;
	const float extent; // Distance from center to the playable boundary.
	bool Contains(simplegl::Vec3 point, float half = 0) const
	{
		return point.x>=-extent+half && point.x<=extent-half &&
			point.z>=-extent+half && point.z<=extent-half;
	}
	Yard(simplegl::Renderer3D& renderer, simplegl::GltfScene scene, Battlefield level);
	std::array<simplegl::Vec3,4> homes{};
	float waterline = -std::numeric_limits<float>::infinity();
	void AddColliders(simplegl::PhysicsWorld& physics);
	void Draw(const DrawContext& context) const;
	void Block(NavigationGrid& grid, float margin) const;
	simplegl::Vec3 Surface(simplegl::Vec3 p) const { return {p.x,field.height(p.x,p.z),p.z}; }

	std::vector<Obstacle> scenery;
	std::vector<Resource> resources;
	simplegl::HeightField field;
	std::array<simplegl::Mesh3D,10> salvage;
	simplegl::Mesh3D ground, props;
};
