#include "mission.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using simplegl::Vec3;

static unsigned Tile(float p)
{
	return unsigned(std::clamp(int(p+Yard::extent)/DrivingGrid::tile,0,DrivingGrid::width-1));
}

void DrivingGrid::Clear()
{
	for (auto& cell : cells) cell.clear();
}

void DrivingGrid::Add(unsigned index, const Building& building)
{
	// Index by every tile a driver's pivot could occupy at contact.
	// Even the tank's farthest hull corner lies within five metres.
	const auto p = building.point;
	const float reach = HalfFootprint(building.type)+6;
	for (auto z=Tile(p.z-reach);z<=Tile(p.z+reach);++z)
		for (auto x=Tile(p.x-reach);x<=Tile(p.x+reach);++x)
			cells[z*width+x].push_back(index);
}

std::span<const unsigned> DrivingGrid::Nearby(Vec3 p) const
{
	return cells[Tile(p.z)*width+Tile(p.x)];
}

struct Chassis
{
	Vec3 front, right, offset, half;

	Chassis(const Tank& tank, Vec3 forward) : front(forward), right{forward.z,0,-forward.x}
	{
		auto box = tank.parts.bounds[0];
		// Include the dozer's blade and the truck bed. A tank's rotating
		// gun can overhang a platform without stopping the tracks.
		if (tank.Builder() || tank.Collector() || tank.Medic())
			for (const auto& part : tank.parts.bounds)
			{
				box.min.x = std::min(box.min.x,part.min.x);
				box.max.x = std::max(box.max.x,part.max.x);
				box.min.z = std::min(box.min.z,part.min.z);
				box.max.z = std::max(box.max.z,part.max.z);
			}
		const auto center = (box.min+box.max)*.5f;
		half = (box.max-box.min)*.5f;
		offset = right*(-center.x)+front*(-center.z);
	}

	// Both rectangles can be turned. Resolve the smallest overlap on
	// their four axes, preserving travel parallel to the contacted face.
	bool Slide(Vec3& next, Vec3 center, Vec3 across, float x, float z) const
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
			if (overlap<=0) return false;
			if (overlap>=depth) continue;
			depth = overlap;
			normal = d<0 ? n*-1 : n;
		}
		next = next+normal*(depth+.001f);
		return true;
	}
};

static bool Contact(const Chassis& hull, Vec3& next, const Building& b, const Map& map)
{
	const auto delta = next-b.point;
	const float reach = HalfFootprint(b.type)+6;
	if (std::abs(delta.x)>reach || std::abs(delta.z)>reach) return false;
	const auto front = Front(b.facing), right = Front(b.facing+1);
	if (b.type==Structure::Depot)
	{
		// Leave both ramps open between the blender and its two thin posts.
		return hull.Slide(next,b.point-right*.13f-front*1.66f,right,3.16f,3.02f) ||
			hull.Slide(next,b.point-right*5.1f+front*1.4f,right,.22f,.27f) ||
			hull.Slide(next,b.point+right*5.14f+front*1.4f,right,.22f,.27f);
	}
	if (b.type==Structure::Wall)
	{
		const WallLayout layout(map.yard,b.point,b.wall);
		for (unsigned i=0;i<layout.count;++i)
		{
			const auto& part = layout.parts[i];
			const auto& m = part.pose.values;
			const Vec3 axis{m[0],0,m[2]};
			const float length = std::sqrt(dot(axis,axis));
			if (hull.Slide(next,b.point+Vec3{m[12],0,m[14]},axis*(1/length),
				part.half_extent.x*length,part.half_extent.z)) return true;
		}
		return false;
	}
	const auto& bounds = map.structures[unsigned(b.type)].platform;
	const auto mid = (bounds.max+bounds.min)*.5f;
	const auto half = (bounds.max-bounds.min)*.5f;
	return hull.Slide(next,b.point+right*mid.x-front*mid.z,right,half.x,half.z);
}

static void RideDeck(const Building& depot, Vec3& next)
{
	const auto offset = next-depot.point;
	const float x = std::abs(dot(offset,Front(depot.facing+1))), z = dot(offset,Front(depot.facing));
	if (depot.Ready() && z>=1.97f && z<=5.91f && x<5.92f)
		next.y = std::lerp(next.y,depot.point.y+.59f,std::min(1.f,(5.92f-x)/3.94f));
}

void DrivingGrid::Drive(const Mission& mission, Tank& tank, unsigned keys, float seconds) const
{
	using enum Player::Button;
	auto& map = mission.map;
	auto& path = tank.patrol;
	path.previous = path.position;
	path.previous_heading = path.heading;
	const float steering = float(bool(keys & Left))-float(bool(keys & Right));
	float throttle = float(bool(keys & ForwardKey))-float(bool(keys & Back));
	if (tank.kind == VehicleKind::Plane && path.position.y >= 8)
		throttle = throttle < 0 ? .25f : throttle > 0 ? 1.f : .55f;
	if (!steering && !throttle) return;
	const float heading = std::remainder(path.heading+steering*path.turn_speed*seconds,2*std::numbers::pi_v<float>);
	const Vec3 axis{std::sin(heading),0,std::cos(heading)};
	auto next = path.position+axis*(throttle*path.speed*seconds);
	if (tank.Airborne())
	{
		path.heading = heading;
		if (path.position.y >= 8) path.position = next;
		return;
	}

	const Chassis hull(tank,axis);
	const auto nearby = Nearby(next);
	// Bounded retries handle corners. If the vehicle cannot fit while
	// steering between two obstacles, retain the last valid pose.
	for (int pass=0;;++pass)
	{
		bool touched = false;
		for (auto index : nearby)
			touched |= Contact(hull,next,mission.buildings[index],map);
		if (!touched || (nearby.size()==1 && mission.buildings[nearby[0]].type!=Structure::Wall &&
			mission.buildings[nearby[0]].type!=Structure::Depot)) break;
		if (pass==3) return;
	}
	if (!steering && std::abs(next.x-path.position.x)+std::abs(next.z-path.position.z)<.00002f) return;
	next = map.yard.Surface(next);
	for (auto index : nearby)
		if (mission.buildings[index].type==Structure::Depot) RideDeck(mission.buildings[index],next);

	// Terrain, resources and other vehicles still block motion. Buildings
	// have already been checked against the entire oriented chassis.
	for (float end : {-1.f,1.f})
	{
		if (!steering && throttle*end<0) continue;
		for (float edge : {-1.f,0.f,1.f})
		{
			const auto probe = next+hull.offset+axis*(end*hull.half.z)+hull.right*(edge*hull.half.x);
			const auto ground = map.yard.Surface(probe);
			if (std::abs(ground.y-next.y)>hull.half.z*.5f+.2f ||
				mission.drivingCells[unsigned(map.navigation.Index(ground))]) return;
			std::optional<std::size_t> hit;
			if (map.physics.cast_ray(ground+Vec3{0,3,0},{0,-2.65f,0},&hit,tank.colliders) &&
				!std::ranges::any_of(nearby,[&](auto i){ return hit==mission.buildings[i].body; })) return;
		}
	}
	path.position = next;
	path.heading = heading;
}
