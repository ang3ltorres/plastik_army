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

class PetrolBarrel;
simplegl::MeshData Desktop();
simplegl::MeshData DeskPaint();
simplegl::MeshData CaptureRing();

struct Flag final : WorldEntity
{
	Flag(Team owner, simplegl::Vec3 base, const simplegl::Mesh3D& model) :
		team(owner), home(base), position(base), cube(model) {}
	void Draw(const DrawContext& context) const override;
	void Update(float, std::minstd_rand&) override {}
	ActorPose NetworkPose() const override { return {position, 0, raised ? 1.f : 0.f, Weapon::None, Motion::Standing, score}; }
	void SetNetworkPose(const ActorPose& pose) override;

	Team team;
	simplegl::Vec3 home, position;
	const simplegl::Mesh3D& cube;
	std::optional<std::size_t> carrier; // Bot index or units.size() + LAN slot.
	std::uint8_t score{};
	bool raised{};
};

class Map
{
public:
	Map(simplegl::Renderer3D& renderer, const std::string& asset_directory, const BaseTeams& teams = default_teams, bool desktop = false);

	[[nodiscard]] simplegl::PhysicsWorld& Physics() noexcept { return physics; }
	[[nodiscard]] std::span<const std::unique_ptr<WorldEntity>> Entities() const noexcept { return entities; }
	void Draw(const DrawContext& context) const;

	Map(simplegl::Renderer3D& renderer, const std::string& asset_directory, const simplegl::MeshData& terrain_data, bool desktop = false);
	static constexpr int teamSize = 18;
	void Deploy();
	static simplegl::Vec3 Headquarters(Team team);
	Tank& SpawnVehicle(Team team, VehicleKind kind, simplegl::Vec3 start);
	void Populate();
	void AssignTeams(const BaseTeams& teams);
	[[nodiscard]] simplegl::Vec3 PlayerSpawn(std::size_t slot) const;
	BaseTeams base_teams = default_teams;
	using Target = PlayerTarget;
	void UpdateFlags(std::span<const Target> players);
	void Think(float seconds, std::span<const Target> players);
	std::vector<Shot> shots;
	std::minstd_rand rifle_random{std::random_device{}()};
	std::vector<Marksman*> units;
	std::array<Flag*, 4> flags{};
	void UpdateCollisions(bool simulate_world);

	simplegl::Mesh3D terrain, paint, ring;
	std::array<BuildingModel,6> structures;
	simplegl::PhysicsWorld physics;
	std::vector<Remains> remains;
	std::minstd_rand debrisRandom{std::random_device{}()};
	void Fall(simplegl::Vec3 feet, float yaw, Motion motion, Team team, simplegl::Vec3 hit);
	void Wreck(const Tank& vehicle);
	void Shatter(simplegl::Vec3 point, Team team, Structure type, int ticks);
	void Step(Player& player);
	NavigationGrid navigation;

	// Entities borrow these meshes. Declare their owning container last so it is destroyed first.
	simplegl::Mesh3D cube;
	SoldierModel soldier;
	TankModel tank;
	std::array<std::optional<TankModel>,4> models;
	simplegl::Mesh3D intact_barrel;
	simplegl::Mesh3D destroyed_barrel;
	std::vector<std::unique_ptr<WorldEntity>> entities;

	// Non-owning views into entities, grouped once when the map is populated.
	struct TankBody { Tank* actor; std::size_t hull, turret; };
	struct BarrelBody { PetrolBarrel* actor; std::size_t body; };
	std::vector<TankBody> tanks;
	std::vector<BarrelBody> barrels;
};
