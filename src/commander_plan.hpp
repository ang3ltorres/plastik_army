#pragma once

#include "simulation.hpp"

#include "mission.hpp"

#include <cmath>

inline float GroundDistance(simplegl::Vec3 a, simplegl::Vec3 b)
{
	return sim::hypot(a.x-b.x,a.z-b.z);
}

// Difficulty changes planning cadence and priorities. Every commander uses
// the same queues, build rules, weapons and finite stock as a human player.
struct Strategy
{
	int reaction, firstOrder, construction, infantry, armor, advance;
	int trucks, formation, garrison, reserve, assault;
};

// Snapshot once per decision. Counts include queued units so several factories
// cannot independently order the same last truck or construction crew.
struct ArmyReport
{
	UnitMask ready{}, mortars{};
	int robots{}, halftracks{}, superGarages{};
	int incomingPlastik{}, operatorId = -1;
	int trucks{}, dozers{}, medics{}, guns{}, fighters{}, air{}, heavy{}, empty{}, wounded{};
	int invaders{}, defenders{}, threat = -1, upgrades{}, escort{}, collector = -1;
	struct Flank
	{
		int danger{}, air{}, tower{}, pillbox{}, aa{};
	};
	std::array<Flank,2> flanks{};
	bool enemyJeep{};
	std::array<int,unsigned(Structure::HQ)+1> bases{}, remote{};
	std::optional<std::size_t> forwardBarracks;
	std::array<int,std::size(infantry)> roles{};

	void Count(VehicleKind kind)
	{
		if (kind==VehicleKind::Truck) ++trucks;
		else if (kind==VehicleKind::Bulldozer) ++dozers;
		else if (kind==VehicleKind::Medic) ++medics;
		else
		{
			++fighters;
			++guns;
			if (kind==VehicleKind::Dumdum) ++robots;
			if (kind==VehicleKind::Halftrack) ++halftracks;
			if (kind==VehicleKind::Huey || kind==VehicleKind::Plane) ++air;
		}
	}

	void Count(Recruitment card)
	{
		if (card.upgrade)
		{
			if (card.Site()==Facility::Garage) ++superGarages;
			else if (card.Site()==Facility::Barracks) ++upgrades;
		}
		else if (card.vehicle) Count(*card.vehicle);
		else
		{
			if (card.rank!=Rank::Radio) ++fighters;
			++roles[unsigned(card.rank)];
			if (card.rank==Rank::Bazooka || card.rank==Rank::Mortar) ++heavy;
		}
	}

	ArmyReport(const Mission& m, unsigned side);

	bool NeedsEscort(int balance) const
	{
		return trucks==1 && collector>=0 && balance<fleet[unsigned(VehicleKind::Truck)].price;
	}
	int Planned(Structure type) const { return bases[unsigned(type)]; }
	int AtHome(Structure type) const { return Planned(type)-remote[unsigned(type)]; }
	bool Has(Structure type) const { return Planned(type)>0; }
};

struct ExitPlan
{
	int wall = -1;
	bool retrofit{}, shortcut{};
	simplegl::Vec3 entry{};
};

// Check the same three routes when placing walls and when looking for
// a way out. Corner starts need a road along the bank and a crossing to
// the far bank. Stop short of the two neighbouring bases.
inline std::array<simplegl::Vec3,3> BaseRoads(const Map& map, unsigned side)
{
	const auto home = map.Home(side);
	const auto front = Front(map.Facing(side,0)), right = Front(map.Facing(side,1));
	const auto road = home+front*52;
	if (home.x!=0 && home.z!=0)
		return {road,simplegl::Vec3{-.75f*home.x,0,home.z},{home.x,0,-.75f*home.z}};
	return {road,home+front*22+right*96,home+front*22-right*96};
}

bool SuitableSite(const Mission& m, const Construction& job);
bool PreservesAccess(Mission& m, const Construction& job);
bool ShieldHeadquarters(Mission& m, unsigned side, int spare);
bool Fortify(Mission& m, const Building& gun, int spare, bool underAttack,
	std::optional<UnitMask> crew = {});
bool ExpandSupply(Mission& m, unsigned side, const ArmyReport& report);
bool NeedsRadar(const Mission& m, unsigned side, simplegl::Vec3 center, int spare);
bool DevelopOutpost(Mission& m, unsigned side, const ArmyReport& report, int spare);
bool RecoverBudget(Mission& m, unsigned side, int need, int slots, bool releaseSites = false);
bool RestoreExit(Mission& m, unsigned side, const ArmyReport& report, ExitPlan& exit);
void ProduceArmy(Mission& m, Commander& bot, unsigned side, const Strategy& plan, ArmyReport& report, int age);
void TrainForces(Mission& m, Commander& bot, unsigned side, const Strategy& plan, ArmyReport& report, int age, int reserve);
UnitMask GuardOutposts(Mission& m, Commander& bot, unsigned side, const ArmyReport& report,
	UnitMask reserves, int budget);
void CommandSquads(Mission& m, Commander& bot, unsigned side, const Strategy& plan,
	const ArmyReport& report, const ExitPlan& exit, int age);
