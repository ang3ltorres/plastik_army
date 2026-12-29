#include "map.hpp"

#include <simplegl/gltf_scene.hpp>

#include "armymen.hpp"
#include "vehicle.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <random>
#include <numeric>
#include <numbers>
#include <stdexcept>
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

// Shuffle once, then swap each reserved pad into its army's slot. Every
// map uses the same pad indices for the preview, AI, saves and simulation.
void Map::ChooseStarts(unsigned seed, const MatchSetup& setup)
{
	std::mt19937 random(seed);
	starts.resize(yard.rules.padCount);
	std::iota(starts.begin(),starts.end(),0u);
	std::shuffle(starts.begin(),starts.end(),random);
	for (unsigned i=0;i<starts.size();++i)
		if (setup.starts[i]!=MatchSetup::random)
			std::swap(starts[i],*std::ranges::find(starts,setup.starts[i]));
}

Map::Map(simplegl::Renderer3D& renderer, const AssetPaths& assets, Battlefield level, unsigned seed, const MatchSetup& setup) :
	ordnance(renderer,assets.models),
	yard(renderer, simplegl::load_gltf_scene((assets.maps+battlefields[unsigned(level)].asset+".glb").c_str(),
		{.load_normals=true,.load_textures=true}),level),
	// Allow simultaneous ten-part ragdolls for all armies plus buildings.
	physics(yard.rules.padCount>4 ? 16384u : 8192u, yard.field.mesh()),
	navigation(yard.field, {-yard.extent,0,-yard.extent},int(yard.extent)+1,int(yard.extent)+1,2.f),
	cube(renderer.create_mesh(make_unit_cube())),
	soldier(renderer,assets.models),
	tank(renderer, (assets.models + "tank.glb").c_str(),VehicleKind::Tank)
{
	if (!setup.Valid(yard.rules.padCount)) throw std::runtime_error("Invalid map setup");
	SetUniforms(setup.colors);
	ChooseStarts(seed,setup);
	if (yard.rules.halfWidth<yard.rules.extent)
		for (int i=0;i<navigation.width*navigation.height;++i)
			if (!yard.Contains(navigation.Position(i),1)) navigation.blocked[unsigned(i)] = 1;
	yard.LoadResources(renderer,assets,level);
	yard.AddColliders(physics);
	for (unsigned i=0;i<blobs.size();++i)
	{
		auto data = simplegl::load_gltf((assets.models+"salvage.glb").c_str(),
			{.load_normals=true,.load_textures=true,.root_node="blob"+std::to_string(i+2)});
		blobs[i] = CreateTeamMesh(renderer,data);
	}
	ring = renderer.create_mesh(RangeRing());
	puddle = renderer.create_mesh(Puddle());
	for (unsigned i=0;i<mineModels.size();++i)
	{
		auto trap = simplegl::load_gltf((assets.models+traps[i].asset+".glb").c_str(),{.load_normals=true,.load_textures=true});
		mineModels[i] = CreateTeamMesh(renderer,trap);
	}
	LoadSupport(renderer,assets.models);
	LoadKits(renderer);
	auto& jeep = models[0].emplace(renderer,(assets.models+"jeep.glb").c_str(),VehicleKind::Jeep);
	const auto helicopter = assets.models+"huey.glb";
	auto& huey = models[1].emplace(renderer,helicopter.c_str(),VehicleKind::Huey);
	auto gun = simplegl::load_gltf(helicopter.c_str(),{.load_normals=true,.load_textures=true,.root_node="gun"});
	huey.chinGun = CreateTeamMesh(renderer,gun);
	// The original turret and cannon nodes are the two rotors. Keep
	// their bounds for collision and use the nose socket for aiming.
	huey.turret_pivot = {0,.46f,-2.94f};
	huey.cannon_rest = simplegl::translation(huey.turret_pivot);
	huey.cannon_pivot = {};
	huey.muzzle = {0,0,gun.bounds.min.z};
	auto& plane = models[2].emplace(renderer,(assets.models+"plane.glb").c_str(),VehicleKind::Plane);
	// The blade pointing along +X gives the full swept radius. A static
	// bounding box around the three blades would be offset from the hub.
	plane.turret_center.x = 0;
	plane.turret_half_extent.x = plane.turret_half_extent.y = plane.bounds[1].max.x;
	models[3].emplace(renderer,(assets.models+"bulldozer.glb").c_str(),VehicleKind::Bulldozer);
	models[4].emplace(renderer,(assets.models+"dumptruck.glb").c_str(),VehicleKind::Truck);
	models[5].emplace(renderer,(assets.models+"medic.glb").c_str(),VehicleKind::Medic);
	models[6].emplace(renderer,(assets.models+"halftrack.glb").c_str(),VehicleKind::Halftrack);
	auto& robot = models[7].emplace(renderer,(assets.models+"dumdum.glb").c_str(),VehicleKind::Dumdum);
	for (auto kind : groundVehicles)
	{
		const auto& model = kind==VehicleKind::Tank ? tank : *models[unsigned(kind)-1];
		turningRadius[unsigned(kind)] = model.TurnRadius();
		halfWidth[unsigned(kind)] = std::max(-model.chassis.min.x,model.chassis.max.x);
	}
	// Its hull begins at the hips. Include the boots in the collision volume.
	const float leg = robot.bounds[0].min.y*.5f;
	robot.hull_center.y -= leg;
	robot.half_extent.y += leg;
	// The open windshield frame isn't a solid roof. End the hull box at
	// the seat back so depressed shots can pass over the hood.
	const float trim = (jeep.hull_center.y+jeep.half_extent.y-2.f)*.5f;
	jeep.hull_center.y -= trim;
	jeep.half_extent.y -= trim;
	const auto load = [&](Structure type, const char* file) {
		structures[unsigned(type)].Load(renderer,assets.models+file,type);
	};
	load(Structure::Clinic,"clinic.glb");
	load(Structure::AmmoTent,"ammo_tent.glb");
	LoadWalls(renderer,assets.models+"wall.glb");
	LoadDoor(renderer,assets.models+"door.glb");
	load(Structure::Tower,"guard_tower.glb");
	load(Structure::Radar,"radar.glb");
	load(Structure::WirePost,"wirepost.glb");
	wire = renderer.create_mesh(simplegl::load_gltf((assets.models+"wire.glb").c_str(),
		{.load_normals=true,.load_textures=true}));
	load(Structure::Pillbox,"pillbox.glb");
	load(Structure::Turret,"turret.glb");
	load(Structure::Depot,"generator.glb");
	load(Structure::Barracks,"barracks.glb");
	load(Structure::HQ,"hq.glb");
	upgradedHQ[0].Load(renderer,assets.models+"hq2.glb",Structure::HQ);
	upgradedHQ[1].Load(renderer,assets.models+"hq3.glb",Structure::HQ);
	for (int tier=1;tier<=3;++tier)
	{
		const auto& hq = Model(Structure::HQ,tier);
		if (hq.Joints()!=(tier==1 ? 9u : tier==2 ? 12u : 14u) || hq.islands!=(tier==3 ? 7u : 5u))
			throw std::runtime_error("Rebuild HQ models for all three technology levels");
	}
	load(Structure::Garage,"garage.glb");
	load(Structure::Airfield,"airfield.glb");
	for (auto type : {Structure::Barracks,Structure::Garage})
	{
		auto attachment = simplegl::load_gltf((assets.models+"upgrades.glb").c_str(),
			{.load_normals=true,.load_textures=true,.root_node=type==Structure::Garage ? "garage" : "barracks"});
		auto& model = structures[unsigned(type)];
		model.upgradeBounds = attachment.bounds;
		model.upgrade = CreateTeamMesh(renderer,attachment);
	}
	Deploy();
}

