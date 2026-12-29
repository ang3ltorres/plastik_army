#include "logistics.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <cmath>

using simplegl::Vec3;

// Look down the next stretch of a route, not toward the final destination.
// A stationary ally can vacate the lane without replacing its guard order.
bool Mission::ClearLane(int index, Vec3 travel)
{
	const float length = sim::hypot(travel.x,travel.z);
	if (length < 0.01f) return true;
	const auto& mover = roster[unsigned(index)];
	const bool worker = mover.tank && mover.tank->Worker();
	bool clearAhead = true;
	const auto from = mover.Position();
	const float remaining = GroundDistance(from,mover.ServiceGoal().value_or(mover.order.goal));
	const Vec3 forward{travel.x/length,0,travel.z/length};
	const Vec3 side{-forward.z,0,forward.x};
	// An ally only yields within a metre of its own goal. Reject distant
	// goals before fetching feet from Jolt. Length + half width + 1 is a
	// conservative bound on either world axis, even on a diagonal.
	const float footLength = mover.tank ? 10.f : 2.f;
	const float footWidth = mover.tank ? 3.f : .85f;
	const float vehicleLength = worker ? std::min(22.f,length+3.f) : 10.f;
	constexpr float vehicleWidth = 6.f;
	const int first = index/teamSize*teamSize;
	const bool skipCaptain = !mover.tank && Captain(first);
	for (int i = first+int(skipCaptain); i < first+teamSize; ++i)
	{
		auto& ally = roster[unsigned(i)];
		auto& order = ally.order;
		const bool passing = worker && ally.tank;
		if (order.yieldUntil && !passing) continue;
		const float lookAhead = ally.tank ? vehicleLength : footLength;
		const float halfWidth = ally.tank ? vehicleWidth : footWidth;
		if (!order.yieldUntil)
		{
			const float reach = lookAhead+halfWidth+1;
			if (std::abs(order.goal.x-from.x)>reach || std::abs(order.goal.z-from.z)>reach) continue;
		}
		if (i==index || ally.pilot || (pilots.size()==1 && ally.selected) ||
			ally.work || order.repair>=0 || order.patrol || order.clearing) continue;
		if (!ally.Alive() || ally.Passenger() || ally.soldier->facility>=0) continue;
		// A parked aircraft must wait for a flight order. Otherwise a
		// passenger walking up to board can make it take off to yield.
		if (ally.tank && (ally.tank->Airborne() || (ally.tank->Collector() && ally.tank->haul.automatic))) continue;
		const auto at = ally.Position();
		const auto delta = at-from;
		const float ahead = simplegl::dot(delta,forward);
		const float across = simplegl::dot(delta,side);
		const bool large = ally.tank || mover.tank;
		// A parked tank needs time to turn before it can pull clear. Look
		// only along the current leg, and wait if it is already very close.
		if (order.yieldUntil)
		{
			// The last half-second is also used for return-to-post retries.
			// A blocked return must never hold the passing worker forever.
			if (order.yieldUntil>ticks+30 && ahead>0 && ahead<=length+3 && ahead<9 && std::abs(across)<7.5f)
				clearAhead = false;
			continue;
		}
		if (ahead <= 0 || ahead > lookAhead || ahead > remaining + (large ? 5.5f : 0.6f) ||
			std::abs(across)>halfWidth || GroundDistance(at,order.goal) > 1.f) continue;

		// Test the oriented hull, so troops walking alongside it leave it alone.
		if (ally.tank)
		{
			const auto& [hull,turret] = ally.tank->colliders;
			std::optional<std::size_t> hit;
			// A tank can clip the blade or bed without touching the center
			// line. Probe the nearest part of the worker's swept width.
			auto probe = from+Vec3{0,.85f,0};
			auto ray = forward*4.f;
			if (passing)
			{
				const auto& box = mover.tank->parts.chassis;
				const float half = std::max(-box.min.x,box.max.x);
				probe = probe+side*std::clamp(across,-half,half);
				ray = forward*ahead;
				ray.y = delta.y;
			}
			const std::span<const std::size_t> own = mover.tank ? mover.tank->colliders : std::span<const std::size_t>{};
			(void)map.physics.cast_ray(probe,ray,&hit,own);
			if (hit != hull && hit != turret) continue;
		}
		const auto& grid = ally.tank ? tracks : map.navigation;
		const auto pass = ally.RoutePass();
		const auto makeRoom = [&](Vec3 point) {
			const auto goal = grid.Position(grid.Index(point));
			if (GroundDistance(point,goal)>1.5f || !grid.ClearSegment(at,goal,pass)) return false;
			order.yieldPoint = goal;
			order.yieldUntil = ticks + (large ? 240 : 90);
			if (passing && ahead<9) clearAhead = false;
			return true;
		};
		const auto preferred = across>=0 ? side : side*(-1.f);
		if (passing)
		{
			// Measure clearance from the lane, not from the parked tank.
			// Prefer its own side and try the shoulder past a narrow gap.
			const auto lane = at-side*across;
			for (const auto verge : {preferred,preferred*(-1.f)})
				if (makeRoom(lane+verge*10) || makeRoom(lane+verge*8) ||
					makeRoom(lane+verge*8+forward*14)) break;
		}
		else
		{
			const auto offset = preferred*(large ? 10.f : 2.f);
			if (!makeRoom(at+offset)) makeRoom(at-offset);
		}
	}
	return clearAhead;
}

