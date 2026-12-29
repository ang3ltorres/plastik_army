#include "mission.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

using simplegl::Vec3;

unsigned DrivingGrid::Tile(float p) const
{
	return unsigned(std::clamp(int(p+extent)/tile,0,int(width)-1));
}

void DrivingGrid::Clear()
{
	for (auto& cell : cells) cell.clear();
	for (auto& cell : props) cell.clear();
	for (auto& cell : openings) cell.clear();
}

void DrivingGrid::Add(unsigned index, const Building& building)
{
	// Index by every tile a driver's pivot could occupy at contact.
	// Even the tank's farthest hull corner lies within five metres.
	const auto p = building.point;
	const float reach = (building.door ? building.Radius() : HalfFootprint(building.type))+6;
	for (auto z=Tile(p.z-reach);z<=Tile(p.z+reach);++z)
		for (auto x=Tile(p.x-reach);x<=Tile(p.x+reach);++x)
			cells[z*width+x].push_back(index);
}

void DrivingGrid::Add(const Obstacle& box)
{
	const auto reach = box.half+Vec3{6,0,6};
	const auto lo = box.center-reach, hi = box.center+reach;
	for (auto z=Tile(lo.z);z<=Tile(hi.z);++z)
		for (auto x=Tile(lo.x);x<=Tile(hi.x);++x)
			props[z*width+x].push_back(box);
}

void DrivingGrid::Add(Opening opening)
{
	const auto p = opening.center;
	for (auto z=Tile(p.z-12);z<=Tile(p.z+12);++z)
		for (auto x=Tile(p.x-12);x<=Tile(p.x+12);++x)
			openings[z*width+x].push_back(opening);
}

// Rebuild just the occupied tiles once per tick. The margin covers the
// longest look-ahead and a full step. Read live poses in spawn order so
// later drivers also see the vehicles that have already moved this tick.
void DrivingGrid::IndexVehicles(const Map& map)
{
	for (auto i : active) traffic[i].clear();
	active.clear();
	indexed = 0;
	if (map.tanks.size()<12) return;
	indexed = map.tanks.size();
	for (unsigned i=0;i<indexed;++i)
	{
		const auto& tank = *map.tanks[i].actor;
		if (tank.Airborne() || !tank.armor) continue;
		const auto p = tank.patrol.position;
		for (auto z=Tile(p.z-17);z<=Tile(p.z+17);++z)
			for (auto x=Tile(p.x-17);x<=Tile(p.x+17);++x)
			{
				const auto cell = z*width+x;
				if (traffic[cell].empty()) active.push_back(cell);
				traffic[cell].push_back(i);
			}
	}
}

static void EachVehicle(const DrivingGrid& grid, const Map& map, const Tank& driver, Vec3 at, auto visit)
{
	const auto check = [&](const Tank& tank) {
		if (&tank!=&driver && tank.armor && !tank.Airborne()) visit(tank);
	};
	if (grid.indexed!=map.tanks.size())
	{
		// Small fleets and direct driving outside a mission tick.
		for (const auto& body : map.tanks) check(*body.actor);
	}
	else
		for (auto i : grid.traffic[grid.Tile(at.z)*grid.width+grid.Tile(at.x)]) check(*map.tanks[i].actor);
}

