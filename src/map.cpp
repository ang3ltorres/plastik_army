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

Map::Map(simplegl::Renderer3D& renderer, const std::string& assets, const BaseTeams& teams, bool desktop) :
	Map(renderer, assets, desktop ? Desktop() : simplegl::load_gltf((assets + "map_002.glb").c_str(),
		{.load_normals = true, .load_textures = true}), desktop)
{
	if (!desktop) AssignTeams(teams);
}

Map::Map(simplegl::Renderer3D& renderer, const std::string& assets, const simplegl::MeshData& terrain_data, bool desktop) :
	terrain(renderer.create_mesh(terrain_data)),
	// LAN can respawn every three seconds, so up to four generations of
	// ten-part ragdolls can overlap during their ten active seconds.
	physics(1536u, terrain_data),
	navigation(physics, desktop ? simplegl::Vec3{-160,0,-110} : simplegl::Vec3{-378,-1.83332f,-510},
		desktop ? 161 : 229, desktop ? 111 : 229, desktop ? 2.f : 3.f),
	cube(renderer.create_mesh(make_unit_cube())),
	soldier(renderer, (assets + "sarge.glb").c_str()),
	tank(renderer, (assets + "tank.glb").c_str()),
	// The two scene roots in this GLB are the intact barrel and its wreck.
	intact_barrel(renderer.create_mesh(simplegl::load_gltf((assets + "petrol_barrel.glb").c_str(),
		{.load_normals = true, .load_textures = true, .root_node = "0"}))),
	destroyed_barrel(renderer.create_mesh(simplegl::load_gltf((assets + "petrol_barrel.glb").c_str(),
		{.load_normals = true, .load_textures = true, .root_node = "1"})))
{
	if (desktop)
	{
		paint = renderer.create_mesh(DeskPaint());
		ring = renderer.create_mesh(CaptureRing());
		models[0].emplace(renderer,(assets+"jeep.glb").c_str());
		models[1].emplace(renderer,(assets+"huey.glb").c_str());
		models[2].emplace(renderer,(assets+"plane.glb").c_str());
		models[3].emplace(renderer,(assets+"bulldozer.glb").c_str());
		structures[unsigned(Structure::Barracks)].Load(renderer,assets+"barracks.glb");
		structures[unsigned(Structure::HQ)].Load(renderer,assets+"hq.glb");
		structures[unsigned(Structure::Garage)].Load(renderer,assets+"garage.glb");
		auto& pad = structures[unsigned(Structure::Airfield)];
		pad.Load(renderer,assets+"airfield.glb");
		constexpr simplegl::Color white{245,232,165};
		for (float x : {-1.4f,1.4f}) pad.blocks.push_back({{x,.82f,0},{.6f,.1f,4},white});
		pad.blocks.push_back({{0,.82f,0},{3,.1f,.6f},white});
		auto& plant = structures[unsigned(Structure::Generator)].blocks;
		plant.push_back({{},{4,2,4},{}});
		for (float h : {2.f,3.f,4.f}) plant.push_back({{0,h,0},{2,.66f,2},{255,197,80}});
		plant.push_back({{0,5,0},{4,.35f,.7f},{17,30,38},true});
		structures[unsigned(Structure::Depot)].blocks = {
			{{},{4,2,4},{}},{{0,2,0},{3,.3f,1},white},{{0,2,0},{1,.3f,3},white}};
		Deploy();
	}
	else Populate();
}

void Map::AssignTeams(const BaseTeams& teams)
{
	// Keep entities in sector order for LAN snapshots. Only ownership changes.
	BaseTeams owner;
	for (std::size_t i = 0; i < teams.size(); ++i)
		owner[static_cast<std::size_t>(base_teams[i])] = teams[i];
	const auto previous = flags;
	for (std::size_t i = 0; i < previous.size(); ++i)
	{
		previous[i]->team = owner[i];
		flags[static_cast<std::size_t>(owner[i])] = previous[i];
	}
	for (auto* unit : units)
	{
		unit->team = owner[static_cast<std::size_t>(unit->team)];
		unit->objective = int(owner[static_cast<std::size_t>(unit->objective)]);
	}
	for (auto& tank_body : tanks)
		tank_body.actor->team = owner[static_cast<std::size_t>(tank_body.actor->team)];
	base_teams = teams;
}

simplegl::Vec3 Map::PlayerSpawn(std::size_t slot) const
{
	const auto base = flags[static_cast<std::size_t>(PlayerTeam(slot))]->home;
	return base + simplegl::Vec3{slot % 2 == 0 ? -1.f : 1.f, 0.1f, 6.f};
}

void Map::Populate()
{
	constexpr float building_floor_y = -1.50f;
	constexpr float road_y = -1.83332f;
	// North to south, inside the perimeter. Each tank needs room to turn at both ends.
	struct Lane { float x, start, end; };
	struct Sector { float x, z; std::array<Lane,2> lanes; };
	constexpr std::array sectors{
		Sector{-72,-330, {Lane{-65,-318,-245}, Lane{-76,-294,-243}}},
		Sector{ 42,-258, {Lane{ 30,-248,-273}, Lane{ 53,-248,-270}}},
		Sector{ 30,-129, {Lane{ 21,-143,-129}, Lane{ 30,-108, -89}}},
		Sector{-75,   6, {Lane{-70, -18, -36}, Lane{-41,   6,  -4}}}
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
			// Two columns fit the narrow southern alley. Players use the third row.
			auto* runner = recruit(base + simplegl::Vec3{j % 2 == 0 ? -1.f : 1.f, 0, j < 2 ? 2.f : 4.f});
			runner->objective = int(i) ^ (1 + j % 3);
		}
		for (const auto& [x, from, to] : sector.lanes)
		{
			const auto start = ground(x,from);
			auto vehicle = std::make_unique<Tank>(tank, start, ground(x,to));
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
			physics.set_kinematic_pose(turret, origin + tank.turret_center, vehicle->turret_yaw);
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
	if (paint) context.DrawMesh(paint, {});
	for (const auto& effect : remains) effect.Draw(*this,context);
}

void Map::UpdateCollisions(bool simulate_world)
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
		if (!simulate_world) continue;

		// Only the host resolves vehicle impacts against explosive props.
		for (const auto& barrel : barrels)
		{
			const auto offset = barrel.actor->position + simplegl::Vec3{0.05f, 0.6f, 0} - hull;
			if (std::abs(offset.y) < vehicle->parts.half_extent.y + 0.6f &&
				std::abs(simplegl::dot(offset, right)) < vehicle->parts.half_extent.x + 0.38f &&
				std::abs(simplegl::dot(offset, forward)) < vehicle->parts.half_extent.z + 0.38f)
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