void Map::Draw(DrawContext context)
{
	yard.Draw(context);
	context.groups = &salvageGroups;
	DrawDeposits(context);
	for (const auto& effect : remains) effect.Draw(*this,context);
	context.Flush();
}

void Map::UpdateCollisions()
{
	bool casualties = false;
	for (const auto& [vehicle, hull_body, turret_body] : tanks)
	{
		if (!vehicle->armor)
		{
			Wreck(*vehicle);
			vehicle->retired = casualties = true;
			physics.remove_kinematic_box(hull_body);
			physics.remove_kinematic_box(turret_body);
			continue;
		}
		if (vehicle->mount || vehicle->slope!=simplegl::Vec3{})
		{
			// The boxes use forward +Z, the render mesh faces -Z.
			const auto frame = vehicle->Hull(1)*simplegl::rotation_y(std::numbers::pi_v<float>);
			physics.move_kinematic_box(hull_body,frame*simplegl::translation(vehicle->parts.hull_center));
			const auto gun = frame*simplegl::translation(vehicle->parts.turret_center);
			physics.move_kinematic_box(turret_body,vehicle->Airborne() ? gun : gun*simplegl::rotation_y(vehicle->turret_yaw));
			continue;
		}
		const auto& patrol = vehicle->patrol;
		const float c = std::cos(patrol.heading), s = std::sin(patrol.heading);
		const simplegl::Vec3 right{c, 0, -s}, forward{s, 0, c};
		const auto center = [&](simplegl::Vec3 offset) {
			return patrol.position + right * offset.x + forward * offset.z + simplegl::Vec3{0, offset.y, 0};
		};
		const auto hull = center(vehicle->parts.hull_center);
		physics.move_kinematic_box(hull_body, hull, patrol.heading);
		physics.move_kinematic_box(turret_body, center(vehicle->parts.turret_center),
			patrol.heading + (vehicle->Airborne() ? 0.f : vehicle->turret_yaw));
	}
	// Mission::Tick has released the crew. Wrecks reference the shared model
	// and own their physics, so the vehicle no longer needs a simulation slot.
	if (casualties)
	{
		std::erase_if(tanks,[](const auto& body) { return body.actor->retired; });
		std::erase_if(entities,[](const auto& entity) { return entity->retired; });
	}
}