// Clear the next few metres of a blocked lane. Keep the task and queue,
// asking a friendly AI driver to use a reachable shoulder briefly.
static bool PullOff(Mission& m, SquadMember& ally, const Tank& driver, Vec3 from, Vec3 end, float clearance)
{
	const auto at = ally.Position();
	const auto away = at-driver.patrol.position;
	const auto lane = end-from;
	const float inv = 1.f/std::max(.01f,dot(lane,lane));
	const auto separation = [&](Vec3 point) {
		const auto d = point-from;
		return GroundDistance(d,lane*std::clamp(dot(d,lane)*inv,0.f,1.f));
	};
	const float before = separation(at);
	if (before>=clearance) return false;
	const auto& vehicle = *ally.tank;
	const auto pass = vehicle.RoutePass();
	const auto& road = m.tracks;
	const auto grid = road.Index(at);
	const auto job = m.projects.find(ally.order.clearing);
	const auto reserved = [&](Vec3 p) {
		if (job==m.projects.end()) return false;
		const auto delta = p-job->second.point;
		return std::max(std::abs(delta.x),std::abs(delta.z))<HalfFootprint(job->second.type)+vehicle.spec.clearance+1;
	};
	// In a single-file lane the only passing place can be outside the
	// walls. Back out on the centre line before steering onto the verge.
	const auto bay = [&](int shoulder) {
		const auto continues = [&](int stride) {
			return grid>=stride && unsigned(grid+stride)<road.blocked.size() &&
				(road.blocked[unsigned(grid-stride)] & road.blocked[unsigned(grid+stride)] & narrowRoad);
		};
		const bool x = continues(1), z = continues(road.width);
		const Vec3 axis = (x!=z ? x : std::abs(away.x)>std::abs(away.z)) ?
			Vec3{std::copysign(1.f,away.x),0,0} : Vec3{0,0,std::copysign(1.f,away.z)};
		const Vec3 side{axis.z,0,-axis.x};
		const auto origin = road.Blocked(unsigned(grid),pass) ? road.NearestOpen(at,pass) : road.Position(grid);
		const auto start = origin+side*(float(shoulder)*road.step);
		if (shoulder && (!road.Contains(start) || !road.ClearSegment(origin,start,pass))) return false;
		const auto offset = side*(std::ceil((clearance+1.f)/road.step)*road.step);
		for (float d=road.step;d<=64;d+=road.step)
		{
			const auto turn = start+axis*d;
			if (!road.Contains(turn) || road.Blocked(unsigned(road.Index(turn)),pass)) break;
			if (road.Blocked(unsigned(road.Index(turn)),pass & ~narrowRoad)) continue;
			for (const auto spot : {turn+offset,turn-offset})
			{
				if (reserved(spot) || separation(spot)<clearance || !road.Contains(spot) || !road.ClearSegment(turn,spot,pass & ~narrowRoad) ||
					m.driving.Occupied(m.map,vehicle,spot,vehicle.patrol.heading)) continue;
				ally.order.yieldPoint = road.Position(road.Index(spot));
				// A fast scout must wait for a slower tank to emerge.
				const float speed = std::min(driver.patrol.speed,vehicle.patrol.speed);
				ally.order.yieldUntil = m.ticks+150+int(60*d/speed);
				return true;
			}
		}
		return false;
	};
	const bool narrow = road.blocked[unsigned(grid)] & narrowRoad;
	if (narrow && bay(0)) return true;
	float best = 1000;
	Vec3 stop;
	for (int z=-5;z<=5;++z)
		for (int x=-5;x<=5;++x)
		{
			const auto cell = grid+z*road.width+x;
			if (unsigned(cell)>=road.blocked.size() || road.Blocked(unsigned(cell),pass & ~narrowRoad)) continue;
			const auto p = road.Position(cell);
			const auto d = p-at;
			const float length2 = dot(d,d);
			if (length2>=best || length2>130 || length2<4) continue;
			if (reserved(p)) continue;
			// An open spot on the far side of the blocked driver is useless
			// if the first step toward it would drive through that driver.
			if (dot(away,d)<0) continue;
			const float space = separation(p);
			if (space<=before+.5f) continue;
			const float shortage = std::max(clearance+.75f-space,0.f);
			const float cost = length2+shortage*shortage*36;
			if (cost>=best || !road.ClearSegment(at,p,pass) || m.driving.Occupied(m.map,vehicle,p,vehicle.patrol.heading)) continue;
			best = cost;
			stop = p;
		}
	if (best>=1000) return (!narrow && bay(0)) || bay(-1) || bay(1);
	ally.order.yieldPoint = stop;
	ally.order.yieldUntil = m.ticks+90;
	return true;
}

