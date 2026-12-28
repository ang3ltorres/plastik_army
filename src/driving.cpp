#include "mission.hpp"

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

// Line up before the front bumper enters a tight opening. Keep the hull
// parallel to the lane until its rear has passed the end of the wall.
void DrivingGrid::Align(const Mission& m, Tank& tank) const
{
	auto& path = tank.patrol;
	const auto p = path.position;
	const auto& nearby = openings[Tile(p.z)*width+Tile(p.x)];
	if (nearby.empty()) return;
	const auto travel = path.target-p;
	const auto bit = ChassisBit(tank.kind);
	// Integrating the patrol's cosine throttle over a quarter turn
	// gives an approach distance of speed / turn_speed.
	const auto& box = tank.parts.chassis;
	const float lead = std::max(-box.min.z,box.max.z)+path.speed/path.turn_speed+m.tracks.step;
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
		if (distance<.01f || ahead<=-lead || ahead>nearest || ahead>distance+lead) continue;
		const float along = std::clamp(ahead/distance,0.f,1.f);
		if (std::abs(across-dot(travel,right)*along)>m.tracks.step*.5f) continue;
		// On a diagonal approach the driver may already be beside the
		// opening. Pull back to the center line before committing to it.
		const bool entering = ahead>lead+.01f || (ahead>=0 && std::abs(across)>.015f);
		const float stop = entering ? ahead-lead : std::min(std::max(distance,ahead),ahead+lead);
		const auto target = m.map.yard.Surface(p+axis*stop+right*across);
		if (m.tracks.ClearSegment(p,target,tank.RoutePass()))
		{
			nearest = ahead;
			path.target = target;
		}
	}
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

static bool FitChassis(const Mission& mission, Team team, const Chassis& hull,
	std::span<const unsigned> nearby, std::span<const Obstacle> props, Vec3& next)
{
	// Bounded retries handle corners. If the vehicle cannot fit while
	// steering between two obstacles, retain the last valid pose.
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
		if (!hit.depth) break;
		if (pass==3) return false;
		next = next+hit.normal*(hit.depth+.001f);
		if (props.empty() && mission.wires.empty() && nearby.size()==1 && mission.buildings[nearby[0]].type!=Structure::Wall &&
			mission.buildings[nearby[0]].type!=Structure::Depot && !mission.buildings[nearby[0]].door) break;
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

void DrivingGrid::MoveVehicle(const Mission& mission, Tank& tank, float seconds, float cruise) const
{
	auto& path = tank.patrol;
	path.Update(seconds,cruise);
	if (path.position==path.previous && path.heading==path.previous_heading) return;

	// A smoothed leg can pass closer to a corner than a cell center.
	// Use the manual driver's oriented hull on both straight runs and turns.
	const unsigned tileIndex = Tile(path.position.z)*width+Tile(path.position.x);
	const auto& nearby = cells[tileIndex];
	const auto& boxes = props[tileIndex];
	if (!nearby.empty() || !boxes.empty() || !mission.wires.empty())
	{
		const Chassis hull(tank,{std::sin(path.heading),0,std::cos(path.heading)});
		if (!FitChassis(mission,tank.team,hull,nearby,boxes,path.position))
		{
			// A driver may have parked in a slot too narrow for a U-turn.
			// Keep the last heading and back out until a turn fits again.
			path.heading = path.previous_heading;
			const Vec3 axis{std::sin(path.heading),0,std::cos(path.heading)};
			const float step = path.speed*seconds*cruise;
			const float along = dot(path.target-path.previous,axis);
			path.position = path.previous+axis*std::clamp(along,-step,step);
			if (!FitChassis(mission,tank.team,Chassis(tank,axis),nearby,boxes,path.position))
				path.position = path.previous;
		}
	}
	path.position = mission.map.yard.Surface(path.position);
	for (auto index : nearby)
		if (mission.buildings[index].type==Structure::Depot) RideDeck(mission.buildings[index],path.position);
}

void DrivingGrid::Drive(const Mission& mission, Tank& tank, unsigned keys, float seconds) const
{
	using enum Player::Button;
	auto& map = mission.map;
	auto& path = tank.patrol;
	path.previous = path.position;
	path.previous_heading = path.heading;
	seconds *= tank.glue.Speed()*tank.rates.move;
	if (seconds<=0) return;
	const float steering = float(bool(keys & Left))-float(bool(keys & Right));
	float throttle = float(bool(keys & ForwardKey))-float(bool(keys & Back));
	const bool aloft = tank.Airborne() && path.position.y-map.yard.Surface(path.position).y>=8;
	if (tank.kind == VehicleKind::Plane && aloft)
		throttle = throttle < 0 ? .25f : throttle > 0 ? 1.f : .55f;
	if (!steering && !throttle) return;
	const float heading = std::remainder(path.heading+steering*path.turn_speed*seconds,2*std::numbers::pi_v<float>);
	const Vec3 axis{std::sin(heading),0,std::cos(heading)};
	auto next = path.position+axis*(throttle*path.speed*seconds);
	if (tank.Airborne())
	{
		path.heading = heading;
		if (aloft) path.position = next;
		return;
	}

	const Chassis hull(tank,axis);
	const auto nearby = Nearby(next);
	const auto& boxes = props[Tile(next.z)*width+Tile(next.x)];
	if (!FitChassis(mission,tank.team,hull,nearby,boxes,next)) return;
	if (!steering && std::abs(next.x-path.position.x)+std::abs(next.z-path.position.z)<.00002f) return;
	next = map.yard.Surface(next);
	for (auto index : nearby)
		if (mission.buildings[index].type==Structure::Depot) RideDeck(mission.buildings[index],next);

	// Terrain and other vehicles still block motion. Buildings and props
	// have already been checked against the entire oriented chassis.
	for (float end : {-1.f,1.f})
	{
		if (!steering && throttle*end<0) continue;
		for (float edge : {-1.f,0.f,1.f})
		{
			const auto probe = next+hull.offset+axis*(end*hull.half.z)+hull.right*(edge*hull.half.x);
			const auto ground = map.yard.Surface(probe);
			if (ground.y<map.yard.waterline || std::abs(ground.y-next.y)>hull.half.z*.5f+.2f ||
				!map.yard.Contains(ground,1.f)) return;
			std::optional<std::size_t> hit;
			if (map.physics.cast_ray(ground+Vec3{0,3,0},{0,-2.65f,0},&hit,tank.colliders) &&
				!std::ranges::any_of(nearby,[&](auto i){ return hit==mission.buildings[i].body; })) return;
		}
	}
	path.position = next;
	path.heading = heading;
}
