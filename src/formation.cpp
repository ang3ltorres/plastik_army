#include "game.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <cmath>
#include <span>

using simplegl::Vec3;

// Share a route only when a unit can walk from its endpoint to its own
// slot. Terrain or a building cutting the formation in two creates another route.
struct FormationRoutes
{
	std::array<int,Mission::squadLimit> cells;
	unsigned count{};

	int Add(const NavigationGrid& grid, simplegl::Vec3 point, unsigned pass)
	{
		for (unsigned i=0;i<count;++i)
			if (!grid.Blocked(unsigned(cells[i]),pass) && grid.ClearSegment(grid.Position(cells[i]),point,pass)) return cells[i];
		return cells[count++] = grid.Index(point);
	}
};

struct FormationSlot
{
	SquadMember* unit;
	Vec3 origin, offset, goal;
	float radius;
};

// Most slots are already clear. On the first conflict, temporarily use
// the navigation flood scratch space as a mask of reserved footprints.
// No flood runs during slot assignment and the next flood resets it.
struct FreeSlots
{
	NavigationGrid& grid;
	unsigned pass{};
	float radius{};
	simplegl::Vec2 flightLimit{};
	std::size_t reserved{};

	void Exclude(const FormationSlot& other)
	{
		const float separation = (radius+other.radius)/grid.step;
		const int cell = grid.Index(other.goal), x = cell%grid.width, z = cell/grid.width;
		for (int dz=-int(separation);dz<=int(separation);++dz)
		{
			const float square = separation*separation-float(dz*dz);
			if (square<=0 || z+dz<0 || z+dz>=grid.height) continue;
			const int half = int(std::ceil(std::sqrt(square)))-1;
			const int first = std::max(0,x-half), last = std::min(grid.width-1,x+half);
			std::fill_n(grid.visited.begin()+(z+dz)*grid.width+first,last-first+1,1);
		}
	}

	Vec3 Find(Vec3 ideal, float size, simplegl::Vec2 limit, unsigned access, std::span<const FormationSlot> used)
	{
		const bool airborne = limit.x>0;
		if (airborne)
		{
			ideal.x = std::clamp(ideal.x,-limit.x,limit.x);
			ideal.z = std::clamp(ideal.z,-limit.y,limit.y);
		}
		if (radius!=size || flightLimit!=limit || pass!=access)
		{
			const auto near = airborne ? grid.Position(grid.Index(ideal)) : grid.NearestOpen(ideal,access);
			if (std::ranges::none_of(used,[&](const FormationSlot& other) {
				const float x = near.x-other.goal.x, z = near.z-other.goal.z;
				const float apart = size+other.radius;
				return x*x+z*z<apart*apart;
			})) return near;

			radius = size;
			flightLimit = limit;
			pass = access;
			reserved = 0;
			if (!airborne) grid.visited = grid.blocked;
			else
			{
				// Aircraft cross the river but turn inside the map rim.
				grid.visited.assign(grid.blocked.size(),1);
				const int first = grid.Index({-limit.x,0,-limit.y}), last = grid.Index({limit.x,0,limit.y});
				const int width = last%grid.width-first%grid.width+1;
				for (int i=first;i<=last;i+=grid.width) std::fill_n(grid.visited.begin()+i,width,0);
			}
		}
		while (reserved<used.size()) Exclude(used[reserved++]);
		return grid.NearestOpen(ideal,pass,grid.visited);
	}
};

struct Ranks
{
	int columns;
	float spacing;
	explicit Ranks(int count, float gap) :
		columns(count<=3 ? std::max(1,count) : int(std::ceil(std::sqrt(float(count))))), spacing(gap) {}
	float Depth(int count) const { return count ? float((count-1)/columns)*spacing : 0; }
};

