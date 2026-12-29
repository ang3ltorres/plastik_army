#include "../mission.hpp"

#include <algorithm>
#include <string>
#include <utility>

void Mission::Notify(std::string message)
{
	notice = std::move(message);
	noticeTime = 2.8f;
}

void Mission::Plan()
{
	// Major changes wake all commanders, staggered over four simulation ticks.
	for (unsigned i=0;i<commanders.size();++i)
	{
		auto& bot = commanders[i];
		bot.nextSquads = 0;
		bot.nextThink = ticks+1+int(i);
	}
}

// Keep these phases in lockstep on every peer. Defenses use the current
// sight grid, factories deliver before orders, and casualties precede victory.
void Mission::Tick(float dt)
{
	++ticks;
	noticeTime -= dt;
	map.shots.clear();
	UpdateVision();
	AdvanceSwings();
	for (unsigned side=0;side<armies.size();++side)
		if (!armies[side].calls.empty()) UpdateCalls(side);
	UpdateDoors();
	UpdateDefenses();
	UpdateFactories(dt);
	if (ticks%30==0) ServiceTents();
	UpdateDrops();
	if (!mines.empty() && ticks%4==0) Sweep();
	for (unsigned side=0;side<armies.size();++side)
	{
		if (Human(side) || armies[side].eliminated) continue;
		auto& bot = commanders[side];
		if (ticks>=bot.nextThink) bot.Update(*this,side);
		if (bot.contact.enemy>=0 && ticks>=bot.contact.next) bot.Respond(*this,side);
	}
	if (!projects.empty()) Work();
	Fuses();
	if (ticks%12==0) RecruitDrivers();
	UpdateUnits(dt);
	ResolveOutcome();
}

void Mission::UpdateUnits(float dt)
{
	PerArmy<UnitRates> rates;
	for (unsigned side=0;side<armies.size();++side) rates[side] = armies[side].supplies.Rates(ticks);
	for (auto& pilot : pilots) if (pilot->controlled>=0)
	{
		pilot->rates = rates[unsigned(pilot->team)];
		pilot->Tick(dt);
	}
	driving.IndexVehicles(map);
	Targets targets;
	for (int i = 0; i < int(roster.size()); ++i)
	{
		auto& member = roster[unsigned(i)];
		if (!member.enlisted) continue;
		auto& unit = *member.soldier;
		auto* tank = member.tank;
		if (!member.Alive())
		{
			Casualty(unsigned(i));
			continue;
		}
		auto& order = member.order;
		const auto side = unsigned(i/teamSize);
		unit.rates = rates[side];
		if (tank) tank->rates = rates[side];
		// Clear lost targets even in midair or on a skipped decision tick.
		if (order.structure>=0 && !Spotted(side,buildings[unsigned(order.structure)])) order.structure = -1;
		if (order.focus>=0 && !Spotted(side,roster[unsigned(order.focus)])) order.focus = -1;
		// Returning to command hands steering back on touchdown. Let an
		// unpiloted jump finish before the route or a depot can move the hull.
		if (tank && tank->drive.flying)
		{
			if (!member.pilot && !member.Passenger())
			{
				driving.Drive(*this,*tank,0,dt);
				if (!tank->drive.flying)
				{
					tank->drive.Stop();
					if (!order.commanded) order.goal = tank->patrol.target = tank->patrol.position;
				}
			}
			continue;
		}
		// After yielding for construction, a guard whose post became a
		// building stays outside instead of walking back in.
		if (order.clearing)
		{
			const auto it = projects.find(order.clearing);
			if (member.pilot || it==projects.end() || !it->second.assigned || it->second.progress)
			{
				order.clearing = 0;
				if (Captain(i)) order.commanded = true;
				const auto& grid = tank ? tracks : map.navigation;
				if (!member.work && grid.Blocked(unsigned(grid.Index(order.goal)),member.RoutePass()))
					order.goal = order.yieldPoint;
			}
		}
		const bool decide = (ticks+i)%6==0;
		if (decide && unit.facility<0 && !member.pilot && !member.Passenger())
		{
			const bool returning = member.clinicGoal.has_value();
			SeekClinic(member);
			if (returning && !member.clinicGoal && Captain(i) && !order.commanded && !tank)
			{
				unit.brain.velocity = {};
				unit.motion = Motion::Standing;
			}
		}
		if (!member.clinicGoal && unit.facility<0 && tank && tank->Collector() && !order.Yielding()) Haul(member);
		if (unit.facility>=0)
		{
			if (tank && !tank->Airborne() && (ticks+i)%12==0) ClearTraffic(i);
			AdvancePassage(member);
			continue;
		}
		// Stagger searches and payments across the roster. Construction,
		// direct control and temporary clearance always take precedence.
		if (tank && tank->Builder() && member.autoRepair && !member.clinicGoal && !member.work && !member.pilot &&
			!order.Yielding() && (ticks+i)%15==0) Repair(member);
		if (tank && tank->Medic() && (ticks+i)%90==0) Assist(*tank);
		if (member.pilot || member.Passenger()) continue;
		// The human captain keeps the player's stance and loadout while idle.
		if (Captain(i) && !member.clinicGoal && !member.order.commanded && !member.order.Yielding() &&
			!(tank && (tank->Collector() || tank->kind==VehicleKind::Plane))) continue;
		unit.brain.cooldown -= dt*unit.rates.fire;
		if (decide) Act(i,targets);
		if (tank)
		{
			if (tank->Airborne())
			{
				const auto floor = map.yard.Surface(tank->patrol.position).y;
				tank->Approach(tank->patrol.target,dt,floor,member.ammoGoal.has_value(),member.clinicGoal && !order.Yielding());
			}
			else
			{
				const bool detouring = order.Yielding() || member.ServiceGoal() || armies[side].supplies.runner==i ||
					commanders[side].contact.units.Contains(unsigned(i%teamSize));
				const float seconds = dt*tank->glue.Speed()*tank->rates.move;
				const float cruise = detouring ? 1.f : order.throttle;
				driving.MoveVehicle(*this,*tank,seconds,cruise,order.Yielding());
				if ((ticks+i)%30==0) ClearTraffic(i);
			}
		}
	}
}

void Mission::ResolveOutcome()
{
	// Keep seat order intact until every casualty has been accounted for.
	for (auto& army : armies) army.purchases = 0;
	for (auto& body : map.tanks)
	{
		if (!body.actor->armor)
		{
			if (body.actor->crew[0]) body.actor->crew = {};
		}
		else if (body.actor->Combat()) ++armies[unsigned(body.actor->team)].purchases;
	}
	// Resolve after every impact this tick, including simultaneous HQ losses.
	// An eliminated host still runs the match for the surviving LAN teams.
	const auto survivors = std::ranges::count(armies,false,&Force::eliminated);
	if (!survivors) phase = Phase::Draw;
	else if (survivors==1)
		phase = armies[Side()].eliminated ? Phase::Defeat : Phase::Victory;
}