// Line up before the front bumper enters a tight opening. Keep the hull
// parallel to the lane until its rear has passed the end of the wall.
static bool Align(const Mission& m, Tank& tank, Vec3 previousTarget, std::span<const DrivingGrid::Opening> nearby)
{
	auto& path = tank.patrol;
	const auto p = path.position;
	const auto travel = path.target-p;
	const auto bit = ChassisBit(tank.kind);
	// Integrating the patrol's cosine throttle over a quarter turn
	// gives an approach distance of speed / turn_speed.
	const auto& box = tank.parts.chassis;
	const float rear = std::max(-box.min.z,box.max.z)+m.tracks.step*.5f;
	const float lead = std::round((rear+path.speed/path.turn_speed)/m.tracks.step)*m.tracks.step;
	float nearest = 11.f;
	for (const auto& opening : nearby)
	{
		if (!((opening.alongX | opening.alongZ) & bit)) continue;
		const bool alongX = opening.alongX & bit;
		const Vec3 axis = alongX ? Vec3{std::copysign(1.f,travel.x),0,0} : Vec3{0,0,std::copysign(1.f,travel.z)};
		const Vec3 right{axis.z,0,-axis.x};
		const auto delta = opening.center-p;
		const float distance = dot(travel,axis);
		const float ahead = dot(delta,axis), across = dot(delta,right);
		// The rear of the vehicle may still be in the previous lane
		// while the driver is already aiming down a perpendicular one.
		if (ahead<0 && std::abs(dot(travel,right))>distance) continue;
		if (distance<.01f || ahead<=-rear || ahead>nearest || ahead>distance+m.tracks.step*.5f) continue;
		const float along = std::clamp(ahead/distance,0.f,1.f);
		if (std::abs(across-dot(travel,right)*along)>m.tracks.step*.5f) continue;
		// On a diagonal approach the driver may already be beside the
		// opening. Pull back to the center line before committing to it.
		// Keep going once the driver has lined up. A corner touching
		// cover can nudge it off centre while it finishes the turn.
		const auto prior = previousTarget-opening.center;
		const auto approach = prior+axis*lead;
		// At a corner the centre of the approach cell can be just
		// inside the turning hull. Start turning once the bumper stops.
		const auto moved = p-path.previous;
		const bool stopped = dot(moved,moved)<.00001f && std::abs(path.heading-path.previous_heading)<.001f &&
			std::abs(dot(approach,axis))<.015f && std::abs(dot(approach,right))<.015f &&
			std::abs(across)<.25f && std::abs(ahead-lead)<m.tracks.step*.5f;
		const bool crossing = dot(prior,axis)>=0 && std::abs(dot(prior,right))<.015f;
		const bool nearEntry = (m.tracks.blocked[unsigned(m.tracks.Index(p))]&narrowRoad) ||
			std::abs(ahead-lead)<m.tracks.step;
		const bool parallel = nearEntry && std::abs(across)<.7f &&
			std::abs(dot(axis,{sim::sin(path.heading),0,sim::cos(path.heading)}))>.92f;
		const bool entering = !stopped && (ahead>lead+.01f ||
			(ahead>=0 && !crossing && !parallel && std::abs(across)>.015f));
		const float stop = entering ? ahead-lead : std::min(std::max(distance,ahead),ahead+lead);
		auto target = m.map.yard.Surface(p+axis*stop+right*across);
		// A driver already nose-to-nose on the deck cannot pull back
		// through the other vehicle. Straighten toward the opening.
		if (entering && stop<0 && m.driving.Occupied(m.map,tank,target,path.heading))
			target = opening.center;
		if (m.tracks.ClearSegment(p,target,tank.RoutePass()))
		{
			nearest = ahead;
			path.target = target;
		}
	}
	return nearest<11.f;
}

std::span<const unsigned> DrivingGrid::Nearby(Vec3 p) const
{
	return cells[Tile(p.z)*width+Tile(p.x)];
}

struct Contact
{
	Vec3 normal{};
	float depth{};
};

struct Chassis
{
	Vec3 front, right, offset, half;

	Chassis(const Tank& tank, Vec3 forward) : front(forward), right{forward.z,0,-forward.x}
	{
		const auto& box = tank.parts.chassis;
		const auto center = (box.min+box.max)*.5f;
		half = (box.max-box.min)*.5f;
		offset = right*(-center.x)+front*(-center.z);
	}

