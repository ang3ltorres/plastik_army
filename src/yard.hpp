#pragma once

#include "resources.hpp"
#include "setup.hpp"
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

struct MapPad
{
	int x, z;
	unsigned facing;
	const char* name;
};

struct MapInfo
{
	const char *title, *asset, *hint;
	int extent, halfWidth, plastik, energy;
	unsigned padCount;
	MapPad pads[maxArmies];
	unsigned Teams() const { return padCount; }
};

#include <battlefields.hpp>

// The map GLB contains only the static environment and starts. Rendering,
// navigation, ground vehicles and Jolt use the same triangle elevations.
struct Yard
{
	static constexpr int maxExtent = std::ranges::max(battlefields,{},&MapInfo::extent).extent;
	const MapInfo& rules;
	const float extent; // Distance from center to the playable boundary.
	bool Contains(simplegl::Vec3 point, float half = 0) const
	{
		return point.x>=-float(rules.halfWidth)+half && point.x<=float(rules.halfWidth)-half &&
			point.z>=-extent+half && point.z<=extent-half;
	}
	Yard(simplegl::Renderer3D& renderer, simplegl::GltfScene scene, Battlefield level);
	std::vector<simplegl::Vec3> homes{rules.padCount};
	float waterline = -std::numeric_limits<float>::infinity();
	void LoadResources(simplegl::Renderer3D& renderer, const AssetPaths& assets, Battlefield level);
	void AddColliders(simplegl::PhysicsWorld& physics);
	void Draw(const DrawContext& context) const;
	simplegl::Vec3 Surface(simplegl::Vec3 p) const { return {p.x,field.height(p.x,p.z),p.z}; }

	std::vector<Obstacle> scenery, overhead;
	std::vector<Resource> resources, decorations;
	simplegl::HeightField field;
	std::vector<ResourceModel> resourceModels;
	simplegl::Mesh3D ground, props;
	float lowest{}, highest{};
};
