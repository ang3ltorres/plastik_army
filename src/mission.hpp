#pragma once

#include "map.hpp"
#include "radio.hpp"
#include "commander.hpp"
#include "driving.hpp"
#include "walls.hpp"
#include "vision.hpp"
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

enum class Facility { Barracks, Garage, Airfield, HQ };
inline constexpr const char* siteNames[]{
	StructureName(Structure::Barracks), StructureName(Structure::Garage),
	StructureName(Structure::Airfield), StructureName(Structure::HQ)
};
inline constexpr Facility Factory(VehicleKind kind)
{
	if (kind==VehicleKind::Bulldozer || kind==VehicleKind::Truck) return Facility::HQ;
	return kind==VehicleKind::Plane || kind==VehicleKind::Huey ? Facility::Airfield : Facility::Garage;
}
// PC skirmish prices are per order. The map sets the starting banks.
// Additional buildings use the same gates as their nearest counterpart.
struct Blueprint
{
	int plastik, energy, seconds, hq;
};

constexpr Blueprint BlueprintFor(Structure type)
{
	switch (type)
	{
	case Structure::HQ:       return {400,  0,15,1};
	case Structure::Depot:    return {500,  0,30,1};
	case Structure::Barracks: return {300,  0,15,1};
	case Structure::Tower:    return {200,  0,20,1};
	case Structure::Garage:   return {400,  0,15,2};
	case Structure::Turret:   return {150,  0,15,2};
	case Structure::Pillbox:  return {300,  0,30,2};
	case Structure::Wall:     return { 25,  0, 3,1};
	case Structure::Door:     return { 50,  0, 5,1}; // Retrofit three paid wall sections.
	case Structure::AmmoTent: return {100, 25,10,1};
	case Structure::Clinic:   return {150, 50,15,1};
	case Structure::Radar:    return {200,150,20,2};
	case Structure::WirePost: return { 50,  0, 5,1};
	case Structure::Airfield: return {350,150,25,3};
	}
	return {};
}

constexpr int Cost(Structure type) { return BlueprintFor(type).plastik; }
inline constexpr Facility SiteType(Structure type)
{
	if (type==Structure::HQ) return Facility::HQ;
	return type==Structure::Garage ? Facility::Garage : type==Structure::Airfield ? Facility::Airfield : Facility::Barracks;
}
constexpr int Cells(Structure type)
{
	switch (type)
	{
	case Structure::WirePost:
	case Structure::Radar:
	case Structure::AmmoTent:
	case Structure::Door: // Each of its three original cells stays reserved.
	case Structure::Wall: return 1;
	case Structure::Tower:
	case Structure::Pillbox:
	case Structure::Turret:
	case Structure::Clinic: return 2;
	case Structure::Depot:
	case Structure::Garage:
	case Structure::Barracks: return 3;
	case Structure::HQ:
	case Structure::Airfield: return 4;
	}
	return 0;
}
constexpr float HalfFootprint(Structure type) { return float(Cells(type)*cellSize)/2; }
simplegl::Vec3 Snap(simplegl::Vec3 point, Structure type);

// A factory exit or depot lane admits one roster slot at a time.
struct Passage
{
	static constexpr int infantry = 82, vehicle = 112;
	static constexpr int approach = 84, unload = 150, departure = 84;
	static constexpr int suctionStart = 30, suctionEnd = 130;
	static constexpr float lane = 3.86f, bedOffset = 1.2f;
	int slot = -1, tick{};
	simplegl::Vec3 start{}, end{};
	float heading{};
};

struct MeltOffer
{
	std::size_t building;
	int plastik, energy;
};