// The unload sequence follows a fixed track. Let traffic leaving the
// deck pass before giving up steering, even at a single-ended depot.
bool GiveWayAtRamp(Mission& mission, SquadMember& driver, const Building& depot)
{
	const auto here = driver.Position();
	const auto right = Front(depot.facing+1);
	const auto ahead = dot(here-depot.point,right)>0 ? right*-1 : right;
	const auto half = mission.map.halfWidth[unsigned(VehicleKind::Truck)];
	for (const auto& u : std::span(mission.roster).subspan(unsigned(depot.side)*Mission::teamSize,Mission::teamSize))
	{
		if (&u==&driver || !u.tank || u.tank->Airborne() || !u.Alive() || u.Passenger()) continue;
		const auto other = u.Position();
		const auto d = other-here;
		const auto radius = mission.map.turningRadius[unsigned(u.tank->kind)];
		const float side = dot(other-depot.point,Front(depot.facing))-Passage::lane;
		if (dot(d,ahead)<0 || dot(d,ahead)>radius+5 || std::abs(side)>radius+half) continue;
		if (PullOff(mission,driver,*u.tank,other,other-ahead*10,half+radius+1.5f)) return true;
	}
	return false;
}

void Mission::ClearTraffic(int index)
{
	auto& driver = roster[unsigned(index)];
	const auto& t = *driver.tank;
	const auto& path = t.patrol;
	const bool passage = driver.soldier->facility>=0;
	auto from = path.position, end = path.target;
	if (passage)
	{
		const auto& b = buildings[unsigned(driver.soldier->facility)];
		const auto& p = b.passage;
		end = p.end;
		if (b.type==Structure::Depot)
		{
			const auto right = Front(b.facing+1);
			const auto forward = dot(p.start-b.point,right)>0 ? right*-1 : right;
			from = b.point+Front(b.facing)*Passage::lane+forward*Passage::bedOffset;
			if (p.tick<Passage::approach) end = p.start;
		}
	}
	else
	{
		// Two hulls can rock against each other without making progress.
		// Compare both the last step and the last half-second of travel.
		const float progress = GroundDistance(driver.tank->trafficSample,from);
		driver.tank->trafficSample = from;
		if (driver.pilot || path.target==from ||
			(GroundDistance(path.previous,from)>.065f && progress>.25f)) return;
		if (driver.order.Yielding() && (path.heading!=path.previous_heading ||
			path.routeGoal!=driver.order.yieldPoint)) return;
		// A vehicle may have to reverse to line up with a gap. In that
		// case it needs the space behind, even if its next bend is ahead.
		if (!t.bends.empty() && dot(t.bends.back()-from,end-from)>0) end = t.bends.back();
		const auto length = GroundDistance(from,end);
		if (length<.1f) return;
		if (length>10) end = from+(end-from)*(10.f/length);
	}
	const int first = index/teamSize*teamSize;
	for (int i=first;i<first+teamSize;++i)
	{
		auto& ally = roster[unsigned(i)];
		if (index==i || !ally.tank || !ally.Alive() || ally.tank->Airborne() || ally.Passenger() ||
			ally.pilot || ally.soldier->facility>=0 || ally.order.yieldUntil>ticks+30) continue;
		const auto& other = *ally.tank;
		const auto at = ally.Position();
		if (ally.order.Yielding() && GroundDistance(other.patrol.previous,at)>.065f) continue;
		const auto d = at-from;
		const float reach = map.turningRadius[unsigned(t.kind)]+map.turningRadius[unsigned(other.kind)]+.35f;
		if (!passage && (dot(d,d)>reach*reach || (other.haul.progress && !ally.order.clearing))) continue;
		// A reversing driver may need the trailing vehicle to move
		// before its rear corner can clear the turn.
		if (!passage && !driver.order.Yielding() && dot(d,end-from)<=0 &&
			(path.heading!=path.previous_heading || path.position!=path.previous)) continue;
		// Queue behind a driver going the same way. Asking the front
		// vehicle to pull over at the entrance blocks a whole column.
		if (!passage && !driver.order.Yielding() && dot(end-from,at-other.patrol.previous)>0 &&
			GroundDistance(other.patrol.previous,at)>.065f) continue;
		if (passage && dot(d,d)>24*24) continue;
		// The work face was chosen before the site was cleared. A truck
		// can be parked there until construction starts. Use another face
		// instead of waiting on each other.
		if (driver.work && ally.order.clearing==driver.work &&
			GroundDistance(driver.order.goal,ally.order.yieldPoint)<t.spec.clearance+other.spec.clearance)
		{
			const auto goal = driver.order.goal;
			if (ApproachSite(driver,projects.at(driver.work),driver.work) && driver.order.goal!=goal) break;
		}
		if (PullOff(*this,ally,t,from,end,reach) && !passage) break;
	}
}
