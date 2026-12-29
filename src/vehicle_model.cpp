#include "vehicle.hpp"
#include "simulation.hpp"

#include <simplegl/gltf_scene.hpp>

#include <algorithm>
#include <numeric>
#include <stdexcept>

using simplegl::Vec3;
using Node = simplegl::GltfScene::Node;

static Vec3 Center(const Node& node)
{
	const auto& m = node.transform.values;
	return {m[12],m[13],m[14]};
}

// Equipment boxes are axis-aligned in the chassis frame.
static Vec3 HalfSize(const Node& node)
{
	const auto& m = node.transform.values;
	return {m[0],m[5],m[10]};
}

static Vec3 ForwardZ(Vec3 p)
{
	return {-p.x,p.y,-p.z};
}

// Import static attachments together. Skinned vehicles keep the animation
// in a separate root so wheel and cargo geometry is only decoded once.
struct Equipment
{
	simplegl::GltfScene scene;
	std::span<const Node> nodes;

	explicit Equipment(const char* path) :
		scene(simplegl::load_gltf_scene(path,{.load_normals=true,.load_textures=true,.root_node="equipment"})),
		nodes(scene.roots.front().children) {}

	const Node* Find(std::string_view name) const
	{
		for (const auto& node : nodes)
			if (node.name==name) return &node;
		return nullptr;
	}

	Vec3 Socket(std::string_view name) const
	{
		if (auto* node = Find(name)) return Center(*node);
		throw std::runtime_error("Missing vehicle socket "+std::string(name));
	}

	simplegl::MeshData& Mesh(std::string_view name)
	{
		if (auto* node = Find(name); node && node->mesh) return scene.meshes[*node->mesh].data;
		throw std::runtime_error("Missing vehicle part "+std::string(name));
	}
};

void TankModel::LoadRig(simplegl::Renderer3D& renderer, const char* path, VehicleKind kind)
{
	auto rig = simplegl::load_animated_gltf(path,true,"vehicle");
	const auto expected = kind==VehicleKind::Dumdum ? Palette{}.size() : bounds.size();
	const auto* action = kind==VehicleKind::Huey ? "default" :
		kind==VehicleKind::Tank || kind==VehicleKind::Halftrack ? "fire" : "move";
	if (rig.clips.size()!=1 || rig.joints.size()!=expected || rig.clips.front().name!=action)
		throw std::runtime_error(std::string("Unexpected vehicle rig in ")+path);
	motion = std::move(rig.clips.front());
	base = CreateTeamMesh(renderer,rig.mesh);
	// Keep the existing physical partitions. The extra robot joints belong
	// to its body, so swinging arms do not need individual Jolt objects.
	for (auto& box : bounds) box = {rig.mesh.bounds.max,rig.mesh.bounds.min};
	for (unsigned i=0;i<rig.mesh.vertices.size();++i)
	{
		const unsigned joint = rig.mesh.skin[i].joints[0];
		auto& [a,b] = bounds[joint<3 ? joint : 0];
		const auto p = rig.mesh.vertices[i].position;
		a = {std::min(p.x,a.x),std::min(p.y,a.y),std::min(p.z,a.z)};
		b = {std::max(p.x,b.x),std::max(p.y,b.y),std::max(p.z,b.z)};
	}
	for (const auto& box : bounds)
		if (box.min.x>box.max.x) throw std::runtime_error(std::string("Missing vehicle section in ")+path);
}

void TankModel::LoadWheels(simplegl::Renderer3D& renderer, simplegl::MeshData& gear)
{
	// Both axles share one draw and one set of materials. Classify
	// the four disconnected tyres once in the model's bind space.
	std::array<simplegl::Bounds3D,4> tires;
	for (auto& tire : tires) tire = {gear.bounds.max,gear.bounds.min};
	gear.skin.reserve(gear.vertices.size());
	for (auto& vertex : gear.vertices)
	{
		auto p = vertex.position;
		const auto joint = std::uint8_t((p.x>0 ? 1 : 0) + (p.z>0 ? 2 : 0));
		auto& [a,b] = tires[joint];
		a = {std::min(p.x,a.x),std::min(p.y,a.y),std::min(p.z,a.z)};
		b = {std::max(p.x,b.x),std::max(p.y,b.y),std::max(p.z,b.z)};
		gear.skin.push_back({{joint},{1}});
	}
	for (unsigned i=0;i<hub.size();++i)
		hub[i] = (tires[i].min+tires[i].max)*.5f;
	wheelRadius = (tires[0].max.y-tires[0].min.y)*.5f;
	wheels = CreateTeamMesh(renderer,gear);
}