struct Building
{
	static constexpr int meltDuration = 54;
	static constexpr int radarSight = 125;
	simplegl::Vec3 point;
	int side;
	Structure type;
	unsigned facing{};
	int health{};
	std::size_t body{};
	GunPose gun{};
	Player* gunner{};
	int nextShot{};
	int fireTarget = -1; // Stable building index. -1 lets the gun choose.
	int installedEnergy{}; // Only a paid, completed project can return energy.
	int meltUntil{};
	bool meltUpgrade{};
	int project{}; // Active foundations are targets but provide no services.
	Passage passage{};
	WallGrid::Mask wall{};
	int retrofit{}; // Door order reserved on a completed wall.
	Door* door{}; // Owned by Mission::doors, keyed by stable building index.
	int delivered{}, deliveredEnergy{}; // Unloaded here, including partial loads.
	// A raider must have witnessed a truck unloading. Returning to view
	// never reveals whether a depot was busy while it was unobserved.
	PerArmy<int> lastDelivery{};
	Obstacle footprint{}; // World-space platform, shared by navigation, Jolt and drivers.
	std::array<Obstacle,3> DepotParts() const;
	bool Ready() const { return health>0 && !project; }
	// Round up the intact fraction so small hits accumulate before a drop.
	int ValueAt(int hp) const
	{
		const int value = Cost(type)+(type==Structure::Door ? 3*Cost(Structure::Wall) : 0);
		return (value*hp+MaxHealth()-1)/MaxHealth();
	}
	int Salvage() const { return ValueAt(health); }
	int RepairCost() const { return health<MaxHealth() ? ValueAt(health+1)-Salvage() : 0; }
	// Traffic and defense planning count physical loads of both kinds.
	int Unloaded() const { return delivered+deliveredEnergy; }
	bool AcceptsCargo(unsigned team) const { return type==Structure::Depot && unsigned(side)==team && Ready(); }
	bool VisibleFrom(const Map& map, simplegl::Vec3 eye, std::span<const std::size_t> excluded,
		simplegl::Vec3& aim) const;
	simplegl::Vec3 SightOrigin() const;
	Shot Sight(float yaw, float pitch) const;
	bool Production() const { return type>=Structure::Garage; }
	int MaxHealth() const
	{
		if (type==Structure::WirePost) return 20;
		if (type==Structure::Radar) return 50;
		if (type==Structure::Wall) return 32;
		if (type==Structure::Door) return Cost(type)+3*Cost(Structure::Wall);
		if (const auto* spec = Defense(type)) return spec->health;
		return type==Structure::HQ ? 150 : type==Structure::Barracks ? 100 : Production() ? 75 : 36;
	}
	float Radius() const
	{
		if (type==Structure::WirePost) return 1.05f;
		if (type==Structure::Radar) return 1.26f;
		if (type==Structure::Wall) return 2.04f;
		if (type==Structure::Door) return Door::span*Door::Stretch(facing);
		if (type==Structure::Clinic) return 3.3f;
		if (type==Structure::Pillbox) return 2.8f;
		return type==Structure::Depot || type>=Structure::Barracks ? 5.5f : Production() ? 4.7f : 2.f;
	}
	float TrackRadius() const { return Radius()+.9f+4; }
	float Height() const
	{
		if (type==Structure::WirePost) return 3.95f;
		if (type==Structure::Radar) return 8.25f;
		if (type==Structure::Clinic) return 3.6f;
		if (type==Structure::AmmoTent) return 2.5f;
		if (type==Structure::Wall) return WallLayout::height;
		if (type==Structure::Door) return Door::height;
		if (const auto* spec = Defense(type)) return spec->height;
		return type==Structure::Airfield ? 1.f : type>=Structure::Garage ? 4.f : type==Structure::Depot ? 13.3f : 2.3f;
	}
};

