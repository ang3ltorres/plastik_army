#include "mission.hpp"
#include "simulation.hpp"

#include <cmath>
#include <numbers>

using simplegl::Vec3;

static float Ease(float t)
{
	t = std::clamp(t,0.f,1.f);
	return t*t*(3-2*t);
}

void Mission::Enter(SquadMember& member, std::size_t index, Vec3 start, Vec3 end)
{
	auto& b = buildings[index];
	auto& unit = *member.soldier;
	auto* vehicle = member.tank;
	if (vehicle) vehicle->drive.Stop();
	unit.facility = int(index);
	const auto axis = end-start;
	const float angle = sim::atan2(axis.x,axis.z);
	b.passage = {int(&member-roster.data()),0,start,end,angle};
	if (b.type==Structure::Depot)
		b.passage.heading = vehicle->patrol.heading;
	else if (vehicle)
	{
		auto& path = vehicle->patrol;
		path.previous = path.position = path.target = start;
		path.previous_heading = path.heading = angle;
	}
	else
	{
		unit.character.set_external_position(start);
		unit.heading = angle;
	}
}

void Mission::Leave(SquadMember& member)
{
	auto& unit = *member.soldier;
	if (unit.facility<0) return;
	auto& b = buildings[unsigned(unit.facility)];
	if (b.type==Structure::Depot)
	{
		auto& truck = *member.tank;
		truck.tipping = 0;
		truck.haul = {.assigned=truck.haul.assigned,.returning=truck.cargo>0};
		member.order = {truck.patrol.position};
	}
	else if (!member.tank) unit.motion = Motion::Standing;
	b.passage = {};
	unit.facility = -1;
}

// Only the registered occupant inside the footprint goes down with the
// building. A truck approaching the ramp or already past it can drive away.
void Mission::DestroyPassage(Building& b)
{
	if (b.passage.slot<0) return;
	auto& member = roster[unsigned(b.passage.slot)];
	const auto d = member.Position()-b.point;
	Leave(member);
	if (std::max(std::abs(d.x),std::abs(d.z))>HalfFootprint(b.type)) return;
	if (member.tank) member.tank->Damage(member.tank->armor);
	else member.Actor().Kill();
}

// One fixed clock drives both the visible machinery and the real unit.
// No duplicate display actor, and no AI steering through a factory wall.
void Mission::AdvancePassage(SquadMember& member)
{
	auto& unit = *member.soldier;
	auto& b = buildings[unsigned(unit.facility)];
	auto& p = b.passage;
	auto* tank = member.tank;
	const int tick = ++p.tick;
	const bool depot = b.type==Structure::Depot;
	const auto front = Front(b.facing);
	int duration = tank ? Passage::vehicle : Passage::infantry;
	Vec3 at;
	float heading = p.heading;
	if (depot)
	{
		auto& truck = *tank;
		auto& haul = truck.haul;
		const auto nozzle = b.point+front*Passage::lane;
		const auto right = Front(b.facing+1);
		const auto forward = right*(dot(p.start-b.point,right)>0 ? -1.f : 1.f);
		const float facing = sim::atan2(forward.x,forward.z);
		heading += std::remainder(facing-heading,2*std::numbers::pi_v<float>)*Ease(float(tick)/23);
		const auto stop = nozzle+forward*Passage::bedOffset;
		const int cycle = tick-Passage::approach;
		duration = Passage::approach+Passage::unload+Passage::departure;
		if (cycle<=0)
		{
			// Align to the deck before reaching the posts, even if the
			// navigation grid sent us to an off-center approach cell.
			at = p.start+(stop-p.start)*Ease(float(tick)/Passage::approach);
			at = at+front*(dot(nozzle-at,front)*Ease(float(tick)/32));
		}
		else if (cycle<=Passage::unload)
		{
			at = stop;
			haul.progress = cycle;
			const auto mouth = map.structures[unsigned(Structure::Depot)].Intake(float(tick));
			haul.beam = b.point+right*mouth.x-front*mouth.z+Vec3{0,mouth.y,0};
			truck.tipping = .12f*Ease(float(cycle)/38)*Ease(float(Passage::unload-cycle)/36);
			if (cycle==Passage::unload)
			{
				auto& force = armies[unsigned(b.side)];
				if (truck.cargoKind==ResourceKind::Energy)
				{
					b.deliveredEnergy += truck.cargo;
					force.energy += truck.cargo;
					force.deliveredEnergy += truck.cargo;
				}
				else
				{
					b.delivered += truck.cargo;
					force.plastik += truck.cargo;
					force.delivered += truck.cargo;
					force.lastPlastikDelivery = ticks;
				}
				for (unsigned side=0;side<vision.size();++side)
					if (side==unsigned(b.side) || (vision[side].Visible(b.point) && vision[side].Visible(at)))
						b.lastDelivery[side] = ticks;
				++force.trips;
				sounds.push_back({SoundEvent::Deposit,at});
				truck.cargo = haul.progress = 0;
			}
		}
		else
		{
			at = stop+(p.end-stop)*Ease(float(cycle-Passage::unload)/Passage::departure);
			at = at+front*(dot(nozzle-at,front)*Ease(float(duration-tick)/32));
		}
		const float x = std::abs(dot(at-b.point,right));
		// Feet of the ramp are flush with terrain, the deck is 60 cm up.
		const float lift = Ease((8.f-x)/4.f);
		at.y = std::lerp(map.yard.Surface(at).y,b.point.y+.6f,lift);
	}
	else
	{
		const int delay = b.type==Structure::Garage ? 26 : tank ? 0 : 14;
		const float t = std::clamp(float(tick-delay)/float(duration-delay),0.f,1.f);
		const float travel = t*t*(2-t);
		at = p.start+(p.end-p.start)*travel;
		const float deck = b.type==Structure::Garage ? 1.f : b.type==Structure::Airfield ? .12f : .4f;
		at.y = std::lerp(b.point.y+deck,p.end.y,Ease((travel-.36f)/.56f));
		if (!tank)
		{
			unit.motion = t>0 ? Motion::Running : Motion::Standing;
			unit.character.set_external_position(at);
		}
	}
	if (tank)
	{
		auto& path = tank->patrol;
		path.previous = path.position;
		path.previous_heading = path.heading;
		// Pause the exit animation with the actual vehicle. A driver
		// crossing a ramp has the same solid hull as a free driver.
		if (!tank->Airborne() && (path.position!=at || path.heading!=heading) &&
			driving.Occupied(map,*tank,at,heading))
		{
			// A truck entirely outside the ramp can steer around a
			// blocked entrance or exit marker under normal control.
			if (depot && (tick<=Passage::approach || tick>Passage::approach+Passage::unload))
			{
				const auto& box = tank->parts.chassis;
				const float along = std::abs(dot(path.position-b.point,Front(b.facing+1)));
				if (along>HalfFootprint(b.type)+std::max(-box.min.z,box.max.z) &&
					!tracks.Blocked(unsigned(tracks.Index(path.position)),tank->RoutePass()))
				{
					Leave(member);
					return;
				}
			}
			--p.tick;
			return;
		}
		path.heading = heading;
		path.position = path.target = at;
	}
	if (tick>=duration) Leave(member);
}
