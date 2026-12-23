#include "map.hpp"

#include "armymen.hpp"
#include "vehicle.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

static simplegl::MeshData make_unit_cube()
{
	using simplegl::Vec3;
	constexpr std::array face_normals{
		Vec3{1, 0, 0}, Vec3{-1, 0, 0}, Vec3{0, 1, 0},
		Vec3{0, -1, 0}, Vec3{0, 0, 1}, Vec3{0, 0, -1}
	};
	simplegl::MeshData cube;
	cube.bounds = {{-0.5f, 0, -0.5f}, {0.5f, 1, 0.5f}};
	cube.vertices.reserve(24);
	cube.normals.reserve(24);
	cube.indices.reserve(36);
	for (const auto normal : face_normals)
	{
		// Use four vertices per face for flat normals and counterclockwise winding.
		const auto center = Vec3{0, 0.5f, 0} + normal * 0.5f;
		const Vec3 u = normal.y == 0 ? Vec3{0, 1, 0} : Vec3{0, 0, 1};
		const auto v = simplegl::cross(normal, u);
		const auto base = static_cast<std::uint32_t>(cube.vertices.size());
		for (const auto corner : std::array{center - (u + v) * 0.5f, center + (u - v) * 0.5f,
			center + (u + v) * 0.5f, center + (v - u) * 0.5f})
		{
			cube.vertices.push_back({corner});
			cube.normals.push_back(normal);
		}
		cube.indices.insert(cube.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
	}
	return cube;
}

Map::Map(simplegl::Renderer3D& renderer, const std::string& assets) :
	Map(renderer, assets, Desktop())
{
}

Map::Map(simplegl::Renderer3D& renderer, const std::string& assets, const simplegl::MeshData& terrain_data) :
	terrain(renderer.create_mesh(terrain_data)),
	physics(1536u, terrain_data),
	navigation(physics, {-160,0,-110},161,111,2.f),
	cube(renderer.create_mesh(make_unit_cube())),
	soldier(renderer, (assets + "sarge.glb").c_str()),
	tank(renderer, (assets + "tank.glb").c_str())
{
	paint = renderer.create_mesh(DeskPaint());
	ring = renderer.create_mesh(CaptureRing());
	auto& jeep = models[0].emplace(renderer,(assets+"jeep.glb").c_str());
	models[1].emplace(renderer,(assets+"huey.glb").c_str());
	models[2].emplace(renderer,(assets+"plane.glb").c_str());
	models[3].emplace(renderer,(assets+"bulldozer.glb").c_str());
	// The open windshield frame isn't a solid roof. End the hull box at
	// the seat back so depressed shots can pass over the hood.
	const float trim = (jeep.hull_center.y+jeep.half_extent.y-2.f)*.5f;
	jeep.hull_center.y -= trim;
	jeep.half_extent.y -= trim;
	const auto load = [&](Structure type, const char* file) {
		structures[unsigned(type)].Load(renderer,assets+file,type);
	};
	load(Structure::Generator,"generator.glb");
	load(Structure::Barracks,"barracks.glb");
	load(Structure::HQ,"hq.glb");
	load(Structure::Garage,"garage.glb");
	load(Structure::Airfield,"airfield.glb");
	auto& pad = structures[unsigned(Structure::Airfield)];
	constexpr simplegl::Color white{245,232,165};
	for (float x : {-1.4f,1.4f}) pad.blocks.push_back({{x,.82f,0},{.6f,.1f,4},white});
	pad.blocks.push_back({{0,.82f,0},{3,.1f,.6f},white});
	structures[unsigned(Structure::Depot)].blocks = {
		{{},{4,2,4},{}},{{0,2,0},{3,.3f,1},white},{{0,2,0},{1,.3f,3},white},
		{{0,0,-2.5f},{3,.4f,1},white}};
	Deploy();
}

void Map::Draw(const DrawContext& context) const
{
	context.DrawMesh(terrain, {});
	context.DrawMesh(paint, {});
	for (const auto& effect : remains) effect.Draw(*this,context);
}

void Map::UpdateCollisions()
{
	for (const auto& [vehicle, hull_body, turret_body] : tanks)
	{
		// Park both colliders away from play. Moving them across the map on
		// respawn would sweep through soldiers and launch riders.
		if (!vehicle->armor)
		{
			if (!vehicle->wrecked)
			{
				Wreck(*vehicle);
				vehicle->wrecked = true;
				physics.set_kinematic_pose(hull_body,{0,-500,0},0);
				physics.set_kinematic_pose(turret_body,{0,-510,0},0);
			}
			continue;
		}
		const auto& patrol = vehicle->patrol;
		const float c = std::cos(patrol.heading), s = std::sin(patrol.heading);
		const simplegl::Vec3 right{c, 0, -s}, forward{s, 0, c};
		const auto center = [&](simplegl::Vec3 offset) {
			return patrol.position + right * offset.x + forward * offset.z + simplegl::Vec3{0, offset.y, 0};
		};
		const auto hull = center(vehicle->parts.hull_center);
		if (vehicle->wrecked)
		{
			vehicle->wrecked = false;
			physics.set_kinematic_pose(hull_body,hull,patrol.heading);
			physics.set_kinematic_pose(turret_body,center(vehicle->parts.turret_center),patrol.heading+vehicle->turret_yaw);
		}
		physics.move_kinematic_box(hull_body, hull, patrol.heading);
		physics.move_kinematic_box(turret_body, center(vehicle->parts.turret_center),
			patrol.heading + vehicle->turret_yaw);
	}
}