// Units reserve a roster slot as soon as they enter the queue. A building
// upgrade occupies production time but needs no crew or population space.
struct Recruitment
{
	std::optional<VehicleKind> vehicle{};
	Rank rank{};
	bool upgrade{};
	Facility upgradeSite = Facility::Barracks;
	int hqLevel{}; // Absolute destination, so a delayed click cannot buy the next tier.
	static Recruitment HQ(int level) { return {.upgrade=true,.upgradeSite=Facility::HQ,.hqLevel=level}; }
	Facility Site() const
	{
		if (upgrade) return upgradeSite;
		if (vehicle) return Factory(*vehicle);
		return rank==Rank::Radio ? Facility::HQ : Facility::Barracks;
	}
	// Stable across the training and cancellation commands. Sarge has no
	// production card, leaving the next negative code for the upgrade.
	static constexpr int upgradeCode = -1-int(Rank::Sarge);
	static constexpr int garageCode = upgradeCode-1;
	static constexpr int hq2Code = garageCode-1, hq3Code = hq2Code-1;
	static constexpr int radioCode = hq3Code-1;
	int Code() const
	{
		if (hqLevel) return hqLevel==2 ? hq2Code : hq3Code;
		if (upgrade) return upgradeSite==Facility::Garage ? garageCode : upgradeCode;
		if (vehicle) return int(*vehicle);
		return rank==Rank::Radio ? radioCode : -1-int(rank);
	}
	static Recruitment Decode(int code)
	{
		if (code==radioCode) return {.rank=Rank::Radio};
		if (code==hq2Code || code==hq3Code) return HQ(code==hq2Code ? 2 : 3);
		if (code==garageCode) return {.upgrade=true,.upgradeSite=Facility::Garage};
		if (code==upgradeCode) return {.upgrade=true};
		if (code<0) return {.rank=Rank(-1-code)};
		return {VehicleKind(code)};
	}
	int Cost() const
	{
		if (upgrade) return hqLevel==3 ? 600 : 400;
		return vehicle ? fleet[unsigned(*vehicle)].price : Spec(rank).price;
	}
	int Energy() const { return vehicle ? fleet[unsigned(*vehicle)].energy : 0; }
	int Seconds() const
	{
		if (upgrade) return 40;
		return vehicle ? fleet[unsigned(*vehicle)].seconds : Spec(rank).seconds;
	}
	const char* Name() const
	{
		if (hqLevel) return hqLevel==2 ? "Super HQ" : "Super-Duper HQ";
		if (upgrade) return upgradeSite==Facility::Garage ? "Super garage" : "Super barracks";
		return vehicle ? fleet[unsigned(*vehicle)].name : Spec(rank).name;
	}
};

struct ProductionSite
{
	ProductionSite(Facility kind) : type(kind) {}
	Facility type;
	bool built{};
	int level = 1;
	bool Upgraded() const { return level>1; }
	int Investment() const
	{
		if (!Upgraded()) return 0;
		return Recruitment{.upgrade=true}.Cost()+(level==3 ? Recruitment::HQ(3).Cost() : 0);
	}
	// Each unit has one production facility. Cross-building technology
	// requirements (like the helicopter unlock) live in Force::Requirement.
	bool Offers(Recruitment order) const
	{
		if (!built || type!=order.Site()) return false;
		if (order.upgrade)
		{
			if (type==Facility::HQ) return level<3 && order.hqLevel==level+1;
			return !Upgraded() && (type==Facility::Barracks || type==Facility::Garage);
		}
		if (order.vehicle) return *order.vehicle!=VehicleKind::Dumdum || Upgraded();
		if (type==Facility::HQ) return level==3 && order.rank==Rank::Radio;
		return type==Facility::Barracks && order.rank<Rank::Sarge && (order.rank<Rank::Bazooka || Upgraded());
	}
	const char* Name() const
	{
		if (!Upgraded()) return siteNames[unsigned(type)];
		return type==Facility::HQ ? Recruitment::HQ(level).Name() : Recruitment{.upgrade=true,.upgradeSite=type}.Name();
	}
	bool Upgrading() const { return std::ranges::any_of(queue,&Recruitment::upgrade); }
	std::size_t building{};
	simplegl::Vec3 point{}, yard{}, rally{};
	// Keep a tested ground exit even while the flag follows a leader.
	int rallyLeader = -1;
	bool attackRally{};
	float production{};
	std::vector<Recruitment> queue;
	void PopFront()
	{
		queue.erase(queue.begin());
		production = queue.empty() ? 0.f : float(queue.front().Seconds());
	}
};

struct Pickup
{
	int id{}, amount{};
	simplegl::Vec3 point{}, half{};
	ResourceKind kind{};
	float Distance(simplegl::Vec3 from) const;
};

// Static starts are part of the map. Their occupants are unknown until
// scouted. Pickups also keep their last observed amount while out of sight.
struct TeamVision : Vision
{
	struct Base
	{
		int team = -1;
		int health = 150;
		int tower = -1; // Last confirmed tower near this start.
		bool Vacant() const { return health==0; }
	};
	// Remaining destinations for automatic scouts, independent of the terrain mask.
	std::vector<simplegl::Vec3> scoutStops;
	void Initialize(int halfWidth);
	std::vector<Base> bases{};
	std::vector<int> stock;
	std::vector<Deposit> salvage, scratch;
	void Observe(const Map& map);
};

