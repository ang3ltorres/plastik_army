#include "../mission.hpp"
#include "../simulation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

using simplegl::Vec3;
constexpr float pi = std::numbers::pi_v<float>;

unsigned SquadMember::Seat() const
{
	if (!tank || tank->Remote()) return 0;
	return unsigned(std::ranges::find(tank->crew,this)-tank->crew.begin());
}

void Tank::ArrangeCrew()
{
	// Stable promotion preserves boarding order on exits and disconnects.
	std::array<SquadMember*,4> ordered{};
	unsigned n = 0;
	for (bool human : {true,false})
		for (auto* member : crew)
			if (member && bool(member->pilot)==human) ordered[n++] = member;
	crew = ordered;
}

void Mission::SetCrew(SquadMember& member, Tank* tank)
{
	if (auto* parked = member.tank)
	{
		parked->crew[member.Seat()] = nullptr;
		parked->ArrangeCrew();
		if (!parked->crew[0])
		{
			parked->drive.Stop();
			parked->patrol.previous = parked->patrol.target = parked->patrol.position;
			parked->patrol.previous_heading = parked->patrol.heading;
			parked->RememberPose();
		}
	}
	member.tank = tank;
	if (!tank) return;
	const auto seat = std::ranges::find(tank->crew,nullptr);
	if (unsigned(seat-tank->crew.begin())>=tank->Seats()) throw std::logic_error("Vehicle crew overflow");
	*seat = &member;
	tank->ArrangeCrew();
	member.soldier->Park();
}

static constexpr float boardingRange = 7.f;

// Search from empty vehicles so a fully crewed battle needs no infantry
// searches. Rebuild assignments in stable order without keeping vehicle
// pointers alive between scans. Only one Grunt approaches each driver seat.
void Mission::RecruitDrivers()
{
	constexpr float radius = 10.f*cellSize;
	for (auto& member : roster) member.boardGoal.reset();
	for (const auto& body : map.tanks)
	{
		auto& vehicle = *body.actor;
		if (!vehicle.armor || vehicle.Remote() || vehicle.crew[0] || vehicle.drive.flying) continue;
		const auto point = vehicle.patrol.position;
		if (point.y-map.yard.Surface(point).y>1.f) continue;
		const auto pass = Access(vehicle.team);
		const auto bay = map.navigation.NearestOpen(point,pass);
		if (GroundDistance(bay,point)>boardingRange) continue;
		const unsigned first = unsigned(vehicle.team)*teamSize;
		SquadMember* driver = nullptr;
		float nearest = radius*radius;
		for (unsigned i=first;i<first+teamSize;++i)
		{
			auto& member = roster[i];
			if (!member.enlisted || member.tank || member.pilot || member.boardGoal ||
				commanders[unsigned(vehicle.team)].contact.Assigned(int(i-first)) ||
				member.soldier->rank!=Rank::Grunt || !member.soldier->Active() || member.soldier->glue.Stuck() ||
				member.soldier->facility>=0 || member.soldier->swing.Busy() || member.ServiceGoal() ||
				member.order.hold || member.order.Yielding()) continue;
			const auto feet = member.Position();
			const auto delta = feet-point;
			const float distance = delta.x*delta.x+delta.z*delta.z;
			if (distance>nearest || (driver && distance==nearest)) continue;
			// Do not divert a player's explicit march across the map.
			if (Human(unsigned(vehicle.team)) && member.order.commanded &&
				distance>boardingRange*boardingRange) continue;
			if (!map.navigation.ClearSegment(feet,bay,pass))
			{
				const auto& route = map.navigation.Distances(map.navigation.Index(bay),pass);
				if (route[unsigned(map.navigation.Index(feet))]==std::numeric_limits<NavigationGrid::Distance>::max()) continue;
			}
			driver = &member;
			nearest = distance;
		}
		if (!driver) continue;
		const auto feet = driver->Position();
		if (nearest>boardingRange*boardingRange || std::abs(feet.y-point.y)>2 ||
			!map.navigation.ClearSegment(feet,point,pass))
		{
			driver->boardGoal = bay;
			continue;
		}

		SetCrew(*driver,&vehicle);
		driver->soldier->brain = {};
		auto& order = driver->order;
		if (!order.commanded && !order.patrol && order.escort<0 && order.focus<0 && order.structure<0)
			order.goal = point;
		else if (!vehicle.Airborne())
			order.goal = Ground(order.goal,true,vehicle.RoutePass());
		order.approach = order.returnApproach = -1;
		if (vehicle.Collector()) vehicle.haul = {.returning=vehicle.cargo==Tank::capacity};
	}
}

void Mission::Board(Player& player)
{
	const int controlled = player.controlled;
	if (controlled<0) return;
	auto& member = roster[unsigned(controlled)];
	if (member.soldier->facility>=0 || player.glue.Stuck() || player.swing.Busy()) return;
	auto* tank = member.tank;
	if (tank && tank->Remote()) { Notify("Remote control   /   Tab returns to command"); return; }
	if (!tank)
	{
		float nearest = boardingRange;
		for (auto& body : map.tanks)
		{
			auto* candidate = body.actor;
			if (candidate->team!=player.team || !candidate->armor || candidate->Remote() || candidate->drive.flying ||
				(candidate->crew[0] && candidate->crew[0]->soldier->facility>=0) ||
				candidate->crew[candidate->Seats()-1] || candidate->patrol.position.y-map.yard.Surface(candidate->patrol.position).y>1) continue;
			const float distance = GroundDistance(player.character.feet(),candidate->patrol.position);
			if (distance<nearest) { tank = candidate; nearest = distance; }
		}
	}
	if (member.tank)
	{
		const auto p = tank->patrol.position;
		if (tank->drive.flying) { Notify("Wait for landing"); return; }
		if (p.y-map.yard.Surface(p).y > 1) { Notify("Land first  /  hold Ctrl"); return; }
		const Vec3 side{sim::cos(tank->patrol.heading),0,-sim::sin(tank->patrol.heading)};
		const float clearance = tank->kind == VehicleKind::Plane ? 6.25f : 4.f;
		for (float offset : {clearance,-clearance})
		{
			auto exit = map.yard.Surface(p + side*offset);
			if (map.navigation.blocked[unsigned(map.navigation.Index(exit))]) continue;
			SetCrew(member,nullptr);
			player.mounted = false;
			player.character.respawn(exit+Vec3{0,0.1f,0});
			player.ClearInput();
			return;
		}
		Notify("Exit blocked");
	}
	else if (tank)
	{
		SetCrew(member,tank);
		player.mounted = true;
		player.character.set_external_position({0,-120,0});
		player.yaw = pi-tank->patrol.heading-tank->turret_yaw;
		player.pitch = tank->pitch;
		if (member.Seat()>=2) player.yaw = pi-tank->patrol.heading+(member.Seat()==2 ? -pi/2 : pi/2);
	}
	else Notify("Approach a grounded friendly vehicle with a free seat");
}
