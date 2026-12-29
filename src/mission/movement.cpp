#include "../mission.hpp"
#include "../simulation.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>

using simplegl::Vec3;

NavigationGrid& Mission::PreviewTracks()
{
	routePreview.blocked = tracks.blocked;
	routePreview.passes = tracks.passes;
	routePreview.fields.clear();
	return routePreview;
}

Vec3 Mission::Ground(Vec3 point, bool tank, unsigned pass) const
{
	const auto& grid = tank ? tracks : map.navigation;
	point.y = 0;
	return grid.NearestOpen(point,pass);
}

// Only divert a stalled walker. Jolt knows which part actually stopped
// the capsule, including high wings and low tracks that a waist ray misses.
static void PassObstacle(Mission& mission, Marksman& unit, Vec3 feet, unsigned pass)
{
	auto& map = mission.map;
	auto& brain = unit.brain;
	const float speed = sim::hypot(brain.velocity.x,brain.velocity.z);
	if (speed<.1f) return;
	const auto travel = brain.velocity*(1.f/speed);
	const Vec3 side{travel.z,0,-travel.x};
	const auto steer = [&](Vec3 point) {
		brain.waypoint = point;
		const auto delta = point-feet;
		brain.velocity = delta*(speed/std::max(.1f,sim::hypot(delta.x,delta.z)));
		brain.jump = false;
	};
	// If the tail stops the retreat, take the sideways leg early.
	// Planning a fresh retreat here would send us back into the wing.
	if (brain.sidestep)
	{
		const auto edge = *brain.sidestep;
		brain.sidestep.reset();
		if (map.navigation.ClearSegment(feet,edge,pass))
		{
			steer(edge);
			return;
		}
	}
	const auto skirt = [&](Vec3 center,float width,float back = 0) {
		const float lateral = dot(center-feet,side);
		const float near = lateral<0 ? width : -width;
		// Back out from between a wing and the tail before moving sideways.
		const auto start = back>1 ? feet-travel*back : feet;
		if (back>1 && (!map.yard.Contains(start) || !map.navigation.ClearSegment(feet,start,pass))) return;
		for (const float edge : {near,-near})
		{
			const auto corner = feet+side*(lateral+edge)-travel*back;
			if (!map.yard.Contains(corner) || !map.navigation.ClearSegment(start,corner,pass)) continue;
			if (back>1) brain.sidestep = corner;
			steer(back>1 ? start : corner);
			return;
		}
	};
	if (const auto hit = unit.character.blocking_box(travel))
	{
		for (const auto& body : map.tanks)
		{
			if (body.hull!=*hit && body.turret!=*hit) continue;
			const auto& tank = *body.actor;
			if (!tank.armor) return;
			const float heading = tank.patrol.heading;
			const Vec3 front{sim::sin(heading),0,sim::cos(heading)}, right{front.z,0,-front.x};
			const auto& model = tank.parts;
			const auto center = tank.patrol.position+front*model.hull_center.z+right*model.hull_center.x;
			const float width = std::abs(dot(front,side))*model.half_extent.z+
				std::abs(dot(right,side))*model.half_extent.x+1.6f;
			const float depth = std::abs(dot(front,travel))*model.half_extent.z+
				std::abs(dot(right,travel))*model.half_extent.x;
			skirt(center,width,std::max(0.f,depth+.5f-dot(center-feet,travel)));
			return;
		}
		return;
	}
	// Other walkers are characters, separate from the vehicle colliders.
	const auto first = unsigned(unit.team)*Mission::teamSize;
	for (const auto& ally : std::span(mission.roster).subspan(first,Mission::teamSize))
	{
		if (ally.tank || ally.soldier==&unit || !ally.Alive()) continue;
		const auto offset = ally.Position()-feet;
		if (dot(offset,offset)>1.4f || dot(offset,travel)<.25f) continue;
		skirt(feet+offset,2.5f);
		return;
	}
}

static void DriveGround(Tank& tank, NavigationGrid& roads, Vec3 goal)
{
	auto& path = tank.patrol;
	const auto from = path.position;
	const auto pass = tank.RoutePass();
	auto& bends = tank.bends;
	const bool changed = path.routeGoal!=goal || tank.roadVersion!=roads.version;
	// A player can park inside the turning margin. PlanRoad already
	// starts from the closest lane. Aim down its first leg instead of
	// trying to turn sideways on the spot to reach the sample centre.
	const bool blocked = !changed && !bends.empty() && !roads.Blocked(unsigned(roads.Index(from)),pass) &&
		!roads.ClearSegment(from,bends.back(),pass);
	if (changed || blocked)
	{
		path.routeGoal = goal;
		tank.roadVersion = roads.version;
		if (roads.Blocked(unsigned(roads.Index(goal)),pass)) goal = roads.NearestOpen(goal,pass);
		const NavigationGrid::Stop stop{goal};
		roads.PlanRoad(from,{&stop,1},pass,&bends);
	}
	// Straighten a turn as soon as the next leg is visible. An unreachable
	// order waits for a road change instead of searching again every tick.
	while (bends.size()>1 && roads.ClearSegment(from,bends[bends.size()-2],pass)) bends.pop_back();
	path.target = bends.empty() ? from : bends.back();
}