// Share the closest reachable tent across a team and movement class.
struct TentField
{
	std::optional<unsigned> version;
	std::vector<unsigned> destination;
};

struct Force
{
	std::optional<simplegl::Vec3> marker;
	FieldSupplies supplies;
	// Slot zero is infantry. Allocate each destination field only when
	// the first unit of that class needs a tent on the current map.
	std::array<TentField,1+std::size(fleet)> ammoRoutes, clinicRoutes;
	int plastik{}, energy{}, spentEnergy{}, kills{}, delivered{}, deliveredEnergy{}, recycled{}, trips{};
	int lastPlastikDelivery{};
	bool eliminated{};
	int trained{}, mineAlert{};
	unsigned deployments{}; // Varies the exit lane, including free and debug units.
	float sargeWait{};
	int strength = Map::initialInfantry, depotsBuilt{}, purchases{}, builders{};
	// Keep references stable as more factories open. Vacant slots are reused
	// for the same type. Only the building ID travels in a command.
	std::deque<ProductionSite> sites{{Facility::Barracks},{Facility::Garage},{Facility::Airfield},{Facility::HQ}};
	// The one HQ always occupies its original slot, even after elimination.
	const ProductionSite& Headquarters() const { return sites[unsigned(Facility::HQ)]; }
	int HQLevel() const { return Headquarters().level; }
	const char* Requirement(Structure type) const
	{
		const int needed = BlueprintFor(type).hq;
		if (HQLevel()>=needed) return nullptr;
		return needed==3 ? "Requires HQ level 3" : "Requires HQ level 2";
	}
	const char* Requirement(Recruitment order) const;
	bool SuperGarage() const
	{
		return std::ranges::any_of(sites,[](const auto& site) {
			return site.built && site.type==Facility::Garage && site.Upgraded();
		});
	}
	ProductionSite& Site(Facility type);
	ProductionSite& OpenSite(Facility type);
	ProductionSite* FindSite(std::size_t building);
	bool HasBarracks() const
	{
		return std::ranges::any_of(sites,[](const auto& site){ return site.built && site.type==Facility::Barracks; });
	}
	std::vector<RadioCall> calls;
	const RadioCall* PendingCall(int caller) const;
	int FreeSlots() const;
	bool HasSlot() const;
	void Enqueue(ProductionSite& site, Recruitment order);
	bool Cancel(ProductionSite& site, Recruitment order);
};

struct Order
{
	simplegl::Vec3 goal{}, anchor{};
	int focus = -1;
	bool patrol{}, commanded{};
	simplegl::Vec3 yieldPoint{};
	int yieldUntil{};
	int structure = -1;
	// Grid cells shared with other formation slots on the same side of cover.
	int approach = -1, returnApproach = -1;
	int escort = -1;
	int repair = -1; // Finished building index. A new order supersedes it.
	bool hold{}, attackMove{};
	std::uint8_t escortSlot{};
	float throttle = 1; // Pace ground vehicles on a long march.
	int clearing{}; // Temporary detour for this active construction project.
	bool Yielding() const { return yieldUntil || clearing; }

	// No extra allocation for a unit with only its current order. A new
	// order drops the remaining route, a clinic detour leaves it intact.
	struct Waypoint
	{
		simplegl::Vec3 goal;
		int approach;
		bool attackMove;
	};
	static constexpr unsigned maxWaypoints = 8;
	std::vector<Waypoint> waypoints{};
	bool Marching() const { return commanded && !patrol && escort<0 && focus<0 && structure<0 && repair<0; }
};