	// Both rectangles can be turned. Resolve the smallest overlap on
	// their four axes, preserving travel parallel to the contacted face.
	void Check(Contact& hit, Vec3 next, Vec3 center, Vec3 across, float x, float z) const
	{
		const Vec3 along{-across.z,0,across.x};
		const auto delta = next+offset-center;
		// The two pairs of perpendicular axes share the same two projections.
		const float c = std::abs(dot(right,across)), s = std::abs(dot(front,across));
		const std::array extent{x+half.x*c+half.z*s, z+half.x*s+half.z*c,
			half.x+x*c+z*s, half.z+x*s+z*c};
		const std::array axes{across,along,right,front};
		Vec3 normal{};
		float depth = 1e6f;
		for (unsigned i=0;i<axes.size();++i)
		{
			const auto n = axes[i];
			const float d = dot(delta,n);
			const float overlap = extent[i]-std::abs(d);
			if (overlap<=hit.depth) return;
			if (overlap>=depth) continue;
			depth = overlap;
			normal = d<0 ? n*-1 : n;
		}
		hit = {normal,depth};
	}
};

static void CheckBox(Contact& hit, const Chassis& hull, Vec3 next, const Obstacle& box)
{
	const auto d = next-box.center;
	if (std::abs(d.x)<box.half.x+6 && std::abs(d.z)<box.half.z+6)
		hull.Check(hit,next,box.center,{1,0,0},box.half.x,box.half.z);
}

static void CheckBuilding(Contact& hit, const Chassis& hull, Vec3 next, const Building& b, const Mission& mission, Team team)
{
	const auto delta = next-b.point;
	const float reach = (b.door ? b.Radius() : HalfFootprint(b.type))+6;
	if (std::abs(delta.x)>reach || std::abs(delta.z)>reach) return;
	if (b.door)
	{
		const auto axis = WallGrid::Direction(b.facing);
		const float scale = Door::Stretch(b.facing);
		if (b.side!=int(team) || !b.door->Open())
			hull.Check(hit,next,b.point,axis,Door::opening*scale,Door::panelDepth);
		for (float sign : {-1.f,1.f})
		{
			const auto post = b.point+axis*((Door::span+Door::opening)*.5f*scale*sign);
			hull.Check(hit,next,post,axis,(Door::span-Door::opening)*.5f*scale,Door::postDepth);
		}
		return;
	}
	if (b.type==Structure::Depot)
	{
		for (const auto& part : b.DepotParts()) CheckBox(hit,hull,next,part);
		return;
	}
	if (b.type==Structure::Wall)
	{
		// In plan view a straight run is one rectangle, even on a
		// hillside. Only bends and intersections need separate arms.
		constexpr float width = WallLayout::halfWidth;
		const auto links = mission.walls.Links(b.point);
		const auto span = [links](unsigned d) {
			// Include the matching arm on the neighbour. The midpoint
			// is not an exposed edge for a bumper to catch on.
			const float step = cellSize*(d%2 ? std::numbers::sqrt2_v<float> : 1.f);
			return links & (1u<<d) ? step-WallLayout::inner : step*.5f+WallLayout::overlap;
		};
		const auto first = unsigned(std::countr_zero(b.wall));
		if (b.wall==(0x11u<<first))
		{
			const auto axis = WallGrid::Direction(first);
			const float positive = span(first), negative = span(first+4);
			hull.Check(hit,next,b.point+axis*((positive-negative)*.5f),axis,(positive+negative)*.5f,width);
			return;
		}
		hull.Check(hit,next,b.point,{1,0,0},width,width);
		for (unsigned bits=b.wall;bits;bits &= bits-1)
		{
			const auto d = unsigned(std::countr_zero(bits));
			const auto axis = WallGrid::Direction(d);
			const float length = (span(d)-WallLayout::inner)*.5f;
			hull.Check(hit,next,b.point+axis*(WallLayout::inner+length),axis,length,width);
		}
		return;
	}
	CheckBox(hit,hull,next,b.footprint);
}

