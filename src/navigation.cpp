#include "mission.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

using simplegl::Vec3;

// Turning around a corner takes more room than driving parallel to a wall.
// Compare the farthest corner of each chassis when the map changes. Finding
// a path then needs just one mask test per cell, regardless of fleet size.
NavigationGrid::Mask Map::RoadMask(float clearance) const
{
	unsigned mask = 0;
	for (const auto kind : groundVehicles)
		if (clearance<turningRadius[unsigned(kind)]) mask |= ChassisBit(kind);
	return NavigationGrid::Mask(mask==chassisBits ? 1 : mask);
}

// The navigation grid and the colliders use the same planar rectangle.
// Round its corners by measuring distance to the nearest point on it.
static void Stamp(Mission& m, Vec3 center, Vec3 across, float halfX, float halfZ)
{
	auto& roads = m.tracks;
	auto& foot = m.map.navigation;
	const auto reach = std::ranges::max(m.map.turningRadius);
	const float c = std::abs(across.x), s = std::abs(across.z);
	const Vec3 span{c*halfX+s*halfZ+reach,0,s*halfX+c*halfZ+reach};
	const int first = roads.Index(center-span), last = roads.Index(center+span);
	// Leave room between the walking capsule and a shortcut across a cell.
	const float walk = ArmyMen::StanceFor(Motion::Standing).capsule.radius+.35f;
	for (int z=first/roads.width;z<=last/roads.width;++z)
		for (int x=first%roads.width;x<=last%roads.width;++x)
		{
			const auto cell = unsigned(z*roads.width+x);
			const auto d = roads.Position(int(cell))-center;
			const float dx = std::max(0.f,std::abs(dot(across,d))-halfX);
			const float dz = std::max(0.f,std::abs(across.x*d.z-across.z*d.x)-halfZ);
			const float distance = std::sqrt(dx*dx+dz*dz);
			if (distance<walk) foot.blocked[cell] = 1;
			const auto turn = m.map.RoadMask(distance+roads.step*.25f);
			roads.blocked[cell] |= turn;
			if (!turn) continue;
			unsigned narrow = 0;
			for (const auto kind : groundVehicles)
				if (distance<m.map.halfWidth[unsigned(kind)]+.01f) narrow |= ChassisBit(kind);
			roads.visited[cell] |= NavigationGrid::Mask(narrow);
		}
}

static void Stamp(Mission& m, const Obstacle& box)
{
	Stamp(m,box.center,{1,0,0},box.half.x,box.half.z);
}

void Mission::PrepareRoads()
{
	// Infantry can wade. On each dry bank reserve turning space for the
	// vehicles that actually need it, including the inside edge of the map.
	const auto& foot = map.navigation;
	tracks.passes = chassisBits | narrowRoad;
	const int radius = int(std::ceil(std::ranges::max(map.turningRadius)/tracks.step));
	for (int i=0;i<tracks.width*tracks.height;++i)
	{
		if (!foot.blocked[unsigned(i)] && tracks.elevation[unsigned(i)]>=map.yard.waterline) continue;
		const int x = i%tracks.width, z = i/tracks.width;
		for (int row=std::max(z-radius,0);row<=std::min(z+radius,tracks.height-1);++row)
			for (int col=std::max(x-radius,0);col<=std::min(x+radius,tracks.width-1);++col)
			{
				const float dx = std::max(0.f,float(std::abs(x-col))-.5f);
				const float dz = std::max(0.f,float(std::abs(z-row))-.5f);
				tracks.blocked[unsigned(row*tracks.width+col)] |= map.RoadMask(tracks.step*std::sqrt(dx*dx+dz*dz));
			}
	}
	tracks.visited = tracks.blocked;
	for (const auto& obstacle : map.yard.scenery) Stamp(*this,obstacle);
	terrainCells = map.navigation.blocked;
	vehicleCells = tracks.blocked;

	// A wreck must settle on permanent ground a collector can reach.
	// Temporary structures never transfer salvage across a player's wall.
	const auto truck = TruckAccess(Team::Green);
	const auto road = tracks.NearestOpen(map.Home(0),truck);
	const auto& routes = tracks.Distances(tracks.Index(road),truck);
	map.salvageBlocked.resize(routes.size());
	for (unsigned i=0;i<routes.size();++i)
		map.salvageBlocked[i] = routes[i]==std::numeric_limits<NavigationGrid::Distance>::max();
}