struct Construction
{
	Structure type;
	simplegl::Vec3 point;
	unsigned turns{};
	int progress{};
	unsigned sections = 1;
	unsigned side{}, setup{};
	// Recomputed at the start of each work tick. Only the first dozer
	// on a clear site operates the blade, regardless of the crew size.
	int installer = -1;
	int building = -1;
	enum class Blocker { None, Ally, Manual, Enemy, Funds };
	Blocker blocker{};
	bool assigned{};
	// The initial reservation pays for every section. Only the current
	// section can lose material. Carry fractional damage across repairs.
	int missing{}, wear{};
	int Value() const { return Cost(type)*int(sections)-missing; }
	bool Started() const { return progress>0; }
	unsigned SetupTicks() const { return type==Structure::Wall || type==Structure::WirePost ? 24u : 54u; }
	float SetupFraction() const { return Started() ? 1.f : float(setup)/float(SetupTicks()); }
	void Advance(int& plastik, int reserve = 0);
	// A drag can change direction or reuse an anchor. Keep the original
	// cells so resuming the job never re-rasterizes a shorter line.
	std::vector<simplegl::Vec3> wallPath{};
	DoorSite doorSite{};
	// Fixed point keeps both a construction tick and one hit point exact, even
	// when construction time is not divisible by the building's HP.
	int Duration() const { return BlueprintFor(type).seconds*int(simplegl::PhysicsWorld::ticks_per_second); }
	int MaxHealth() const { return Building{point,int(side),type}.MaxHealth(); }
	int Required() const { return Duration()*MaxHealth(); }
	int Health() const { return (progress+Duration()-1)/Duration(); }
	float Fraction() const { return float(progress)/float(Required()); }
	simplegl::Vec3 Section(const Map& map, unsigned i) const
	{
		if (!wallPath.empty()) return wallPath[wallPath.size()-sections+i];
		return point+Front(map.Facing(side,turns)+1)*float(cellSize*i);
	}
};

// Keys 1-9 address user groups. The intervening bit belongs to Sarge.
constexpr unsigned GroupBit(unsigned key)
{
	assert(key<=9);
	return key ? 1u<<(key<=7 ? key-1 : key) : 0;
}
constexpr unsigned numberedGroups = ((GroupBit(9)<<1)-1) & ~128u;

struct SquadMember
{
	Marksman* soldier{};
	Player* pilot{};
	ArmyMen& Actor() const { return pilot ? static_cast<ArmyMen&>(*pilot) : *soldier; }
	Tank* tank{};
	unsigned RoutePass() const { return tank ? tank->RoutePass() : Access(Actor().team); }
	Order order;
	// Only IDs cross orders or frames. A completed site cannot alias a later one.
	int work{};
	bool autoRepair = true;
	void StopRepair()
	{
		if (order.repair<0) return;
		order = {Position()};
		tank->patrol.target = order.goal;
	}
	std::vector<int> buildQueue;
	std::optional<simplegl::Vec3> ammoGoal, clinicGoal, boardGoal;
	struct BreachPlan
	{
		int barrier = -1, approach = -1, retry{};
		unsigned version{};
	} breach;
	std::optional<simplegl::Vec3> ServiceGoal() const { return clinicGoal ? clinicGoal : ammoGoal; }
	bool OutOfAmmo() const;
	int refillUntil{}; // Local HUD feedback only.
	void LeaveWork()
	{
		if (work && tank) tank->bladeCycle = 0;
		work = 0;
		buildQueue.clear();
	}
	bool enlisted{}, selected{};
	unsigned Seat() const;
	bool Passenger() const { return tank && tank->Seats() && tank->crew[0]!=this; }
	// Local shortcuts follow this recruit until its roster slot is freed.
	unsigned groups{}, automaticGroup{};
	[[nodiscard]] bool Alive() const { return enlisted && (tank ? tank->armor : Actor().health); }
	[[nodiscard]] simplegl::Vec3 Position() const { return tank ? tank->patrol.position : Actor().character.feet(); }
	simplegl::Vec3 Chest() const;
};

// Damage reports belong to the local commander. Neither radio playback
// nor the player's choice of which front to visit affects simulation.
struct Alarm
{
	enum Kind { Squad, Truck, Dozer, Base, Home };
	static constexpr int capacity = 4, lifetime = 8*60, memory = 45*60;
	struct Incident
	{
		Kind kind{};
		simplegl::Vec3 point{};
		int opened{}, until{};
		bool Active(int now) const { return until>now; }
		bool Recent(int now) const { return until && now<until-lifetime+memory; }
	};
	std::array<Incident,capacity> reports{};
	std::optional<Kind> call;
	int nextRadio{};
	unsigned visited{};
	std::uint64_t cycleUntil{};

	void Report(Kind kind, simplegl::Vec3 point, int now);
	[[nodiscard]] int Best(int now, unsigned skip = 0) const;
};