// A temporary order for supplies, a pickup or a counterattack may
// differ from the original order kept by this roster entry.
void Mission::AdvanceOrder(int index, Order& order, Vec3 feet)
{
	auto& member = roster[unsigned(index)];
	auto* tank = member.tank;
	const auto pass = member.RoutePass();
	// Another crew may have closed the path while leaving the actual work
	// spot open. Reconsider the other faces before circling the new wall.
	if (tank && tank->Builder() && &order==&member.order && !order.Yielding() &&
		(member.work || order.repair>=0) && tank->roadVersion!=tracks.version &&
		GroundDistance(feet,order.goal)>1.1f && !tracks.ClearSegment(feet,order.goal,tank->RoutePass()))
	{
		if (member.work)
		{
			if (!ApproachSite(member,projects.at(member.work),member.work)) AdvanceQueue(member);
		}
		else if (!SendToRepair(member,order.repair)) member.StopRepair();
	}
	// Use physical arrival, never the zero steering distance used while
	// firing. A fighter circles at 14 m and cannot reach its orbit center.
	if (!order.waypoints.empty() && !order.Yielding())
	{
		const float radius = !tank ? 1.6f : tank->kind==VehicleKind::Plane ? 17.f : 3.f;
		const auto& grid = tank ? tracks : map.navigation;
		const bool flying = tank && tank->Airborne();
		if (!flying && grid.Blocked(unsigned(grid.Index(order.goal)),pass))
			order.goal = Ground(order.goal,tank!=nullptr,pass);
		if (GroundDistance(feet,order.goal)<=radius)
		{
			const auto next = order.waypoints.front();
			order.waypoints.erase(order.waypoints.begin());
			order.goal = flying ? next.goal : Ground(next.goal,tank!=nullptr,pass);
			order.approach = next.approach;
			order.attackMove = next.attackMove;
			member.breach = {};
		}
	}
	if (order.yieldUntil && ticks >= order.yieldUntil)
	{
		order.yieldUntil = 0;
		// Wait for the last squad member before pulling back into the lane.
		// A collector has a new pickup or ramp to reach after yielding.
		// Waiting for an entire queue to leave the ramp would deadlock it.
		const int first = index/teamSize*teamSize;
		const bool busy = member.work || order.repair>=0 || (tank && tank->Collector() && tank->haul.automatic) ||
			(tank && (order.Marching() || GroundDistance(feet,order.goal)>14.f));
		bool occupied = !busy && tank && driving.Occupied(map,*tank,order.goal,tank->patrol.heading);
		for (int i = first; !busy && i < first+teamSize; ++i)
		{
			const auto& other = roster[unsigned(i)];
			if (i==index || (tank && other.tank) || !other.Alive() || other.Passenger()) continue;
			const float radius = (tank ? tank->spec.clearance : .5f)+(other.tank ? other.tank->spec.clearance : .5f);
			if (GroundDistance(Position(i),order.goal)<radius) { occupied = true; break; }
		}
		if (occupied)
		{
			if (!order.clearing) order.yieldPoint = feet;
			order.yieldUntil = ticks+30;
		}
		// A human captain skips AI updates while idle. Keep steering
		// through the return trip so the last walking input can stop.
		else if (Captain(index)) order.commanded = true;
	}
	if (order.escort>=0)
	{
		const auto& leader = roster[unsigned(order.escort)];
		if (!leader.Alive()) order = {feet};
		else
		{
			const auto destination = leader.Position()+order.anchor;
			if (GroundDistance(destination,order.goal)>3.f) order.goal = Ground(destination,tank!=nullptr,pass);
		}
	}
}

void Mission::FollowOrder(int index, Order& order, Vec3 feet, float distance, bool engaged)
{
	auto& member = roster[unsigned(index)];
	auto& unit = *member.soldier;
	auto* tank = member.tank;
	const auto pass = member.RoutePass();
	// A patrol can swap its destination during this update.
	const auto& goal = order.Yielding() ? order.yieldPoint : order.goal;
	if (order.patrol && !order.Yielding() && distance < 2)
	{
		std::swap(order.anchor,order.goal);
		std::swap(order.approach,order.returnApproach);
	}
	const int approach = order.Yielding() ? -1 : order.approach;
	if (Captain(index) && !order.Yielding() && !engaged && !order.patrol && order.escort<0 &&
		order.focus<0 && order.structure<0 && distance<.9f && !(tank && tank->Airborne()))
		order.commanded = false;
	if (tank)
	{
		auto& path = tank->patrol;
		if (tank->kind==VehicleKind::Plane) path.target = goal;
		else if (distance < (order.yieldUntil ? .2f : 1.f)) path.target = feet;
		else if (tank->Airborne()) path.target = goal;
		else
		{
			const auto previousTarget = path.target;
			DriveGround(*tank,tracks,goal);
			if (!order.Yielding() && !ClearLane(index,path.target-feet)) path.target = feet;
			else driving.Steer(*this,*tank,previousTarget);
		}
	}
	else
	{
		if (!ArmyMen::StanceFor(unit.motion).upright) (void)unit.TrySetMotion(Motion::Standing);
		if (unit.rank==Rank::Sarge && unit.equipped_weapon==Weapon::None)
			unit.Equip(Spec(unit.rank).weapon);
		const bool sprint = member.clinicGoal || distance>=12;
		const auto motion = distance<.9f ? Motion::Standing : sprint ? Motion::Running : Motion::Walking;
		unit.motion = motion;
		if (motion == Motion::Standing) unit.brain.velocity = {};
		else
		{
			const float speed = ArmyMen::StanceFor(motion).move_speed;
			unit.brain.Navigate(map.navigation,feet,goal,motion==Motion::Running ? speed*unit.pace : speed,approach,pass);
			if (unit.brain.jump && distance>3 && !order.Yielding())
				PassObstacle(*this,unit,feet,pass);
			const auto v = unit.brain.velocity;
			if (!order.Yielding()) ClearLane(index,v);
			if (simplegl::dot(v,v)>.0001f)
			{
				unit.brain.facing = sim::atan2(v.x,v.z);
				unit.brain.turning = true;
			}
		}
	}
}
