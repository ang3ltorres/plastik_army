#include "yard.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>

using simplegl::Vec3;

// Both authored and generated placements can use this before the match
// builds its colliders and navigation grids. The map supplies only elevation.
static void PlaceResource(Yard& yard, simplegl::Renderer3D& renderer, const std::string& directory,
	const std::string& name, Vec3 position, float yaw, int stock, ResourceKind kind)
{
	auto model = std::ranges::find(yard.resourceModels,name,&ResourceModel::name);
	const auto index = unsigned(model-yard.resourceModels.begin());
	if (model==yard.resourceModels.end())
	{
		const auto data = simplegl::load_gltf((directory+name+".glb").c_str(),
			{.load_normals=true,.load_textures=true});
		yard.resourceModels.push_back({name,renderer.create_mesh(data),(data.bounds.max-data.bounds.min)*.5f});
	}
	const auto point = yard.Surface(position);
	const auto half = yard.resourceModels[index].half;
	// Project the local box onto the navigation axes for any facing.
	const auto c = std::abs(sim::cos(yaw)), s = std::abs(sim::sin(yaw));
	const Vec3 size{.83f*(half.x*c+half.z*s),half.y,.83f*(half.z*c+half.x*s)};
	auto& list = stock ? yard.resources : yard.decorations;
	list.push_back({index,point,yaw,stock,{point+Vec3{0,half.y,0},size},0,kind});
}

// Layout order defines stable, one-based hauling targets. Keep placement
// independent of the static GLB and upload each requested model only once.
void Yard::LoadResources(simplegl::Renderer3D& renderer, const AssetPaths& assets, Battlefield level)
{
	const auto path = assets.maps+battlefields[unsigned(level)].asset+".txt";
	std::ifstream layout(path);
	if (!layout) throw std::runtime_error("Missing resource layout " + path);
	std::string line;
	unsigned row = 0;
	while (std::getline(layout,line))
	{
		++row;
		std::istringstream entry(line);
		std::string name, type, extra;
		Vec3 position{};
		float yaw;
		int stock;
		if (!(entry>>name) || name.starts_with('#')) continue;
		if (!(entry>>position.x>>position.z>>yaw>>type>>stock) || entry>>extra ||
			(type=="prop" ? stock!=0 : (type!="plastik" && type!="energy") || stock<=0) ||
			!Contains(position) || !std::isfinite(yaw) ||
			name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_")!=std::string::npos)
			throw std::runtime_error("Invalid resource in " + path + " at line " + std::to_string(row));

		PlaceResource(*this,renderer,assets.models,name,position,yaw,stock,
			type=="energy" ? ResourceKind::Energy : ResourceKind::Plastik);
	}
	if (layout.bad()) throw std::runtime_error("Could not read resource layout " + path);
}