// Each team owns a contiguous block of roster slots. Only vacant slots may be reused.
struct Mission
{
	Map& map;
	static constexpr int teamSize = Map::teamSize;
	static constexpr int squadLimit = UnitMask::squadLimit;
	enum class Phase { Live, Paused, Victory, Defeat, Draw };
	Phase phase = Phase::Live;
	bool Strategic() const { return !Local().InControl(); }
	bool Finished() const { return phase >= Phase::Victory; }
	void KillSelected(unsigned side, UnitMask mask);
	std::vector<Building> buildings;
	std::vector<Mine> mines;
	std::vector<FieldDrop> drops;
	void UpdateDrops();
	const FieldDrop* DropAt(unsigned side, simplegl::Vec3 point, float radius = FieldDrop::reach) const;
	void Claim(FieldDrop& drop, unsigned side);
	void FindRunner(unsigned side);
	void DropPair(unsigned wave);
	std::optional<simplegl::Vec3> Detour(int index) const;
	bool Operator(int id) const;
	const char* PrepareCall(int id, RadioPower power);
	const char* LaunchCall(int id, RadioPower power, simplegl::Vec3 point);
	bool CancelCall(int id, bool casualty = false);
	void UpdateCalls(unsigned side);
	bool Plant(SquadMember& driver, Trap kind = Trap::Mine);
	void Sweep();
	void Fuses();
	void Assist(Tank& jeep);
	[[nodiscard]] bool CanLead(unsigned side, int leader) const;
	bool Escort(unsigned side, UnitMask mask, int leader);
	// A single blast can wound several armies. Report it only once per side.
	void ReportFire(const Shot& shot, simplegl::Vec3 point, unsigned units, unsigned sites);
	unsigned Splash(Team side, simplegl::Vec3 point, float radius, int damage, int armorDamage,
		std::span<const std::size_t> groundSource = {});
	std::vector<NavigationGrid::Mask> terrainCells, vehicleCells;
	DrivingGrid driving{map.yard.extent};
	void AddBuildingCollider(Building& building);
	void AddDoorCollider(Building& center);
	int Place(unsigned side, Structure type, simplegl::Vec3 point, unsigned turns);
	void Activate(int index);
	void Construct(unsigned side, Structure type, simplegl::Vec3 point, unsigned turns = 0);
	void PrepareRoads();
	void RefreshRoutes();
	void DamageBuilding(std::size_t index, int damage, std::optional<simplegl::Vec3> hit = {});
	[[nodiscard]] std::optional<MeltOffer> MeltValue(unsigned side, std::size_t index);
	bool MeltBuilding(unsigned side, std::size_t index);
	void RemoveBuilding(std::size_t index, int remaining, std::optional<MeltOffer> refund = {});
	void ScatterPlastik(const Building& building, std::optional<simplegl::Vec3> hit, int worth);
	unsigned Strike(Team attacker, std::optional<std::size_t> body, simplegl::Vec3 hit, int damage, float blast,
		std::span<const std::size_t> excluded = {});
	void Defend(Building& turret);
	void Eliminate(unsigned side);
	void Casualty(unsigned id);
	const char* FootprintError(int side, simplegl::Vec3 point, Structure type,
		const Construction* paid = nullptr) const;
	bool CanBuild(int side, simplegl::Vec3 point, Structure type) const
	{
		return !FootprintError(side,point,type);
	}
	SquadMember* Builder(unsigned side, std::optional<UnitMask> mask = {});
	std::map<int,Construction> projects;
	WallGrid walls{map.yard.extent};
	std::map<unsigned,Door> doors;
	std::optional<DoorSite> FindDoorSite(unsigned side, simplegl::Vec3 point, const Construction* paid = nullptr) const;
	Construction PlanDoor(unsigned side, simplegl::Vec3 point) const;
	void InstallDoor(const DoorSite& site);
	void RemoveDoor(Building& building);
	void UpdateDoors();
	void RouteDoor(const Building& building);
	WallGrid PlannedWalls() const;
	void UpdateWall(Building& wall, bool force = false);
	std::vector<WireLink> wires;
	void RefreshWire();
	Construction PlanWire(unsigned side, simplegl::Vec3 start, simplegl::Vec3 end) const;
	bool CanLink(simplegl::Vec3 start, simplegl::Vec3 end) const;
	Construction PlanWall(unsigned side, simplegl::Vec3 start, simplegl::Vec3 end, unsigned rotation = 0) const;
	int nextProject = 1;
	UnitMask Builders(unsigned side, std::optional<UnitMask> mask) const;
	UnitMask BuildCrew(const Construction& job, std::optional<UnitMask> mask = {});
	bool Assign(unsigned side, int id, UnitMask mask, bool append = false);
	void AdvanceQueue(SquadMember& worker);
	enum class ProjectEnd { Completed, Cancelled, Destroyed };
	void EndProject(int id, ProjectEnd reason);
	void RemoveFoundation(int index);
	void HandOffSite(int id);
	void ReleaseBuilders(int id, unsigned side, bool lookNearby);
	const char* InstantBuildError(const Construction& plan) const;
	void ClearFootprint(int id, Construction& job);
	void GatherBuilders();
	bool PrepareSite(int id, Construction& job);
	void Work();
	int RepairBudget(const Building& site) const;
	bool SendToRepair(SquadMember& worker, int index);
	void Repair(SquadMember& worker);
	std::vector<Force> armies;
	std::vector<TeamVision> vision;
	void UpdateVision();
	std::optional<simplegl::Vec3> ScoutGoal(unsigned side, simplegl::Vec3 from, bool vehicle);
	// The simulation always asks on behalf of the issuing team. Viewer()
	// is a local display choice and can be unrestricted for a spectator.
	bool Spotted(unsigned side, const SquadMember& enemy) const
	{
		return enemy.Alive() && !enemy.Passenger() && unsigned(enemy.soldier->team)!=side &&
			vision[side].Visible(enemy.Position());
	}
	bool Spotted(unsigned side, const Building& enemy) const
	{
		return enemy.health && unsigned(enemy.side)!=side && vision[side].Visible(enemy.point);
	}
	const TeamVision* Viewer() const { return Observing() || armies[Side()].eliminated ? nullptr : &vision[Side()]; }
	bool KnowsHQ(unsigned team) const
	{
		const auto* viewer = Viewer();
		return !viewer || viewer->bases[map.starts[team]].team==int(team);
	}
	const simplegl::Vec3* TeamMarker() const
	{
		if (Observing() || armies[Side()].eliminated) return nullptr;
		const auto& mark = armies[Side()].marker;
		return mark ? &*mark : nullptr;
	}
	bool InView(simplegl::Vec3 point) const { return !Viewer() || Viewer()->Visible(point); }
	// Fixed at deployment. Seat and formation pointers must remain stable.
	std::vector<SquadMember> roster;
	bool Build(int side, simplegl::Vec3 point, Structure type = Structure::Depot, bool preview = false,
		std::optional<UnitMask> mask = {}, unsigned turns = 0, unsigned sections = 1, bool append = false);
	bool Build(const Construction& job, bool preview, std::optional<UnitMask> mask = {}, bool append = false);
	bool ApproachSite(SquadMember& worker, Construction& job, int id, int repair = -1);
	static constexpr float tentRadius = 12.f;
	static constexpr int clinicSeconds = 3;
	void ServiceTents();
	void SeekAmmo(SquadMember& member);
	void SeekClinic(SquadMember& member);
	std::vector<std::unique_ptr<Player>> pilots;
	unsigned localSlot{}, participants = 1;
	Player& Local() const { return *pilots[localSlot]; }
	MatchSetup setup;
	bool Observing() const { return pilots.size()==1 && !participants; }
	void ConfigureTeams(Team startingTeam = Team::Green);
	Role PlayerRole(unsigned slot) const;
	void AssignSoldiers(bool opening = false);
	bool CanReplace(const Player& player) const;
	void LoseControl(Player& player, simplegl::Vec3 point);
	Difficulty Skill(unsigned side) const
	{
		return setup.bots[side]<MatchSetup::closed ? Difficulty(setup.bots[side]) : difficulty;
	}
	unsigned Slots(unsigned side) const { return pilots.size()==1 ? 1u<<side : setup.Slots(side); }
	unsigned Side() const { return unsigned(Local().team); }
	bool Human(unsigned side) const { return participants & Slots(side); }
	void SetParticipants(unsigned mask);
	bool Captain(int i) const { return i%teamSize==0 && Human(unsigned(i/teamSize)); }
	NavigationGrid tracks;
	// Planners borrow this grid for a single query. Only tracks holds
	// the live routes used to steer vehicles.
	NavigationGrid routePreview;
	NavigationGrid& PreviewTracks();
	Difficulty difficulty = Difficulty::Normal;
	std::vector<Commander> commanders;
	int ticks{};
	float noticeTime{};
	std::string notice;
	Alarm alarm;
	PerArmy<unsigned> savedGroups{};
	void Warn(unsigned side, Alarm::Kind kind, simplegl::Vec3 point);
	void HitVehicle(Tank& vehicle, Team attacker, int damage);