static void CheckVehicle(Contact& hit, const Chassis& hull, Vec3 next, const Tank& other)
{
	const auto& path = other.patrol;
	const auto delta = next-path.position;
	if (delta.x*delta.x+delta.z*delta.z>=100) return;
	const Chassis body(other,{sim::sin(path.heading),0,sim::cos(path.heading)});
	hull.Check(hit,next,path.position+body.offset,body.right,body.half.x,body.half.z);
}

bool DrivingGrid::Occupied(const Map& map, const Tank& driver, Vec3 point, float heading) const
{
	const Chassis hull(driver,{sim::sin(heading),0,sim::cos(heading)});
	Contact hit;
	EachVehicle(*this,map,driver,point,[&](const Tank& other){ CheckVehicle(hit,hull,point,other); });
	return hit.depth>0;
}

// Start turning as the bumper reaches the next lane. Waiting for the
// pivot to arrive first can pin a long vehicle against a diagonal wall.
static bool RoundBend(const NavigationGrid& roads, Tank& tank)
{
	const auto& box = tank.parts.chassis;
	const float lead = std::max(-box.min.z,box.max.z);
	if (tank.bends.size()<2 || lead<=roads.step) return false;
	const auto bend = tank.bends.back();
	if (!(roads.blocked[unsigned(roads.Index(bend))]&narrowRoad)) return false;
	const auto exit = tank.bends[tank.bends.size()-2]-bend;
	const float length = sim::hypot(exit.x,exit.z);
	if (length<.1f) return false;
	const auto axis = exit*(1.f/length);
	const auto to = bend-tank.patrol.position;
	const float along = dot(to,axis);
	const auto gap = to-axis*along;
	const float across = sim::hypot(gap.x,gap.z);
	if (along>=roads.step || across>=lead) return false;
	// Advance the steering point along the exit as the hull turns.
	tank.patrol.target = bend+axis*std::min(length,(lead-across)*2);
	return true;
}

void DrivingGrid::Steer(const Mission& m, Tank& tank, Vec3 previousTarget) const
{
	auto& path = tank.patrol;
	const auto from = path.position;
	const float turn = m.map.turningRadius[unsigned(tank.kind)];
	// Merge before the turn. Closing on the same corner from two sides
	// can force both bumpers into the opening at once. Nearest goes first.
	if (tank.bends.size()>1 && !(tank.crew[0] && tank.crew[0]->order.Yielding()))
	{
		const auto to = tank.bends.back()-from;
		const float distance = dot(to,to);
		bool wait = false;
		EachVehicle(*this,m.map,tank,from,[&](const Tank& other) {
			if (wait || tank.team!=other.team || other.bends.empty()) return;
			if (!other.Remote() && (!other.crew[0] || other.crew[0]->pilot || other.crew[0]->soldier->facility>=0)) return;
			const bool merging = other.bends.back()==tank.bends.back();
			const auto d = other.patrol.position-from;
			const float limit = turn+m.map.turningRadius[unsigned(other.kind)]+2+path.speed/path.turn_speed;
			if (dot(d,d)>limit*limit) return;
			const auto next = tank.bends.back()-other.patrol.position;
			const float ahead = dot(next,next);
			if (!merging)
			{
				if (ahead>64 || other.bends.size()!=1 || other.patrol.target==other.patrol.position ||
					dot(to,d)<=0 || dot(to,other.patrol.routeGoal-other.patrol.position)<=0) return;
				wait = true;
			}
			else wait = ahead<distance || (ahead==distance && other.colliders[0]<tank.colliders[0]);
		});
		if (wait) { path.target = from; return; }
	}
	if (RoundBend(m.tracks,tank)) return;
	const auto& nearby = openings[Tile(from.z)*width+Tile(from.x)];
	if (!nearby.empty() && Align(m,tank,previousTarget,nearby)) return;
	const auto leg = path.target-from;
	const float length = sim::hypot(leg.x,leg.z);
	if (length<.1f) return;
	const Vec3 axis{leg.x/length,0,leg.z/length}, right{axis.z,0,-axis.x};
	const float half = m.map.halfWidth[unsigned(tank.kind)];
	float nearest = std::min(length+turn,turn+10.f);
	EachVehicle(*this,m.map,tank,from,[&](const Tank& other) {
		if (other.crew[0] && other.crew[0]->order.Yielding()) return;
		const auto& p = other.patrol;
		const auto delta = p.position-from;
		const float ahead = dot(delta,axis);
		if (ahead<.05f || ahead>=nearest) return;
		const float across = dot(delta,right);
		const float radius = m.map.turningRadius[unsigned(other.kind)];
		if (std::abs(across)>radius+half+.25f) return;
		const Chassis box(other,{sim::sin(p.heading),0,sim::cos(p.heading)});
		const float clear = std::abs(dot(box.right,right))*box.half.x+std::abs(dot(box.front,right))*box.half.z+half+.25f;
		if (std::abs(across)>=clear) return;
		const auto v = p.target-p.position;
		const float moving = sim::hypot(v.x,v.z);
		if (moving>.1f)
		{
			if (dot(axis,v)>.8f*moving || across*dot(v,right)>.25f*moving) return;
			if (std::abs(dot(v,right))>.5f*moving && across>.1f && dot(delta,v)<0) return;
		}
		if (tank.Robot() && tank.team!=other.team) return;
		if (tank.Collector() && other.Collector() && tank.haul.returning && other.team==tank.team) return;
		// A passing driver only changes the next short steering target.
		// Keep the original bends and the player's actual order intact.
		const float side = across>.1f ? -1.f : 1.f;
		for (float offset : {side,-side})
		{
			const auto lateral = right*(across+offset*(clear+.5f));
			const auto goal = from+axis*std::max(0.f,ahead-turn)+lateral;
			if (!m.tracks.ClearSegment(from,goal,tank.RoutePass())) continue;
			path.target = m.map.yard.Surface(goal);
			nearest = ahead;
			break;
		}
	});
}

