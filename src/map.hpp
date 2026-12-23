#pragma once

#include "armymen.hpp"
#include "remains.hpp"
#include "vehicle.hpp"
#include "world.hpp"

#include <simplegl/physics.hpp>

#include <memory>
#include <span>
#include <string>
#include <vector>

simplegl::MeshData Desktop();
simplegl::MeshData DeskPaint();
simplegl::MeshData CaptureRing();

struct Flag
{
	Team team{};
	simplegl::Vec3 home{}, position{};
	std::optional<std::size_t> carrier;
};

class Map
{
public:
	Map(simplegl::Renderer3D& renderer, const std::string& asset_directory);

	[[nodiscard]] simplegl::PhysicsWorld& Physics() noexcept { return physics; }
	[[nodiscard]] std::span<const std::unique_ptr<WorldEntity>> Entities() const noexcept { return entities; }
	void Draw(const DrawContext& context) const;

	Map(simplegl::Renderer3D& renderer, const std::string& asset_directory, const simplegl::MeshData& terrain_data);
	static constexpr int teamSize = 64;
	void Deploy();
	static simplegl::Vec3 Headquarters(Team team);
	Tank& SpawnVehicle(Team team, VehicleKind kind, simplegl::Vec3 start);
	std::vector<Shot> shots;
	std::minstd_rand rifle_random{std::random_device{}()};
	std::vector<Marksman*> units;
	std::array<Flag, 4> flags{};
	void UpdateCollisions();

	simplegl::Mesh3D terrain, paint, ring;
	std::array<BuildingModel,6> structures;
	simplegl::PhysicsWorld physics;
	std::vector<Remains> remains;
	std::minstd_rand debrisRandom{std::random_device{}()};
	void Fall(simplegl::Vec3 feet, float yaw, Motion motion, Team team, simplegl::Vec3 hit);
	void Wreck(const Tank& vehicle);
	void Shatter(simplegl::Vec3 point, Team team, Structure type, unsigned facing);
	void Step(std::span<const std::unique_ptr<Player>> pilots);
	NavigationGrid navigation;

	// Entities borrow these meshes. Declare their owning container last so it is destroyed first.
	simplegl::Mesh3D cube;
	SoldierModel soldier;
	TankModel tank;
	std::array<std::optional<TankModel>,4> models;
	std::vector<std::unique_ptr<WorldEntity>> entities;

	// Non-owning views into entities, grouped once when the map is populated.
	struct TankBody { Tank* actor; std::size_t hull, turret; };
	std::vector<TankBody> tanks;
};