// Place the frontmost members first, then sort each rank left to right.
// A turn starts at the previous destination for queued formations.
static void Arrange(std::span<FormationSlot> slots, Vec3 point, float extent)
{
	if (slots.size()<2) return;
	Vec3 sum{};
	int vehicles = 0;
	float radius = 0;
	for (const auto& slot : slots)
	{
		sum = sum+slot.origin;
		if (!slot.unit->tank) continue;
		++vehicles;
		radius = std::max(radius,slot.radius);
	}
	const auto delta = point-sum*(1.f/float(slots.size()));
	const float length = sim::hypot(delta.x,delta.z);
	const auto forward = length>1 ? Vec3{delta.x/length,0,delta.z/length} : Vec3{0,0,-1};
	const Vec3 right{-forward.z,0,forward.x};
	const auto before = [](const auto& a,const auto& b,Vec3 axis) {
		const float x = dot(a.origin,axis), y = dot(b.origin,axis);
		return x==y ? a.unit<b.unit : x<y;
	};
	std::sort(slots.begin(),slots.end(),[&](const auto& a,const auto& b) {
		if (bool(a.unit->tank)!=bool(b.unit->tank)) return bool(a.unit->tank);
		return before(a,b,forward*(-1.f));
	});

	const int infantryCount = int(slots.size())-vehicles;
	const Ranks armor(vehicles,2*radius+1), foot(infantryCount,3.2f);
	const float gap = infantryCount && vehicles ? radius+2.5f : 0;
	const float front = (armor.Depth(vehicles)+gap+foot.Depth(infantryCount))*.5f;
	const auto rows = [&](std::span<FormationSlot> group, Ranks layout, float depth) {
		while (!group.empty())
		{
			const auto count = std::min(group.size(),std::size_t(layout.columns));
			auto row = group.first(count);
			std::sort(row.begin(),row.end(),[&](const auto& a,const auto& b){ return before(a,b,right); });
			for (unsigned i=0;i<count;++i)
			{
				const float across = (float(i)-float(count-1)*.5f)*layout.spacing;
				row[i].offset = right*across+forward*depth;
			}
			group = group.subspan(count);
			depth -= layout.spacing;
		}
	};
	rows(slots.first(unsigned(vehicles)),armor,front);
	rows(slots.subspan(unsigned(vehicles)),foot,front-armor.Depth(vehicles)-gap);

	// Move the whole footprint inside the playable square. Clipping each
	// member separately would collapse the outer rows onto one cell.
	Vec3 low{}, high{}, bias{};
	for (const auto& slot : slots)
	{
		const auto p = slot.offset;
		bias = bias+p;
		const float margin = slot.unit->tank && slot.unit->tank->Airborne() ? 8.f : std::max(2.f,slot.radius);
		low.x = std::min(low.x,p.x-margin);
		low.z = std::min(low.z,p.z-margin);
		high.x = std::max(high.x,p.x+margin);
		high.z = std::max(high.z,p.z+margin);
	}
	bias = bias*(1.f/float(slots.size()));
	const Vec3 shift{std::clamp(point.x-bias.x,-extent-low.x,extent-high.x)-point.x,0,
		std::clamp(point.z-bias.z,-extent-low.z,extent-high.z)-point.z};
	for (auto& slot : slots) slot.offset = slot.offset+shift;
	// A shared route should lead to the center of a formation. Picking
	// the far corner makes units circle around their own destination.
	std::sort(slots.begin(),slots.end(),[&](const auto& a,const auto& b) {
		const auto x = a.offset-shift-bias, y = b.offset-shift-bias;
		const float ax = dot(x,x), by = dot(y,y);
		return ax==by ? a.unit<b.unit : ax<by;
	});
}