TankModel::TankModel(simplegl::Renderer3D& renderer, const char* path, VehicleKind kind)
{
	if (kind!=VehicleKind::Plane) LoadRig(renderer,path,kind);
	Equipment equipment(path);
	if (kind==VehicleKind::Plane)
	{
		auto& body = equipment.Mesh("base");
		auto& blades = equipment.Mesh("turret");
		auto& tail = equipment.Mesh("cannon");
		bounds = {body.bounds,blades.bounds,tail.bounds};
		base = CreateTeamMesh(renderer,body,Paint::GreenCanvas);
		turret = CreateTeamMesh(renderer,blades,Paint::GreenCanvas);
		cannon = CreateTeamMesh(renderer,tail,Paint::GreenCanvas);
	}

	if (equipment.Find("tracks")) tracks = CreateTeamMesh(renderer,equipment.Mesh("tracks"));
	if (equipment.Find("wheels")) LoadWheels(renderer,equipment.Mesh("wheels"));
	if (equipment.Find("cargo")) load = renderer.create_mesh(equipment.Mesh("cargo"));
	if (wheels || tracks)
	{
		auto& [a,b] = bounds[0];
		const auto [p,q] = equipment.Mesh(wheels ? "wheels" : "tracks").bounds;
		a = {std::min(p.x,a.x),std::min(p.y,a.y),std::min(p.z,a.z)};
		b = {std::max(q.x,b.x),std::max(q.y,b.y),std::max(q.z,b.z)};
	}
	if (!fleet[unsigned(kind)].altitude)
		nitro = {equipment.Socket("Nitro.L"),equipment.Socket("Nitro.R")};
	if (kind==VehicleKind::Bulldozer) exhaust = equipment.Socket("Exhaust");
	if (kind==VehicleKind::Truck) intake = equipment.Socket("Intake");

	// A rotating gun may overhang a wall. Include fixed equipment such as
	// the bulldozer blade and the truck bed in the driving footprint.
	chassis = bounds[0];
	if (kind==VehicleKind::Bulldozer || kind==VehicleKind::Truck || kind==VehicleKind::Medic)
		for (const auto& part : bounds)
		{
			chassis.min.x = std::min(chassis.min.x,part.min.x);
			chassis.max.x = std::max(chassis.max.x,part.max.x);
			chassis.min.z = std::min(chassis.min.z,part.min.z);
			chassis.max.z = std::max(chassis.max.z,part.max.z);
		}
	auto hull = bounds[0];
	if (auto* top = equipment.Find("HullTop")) hull.max.y = Center(*top).y;
	if (auto* bottom = equipment.Find("HullBottom")) hull.min.y = Center(*bottom).y;
	half_extent = (hull.max-hull.min)*.5f;
	hull_center = (hull.min+hull.max)*.5f;
	// The rendered hull turns 180 degrees to face patrol forward.
	hull_center = ForwardZ(hull_center);
	for (const auto& node : equipment.nodes)
		if (node.name.starts_with("Body."))
			bodyParts.push_back({simplegl::translation(ForwardZ(Center(node))-hull_center),HalfSize(node)});

	// All sections now share the hull's bind space.
	const auto& ring = bounds[1];
	turret_pivot = {std::midpoint(ring.min.x, ring.max.x), ring.min.y, std::midpoint(ring.min.z, ring.max.z)};
	turret_half_extent = (ring.max - ring.min) * (scale * 0.5f);
	turret_center = {-turret_pivot.x * scale, turret_pivot.y * scale + turret_half_extent.y, -turret_pivot.z * scale};
	if (auto* rotor = equipment.Find("Rotor"))
	{
		turret_center = ForwardZ(Center(*rotor));
		turret_half_extent = HalfSize(*rotor);
	}
	const auto& barrel = bounds[2];
	cannon_pivot = {std::midpoint(barrel.min.x, barrel.max.x), std::midpoint(barrel.min.y, barrel.max.y),
		barrel.max.z};
	muzzle = {cannon_pivot.x, cannon_pivot.y, barrel.min.z};
	if (kind==VehicleKind::Huey)
	{
		// The two rig sections are rotors. Its actual gun hangs from the nose.
		auto& gun = equipment.Mesh("gun");
		chinGun = CreateTeamMesh(renderer,gun);
		turret_pivot = equipment.Socket("GunPivot");
		cannon_rest = simplegl::translation(turret_pivot);
		cannon_pivot = {};
		muzzle = {0,0,gun.bounds.min.z};
	}
}

float TankModel::TurnRadius() const
{
	// The pivot can be off-center. Use the farthest corner at any heading.
	return sim::hypot(std::max(-chassis.min.x,chassis.max.x),std::max(-chassis.min.z,chassis.max.z));
}
