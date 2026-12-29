#pragma once
#include "setup.hpp"

#include "unit_mask.hpp"
#include "field_kits.hpp"
#include "industry.hpp"

#include "armymen.hpp"
#include "remains.hpp"
#include "vehicle.hpp"
#include "walls.hpp"
#include "world.hpp"
#include "yard.hpp"

#include <simplegl/physics.hpp>

#include <memory>
#include <span>
#include <string>
#include <vector>

inline constexpr float ringRadius = 11.f;
simplegl::MeshData RangeRing();
simplegl::MeshData BuildingMark(Structure type);
simplegl::MeshData Puddle();

class Map
{
public:
	Map(simplegl::Renderer3D& renderer, const AssetPaths& assets, Battlefield level, unsigned seed, const MatchSetup& setup = {});

	[[nodiscard]] simplegl::PhysicsWorld& Physics() noexcept { return physics; }
	[[nodiscard]] std::span<const std::unique_ptr<WorldEntity>> Entities() const noexcept { return entities; }
	void Draw(DrawContext context);

	static constexpr int teamSize = UnitMask::capacity;
	static constexpr int initialInfantry = 3; // Sarge and two grunts.
	void Deploy();
	simplegl::Vec3 Headquarters(Team team) const;
	Tank& SpawnVehicle(Team team, VehicleKind kind, simplegl::Vec3 start);
	void QueueAutonomousShot(Shot shot, float targetDistance)
	{
		shot.control = Shot::Control::Autonomous;
		shot.targetDistance = targetDistance;
		shots.push_back(shot);
	}
	std::vector<Shot> shots;
	std::vector<Explosion> explosions;
	Ordnance ordnance;
	Industry industry;
	std::minstd_rand rifle_random{std::random_device{}()};
	std::vector<Marksman*> units;
	// A start owns its position and orientation. Roster IDs, LAN slots and
	// access permissions always use the team, regardless of its start.
	std::vector<unsigned> starts;
	void ChooseStarts(unsigned seed, const MatchSetup& setup);
	unsigned Facing(unsigned side, unsigned turns) const
	{
		return (yard.rules.pads[starts[side]].facing+turns)%4;
	}
	simplegl::Vec3 Home(unsigned side) const { return yard.homes[starts[side]]; }
	void UpdateCollisions();

	Yard yard;
	simplegl::Mesh3D ring, puddle, wire;
	void DrawWire(const DrawContext& context, simplegl::Vec3 a, simplegl::Vec3 b, simplegl::Color color) const;
	std::array<simplegl::Mesh3D,std::size(traps)> mineModels;
	void LoadSupport(simplegl::Renderer3D& renderer, const std::string& path);
	simplegl::Mesh3D parachute, lens, bomb;
	std::array<simplegl::Mesh3D,std::size(fieldKits)> kits;
	simplegl::Mesh3D canopy;
	void LoadKits(simplegl::Renderer3D& renderer);
	void DrawKits(const DrawContext& context, std::span<const FieldDrop> drops, int ticks) const;
	simplegl::AnimationClip descent;
	std::array<BuildingModel,unsigned(Structure::HQ)+1> structures;
	std::array<BuildingModel,2> upgradedHQ;
	const BuildingModel& Model(Structure type, int level = 1) const
	{
		return type==Structure::HQ && level>1 ? upgradedHQ[unsigned(level-2)] : structures[unsigned(type)];
	}
	std::array<BuildingModel,2> junctions;
	void LoadWalls(simplegl::Renderer3D& renderer, const std::string& path);
	std::array<simplegl::AnimationClip,2> doorClips;
	void LoadDoor(simplegl::Renderer3D& renderer, const std::string& path);
	void DrawDoor(const DrawContext& context, simplegl::Vec3 point, simplegl::Color tint, unsigned axis,
		float tick, bool closing = false, bool ghost = false, float rise = 1) const;
	const BuildingModel& WallModel(unsigned count) const;
	void DrawWall(const DrawContext& context, simplegl::Vec3 point, simplegl::Color tint,
		WallGrid::Mask shape, bool ghost, float rise = 1) const;
	simplegl::PhysicsWorld physics;
	std::vector<Remains> remains;
	std::vector<MeshGroup> salvageGroups;
	std::vector<Deposit> deposits;
	std::vector<NavigationGrid::Mask> salvageBlocked;
	std::vector<FlyingClump> clumps;
	std::minstd_rand clumpRandom;
	void StepClumps();
	std::array<simplegl::Mesh3D,4> blobs;
	void Melt(const Remains& effect);
	void Spill(simplegl::Vec3 point, int worth, simplegl::Color tint, ResourceKind kind = ResourceKind::Plastik);
	void DrawDeposits(const DrawContext& context) const;
	int nextScrap = -1;
	std::minstd_rand debrisRandom{std::random_device{}()};
	void Fall(simplegl::Vec3 feet, float yaw, Motion motion, Team team, simplegl::Vec3 hit, Rank rank, int worth);
	void Wreck(const Tank& vehicle);
	void Shatter(simplegl::Vec3 point, Team team, Structure type, unsigned facing, int worth, GunPose gun = {},
		MachineTime time = {}, bool upgraded = false, WallGrid::Mask wall = 0);
	void Step(std::span<const std::unique_ptr<Player>> pilots);
	NavigationGrid navigation;

	// Entities borrow these meshes. Declare their owning container last so it is destroyed first.
	simplegl::Mesh3D cube;
	SoldierModel soldier;
	TankModel tank;
	std::array<std::optional<TankModel>,std::size(fleet)-1> models;
	std::array<float,std::size(fleet)> turningRadius{}, halfWidth{};
	[[nodiscard]] NavigationGrid::Mask RoadMask(float clearance) const;
	std::vector<std::unique_ptr<WorldEntity>> entities;

	// Non-owning views into entities, grouped once when the map is populated.
	struct TankBody { Tank* actor; std::size_t hull, turret; };
	std::vector<TankBody> tanks;
};
