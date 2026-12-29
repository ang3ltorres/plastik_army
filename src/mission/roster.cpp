#include "../mission.hpp"
#include "../simulation.hpp"

#include <algorithm>
#include <cstddef>
#include <string>

using simplegl::Vec3;

void Mission::KillSelected(unsigned side, UnitMask mask)
{
	if (phase!=Phase::Live) return;
	int killed = 0;
	for (unsigned i=side*teamSize; i<(side+1)*teamSize; ++i)
	{
		auto& member = roster[unsigned(i)];
		if (member.Passenger() || member.pilot || !mask.Contains(unsigned(i%teamSize)) || !member.Alive()) continue;
		member.selected = false;
		// Use normal casualty handling without rewarding the previous attacker.
		if (auto* vehicle = member.tank)
		{
			vehicle->attacker = vehicle->team;
			vehicle->Damage(vehicle->armor);
		}
		else
		{
			auto& unit = *member.soldier;
			unit.attacker = unit.team;
			unit.lastHit = {};
			unit.Kill();
		}
		++killed;
	}
	if (killed) Notify(std::to_string(killed)+(killed==1 ? " unit lost" : " units lost"));
}

SquadMember* Mission::Deploy(unsigned side, Recruitment order, Vec3 point, Vec3 rally)
{
	auto& force = armies[side];
	if (force.eliminated) return nullptr;
	// Slot zero belongs to Sarge, even during his recovery countdown.
	auto first = roster.begin()+std::ptrdiff_t(side)*teamSize;
	auto free = std::find_if(first+1,first+teamSize,[](const auto& u){ return !u.enlisted; });
	if (free==first+teamSize) return nullptr;
	auto& member = *free;
	auto& unit = *member.soldier;
	unit.rank = order.rank;
	unit.material = order.vehicle ? 0 : order.Cost();
	unit.ResetAt(point,double(ticks)/60);
	unit.brain = {};
	unit.animation.phase_offset = double(free-roster.begin())*1.367;
	unit.heading = sim::atan2(Front(map.Facing(side,0)).x,Front(map.Facing(side,0)).z);
	unsigned group = order.rank==Rank::Radio ? 0u : 2u;
	member.refillUntil = 0;
	if (order.vehicle)
	{
		const auto kind = *order.vehicle;
		auto& vehicle = map.SpawnVehicle(Team(side),kind,point);
		// Remote vehicles use a roster slot for orders, without a dismountable driver.
		if (vehicle.Remote()) { member.tank = &vehicle; unit.Park(); }
		else SetCrew(member,&vehicle);
		group = vehicle.Medic() ? 9 : vehicle.Collector() ? 8 :
			kind==VehicleKind::Halftrack || vehicle.Robot() ? 4 : 3+unsigned(kind);
		member.order = {rally};
		if (vehicle.Builder()) ++force.builders;
		else if (vehicle.Combat()) ++force.purchases;
	}
	else
	{
		unit.parked = false;
		member.order = {rally};
	}
	member.automaticGroup = GroupBit(group);
	member.groups = member.automaticGroup & ~savedGroups[side];
	if (side==Side() && order.rank!=Rank::Paratrooper)
	{
		auto message = std::string(order.Name())+" ready";
		if (member.groups) message += "   /   Group "+std::to_string(group);
		else if (order.rank==Rank::Radio) message += "   /   Z to select";
		Notify(message);
	}
	member.enlisted = true;
	++force.strength;
	++force.deployments;
	return &member;
}

void Mission::Casualty(unsigned id)
{
	auto& member = roster[id];
	auto& unit = *member.soldier;
	auto& force = armies[id/teamSize];
	// A later recruit reusing this slot must not inherit its assignment.
	auto& bot = commanders[id/teamSize];
	const auto keep = ~(UnitMask::One(id%teamSize));
	bot.raid.units &= keep;
	bot.raid.strikers &= keep;
	bot.contact.units &= keep;
	for (auto& post : bot.posts) post.units &= keep;
	auto* tank = member.tank;
	Leave(member);
	const bool passenger = member.Passenger();
	const auto attacker = tank ? tank->attacker : member.Actor().attacker;
	if (unit.rank==Rank::Radio) CancelCall(int(id),true);
	member.LeaveWork();
	if (auto* pilot = member.pilot)
		LoseControl(*pilot,tank ? tank->patrol.position : pilot->fallen.value_or(member.Position()));
	if (!passenger && attacker!=unit.team && !armies[unsigned(attacker)].eliminated)
	{
		auto& foe = armies[unsigned(attacker)];
		++foe.kills;
	}
	if (tank) map.Spill(tank->patrol.position,unit.material,TeamColor(unit.team));
	if (tank && tank->Builder()) --force.builders;
	--force.strength;
	if (unit.rank==Rank::Sarge && force.Site(Facility::HQ).built) force.sargeWait = 30.f;
	unit.health = 0;
	unit.brain = {};
	unit.Park();
	// A recruit can take this slot before the next production tick.
	for (auto& site : force.sites)
		if (site.rallyLeader==int(id)) site.rallyLeader = -1;
	member = {};
	member.soldier = &unit;
	for (auto& other : roster)
	{
		if (other.order.focus==int(id))
		{
			if (other.order.commanded && !other.order.patrol) other.order = {other.Position()};
			else other.order.focus = -1;
		}
		if (other.order.escort==int(id)) other.order = {other.Position()};
	}
}
