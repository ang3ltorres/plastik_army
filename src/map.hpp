#pragma once

#include "armymen.hpp"
#include "vehicle.hpp"
#include "world.hpp"

#include <simplegl/physics.hpp>

#include <memory>
#include <span>
#include <string>
#include <vector>

class PetrolBarrel;

class Map
{
public:
	Map(simplegl::Renderer3D& renderer, const std::string& asset_directory);

	[[nodiscard]] simplegl::PhysicsWorld& Physics() noexcept { return physics; }
	[[nodiscard]] std::span<const std::unique_ptr<WorldEntity>> Entities() const noexcept { return entities; }
	void Draw(const DrawContext& context) const;

	Map(simplegl::Renderer3D& renderer, const std::string& asset_directory, const simplegl::MeshData& terrain_data);
	void Populate();
	void UpdateCollisions(bool simulate_world);

	simplegl::Mesh3D terrain;
	simplegl::PhysicsWorld physics;

	// Entities borrow these meshes. Declare their owning container last so it is destroyed first.
	simplegl::Mesh3D cube;
	SoldierModel soldier;
	TankModel tank;
	simplegl::Mesh3D intact_barrel;
	simplegl::Mesh3D destroyed_barrel;
	std::vector<std::unique_ptr<WorldEntity>> entities;

	// Non-owning views into entities, grouped once when the map is populated.
	struct TankBody { Tank* actor; std::size_t hull, turret; };
	struct BarrelBody { PetrolBarrel* actor; std::size_t body; };
	std::vector<TankBody> tanks;
	std::vector<BarrelBody> barrels;
};
