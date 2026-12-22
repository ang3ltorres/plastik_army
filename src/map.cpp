#include "map.hpp"

#include "armymen.hpp"
#include "object.hpp"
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
	Map(renderer, assets, simplegl::load_gltf((assets + "map_002.glb").c_str(),
		{.load_normals = true, .load_textures = true}))
{
}

Map::Map(simplegl::Renderer3D& renderer, const std::string& assets, const simplegl::MeshData& terrain_data) :
	terrain(renderer.create_mesh(terrain_data)),
	physics(terrain_data),
	navigation(physics, {-378,-1.83332f,-510}, 229, 229, 3.0f),
	cube(renderer.create_mesh(make_unit_cube())),
	soldier(renderer, (assets + "sarge.glb").c_str()),
	tank(renderer, (assets + "tank.glb").c_str()),
	// The two scene roots in this GLB are the intact barrel and its wreck.
	intact_barrel(renderer.create_mesh(simplegl::load_gltf((assets + "petrol_barrel.glb").c_str(),
		{.load_normals = true, .load_textures = true, .root_node = "0"}))),
	destroyed_barrel(renderer.create_mesh(simplegl::load_gltf((assets + "petrol_barrel.glb").c_str(),
		{.load_normals = true, .load_textures = true, .root_node = "1"})))
{
	Populate();
}

void Map::Populate()
{
	constexpr float building_floor_y = -1.50f;
	constexpr float road_y = -1.83332f;
	// Barracks, western plain, southern perimeter and eastern lowlands.
	struct Sector { float x, z; std::array<float,2> lanes; float start, end; };
	constexpr std::array sectors{
		Sector{0,-21, {-8,4}, -42,-118},
		Sector{-288,-102, {-312,-264}, -102,-186},
		Sector{-210,-390, {-231,-176}, -390,-312},
		Sector{210,-192, {235,255}, -192,-291}
	};
	const auto ground = [&](float x, float z) {
		const float y = 6 - 14*physics.cast_ray({x,6,z},{0,-14,0}).value();
		return simplegl::Vec3{x,y,z};
	};
	entities.reserve(40);
	for (std::size_t i = 0; i < flags.size(); ++i)
	{
		const auto team = static_cast<Team>(i);
		const auto& sector = sectors[i];
		const auto base = ground(sector.x,sector.z);
		auto flag = std::make_unique<Flag>(team, base, cube);
		flags[i] = flag.get();
		entities.push_back(std::move(flag));

		const auto recruit = [&](simplegl::Vec3 spawn) {
			auto unit = std::make_unique<Marksman>(physics, soldier, team, spawn);
			unit->brain.decision_time = float(units.size() % 6) / 60.f;
			units.push_back(unit.get());
			entities.push_back(std::move(unit));
			return units.back();
		};
		for (int j = 0; j < 4; ++j)
		{
			auto* runner = recruit(base + simplegl::Vec3{float(j)*3.f-4.5f,0,3.f});
			runner->objective = int(i) ^ (1 + j % 3);
		}
		// Separate lanes leave room for the hull to turn at either end.
		for (float x : sector.lanes)
		{
			const auto start = ground(x,sector.start);
			auto vehicle = std::make_unique<Tank>(tank, start, ground(x,sector.end));
			vehicle->team = team;
			auto* driver = recruit(start + simplegl::Vec3{x < sector.x ? -4.5f : 4.5f,0,0});
			driver->assignment = vehicle.get();
			entities.push_back(std::move(vehicle));
		}
	}

	entities.push_back(std::make_unique<PetrolBarrel>(simplegl::Vec3{1.5f, building_floor_y, 4.0f},
		intact_barrel, destroyed_barrel, cube));
	entities.push_back(std::make_unique<PetrolBarrel>(simplegl::Vec3{-4.5f, road_y, -12.0f},
		intact_barrel, destroyed_barrel, cube));
	entities.push_back(std::make_unique<PetrolBarrel>(simplegl::Vec3{4.5f, road_y, -13.0f},
		intact_barrel, destroyed_barrel, cube));
	auto wreck = std::make_unique<PetrolBarrel>(simplegl::Vec3{-1.3f, building_floor_y, 3.0f},
		intact_barrel, destroyed_barrel, cube);
	wreck->Destroy();
	entities.push_back(std::move(wreck));

	for (const auto& entity : entities)
	{
		if (auto* vehicle = dynamic_cast<Tank*>(entity.get()))
		{
			const auto origin = vehicle->patrol.position;
			const auto hull = physics.add_kinematic_box(origin + tank.hull_center, tank.half_extent);
			const auto turret = physics.add_kinematic_box(origin + tank.turret_center, tank.turret_half_extent);
			physics.set_kinematic_pose(turret, origin + tank.turret_center, Tank::TurretYaw(vehicle->sweep_phase));
			tanks.push_back({vehicle, hull, turret});
		}
		if (auto* barrel = dynamic_cast<PetrolBarrel*>(entity.get()); barrel && barrel->phase == 0)
		{
			const auto center = barrel->position + simplegl::Vec3{0.05f, 0.6f, 0};
			barrels.push_back({barrel, physics.add_kinematic_box(center, {0.35f, 0.6f, 0.4f}, false)});
		}
	}
}

void Map::Draw(const DrawContext& context) const
{
	context.DrawMesh(terrain, {});
}

void Map::UpdateCollisions(bool simulate_world)
{
	for (const auto& [vehicle, hull_body, turret_body] : tanks)
	{
		const auto& patrol = vehicle->patrol;
		const float c = std::cos(patrol.heading), s = std::sin(patrol.heading);
		const simplegl::Vec3 right{c, 0, -s}, forward{s, 0, c};
		const auto center = [&](simplegl::Vec3 offset) {
			return patrol.position + right * offset.x + forward * offset.z + simplegl::Vec3{0, offset.y, 0};
		};
		const auto hull = center(tank.hull_center);
		physics.move_kinematic_box(hull_body, hull, patrol.heading);
		physics.move_kinematic_box(turret_body, center(tank.turret_center),
			patrol.heading + Tank::TurretYaw(vehicle->sweep_phase));
		if (!simulate_world) continue;

		// Only the host resolves vehicle impacts against explosive props.
		for (const auto& barrel : barrels)
		{
			const auto offset = barrel.actor->position + simplegl::Vec3{0.05f, 0.6f, 0} - hull;
			if (std::abs(offset.y) < tank.half_extent.y + 0.6f &&
				std::abs(simplegl::dot(offset, right)) < tank.half_extent.x + 0.38f &&
				std::abs(simplegl::dot(offset, forward)) < tank.half_extent.z + 0.38f)
				barrel.actor->Explode();
		}
	}

	// A shot, vehicle impact or LAN snapshot can turn a barrel into a wreck.
	std::erase_if(barrels, [&](const BarrelBody& barrel) {
		if (barrel.actor->phase == 0) return false;
		physics.remove_kinematic_box(barrel.body);
		return true;
	});
}