static bool FitChassis(const Mission& mission, const Tank& tank, const Chassis& hull,
	std::span<const unsigned> nearby, std::span<const Obstacle> props, Vec3& next)
{
	const auto team = tank.team;
	// Bounded retries handle corners. If the vehicle cannot fit while
	// steering between two obstacles, retain the last valid pose.
	Vec3 last{};
	for (int pass=0;;++pass)
	{
		// Resolve the deepest contact first. A shallow hit on the end of
		// an adjacent section must not push the bumper back along a seam.
		Contact hit;
		for (auto index : nearby)
			CheckBuilding(hit,hull,next,mission.buildings[index],mission,team);
		for (const auto& link : mission.wires)
		{
			if (link.side==unsigned(team)) continue;
			const auto d = next-link.center;
			if (std::abs(d.x)>link.half+6 || std::abs(d.z)>link.half+6) continue;
			hull.Check(hit,next,link.center,link.axis,link.half,.18f);
		}
		for (const auto& box : props) CheckBox(hit,hull,next,box);
		EachVehicle(mission.driving,mission.map,tank,next,[&](const Tank& other){ CheckVehicle(hit,hull,next,other); });
		if (hit.depth==0) break;
		if (pass==3) return false;
		// In a wedge, resolving the second contact straight along its
		// normal can undo the first. Slide along the first face, limiting
		// the correction to 25 cm when the faces are nearly parallel.
		const float depth = hit.depth+.001f;
		const float cosine = dot(last,hit.normal);
		const float sine2 = 1.f-cosine*cosine;
		constexpr float maxSlide = .25f;
		if (cosine<-.01f && sine2*maxSlide*maxSlide>depth*depth)
			next = next+(hit.normal-last*cosine)*(depth/sine2);
		else next = next+hit.normal*depth;
		last = hit.normal;
	}
	return true;
}

static void RideDeck(const Building& depot, Vec3& next)
{
	const auto offset = next-depot.point;
	const float x = std::abs(dot(offset,Front(depot.facing+1))), z = dot(offset,Front(depot.facing));
	if (depot.Ready() && z>=1.97f && z<=5.91f && x<5.92f)
		next.y = std::lerp(next.y,depot.point.y+.59f,std::min(1.f,(5.92f-x)/3.94f));
}