	explicit Mission(Map& world, unsigned count, const MatchSetup& settings = {}, unsigned players = 1, Team start = Team::Green, bool resume = false);
	void CreatePilots(unsigned count);
	void DeployBases(unsigned count, unsigned players, Team start);
	void Tick(float dt);
	void UpdateDefenses();
	void UpdateFactories(float dt);
	void UpdateUnits(float dt);
	void ResolveOutcome();
	Pickup Stock(int id) const;
	Pickup KnownStock(unsigned side, int id) const;
	Pickup FindPickup(Tank& truck, bool manual);
	void Haul(SquadMember& driver);
	void Dispatch(unsigned side, UnitMask mask, int source, int building);
	void Collect(Tank& truck);
	struct SoundEvent
	{
		enum Type { Gather, Deposit, Complete, Explosion, Plant, Detect, LargeCollapse, SmallCollapse, Demolition, Refill,
			Swish, Thud, Clack, Knock } type;
		simplegl::Vec3 point;
	};
	std::vector<SoundEvent> sounds;
	void Plan();
	void Act(int index);
	struct Targets
	{
		struct Candidate { int index; simplegl::Vec3 chest; };
		std::array<Candidate,(maxArmies-1)*teamSize> entries;
		int side = -1;
		unsigned count{};
		std::span<const Candidate> For(const Mission& mission, int team);
	};
	void Act(int index, Targets& targets);
	void AdvanceOrder(int index, Order& order, simplegl::Vec3 feet);
	void FollowOrder(int index, Order& order, simplegl::Vec3 feet, float distance, bool engaged);
	// Collect contacts once for simultaneous damage and local hit effects.
	struct Blow
	{
		int source, victim, barrier;
		simplegl::Vec3 point, direction;
	};
	std::vector<Blow> blows;
	// Only soldiers winding up or recovering are visited between decisions.
	PerArmy<UnitMask> swinging{};
	bool BeginSwing(int index);
	void AdvanceSwings();
	bool CloseCombat(int index, Targets& targets);
	bool Breach(int index);
	bool ClearLane(int index, simplegl::Vec3 travel);
	void ClearTraffic(int index);
	void Notify(std::string message);
	bool Train(unsigned side, ProductionSite& site, Recruitment order);
	bool Recruit(int side, Rank rank = Rank::Grunt);
	bool Upgrade(unsigned side);
	void Produce(unsigned side, float dt);
	void Deliver(unsigned side, ProductionSite& site, float dt);
	SquadMember* Deploy(unsigned side, Recruitment order, simplegl::Vec3 point, simplegl::Vec3 rally);
	void Enter(SquadMember& unit, std::size_t building, simplegl::Vec3 start, simplegl::Vec3 end);
	void AdvancePassage(SquadMember& unit);
	MachineTime AnimationTime(std::size_t index, float interpolation);
	void Leave(SquadMember& unit);
	void DestroyPassage(Building& building);
	bool YardClear(simplegl::Vec3 yard, float clearance) const;
	std::optional<simplegl::Vec3> ExitPoint(const ProductionSite& site, std::optional<VehicleKind> vehicle);
	bool Purchase(int side, VehicleKind kind, simplegl::Vec3 point, bool preview = false);
	void Take(Player& player, int index);
	bool TakeDefense(Player& player, std::size_t index);
	const Building* LocalDefense() const { return Local().defense ? &buildings[*Local().defense] : nullptr; }
	void Operate(Building& building);
	void Release(Player& player, bool replacing = false);
	void Board(Player& player);
	void RecruitDrivers();
	void SetCrew(SquadMember& member, Tank* tank);
	simplegl::Vec3 Position(int i) const { return roster[unsigned(i)].Position(); }
	simplegl::Vec3 Ground(simplegl::Vec3 point, bool tank = false, unsigned pass = 0) const;
};
