#include "yard.hpp"
#include "ai.hpp"

#include <simplegl/gltf_scene.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

using simplegl::GltfScene;
using simplegl::Vec3;

struct Source
{
	std::string_view name;
	int hill, hose, range{};
};

static constexpr Source sources[]{
	{"watergun",600,900}, {"megarobo",600,1000}, {"walkietalkie",400,600}, {"dogbowl",800,0},
	{"battery",240,440}, {"watch",240,0}, {"watchdigital",240,0}, {"gnome",240,0}, {"lamp",0,600}, {"brick",0,0,420}
};

static GltfScene::Node& Layer(GltfScene& scene, std::string_view name)
{
	auto root = std::ranges::find(scene.roots,name,&GltfScene::Node::name);
	if (root==scene.roots.end()) throw std::runtime_error("Missing map layer " + std::string(name));
	return *root;
}

static simplegl::MeshData& Geometry(GltfScene& scene, std::string_view name)
{
	const auto& root = Layer(scene,name);
	if (!root.mesh || root.transform.values!=simplegl::Mat4{}.values)
		throw std::runtime_error("Expected world-space geometry for " + std::string(name));
	return scene.meshes.at(*root.mesh).data;
}

static simplegl::HeightField GroundField(const simplegl::MeshData& terrain)
{
	// Texture seams duplicate vertices. All copies at a grid point must agree.
	constexpr unsigned width = 125;
	auto origin = terrain.bounds.min;
	origin.y = 0;
	const float step = (terrain.bounds.max.x-origin.x)/(width-1);
	if (!(step>0) || terrain.bounds.max.z-origin.z!=step*(width-1))
		throw std::runtime_error("Expected a square terrain grid");
	std::vector<float> heights(width*width,std::numeric_limits<float>::quiet_NaN());
	for (const auto& vertex : terrain.vertices)
	{
		const auto p = vertex.position-origin;
		const float x = p.x/step, z = p.z/step;
		if (x<0 || x>=width || z<0 || z>=width || x!=std::floor(x) || z!=std::floor(z))
			throw std::runtime_error("Off-grid terrain vertex in map");
		auto& y = heights[unsigned(z)*width+unsigned(x)];
		if (std::isfinite(y) && y!=p.y) throw std::runtime_error("Conflicting terrain heights in map");
		y = p.y;
	}
	// HeightField rejects any missing samples left as NaN.
	return simplegl::HeightField(origin,width,width,step,std::move(heights));
}

static simplegl::Mesh3D UploadStatic(simplegl::Renderer3D& renderer, simplegl::MeshData& model)
{
	// Keep spatial culling on large material batches without reordering cutouts.
	constexpr std::size_t chunk = 256*3;
	std::vector<simplegl::MeshDrawRange> ranges;
	for (auto range : model.draw_ranges)
	{
		while (range.index_count>chunk)
		{
			auto part = range;
			part.index_count = chunk;
			ranges.push_back(part);
			range.first_index += chunk;
			range.index_count -= chunk;
		}
		ranges.push_back(range);
	}
	model.draw_ranges = std::move(ranges);
	return renderer.create_mesh(model);
}

Yard::Yard(simplegl::Renderer3D& renderer, GltfScene scene, Battlefield level) :
	extent(float(battlefields[unsigned(level)].extent)),
	field(GroundField(Geometry(scene,"Terrain"))),
	ground(UploadStatic(renderer,Geometry(scene,"Terrain"))),
	props(UploadStatic(renderer,Geometry(scene,"Scenery")))
{
	if (level==Battlefield::Hose) waterline = Layer(scene,"Waterline").transform.values[13];
	if (level!=Battlefield::Hill)
	{
		auto& spawns = Layer(scene,"Spawns").children;
		if (spawns.size()!=homes.size()) throw std::runtime_error("Expected four map starts");
		std::ranges::sort(spawns,{},&GltfScene::Node::name);
		for (unsigned i=0;i<homes.size();++i)
		{
			const auto& m = spawns[i].transform.values;
			homes[i] = Surface({m[12],0,m[14]});
		}
	}
	// Collision markers are unit boxes scaled to their half-extents.
	// Project all three axes so a rotated marker still yields a valid AABB.
	const auto& markers = Layer(scene,"Collision").children;
	scenery.reserve(markers.size());
	for (const auto& box : markers)
	{
		const auto& m = box.transform.values;
		const auto half = [&](unsigned i) { return std::abs(m[i])+std::abs(m[i+4])+std::abs(m[i+8]); };
		scenery.push_back({{m[12],m[13],m[14]},{half(0),half(1),half(2)}});
	}

	// IDs come from the numbered nodes. Many placements share one GPU mesh.
	static_assert(std::tuple_size_v<decltype(salvage)> == std::size(sources));
	auto& deposits = Layer(scene,"Deposits").children;
	std::ranges::sort(deposits,{},&GltfScene::Node::name);
	resources.reserve(deposits.size());
	for (const auto& node : deposits)
	{
		if (!node.mesh) throw std::runtime_error("Missing deposit mesh in map");
		const auto& mesh = scene.meshes.at(*node.mesh);
		const auto item = std::ranges::find(sources,mesh.name,&Source::name);
		if (item==std::end(sources)) throw std::runtime_error("Unknown deposit " + mesh.name);
		const auto model = unsigned(item-sources);
		if (!salvage[model]) salvage[model] = renderer.create_mesh(mesh.data);
		const auto& m = node.transform.values;
		const Vec3 point{m[12],field.height(m[12],m[14]),m[14]};
		// The converter stores yaw to five decimals. Keep the same
		// heading after the quaternion-to-matrix round trip.
		const float heading = std::round(std::atan2(-m[2],m[0])*1e5f)/1e5f;
		const auto bounds = mesh.data.bounds;
		auto size = (bounds.max-bounds.min)*.5f;
		if (std::abs(m[2])>.7f) std::swap(size.x,size.z);
		const Obstacle shape{point+Vec3{0,size.y,0},{size.x*.83f,size.y,size.z*.83f}};
		const int amounts[]{item->hill,item->hose,item->range};
		resources.push_back({model,point,heading,amounts[unsigned(level)],shape});
	}
}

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

void Yard::AddColliders(simplegl::PhysicsWorld& physics)
{
	for (auto& site : resources)
	{
		site.body = physics.add_kinematic_box(site.shape.center,site.shape.half);
		if (sources[site.model].name=="gnome") GnomeCollider(physics,site);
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