void DrivingGrid::MoveVehicle(const Mission& mission, Tank& tank, float seconds, float cruise, bool pullingOff) const
{
	auto& path = tank.patrol;
	// Back up for short pull-offs and in tight passages. A U-turn can
	// wedge a truck diagonally between walls that it cleared on the way in.
	const auto delta = path.target-path.position;
	const auto cell = unsigned(mission.tracks.Index(path.position));
	bool reverse = false;
	if (pullingOff || (mission.tracks.blocked[cell] & narrowRoad))
	{
		const float behind = -sim::sin(path.heading)*delta.x-sim::cos(path.heading)*delta.z;
		reverse = behind>0 && behind*behind>.25f*(delta.x*delta.x+delta.z*delta.z);
	}
	path.Update(seconds,cruise,reverse);
	if (path.position==path.previous && path.heading==path.previous_heading) return;

	// A smoothed leg can pass closer to a corner than a cell center.
	// Use the manual driver's oriented hull on both straight runs and turns.
	const unsigned tileIndex = Tile(path.position.z)*width+Tile(path.position.x);
	const auto& nearby = cells[tileIndex];
	const auto& boxes = props[tileIndex];
	if (!nearby.empty() || !boxes.empty() || !mission.wires.empty() || mission.map.tanks.size()>1)
	{
		const Chassis hull(tank,{sim::sin(path.heading),0,sim::cos(path.heading)});
		if (!FitChassis(mission,tank,hull,nearby,boxes,path.position))
		{
			// A driver may have parked in a slot too narrow for a U-turn.
			// Keep the last heading and back out until a turn fits again.
			path.heading = path.previous_heading;
			const Vec3 axis{sim::sin(path.heading),0,sim::cos(path.heading)};
			const float step = path.speed*seconds*cruise;
			const float along = dot(path.target-path.previous,axis);
			path.position = path.previous+axis*std::clamp(along,-step,step);
			if (!FitChassis(mission,tank,Chassis(tank,axis),nearby,boxes,path.position))
				path.position = path.previous;
			// Pinned between a moving hull and a corner, let the driver
			// slide along the contact with its last legal orientation.
			const auto moved = path.position-path.previous;
			if (dot(moved,moved)<.00001f)
			{
				const Vec3 side{axis.z,0,-axis.x};
				auto slide = path.previous+side*std::clamp(dot(delta,side),-step*.2f,step*.2f);
				if (FitChassis(mission,tank,Chassis(tank,axis),nearby,boxes,slide))
					path.position = slide;
			}
		}
	}
	path.position = mission.map.yard.Surface(path.position);
	for (auto index : nearby)
		if (mission.buildings[index].type==Structure::Depot) RideDeck(mission.buildings[index],path.position);
}

// Chase a speed rather than snapping to it. Counter-throttle brakes first.
// Grade accelerates a rolling vehicle downhill, but a parked one stays put.
void GroundDrive::Control(float throttle, float steer, bool nitro, float cruise,
	float steering, float grade, bool wheeled, float dt)
{
	boosting = nitro && throttle>0 && !depleted && cruise>0 && (flying ? speed>0 : speed>=0);
	const float boosted = std::min(34.f,cruise*2.15f);
	if (flying)
	{
		// A short jet can add forward speed in the air. The tires cannot
		// steer or brake until they make contact again.
		if (boosting && speed<boosted) speed = std::min(boosted,speed+8*dt);
		return;
	}
	if (cruise<=0)
	{
		speed = turn = vertical = 0;
		return;
	}

	const bool brake = throttle*speed<0;
	const float target = boosting ? boosted : cruise*throttle*(throttle<0 ? .8f : 1.f);
	const float acceleration = brake ? 3.2f : boosting ? 3.f : throttle==0 ? 1.05f : 1.68f;
	const float rate = cruise*acceleration;
	const float slope = std::clamp(grade*9.8f,-.65f*rate,.65f*rate);
	speed += std::clamp(target-speed,(-rate-slope)*dt,(rate-slope)*dt);
	if (std::abs(speed)<.002f) speed = 0;

	// Tracks pivot freely. A wheeled vehicle reverses its steering when
	// backing up and takes wider turns at speed, especially under boost.
	if (wheeled && speed<-.1f) steer = -steer;
	const float ratio = std::min(2.2f,std::abs(speed)/cruise);
	const float lock = steer*steering/(1.f+.36f*ratio*ratio);
	turn += (lock-turn)*std::min(1.f,(steer ? 10.f : 16.f)*dt);
	if (std::abs(turn)<.002f) turn = 0;
}