void Game::Formation(int side, Command command)
{
	auto& m = mission;
	const int focus = command.arg, structure = command.target;
	const bool patrol = command.action==Action::Patrol;
	const bool append = command.action==Action::QueueMove || command.action==Action::QueueAttackMove;
	const bool advance = command.action==Action::AttackMove || command.action==Action::QueueAttackMove;
	const bool local = unsigned(side)==m.Side();
	if (focus>=0 && (focus>=int(m.roster.size()) || !m.Spotted(unsigned(side),m.roster[unsigned(focus)]))) return;
	if (structure>=0 && (unsigned(structure)>=m.buildings.size() || !m.Spotted(unsigned(side),m.buildings[unsigned(structure)]))) return;
	auto point = focus>=0 ? m.Position(focus) : simplegl::Vec3{command.x,0,command.z};
	const auto* drop = !patrol && !advance && focus<0 && structure<0 ? m.DropAt(unsigned(side),point) : nullptr;
	if (drop) point = drop->point;
	if (command.selection.Count()>Mission::squadLimit) return;
	std::array<FormationSlot,Mission::squadLimit> slots;
	unsigned n = 0;
	bool full = false, busy = false;
	for (auto members=command.selection;members;members.DropFirst())
	{
		auto& u = m.roster[unsigned(side)*Mission::teamSize+members.First()];
		if (!u.Alive() || u.pilot || u.Passenger() || u.soldier->facility>=0) continue;
		if (append)
		{
			if (u.order.waypoints.size()==Order::maxWaypoints) { full = true; continue; }
			// Appending to a march must not cancel paid work or hauling.
			if (u.work || u.order.repair>=0 || (u.tank && u.tank->Collector() && u.tank->haul.automatic))
			{
				busy = true;
				continue;
			}
		}
		const auto& route = u.order.waypoints;
		const auto start = append && u.order.Marching() ?
			(route.empty() ? u.order.goal : route.back().goal) : u.Position();
		const float radius = u.tank ? std::max(u.tank->spec.clearance,map.turningRadius[unsigned(u.tank->kind)]) : 1.f;
		slots[n++] = {&u,start,{},{},radius};
	}
	if (!n)
	{
		if (local) m.Notify(full ? "Route full   /   8 stops queued" : busy ? "Workers busy   /   Move first" : "Select troops first");
		return;
	}
	const auto group = std::span(slots).first(n);
	Arrange(group,point,m.map.yard.extent);
	// Reserve the actual kit first. A formation with an even number of
	// columns would otherwise straddle the case without claiming it.
	bool collecting = false;
	if (drop)
	{
		const auto runner = std::ranges::min_element(group,{},[](const auto& slot) {
			if (slot.unit->tank && slot.unit->tank->Airborne()) return 1e9f;
			return dot(slot.offset,slot.offset);
		});
		if (!runner->unit->tank || !runner->unit->tank->Airborne())
		{
			runner->offset = {};
			std::iter_swap(group.begin(),runner);
			collecting = true;
		}
	}
	unsigned queued = 0;
	FormationRoutes outbound[2], inbound[2];
	FreeSlots spaces[]{{map.navigation},{m.tracks}};
	for (unsigned i=0;i<n;++i)
	{
		auto& slot = slots[i];
		auto& u = *slot.unit;
		const bool tank = u.tank!=nullptr;
		const unsigned access = u.RoutePass();
		const bool contact = tank && u.tank->Robot() && (structure>=0 || focus>=0);
		const auto& grid = tank ? m.tracks : map.navigation;
		const auto flightLimit = tank && u.tank->Airborne() ? u.tank->flightLimit : simplegl::Vec2{};
		const auto goal = contact ? m.Ground(structure>=0 ? m.buildings[unsigned(structure)].point : point,true,access) :
			spaces[tank].Find(point+slot.offset,slot.radius,flightLimit,n>1 ? access & ~narrowRoad : access,group.first(i));
		slot.goal = goal;
		const bool shared = n>1 && !(tank && (u.tank->Worker() || u.tank->Airborne()));
		const int approach = shared ? outbound[tank].Add(grid,goal,access) : -1;
		if (append && u.order.Marching())
		{
			auto& route = u.order.waypoints;
			route.push_back({goal,approach,advance});
			queued = std::max(queued,unsigned(route.size()));
			continue;
		}
		u.LeaveWork();
		if (u.tank && u.tank->Collector()) u.tank->haul = {.automatic=false};
		u.order = {goal,patrol ? m.Ground(u.Position(),tank,access) : u.Position(),focus,patrol,true};
		// Preserve the formation while chasing a moving focus target.
		if (focus>=0 && !patrol && !contact) u.order.anchor = slot.offset;
		u.order.approach = approach;
		if (patrol && shared) u.order.returnApproach = inbound[tank].Add(grid,u.order.anchor,access);
		u.breach = {};
		u.order.structure = structure;
		u.order.attackMove = advance;
		if (tank) u.tank->patrol.target = u.Position();
	}
	if (!local) return;
	if (advance && !multiplayer.Online()) lessons[m.Side()].advanced = true;
	if (full) m.Notify("Some routes full   /   8 stops queued");
	else if (queued) m.Notify(std::string(advance ? "Attack move" : "Move")+" queued   /   "+std::to_string(queued)+" of 8");
	else if (collecting) m.Notify(std::string("Collect   /   ")+Spec(drop->kind).name);
	else if (advance) m.Notify("Advancing   /   Engage on sight");
	else m.Notify(patrol ? "Patrolling route" : structure>=0 ? "Attack building" : focus >= 0 ? "Focus fire" : "Moving to guard");
}
