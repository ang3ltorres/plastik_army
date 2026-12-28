#pragma once

#include "resources.hpp"
#include "assets.hpp"
#include "world.hpp"

#include <simplegl/height_field.hpp>
#include <simplegl/physics.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <string>
#include <vector>

namespace simplegl { struct GltfScene; }

struct NavigationGrid;

struct Obstacle
{
	simplegl::Vec3 center, half;
};

struct ResourceModel
{
	std::string name;
	simplegl::Mesh3D mesh;
	simplegl::Vec3 half;
};

struct Resource
{
	unsigned model;
	simplegl::Vec3 point;
	float heading;
	int remaining;
	Obstacle shape;
	std::size_t body{};
	ResourceKind kind{};
};

enum class Battlefield : unsigned { Hill, Hose, Range };
struct MapInfo { const char* title; const char* asset; const char* hint; int extent; int plastik, energy; };
inline constexpr MapInfo battlefields[]{
	{"King of the Hill","hill","Four ramps lead to the garden gnomes",200,2000,1000},
	{"A Hose Too Far","hose","Infantry can wade   /   Vehicles use the two fords",200,2000,800},
	{"Test Range","range","Raised bases   /   Open center   /   4x area",400,2000,1000}
};

// The map GLB contains only the static environment and starts. Rendering,
// navigation, ground vehicles and Jolt use the same triangle elevations.
struct Yard
{
	static constexpr int maxExtent = std::ranges::max(battlefields,{},&MapInfo::extent).extent;
	const MapInfo& rules;
	const float extent; // Distance from center to the playable boundary.
	bool Contains(simplegl::Vec3 point, float half = 0) const
	{
		return point.x>=-extent+half && point.x<=extent-half &&
			point.z>=-extent+half && point.z<=extent-half;
	}
	Yard(simplegl::Renderer3D& renderer, simplegl::GltfScene scene, Battlefield level);
	std::array<simplegl::Vec3,4> homes{};
	float waterline = -std::numeric_limits<float>::infinity();
	void LoadResources(simplegl::Renderer3D& renderer, const AssetPaths& assets, Battlefield level);
	void AddColliders(simplegl::PhysicsWorld& physics);
	void Draw(const DrawContext& context) const;
	void Block(NavigationGrid& grid, float margin, unsigned char mask = 1) const;
	simplegl::Vec3 Surface(simplegl::Vec3 p) const { return {p.x,field.height(p.x,p.z),p.z}; }

	std::vector<Obstacle> scenery;
	std::vector<Resource> resources, decorations;
	simplegl::HeightField field;
	std::vector<ResourceModel> resourceModels;
	simplegl::Mesh3D ground, props;
	float lowest{}, highest{};
};
