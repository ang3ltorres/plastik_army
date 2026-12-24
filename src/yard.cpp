#include "yard.hpp"
#include "ai.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string_view>

using simplegl::Vec3;

struct Source
{
	const char* name;
	int stock;
};

static constexpr Source sources[]{
	{"watergun",600}, {"megarobo",600}, {"walkietalkie",400}, {"dogbowl",800},
	{"battery",240}, {"watch",240}, {"watchdigital",240}, {"gnome",240}
};

static simplegl::HeightField ReadYard(Yard& yard, const std::string& directory)
{
	std::ifstream file(directory+"hill.yard");
	std::string name;
	unsigned columns{}, rows{};
	float x{}, z{}, step{};
	file >> name >> columns >> rows >> x >> z >> step;
	if (!file || name!="YARD2" || columns!=125 || rows!=125 || step!=4)
		throw std::runtime_error("Missing or incompatible hill.yard. Run tools/yard.py.");
	std::vector<float> samples(columns*rows);
	for (auto& h : samples) file >> h;
	simplegl::HeightField field({x,0,z},columns,rows,step,std::move(samples));
	unsigned count{};
	file >> count;
	if (!file || count>1024) throw std::runtime_error("Invalid yard scenery");
	yard.scenery.resize(count);
	for (auto& [p,r] : yard.scenery) file >> p.x >> p.y >> p.z >> r.x >> r.y >> r.z;
	file >> count;
	if (!file || count>1024) throw std::runtime_error("Invalid yard resources");
	for (unsigned i=0;i<count;++i)
	{
		float heading{};
		file >> name >> x >> z >> heading;
		auto item = std::ranges::find(sources,name,&Source::name);
		if (!file || item==std::end(sources)) throw std::runtime_error("Invalid yard resource");
		yard.resources.push_back({unsigned(item-sources),{x,field.height(x,z),z},heading,item->stock,{}});
	}
	return field;
}

Yard::Yard(const std::string& directory) : field(ReadYard(*this,directory)) {}

// The gnome's overhanging arms and tapered hat leave a lot of air in a
// single box. Keep the pieces in mesh space so all four facings share one
// collider description and collecting the last unit removes the whole body.
static void GnomeCollider(simplegl::PhysicsWorld& physics, const Resource& site)
{
	using simplegl::translation;
	const simplegl::ColliderBox parts[]{
		{translation({.1f,.75f,-.55f}),{3.55f,1.f,2.45f}},
		{translation({.1f,.75f,2.55f}),{1.8f,.85f,1.15f}},
		{translation({.1f,2.85f,.85f}),{2.1f,1.25f,1.55f}},
		{translation({.1f,6.1f,.25f}),{4.15f,2.f,2.1f}},
		{translation({.1f,9.55f,.4f}),{3.25f,1.5f,2.f}},
		{translation({.1f,12.1f,.7f}),{1.85f,1.1f,1.65f}},
		{translation({.1f,13.95f,1.f}),{1.1f,.8f,1.2f}},
		{translation({.1f,15.2f,1.1f}),{.5f,.6f,.65f}}
	};
	physics.set_kinematic_boxes(site.body,parts);
	physics.set_kinematic_pose(site.body,site.point,site.heading);
}

void Yard::Load(simplegl::Renderer3D& renderer, simplegl::PhysicsWorld& physics, const std::string& directory)
{
	const auto mesh = [&](const char* name) {
		auto model = simplegl::load_gltf((directory+"hill_"+name+".glb").c_str(),
			{.load_normals=true,.load_textures=true});
		// A single grass material spans most of the yard. Give nearby
		// triangles their own culling bounds without reordering cutouts.
		constexpr std::size_t chunk = 256*3;
		std::vector<simplegl::MeshDrawRange> ranges;
		for (auto range : model.draw_ranges)
		{
			while (range.index_count>chunk)
			{
				ranges.push_back({range.first_index,chunk,range.texture,range.alpha_cutoff});
				range.first_index += chunk;
				range.index_count -= chunk;
			}
			ranges.push_back(range);
		}
		model.draw_ranges = std::move(ranges);
		return renderer.create_mesh(model);
	};
	ground = mesh("ground");
	props = mesh("scenery");
	static_assert(std::tuple_size_v<decltype(salvage)> == std::size(sources));
	std::array<simplegl::Bounds3D,std::size(sources)> extents;
	for (unsigned i=0;i<salvage.size();++i)
	{
		auto model = simplegl::load_gltf((directory+"hill_salvage.glb").c_str(),
			{.load_normals=true,.load_textures=true,.root_node=sources[i].name});
		extents[i] = model.bounds;
		salvage[i] = renderer.create_mesh(model);
	}
	for (auto& site : resources)
	{
		const auto bounds = extents[site.model];
		auto size = (bounds.max-bounds.min)*.5f;
		if (std::abs(std::sin(site.heading))>.7f) std::swap(size.x,size.z);
		site.shape = {site.point+Vec3{0,size.y,0},{size.x*.83f,size.y,size.z*.83f}};
		site.body = physics.add_kinematic_box(site.shape.center,site.shape.half);
		if (std::string_view(sources[site.model].name)=="gnome") GnomeCollider(physics,site);
	}
	for (auto& [p,r] : scenery)
	{
		// Extend the collision box into the ground even when a prop stands on a slope.
		const auto bottom = field.height(p.x,p.z)-.5f;
		r.y = std::max(.5f,(p.y+r.y-bottom)*.5f);
		p.y = bottom+r.y;
		(void)physics.add_kinematic_box(p,r);
	}
	for (float end : {-extent,extent})
	{
		(void)physics.add_kinematic_box({end,5,0},{1,20,extent});
		(void)physics.add_kinematic_box({0,5,end},{extent,20,1});
	}
}

void Yard::Block(NavigationGrid& grid, float margin) const
{
	for (auto& site : resources)
		if (site.remaining) grid.Block(site.shape.center,site.shape.half,margin);
}

void Yard::Draw(const DrawContext& context) const
{
	context.DrawMesh(ground,{});
	context.DrawMesh(props,{}, {},false);
	for (const auto& site : resources)
		if (site.remaining) context.DrawMesh(salvage[site.model],
			simplegl::translation(site.point)*simplegl::rotation_y(site.heading));
}
