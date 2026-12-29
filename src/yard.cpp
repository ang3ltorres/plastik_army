#include "yard.hpp"

#include <simplegl/gltf_scene.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>

using simplegl::GltfScene;
using simplegl::Vec3;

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

static simplegl::HeightField GroundField(const simplegl::MeshData& terrain, float step)
{
	// Texture seams duplicate vertices. All copies at a grid point must agree.
	auto origin = terrain.bounds.min;
	origin.y = 0;
	const float cells = (terrain.bounds.max.x-origin.x)/step;
	if (cells<2 || cells>1024 || std::floor(cells)!=cells || terrain.bounds.max.z-origin.z!=cells*step)
		throw std::runtime_error("Expected a square terrain grid");
	const unsigned width = unsigned(cells)+1;
	std::vector<float> heights(width*width,std::numeric_limits<float>::quiet_NaN());
	for (const auto& vertex : terrain.vertices)
	{
		const auto p = vertex.position-origin;
		const float x = p.x/step, z = p.z/step;
		if (x<0 || x>cells || z<0 || z>cells || x!=std::floor(x) || z!=std::floor(z))
			throw std::runtime_error("Off-grid terrain vertex in map");
		auto& y = heights[unsigned(z)*width+unsigned(x)];
		if (std::isfinite(y) && y!=p.y) throw std::runtime_error("Conflicting terrain heights in map");
		y = p.y;
	}
	// HeightField rejects any missing samples left as NaN.
	return simplegl::HeightField(origin,width,width,step,std::move(heights));
}

// Keep nearby triangles next to one another in the index buffer. Interleave
// four bits from each coordinate (Morton order on a 16 by 16 grid).
static unsigned TileBits(float coordinate)
{
	const auto cell = unsigned(std::clamp(coordinate,0.f,15.f));
	const auto pairs = (cell | (cell<<2)) & 0x33u;
	return (pairs | (pairs<<1)) & 0x55u;
}

static void ClusterStatic(simplegl::MeshData& model, simplegl::MeshDrawRange range,
	std::vector<simplegl::MeshDrawRange>& ranges)
{
	const auto low = model.bounds.min;
	const auto size = model.bounds.max-low;
	const float sx = size.x>0 ? 16.f/size.x : 0;
	const float sz = size.z>0 ? 16.f/size.z : 0;
	auto indices = std::span(model.indices).subspan(range.first_index,range.index_count);

	// Stable counting sort within one material. The temporary storage lasts
	// only until upload and leaves vertices, normals and the height field alone.
	std::array<std::size_t,256> offsets{};
	std::vector<std::uint8_t> tiles;
	tiles.reserve(indices.size()/3);
	for (std::size_t i=0;i<indices.size();i+=3)
	{
		const auto center = (model.vertices[indices[i]].position + model.vertices[indices[i+1]].position
			+ model.vertices[indices[i+2]].position)*(1.f/3);
		const auto tile = TileBits((center.x-low.x)*sx) | (TileBits((center.z-low.z)*sz)<<1);
		tiles.push_back(std::uint8_t(tile));
		offsets[tile] += 3;
	}
	std::exclusive_scan(offsets.begin(),offsets.end(),offsets.begin(),std::size_t{0});
	std::vector<std::uint32_t> sorted(indices.size());
	const auto* face = indices.data();
	for (auto tile : tiles)
	{
		std::copy_n(face,3,sorted.data()+offsets[tile]);
		offsets[tile] += 3;
		face += 3;
	}
	std::ranges::copy(sorted,indices.begin());

	// Each cursor now marks the end of a tile. Join small neighbors so
	// skipping offscreen tiles doesn't fragment a wide view into tiny draws.
	std::size_t first = 0;
	for (auto end : offsets)
	{
		if (end==first || (end<indices.size() && end-first<192*3)) continue;
		range.index_count = end-first;
		ranges.push_back(range);
		range.first_index += range.index_count;
		first = end;
	}
}

