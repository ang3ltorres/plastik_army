#include "map.hpp"

#include "armymen.hpp"
#include "object.hpp"
#include "vehicle.hpp"

#include <array>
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
	physics(terrain_data, {0.0f, -1.0f, 10.0f}),
	cube(renderer.create_mesh(make_unit_cube())),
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
	// The spawn building has a raised floor. The patrol areas are on the road outside.
	constexpr float building_floor_y = -1.50f;
	constexpr float road_y = -1.83332f;
	entities.reserve(9);
	entities.push_back(std::make_unique<Marksman>(cube, ArmyMen::Team::Ally,
		simplegl::Vec3{-2.5f, road_y, -13.5f}, PatrolArea{-4.0f, -1.5f, -19.0f, -12.0f}));
	entities.push_back(std::make_unique<Marksman>(cube, ArmyMen::Team::Enemy,
		simplegl::Vec3{2.5f, road_y, -17.0f}, PatrolArea{1.5f, 4.0f, -23.0f, -15.0f}));
	entities.push_back(std::make_unique<Marksman>(cube, ArmyMen::Team::Ally,
		simplegl::Vec3{-1.0f, road_y, -28.5f}, PatrolArea{-2.0f, 2.0f, -33.0f, -27.0f}));
	entities.push_back(std::make_unique<Tank>(tank,
		simplegl::Vec3{-5.5f, road_y, -22.0f}, PatrolArea{-7.5f, -4.5f, -30.0f, -21.0f}));
	entities.push_back(std::make_unique<Tank>(tank,
		simplegl::Vec3{5.5f, road_y, -26.5f}, PatrolArea{4.5f, 7.5f, -33.0f, -25.0f}));

	entities.push_back(std::make_unique<PetrolBarrel>(simplegl::Vec3{1.5f, building_floor_y, 4.0f},
		intact_barrel, destroyed_barrel));
	entities.push_back(std::make_unique<PetrolBarrel>(simplegl::Vec3{-4.5f, road_y, -12.0f},
		intact_barrel, destroyed_barrel));
	entities.push_back(std::make_unique<PetrolBarrel>(simplegl::Vec3{4.5f, road_y, -13.0f},
		intact_barrel, destroyed_barrel));
	auto wreck = std::make_unique<PetrolBarrel>(simplegl::Vec3{-1.3f, building_floor_y, 3.0f},
		intact_barrel, destroyed_barrel);
	wreck->Destroy();
	entities.push_back(std::move(wreck));
}

void Map::Draw(const DrawContext& context) const
{
	context.DrawMesh(terrain, {});
}