// Where the two shoulders close a lane, test width instead of turning
// radius. Only open a straight crossing with a free cell on either end.
static void OpenLanes(Mission& m)
{
	auto& grid = m.tracks;
	// Keep the original turning masks in flood scratch for the few
	// cells we open. A neighbouring straight lane is not turning room.
	const auto turns = [&](unsigned cell) {
		return grid.blocked[cell]&narrowRoad ? grid.queue[cell] : unsigned(grid.blocked[cell]);
	};
	const auto open = [&](unsigned cell, unsigned mask) {
		grid.queue[cell] = turns(cell);
		grid.blocked[cell] = NavigationGrid::Mask((grid.blocked[cell]&~mask)|narrowRoad);
	};
	const auto solid = [&](unsigned cell) {
		return grid.blocked[cell]&1 ? chassisBits : unsigned(grid.visited[cell]);
	};
	const auto row = unsigned(grid.width);
	for (unsigned i=row+1;i+row+1<grid.blocked.size();++i)
	{
		const unsigned candidates = turns(i) & chassisBits & ~solid(i);
		if (!candidates) continue;
		const auto left = solid(i-1), right = solid(i+1), top = solid(i-row), bottom = solid(i+row);
		const auto x = candidates & top & bottom & ~(left | right);
		const auto z = candidates & left & right & ~(top | bottom);
		if (!(x | z)) continue;
		open(i,x | z);
		m.driving.Add(DrivingGrid::Opening{grid.Position(int(i)),x,z});
		// At the mouth of a long lane the shoulder cells can open one
		// step before the turning margin ends. Keep the aligned exit
		// connected to open ground, without removing a solid obstacle.
		const auto exit = [&](unsigned at, unsigned beyond, unsigned mask) {
			const unsigned fit = mask & turns(at) & ~solid(at) & ~turns(beyond);
			if (fit && !(grid.blocked[beyond]&1)) open(at,fit);
		};
		if (x && i%row>=2 && i%row+2<row)
		{
			exit(i-1,i-2,x);
			exit(i+1,i+2,x);
		}
		if (z && i>=row*2 && i+row*2<grid.blocked.size())
		{
			exit(i-row,i-row*2,z);
			exit(i+row,i+row*2,z);
		}
	}
}

// Start with terrain only. Removing one obstacle must preserve all the others.
void Mission::RefreshRoutes()
{
	map.navigation.blocked = terrainCells;
	tracks.blocked = vehicleCells;
	// Reuse the flood scratch mask until the next route search. It holds
	// the chassis that are too wide even when travelling straight.
	tracks.visited = vehicleCells;
	map.navigation.passes = 0;
	tracks.passes = chassisBits | narrowRoad;
	driving.Clear();
	for (const auto& obstacle : map.yard.scenery) driving.Add(obstacle);
	const auto prop = [&](const Obstacle& box) {
		Stamp(*this,box);
		driving.Add(box);
	};
	for (const auto& site : map.yard.decorations) prop(site.shape);
	for (const auto& site : map.yard.resources)
		if (site.remaining) prop(site.shape);

	for (auto& building : buildings)
	{
		if (!building.health) continue;
		driving.Add(unsigned(&building-buildings.data()),building);
		if (building.door) RouteDoor(building);
		else if (building.type==Structure::Wall)
		{
			UpdateWall(building);
			// Stamp the actual sandbag arms, including diagonal bends.
			const WallLayout shape(map.yard,building.point,building.wall);
			for (unsigned i=0;i<shape.count;++i)
			{
				const auto& [pose,half] = shape.parts[i];
				const auto& p = pose.values;
				const auto center = building.point+Vec3{p[12],0,p[14]};
				const auto length = std::sqrt(p[0]*p[0]+p[2]*p[2]);
				Stamp(*this,center,{p[0]/length,0,p[2]/length},half.x*length,half.z);
			}
		}
		else if (building.type==Structure::Depot)
		{
			for (const auto& part : building.DepotParts()) Stamp(*this,part);
		}
		else Stamp(*this,building.footprint);
	}
	OpenLanes(*this);
	RefreshWire();
	++map.navigation.version;
	++tracks.version;
	map.navigation.fields.clear();
	tracks.fields.clear();
	for (auto& army : armies)
		for (auto& site : army.sites)
			if (site.built) site.rally = Ground(site.rally,true);
}