static simplegl::Mesh3D UploadStatic(simplegl::Renderer3D& renderer, simplegl::MeshData& model)
{
	constexpr std::size_t chunk = 256*3;
	std::vector<simplegl::MeshDrawRange> ranges;
	for (auto range : model.draw_ranges)
	{
		// Small materials already have good locality. Blended triangles
		// must retain the author's order regardless of mesh size.
		if (!range.alpha_blend && range.index_count>32*chunk)
		{
			ClusterStatic(model,range,ranges);
			continue;
		}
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
	rules(battlefields[unsigned(level)]), extent(float(rules.extent)),
	field(GroundField(Geometry(scene,"Terrain"),level==Battlefield::Range ? 8.f : 4.f)),
	ground(UploadStatic(renderer,Geometry(scene,"Terrain"))),
	props(UploadStatic(renderer,Geometry(scene,"Scenery")))
{
	const auto& terrain = Geometry(scene,"Terrain").bounds;
	const auto& sceneryBounds = Geometry(scene,"Scenery").bounds;
	lowest = std::min(terrain.min.y,sceneryBounds.min.y);
	highest = std::max(terrain.max.y,sceneryBounds.max.y);
	const auto water = std::ranges::find(scene.roots,"Waterline",&GltfScene::Node::name);
	if (water!=scene.roots.end()) waterline = water->transform.values[13];
	// Every exported home must agree with the lobby and height field.
	auto& spawns = Layer(scene,"Spawns").children;
	if (spawns.size()!=rules.padCount) throw std::runtime_error("Wrong map start count");
	std::ranges::sort(spawns,{},&GltfScene::Node::name);
	for (unsigned i=0;i<rules.padCount;++i)
	{
		const auto& m = spawns[i].transform.values;
		const auto pad = rules.pads[i];
		if (m[12]!=float(pad.x) || m[14]!=float(pad.z) || std::abs(m[13]-field.height(m[12],m[14]))>.01f)
			throw std::runtime_error("Map start disagrees with briefing or ground");
		homes[i] = Surface({m[12],0,m[14]});
		// Hill's original Front * -130 supplied negative zeros, which
		// affect atan2 during a replay on a principal axis.
		if (level==Battlefield::Hill)
		{
			if (!pad.x) homes[i].x = -0.f;
			if (!pad.z) homes[i].z = -0.f;
			homes[i].y = -0.f;
		}
	}
	// Collision markers are unit boxes scaled to their half-extents.
	// Project all three axes so a rotated marker still yields a valid AABB.
	const auto boxes = [](const auto& markers, std::vector<Obstacle>& result) {
		result.reserve(markers.size());
		for (const auto& box : markers)
		{
			const auto& m = box.transform.values;
			const auto half = [&](unsigned i) { return std::abs(m[i])+std::abs(m[i+4])+std::abs(m[i+8]); };
			result.push_back({{m[12],m[13],m[14]},{half(0),half(1),half(2)}});
		}
	};
	boxes(Layer(scene,"Collision").children,scenery);
	const auto raised = std::ranges::find(scene.roots,"Overhead",&GltfScene::Node::name);
	if (raised!=scene.roots.end()) boxes(raised->children,overhead);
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
		site.body = physics.add_kinematic_box(site.shape.center,site.shape.half);
	for (auto& site : decorations)
	{
		site.body = physics.add_kinematic_box(site.shape.center,site.shape.half);
		if (resourceModels[site.model].name=="gnome") GnomeCollider(physics,site);
	}
	for (auto& [p,r] : scenery)
	{
		// Extend the collision box into the ground even when a prop stands on a slope.
		const auto bottom = field.height(p.x,p.z)-.5f;
		r.y = std::max(.5f,(p.y+r.y-bottom)*.5f);
		p.y = bottom+r.y;
		(void)physics.add_kinematic_box(p,r);
	}
	for (const auto& box : overhead)
		(void)physics.add_kinematic_box(box.center,box.half);
	// Keep the old bounds on flat boards. Tall scenery above the playable
	// floor needn't enlarge the four Jolt proxies.
	float low = -15, high = 25;
	for (float x=-extent;x<=extent;x+=4)
		for (float sign : {-1.f,1.f})
			for (float y : {field.height(sign*float(rules.halfWidth),x),field.height(x,sign*extent)})
			{
				low = std::min(low,y-8);
				high = std::max(high,y+12);
			}
	const float height = (high+low)/2, half = (high-low)/2;
	for (float sign : {-1.f,1.f})
	{
		(void)physics.add_kinematic_box({sign*float(rules.halfWidth),height,0},{1,half,extent});
		(void)physics.add_kinematic_box({0,height,sign*extent},{extent,half,1});
	}
}

static bool ClipTerrain(simplegl::Rect& area, const DrawContext& context, float lowest, float highest)
{
	// Far outside sight even very broad material batches may
	// overlap the view. Reject the whole visible area if even an aircraft
	// or a high projectile over it would be off screen.
	if (area.width==0) return false;
	const float right = area.x+area.width, bottom = area.y+area.height;
	for (const auto& [n,offset] : context.bounds.planes)
	{
		if (n.y>0) continue;
		if (dot(n,{n.x>0 ? right : area.x,lowest,n.z>0 ? bottom : area.y})+offset < -1) return false;
	}
	// Keep hills between the eye and every visible surface for depth.
	// Above the tallest prop only the lower part of a ray can hit the map.
	const auto eye = context.eye;
	const float t = eye.y>highest ? (highest-lowest)/(eye.y-lowest) : 1.f;
	area.x = std::lerp(area.x,std::min(area.x,eye.x),t);
	area.y = std::lerp(area.y,std::min(area.y,eye.z),t);
	area.width = std::lerp(right,std::max(right,eye.x),t)-area.x;
	area.height = std::lerp(bottom,std::max(bottom,eye.z),t)-area.y;
	return true;
}

void Yard::Draw(const DrawContext& context) const
{
	const auto surface = [&](const simplegl::Mesh3D& mesh, const simplegl::Mat4& pose, bool cull,
		const simplegl::PlanarOverlay* overlay) {
		context.renderer.draw_lit(mesh,pose,context.view_projection,context.eye,context.light,{},cull,
			context.fog,{},0,{},overlay);
	};
	const auto terrain = [&](const simplegl::PlanarOverlay* overlay) {
		surface(ground,{},true,overlay);
		surface(props,{},false,overlay);
	};
	if (context.overlay && context.overlay->draw_bounds)
	{
		auto clipped = *context.overlay;
		if (ClipTerrain(*clipped.draw_bounds,context,lowest,highest)) terrain(&clipped);
	}
	else terrain(context.overlay);
	const auto draw = [&](const Resource& site) {
		if (context.Seen(site.shape.center))
			surface(resourceModels[site.model].mesh,simplegl::translation(site.point)*simplegl::rotation_y(site.heading),true,context.overlay);
	};
	for (const auto& site : resources) if (site.remaining) draw(site);
	for (const auto& site : decorations) draw(site);
}
