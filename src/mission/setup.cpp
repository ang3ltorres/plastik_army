#include "../mission.hpp"
#include "../simulation.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <memory>

using simplegl::Vec3;

// Two of Hill's toys occupy the default depot pad. Slide the pad toward
// the field in whole cells, one column in from the base's wall line.
static Vec3 DepotPad(const Map& map, unsigned side)
{
	const auto forward = Front(map.Facing(side,0)), right = Front(map.Facing(side,1));
	const auto pad = map.Home(side)-forward*4-right*18;
	constexpr float clearance = HalfFootprint(Structure::Depot)+fleet[unsigned(VehicleKind::Truck)].clearance;
	const auto& yard = map.yard;
	for (int i=0;i<=8;++i)
	{
		const auto p = i ? pad+(forward*float(i)+right)*cellSize : pad;
		if (!yard.Contains(p,clearance)) break;
		const auto blocks = [&](const Resource& site) {
			const auto d = site.shape.center-p;
			return std::abs(d.x)<site.shape.half.x+clearance && std::abs(d.z)<site.shape.half.z+clearance;
		};
		if (std::ranges::none_of(yard.resources,blocks)) return p;
	}
	return pad;
}

Mission::Mission(Map& world, unsigned count, const MatchSetup& settings, unsigned players, Team start, bool resume) :
	map(world), drops(std::max(4u,map.yard.rules.padCount)), armies(map.starts.size()), vision(armies.size()),
	roster(armies.size()*teamSize), participants(players), setup(settings), tracks(map.navigation),
	routePreview(map.navigation), commanders(armies.size())
{
	PrepareRoads();
	if (!resume) DeployBases(count,players,start);
	CreatePilots(count);
	ConfigureTeams(start);
	for (auto& sight : vision)
	{
		sight.bases.resize(armies.size());
		sight.Initialize(int(map.yard.extent));
	}
	if (resume)
	{
		// Loading provides every soldier, vehicle and structure. Running the
		// opening economy here would issue free crews and duplicate bodies.
		for (unsigned i=0;i<roster.size();++i) roster[i].soldier = map.units[i];
		return;
	}
	for (unsigned i = 0; i < roster.size(); ++i)
	{
		auto& member = roster[i];
		auto& unit = *map.units[i];
		const unsigned side = i/teamSize, slot = i%teamSize;
		member.soldier = &unit;
		member.enlisted = int(slot) < armies[side].strength;
		if (!member.enlisted && !unit.parked) unit.Park();
		unit.pace = .45f;
		unit.rank = slot==0 ? Rank::Sarge : Rank::Grunt;
		unit.material = member.enlisted ? Spec(unit.rank).price : 0;
		if (unit.rank==Rank::Sarge)
		{
			unit.health = unit.MaxHealth();
			unit.Equip(Spec(unit.rank).weapon);
		}
		unit.heading = sim::atan2(Front(map.Facing(side,0)).x,Front(map.Facing(side,0)).z);
		member.order.goal = member.Position();
		member.groups = member.automaticGroup = slot==0 ? 128u : slot <= 2 ? 1u : 2u;
		member.selected = !side && member.enlisted && unit.rank!=Rank::Sarge;
	}
	// All sides get one piloted truck, so the economy is working at launch.
	for (unsigned side=0;side<armies.size();++side)
	{
		if (armies[side].eliminated) continue;
		const auto truck = Ground(map.Home(side)-Front(map.Facing(side,1))*8,true,TruckAccess(Team(side)));
		Deploy(side,{VehicleKind::Truck},truck,truck);
		// Three infantry already exist. Issue a grunt for every additional
		// field player once, never manufacture replacement lives on death.
		const int soldiers = std::popcount(players&setup.Slots(side))-1;
		for (int i=Map::initialInfantry;i<soldiers;++i)
		{
			const auto point = Ground(map.Home(side)+Front(map.Facing(side,0))*9+
				Front(map.Facing(side,1))*(float(i-Map::initialInfantry)*2-3),false,Access(Team(side)));
			Deploy(side,{.rank=Rank::Grunt},point,point);
		}
	}
	AssignSoldiers(true);
	UpdateVision();
	noticeTime = 0;
}

void Mission::DeployBases(unsigned count, unsigned players, Team start)
{
	for (unsigned side=0;side<armies.size();++side)
	{
		const auto team = Team(side);
		auto& army = armies[side];
		const bool human = count==1 ? team==start : (players&setup.Slots(unsigned(team)))!=0;
		if (!human && setup.bots[unsigned(team)]==MatchSetup::closed)
		{
			army.eliminated = true;
			army.strength = army.plastik = army.energy = 0;
			continue;
		}
		army.plastik = setup.plastik<0 ? map.yard.rules.plastik : setup.plastik;
		army.energy = setup.energy<0 ? map.yard.rules.energy : setup.energy;
		Construct(unsigned(team),Structure::Depot,DepotPad(map,unsigned(team)));
	}
	for (unsigned side=0;side<armies.size();++side)
		if (!armies[side].eliminated) Construct(side,Structure::HQ,map.Headquarters(Team(side)));
	RefreshRoutes();
}

void Mission::CreatePilots(unsigned count)
{
	for (unsigned slot=unsigned(pilots.size());slot<count;++slot)
	{
		pilots.push_back(std::make_unique<Player>(map.physics,Team(setup.teams[slot])));
		pilots.back()->character.set_external_position({0,-120,0});
	}
}

void Mission::ConfigureTeams(Team startingTeam)
{
	const bool solo = pilots.size()==1;
	if (solo) participants = 1u<<unsigned(startingTeam);
	for (unsigned i=0;i<pilots.size();++i)
	{
		auto& player = *pilots[i];
		player.team = solo ? startingTeam : Team(setup.teams[i]);
		player.character.set_collision_groups(Access(player.team));
	}
}