void GroundDrive::UpdateCharge()
{
	// A blocked bumper cancels boosting before we debit the tank.
	if (boosting)
	{
		charge = std::max(0,charge-3);
		depleted = charge==0;
		return;
	}
	// A spent tank must build up a useful burst before it can fire again.
	++charge;
	if (charge>=full/3) depleted = false;
}

// Resolve steering, tire motion and obstacles in the horizontal plane.
// Reuse the AI chassis, including narrow doors and the depot's ramp posts.
static bool TryStep(const Mission& mission, const Tank& tank, const Chassis& hull,
	Vec3 axis, bool turning, float travel, Vec3& next, bool& deck)
{
	const auto& grid = mission.driving;
	const auto& map = mission.map;
	const auto nearby = grid.Nearby(next);
	const auto& boxes = grid.props[grid.Tile(next.z)*grid.width+grid.Tile(next.x)];
	if (!FitChassis(mission,tank,hull,nearby,boxes,next)) return false;
	// Remove only sub-millimetre solver noise at a stationary bumper.
	// Even a very shallow approach must still slide along the wall.
	const auto delta = next-tank.patrol.position;
	if (!turning && std::abs(delta.x)+std::abs(delta.z)<.00002f) return false;
	next = map.yard.Surface(next);
	const float terrain = next.y;
	for (auto index : nearby)
		if (mission.buildings[index].type==Structure::Depot) RideDeck(mission.buildings[index],next);

	// A raised face can block the bumper. Missing support under a wheel
	// cannot. Keep the last height while crossing a lip or falling so the
	// rear axle can leave the ledge, even during a turn.
	// Count the usual grade allowance from the terrain, never from an
	// airborne chassis. Otherwise a small bounce can scale a vertical wall.
	const float maxRise = std::max(next.y+hull.half.z*.5f,tank.patrol.previous.y)+.2f;
	for (float end : {-1.f,1.f})
	{
		if (!turning && travel*end<0) continue;
		for (float edge : {-1.f,0.f,1.f})
		{
			const auto probe = next+hull.offset+axis*(end*hull.half.z)+hull.right*(edge*hull.half.x);
			const auto ground = map.yard.Surface(probe);
			if (ground.y<map.yard.waterline || ground.y>maxRise ||
				!map.yard.Contains(ground,1.f)) return false;
			std::optional<std::size_t> hit;
			if (map.physics.cast_ray(ground+Vec3{0,3,0},{0,-2.65f,0},&hit,tank.colliders) &&
				!std::ranges::any_of(nearby,[&](auto i){ return hit==mission.buildings[i].body; })) return false;
		}
	}
	deck = next.y!=terrain;
	return true;
}

static void RideTerrain(Tank& tank, float dt, bool deck)
{
	auto& d = tank.drive;
	auto& path = tank.patrol;
	// The depot lifts a truck onto its platform even from the side.
	// That artificial step must never become takeoff velocity.
	if (deck && !d.flying)
	{
		d.vertical = 0;
		return;
	}
	const float rise = (path.position.y-path.previous.y)/dt;
	constexpr float gravity = 20.f;
	const float velocity = d.vertical-gravity*dt;
	// Losing contact at a crest preserves upwards momentum. Driving off
	// a ledge starts a fall even with a level run-up and no boost.
	const float speed = std::abs(d.speed);
	const bool crest = speed>7 && d.vertical>1.8f && velocity>rise+1.f;
	const bool drop = rise < -std::max(.5f,speed*.5f) && velocity>rise;
	const float verticalStep = (d.vertical+velocity)*.5f;
	if ((d.flying || crest || drop) && verticalStep>rise)
	{
		path.position.y = path.previous.y+verticalStep*dt;
		d.vertical = velocity;
		d.flying = true;
		return;
	}
	if (d.flying)
	{
		// Wake the existing recoil spring only on a hard landing. A central
		// push settles the body without changing its path or damaging riders.
		if (velocity<-3.f)
			tank.Impulse({0,std::max(-3200.f,velocity*210.f),0},path.position);
		d.flying = false;
		d.vertical = 0;
		return;
	}
	const float limit = std::min(11.f,speed*.5f);
	d.vertical = std::clamp(rise,-limit,limit);
}

void DrivingGrid::Drive(const Mission& mission, Tank& tank, unsigned keys, float dt) const
{
	auto& path = tank.patrol;
	path.previous = path.position;
	path.previous_heading = path.heading;
	if (dt<=0) return;
	const auto input = Player::Movement(keys);
	const float pace = tank.glue.Speed()*tank.rates.move;
	if (tank.Airborne())
	{
		if (tank.kind==VehicleKind::Plane)
		{
			const bool clear = !mission.tracks.blocked[unsigned(mission.tracks.Index(path.position))];
			tank.PilotPlane(input,keys&Player::Climb,keys&Player::Land,clear,dt);
			return;
		}
		const bool aloft = path.position.y-mission.map.yard.Surface(path.position).y>=8;
		const float seconds = dt*pace;
		path.heading = std::remainder(path.heading-input.x*path.turn_speed*seconds,2*std::numbers::pi_v<float>);
		if (!aloft) return;
		const Vec3 axis{sim::sin(path.heading),0,sim::cos(path.heading)};
		path.position = path.position+axis*(input.y*path.speed*seconds);
		return;
	}

	auto& d = tank.drive;
	const bool wheeled = tank.kind==VehicleKind::Jeep || tank.Collector() || tank.Medic();
	const float cruise = GroundDrive::Cruise(path.speed)*pace;
	const float lock = std::clamp(path.turn_speed,1.7f,2.5f)*pace;
	d.Control(input.y,-input.x,keys&Player::Sprint,cruise,lock,tank.slope.x,wheeled,dt);
	if (!d.speed && !d.turn && !d.flying)
	{
		d.vertical = 0;
		return;
	}

	const bool turning = d.turn!=0 && !d.flying;
	const float heading = std::remainder(path.heading+(turning ? d.turn*dt : 0.f),2*std::numbers::pi_v<float>);
	const Vec3 axis{sim::sin(heading),0,sim::cos(heading)};
	const Chassis hull(tank,axis);
	const float travel = d.speed*dt;
	// Avoid skipping a thin post at boost speed. Most ticks need one pass.
	const int steps = std::max(1,int(std::ceil(std::abs(travel)/.36f)));
	const auto stride = axis*(travel/float(steps));
	bool deck = false;
	for (int i=0;i<steps;++i)
	{
		auto next = path.position+stride;
		if (!TryStep(mission,tank,hull,axis,turning,travel,next,deck))
		{
			// An airborne nose hitting a face should settle back on the
			// approach side instead of landing embedded halfway up the bank.
			d.speed = d.flying && std::abs(d.speed)>2 ? -.24f*d.speed : 0;
			d.turn = 0;
			d.boosting = false;
			if (!i && d.flying) path.position = mission.map.yard.Surface(path.position);
			break;
		}
		path.heading = heading;
		path.position = next;
	}
	if (!d.speed) d.boosting = false;
	RideTerrain(tank,dt,deck);
}
