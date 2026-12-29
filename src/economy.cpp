#include "logistics.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <span>

using simplegl::Vec3;

// Measure to the edge. A water pistol is several trucks long and its
// centre is deliberately unreachable on the vehicle grid.
float Pickup::Distance(Vec3 from) const
{
	return std::max(std::max(0.f,std::abs(point.x-from.x)-half.x),
		std::max(0.f,std::abs(point.z-from.z)-half.z));
}

Pickup Mission::Stock(int id) const
{
	if (id>0 && unsigned(id)<=map.yard.resources.size())
	{
		const auto& site = map.yard.resources[unsigned(id-1)];
		return {id,site.remaining,site.shape.center,site.shape.half,site.kind};
	}
	if (id<0)
		for (const auto& scrap : map.deposits)
			if (scrap.scrapId==id) return {id,scrap.worth,scrap.origin,{},scrap.kind};
	return {};
}

Pickup Mission::KnownStock(unsigned side, int id) const
{
	const auto& sight = vision[side];
	if (id>0 && unsigned(id)<=map.yard.resources.size())
	{
		const auto i = unsigned(id-1);
		const auto& r = map.yard.resources[i];
		const int amount = sight.Visible(r.shape.center) ? r.remaining : i<sight.stock.size() ? sight.stock[i] : 0;
		if (amount) return {id,amount,r.shape.center,r.shape.half,r.kind};
	}
	if (id<0)
	{
		const auto at = std::ranges::lower_bound(sight.salvage,id,std::greater{},&Deposit::scrapId);
		if (at!=sight.salvage.end() && at->scrapId==id && !sight.Visible(at->origin))
			return {id,at->worth,at->origin,{},at->kind};
		const auto current = Stock(id);
		if (sight.Visible(current.point)) return current;
	}
	return {};
}

// A model can have a blocked near face and a clear loading bay on its far
// side. Look at all reachable cells along the perimeter. A single cached
// distance field from the truck covers every source and depot considered.
std::optional<Vec3> LoadingBay(NavigationGrid& grid, Vec3 from, Pickup target, unsigned pass, int hops)
{
	if (target.Distance(from)<=loadingReach) return from;
	const auto span = target.half+Vec3{loadingReach,0,loadingReach};
	const int a = grid.Index(target.point-span), b = grid.Index(target.point+span);
	const int origin = grid.Index(grid.NearestOpen(from,pass));
	const auto& routes = grid.Distances(origin,pass);
	std::optional<Vec3> best;
	float nearest = 1e8f;
	for (int z=a/grid.width;z<=b/grid.width;++z)
		for (int x=a%grid.width;x<=b%grid.width;++x)
		{
			const int cell = z*grid.width+x;
			const int cost = routes[unsigned(cell)];
			if (cost>hops) continue;
			const auto p = grid.Position(cell);
			if (target.Distance(p)>loadingReach) continue;
			const float distance = simplegl::dot(p-from,p-from);
			if (cost==hops && distance>=nearest) continue;
			best = p;
			hops = cost;
			nearest = distance;
		}
	return best;
}

// Estimate danger once when selecting a route. Ignore idle workers and
// account for escorts, static defenses and a hazardous road to a safe object.
static int Danger(const Mission& m, const Tank& truck, const Pickup& target)
{
	const auto start = truck.patrol.position;
	auto road = target.point-start;
	road.y = 0;
	const float inv = 1.f/std::max(simplegl::dot(road,road),1.f);
	// A pickup is only a rough bearing. An active convoy bend (id zero)
	// is an actual drive segment, so check the full firing radius along it.
	const auto threatened = [&](Vec3 point, float range) {
		if (target.id && target.Distance(point)<range+3.f) return true;
		const float t = std::clamp(simplegl::dot(point-start,road)*inv,0.f,1.f);
		const auto delta = start+road*t-point;
		const float limit = target.id ? range*range*.6f : (range+3.f)*(range+3.f);
		return delta.x*delta.x+delta.z*delta.z<limit;
	};
	int danger = 0, guards = 0;
	for (const auto& u : m.roster)
	{
		if (!u.Alive() || u.Passenger() || (u.tank && !u.tank->Combat())) continue;
		const auto point = u.Position();
		const int power = u.tank ? 2 : 1;
		if (truck.team==u.Actor().team)
		{
			if (target.Distance(point)<32 && !u.OutOfAmmo()) guards += power;
			continue;
		}
		if (!m.vision[unsigned(truck.team)].Visible(point)) continue;
		const float range = u.tank ? Shot::vehicleReach : Spec(u.Actor().rank).reach;
		if (threatened(point,range)) danger += power;
	}
	for (const auto& b : m.buildings)
		if (const auto* spec = Defense(b.type); spec && b.Ready() && b.type!=Structure::Turret &&
			(Team(b.side)==truck.team || m.vision[unsigned(truck.team)].Visible(b.point)) &&
			(target.id || Team(b.side)==truck.team ? target.Distance(b.point)<spec->range+4.f : threatened(b.point,spec->range)))
			(Team(b.side)==truck.team ? guards : danger) += 2;
	return std::max(0,danger-guards);
}

// Rank by horizontal distance to the nearest edge of the source. Keep
// the square loading zones in Pickup::Distance separate from this metric.
static float DistanceSquared(Vec3 from, const Pickup& target)
{
	const float x = std::max(0.f,std::abs(from.x-target.point.x)-target.half.x);
	const float z = std::max(0.f,std::abs(from.z-target.point.z)-target.half.z);
	return x*x+z*z;
}

// Either ramp can be the entrance. Compare both approaches using the
// same distance field. A single open ramp also doubles as the way out.
std::optional<DepotRoute> DepotLane(NavigationGrid& grid, const NavigationGrid& ground, const Building& depot, Vec3 from)
{
	const auto center = depot.point+Front(depot.facing)*4;
	const auto right = Front(depot.facing+1);
	const auto pass = TruckAccess(Team(depot.side));
	const auto& routes = grid.Distances(grid.Index(grid.NearestOpen(from,pass)),pass);
	const auto gate = [&](float sign) -> std::optional<Vec3> {
		// The truck grid includes the depot's own turning clearance.
		// Use the tighter grid for the last straight stretch to its deck.
		const auto ramp = center+right*(8*sign);
		if (!ground.Contains(ramp) || ground.blocked[unsigned(ground.Index(ramp))]) return {};
		for (float side : {12.f,14.f,10.f})
			for (float offset : {0.f,2.f,-2.f,4.f})
			{
				const auto point = center+right*(side*sign)+Front(depot.facing)*offset;
				const int cell = grid.Index(point);
				if (grid.Contains(point) && routes[unsigned(cell)]<=anyRoute && !grid.Blocked(unsigned(cell),pass) &&
					ground.ClearSegment(ramp,point))
					return grid.Position(cell);
			}
		return {};
	};
	const auto positive = gate(1), negative = gate(-1);
	if (!positive && !negative) return {};

	std::array<NavigationGrid::Stop,2> ramps;
	unsigned count = 0;
	for (const auto& p : {positive,negative})
		if (p) ramps[count++] = {*p,sim::hypot(center.x-p->x,center.z-p->z)};
	const auto trip = grid.PlanRoad(from,std::span(ramps).first(count),pass);
	if (!trip) return {};
	const auto exit = trip->goal==ramps[0].point ? ramps[count-1].point : ramps[0].point;
	return DepotRoute{trip->goal,exit,trip->length};
}

static int NearestDepot(Mission& mission, const Tank& truck, bool manual, std::optional<DepotRoute>* delivery = nullptr)
{
	const auto here = truck.patrol.position;
	int depot = -1;
	float nearest = std::numeric_limits<float>::max();
	for (unsigned i=0;i<mission.buildings.size();++i)
	{
		const auto& b = mission.buildings[i];
		if (!b.AcceptsCargo(unsigned(truck.team))) continue;
		const Pickup receiver{0,0,b.point,{b.Radius(),0,b.Radius()}};
		if (manual && receiver.Distance(here)>=8.f) continue;
		// Gathering ranks sources around the closest depot. A loaded
		// truck compares the drive to the actual unloading ramps.
		const float range = DistanceSquared(here,receiver);
		if (!delivery && range>=nearest) continue;
		const auto lane = DepotLane(mission.tracks,mission.map.navigation,b,here);
		if (!lane) continue;
		const float cost = delivery ? lane->length : range;
		if (cost>=nearest) continue;
		nearest = cost;
		if (delivery) *delivery = lane;
		depot = int(i);
	}
	return depot;
}

// A straight line from one base to the opposite one runs through the
// summit. Mark hostile firing positions on a temporary copy of the truck
// grid instead. An outbound convoy can take the longer perimeter road.
NavigationGrid& RecoveryRoads(Mission& m, Team team)
{
	auto& roads = m.PreviewTracks();
	// The threat check tests the actual segment, including its bends.
	// Allow for the truck nose, the last half-cell and the distance at
	// which the driver starts steering toward the next waypoint.
	const auto margin = m.map.turningRadius[unsigned(VehicleKind::Truck)]+roads.step*.5f+1.5f;
	const auto avoid = [&](Vec3 at, float radius) {
		const Vec3 pad{radius,0,radius};
		const int a = roads.Index(at-pad), b = roads.Index(at+pad);
		for (int z=a/roads.width;z<=b/roads.width;++z)
			for (int x=a%roads.width;x<=b%roads.width;++x)
			{
				const int cell = z*roads.width+x;
				const auto delta = roads.Position(cell)-at;
				if (delta.x*delta.x+delta.z*delta.z<=radius*radius)
					roads.blocked[unsigned(cell)] = 1;
			}
	};
	for (const auto& u : m.roster)
	{
		if (!m.Spotted(unsigned(team),u) || (u.tank && !u.tank->Combat())) continue;
		const float reach = u.tank ? Shot::vehicleReach : Spec(u.Actor().rank).reach;
		avoid(u.Position(),reach+margin);
	}
	for (const auto& b : m.buildings)
		if (const auto* gun = Defense(b.type); gun && b.Ready() && b.type!=Structure::Turret && m.Spotted(unsigned(team),b))
			avoid(b.point,gun->range+margin);
	return roads;
}

// Save only the bends. Unrelated construction and other teams may reuse
// the scratch grid immediately. The driver still yields and steers normally.
static bool PlotCourse(Tank& truck, NavigationGrid& roads, Vec3 goal)
{
	auto& path = truck.haul.course;
	path.clear();
	const auto pass = truck.RoutePass();
	const auto from = truck.patrol.position;
	if (roads.Blocked(unsigned(roads.Index(from)),pass)) return false;
	const NavigationGrid::Stop stop{goal};
	return roads.PlanRoad(from,{&stop,1},pass,&path).has_value();
}

static void FollowCourse(SquadMember& driver)
{
	auto& path = driver.tank->haul.course;
	if (path.empty()) return;
	while (path.size()>1)
	{
		const auto delta = driver.Position()-path.back();
		if (delta.x*delta.x+delta.z*delta.z>2.25f) break;
		path.pop_back();
	}
	driver.order.goal = path.back();
}

// Send one empty truck per fallen base while the others gather locally.
// Only settled piles count. The depot still has to receive the load.
static Pickup RecoverSalvage(Mission& m, Tank& truck, Pickup local)
{
	const auto side = unsigned(truck.team);
	const auto& army = m.armies[side];
	auto& job = truck.haul;
	// If a rival empties our pile en route, finish the trip at another
	// nearby pile even if a second truck has just topped up our bank.
	const bool diverted = job.salvageBase>=0;
	job.salvageBase = -1;
	if (!army.depotsBuilt || (!diverted && local.id && army.plastik>=2*Tank::capacity)) return local;
	constexpr float radius = 55;
	const auto nearBase = [&m](const Deposit& d, unsigned base) {
		if (d.kind!=ResourceKind::Plastik) return false;
		const auto delta = d.origin-m.map.yard.homes[base];
		return delta.x*delta.x+delta.z*delta.z<=radius*radius;
	};
	PerArmy<int> available{};
	for (unsigned base=0;base<m.armies.size();++base)
	{
		if (!m.vision[side].bases[base].Vacant()) continue;
		for (const auto& d : m.vision[side].salvage)
			if (nearBase(d,base)) available[base] += d.worth;
	}
	const int threshold = local.id && !diverted ? std::clamp(local.amount,Tank::capacity/2,Tank::capacity) : 1;
	if (std::ranges::max(available)<threshold) return local;
	int trucks = 0;
	for (const auto& u : std::span(m.roster).subspan(side*Mission::teamSize,Mission::teamSize))
	{
		if (!u.Alive() || !u.tank || !u.tank->Collector() || u.Passenger()) continue;
		++trucks;
		const auto& h = u.tank->haul;
		if (u.tank!=&truck && h.salvageBase>=0 && h.source && !h.returning)
			available[unsigned(h.salvageBase)] = 0;
	}
	// A lone hauler with an easy full load nearby should bank that first.
	const auto here = truck.patrol.position;
	if (!diverted && trucks==1 && local.amount>=Tank::capacity && local.Distance(here)<60) return local;
	if (std::ranges::max(available)<threshold) return local;
	auto& roads = RecoveryRoads(m,truck.team);
	const auto pass = truck.RoutePass();
	const auto origin = roads.Index(here);
	if (roads.Blocked(unsigned(origin),pass)) return local;
	const auto& distances = roads.Distances(origin,pass);
	struct Choice
	{
		int score = anyRoute, base = -1;
		Pickup source{};
		Vec3 bay{};
	} best;
	for (unsigned base=0;base<m.armies.size();++base)
	{
		if (available[base]<threshold) continue;
		Choice option;
		int reachable = 0;
		for (const auto& d : m.vision[side].salvage)
		{
			if (!nearBase(d,base) || job.Avoids(d.scrapId,m.ticks)) continue;
			const Pickup candidate{d.scrapId,d.worth,d.origin,{}};
			const auto bay = LoadingBay(roads,here,candidate,pass);
			if (!bay) continue;
			reachable += d.worth;
			// A substantial pile is worth a few extra cells of travel.
			const int score = distances[unsigned(roads.Index(*bay))]-std::min(d.worth,Tank::capacity)/4;
			if (score<option.score) option = {score,int(base),candidate,*bay};
		}
		// A rich stash behind a sealed wall cannot justify a trip for
		// the one loose chip outside it.
		if (reachable>=threshold && option.score<best.score) best = option;
	}
	if (!best.source.id || !PlotCourse(truck,roads,best.bay)) return local;
	job.salvageBase = best.base;
	return best.source;
}

// Put an empty truck to work at a new depot. Keep one crew on a productive
// local route, and avoid sending several trucks after the same remote load.
// Once the first delivery lands, ordinary nearest-depot selection takes over.
static Pickup SupplyOutpost(Mission& m, Tank& truck, Vec3 origin, Pickup local, ResourceKind preferred)
{
	const auto side = unsigned(truck.team);
	auto& haul = truck.haul;
	haul.outpost = false;
	if (m.armies[side].depotsBuilt<2 || haul.salvageBase>=0) return {};
	const auto staffed = [&](Vec3 point) {
		for (const auto& u : std::span(m.roster).subspan(side*Mission::teamSize,Mission::teamSize))
		{
			const auto* other = u.tank;
			if (!u.Alive() || !other || other==&truck || !other->Collector()) continue;
			if (other->haul.source)
			{
				const auto task = m.KnownStock(side,other->haul.source);
				if (task.amount && task.Distance(point)<48) return true;
			}
			else if (other->cargo && Pickup{0,0,point,{}}.Distance(other->patrol.position)<48)
				return true;
		}
		return false;
	};
	const bool busy = local.amount && local.Distance(origin)<48;
	if (busy && !staffed(origin)) return {};
	const auto here = truck.patrol.position;
	const auto pass = truck.RoutePass();
	NavigationGrid* roads = nullptr;
	float best = 1e6f;
	Pickup source;
	Vec3 goal;
	for (const auto& depot : m.buildings)
	{
		if (!depot.AcceptsCargo(side) || depot.point==origin || (busy && staffed(depot.point))) continue;
		// Test loading positions from the ramp. One distance field serves
		// every pile, including the ones behind a blocked nearer pickup.
		if (!roads) roads = &RecoveryRoads(m,truck.team);
		const auto lane = DepotLane(*roads,m.map.navigation,depot,here);
		if (!lane) continue;
		Pickup nearest;
		Vec3 goalAtDepot;
		float range = 48*48+1;
		int stock = 0;
		ForEachPickup(m,side,[&](Pickup candidate) {
			if (candidate.kind!=preferred || haul.Avoids(candidate.id,m.ticks)) return;
			const float d = DistanceSquared(depot.point,candidate);
			if (d>48*48 || (d>=range && (!busy || stock>=Tank::capacity))) return;
			const auto bay = LoadingBay(*roads,lane->entry,candidate,pass,int(56/roads->step));
			if (!bay) return;
			stock += candidate.amount;
			if (d<range) { range = d; nearest = candidate; goalAtDepot = *bay; }
		});
		if (!nearest.amount || (busy && stock<Tank::capacity)) continue;
		const float cost = lane->length+std::sqrt(range);
		if (cost<best) { best = cost; source = nearest; goal = goalAtDepot; }
	}
	if (!source.id || !PlotCourse(truck,*roads,goal)) return {};
	haul.outpost = true;
	return source;
}

// Decide only when starting a new load. Account for teammates already
// en route so an entire fleet does not switch to batteries at once.
static ResourceKind NeededMaterial(const Mission& m, const Tank& truck)
{
	const auto side = unsigned(truck.team);
	int plastik = m.armies[side].plastik, energy = m.armies[side].energy;
	const auto members = std::span(m.roster).subspan(side*Mission::teamSize,Mission::teamSize);
	for (const auto& member : members)
	{
		const auto* other = member.tank;
		if (!other || !other->Collector() || other==&truck || !member.Alive()) continue;
		const auto next = m.KnownStock(side,other->haul.source);
		const auto material = other->cargo ? other->cargoKind : next.kind;
		const int incoming = std::min(Tank::capacity,other->cargo+next.amount);
		(material==ResourceKind::Energy ? energy : plastik) += incoming;
	}
	// Keep a PLASTIK reserve for the next depot. Two tanks' worth of
	// energy covers a short production run even after a costly upgrade.
	return plastik>=500 && energy<std::clamp(plastik/3,500,1000) ?
		ResourceKind::Energy : ResourceKind::Plastik;
}

Pickup Mission::FindPickup(Tank& truck, bool manual)
{
	// Partly loaded trucks make short detours only. Limit both the distance
	// to the object's edge and the route to a reachable loading position.
	constexpr float nearby = 6*cellSize;
	const bool toppingUp = truck.cargo>0;
	const auto preferred = toppingUp || manual ? truck.cargoKind : NeededMaterial(*this,truck);
	const int maxHops = toppingUp ? int(nearby/tracks.step) : anyRoute;
	Pickup result;
	float contested = std::numeric_limits<float>::max();
	truck.haul.escort = 0;
	float best = std::numeric_limits<float>::max();
	const auto here = truck.patrol.position;
	// Use the chosen drop-off, or the closest working depot. With no
	// reachable depot, a truck can still gather around its own position.
	auto origin = here;
	if (!manual)
	{
		int depot = truck.haul.stop;
		if (depot<0 || !buildings[unsigned(depot)].AcceptsCargo(unsigned(truck.team)))
			depot = NearestDepot(*this,truck,false);
		if (depot>=0) origin = buildings[unsigned(depot)].point;
	}
	const auto consider = [&](Pickup candidate) {
		if (candidate.amount<=0 || (toppingUp && candidate.kind!=preferred)) return;
		if (!manual && !toppingUp && candidate.kind==ResourceKind::Energy &&
			armies[unsigned(truck.team)].energy>=1000) return;
		const float reach = candidate.Distance(here);
		if ((manual && reach>=loadingReach) || (toppingUp && reach>nearby)) return;
		// Prefer a safe route to the needed material. If none is known,
		// work the other resource instead of idling at the depot.
		const float distance = manual ? reach : DistanceSquared(origin,candidate)+
			(candidate.kind==preferred ? 0.f : 4.f*map.yard.extent*map.yard.extent*2);
		if (distance>=best) return;
		if (!manual)
		{
			if (truck.haul.Avoids(candidate.id,ticks)) return;
			const int risk = Danger(*this,truck,candidate);
			if (risk)
			{
				if (toppingUp) return;
				const float cost = std::sqrt(distance)+float(risk)*55;
				if (cost<contested && LoadingBay(tracks,here,candidate,truck.RoutePass()))
				{
					contested = cost;
					truck.haul.escort = candidate.id;
				}
				return;
			}
			if (!LoadingBay(tracks,here,candidate,truck.RoutePass(),maxHops)) return;
		}
		best = distance;
		result = candidate;
	};
	ForEachPickup(*this,unsigned(truck.team),consider);
	if (!manual && !toppingUp && !Human(unsigned(truck.team)) && truck.haul.stop<0 && !truck.haul.assigned)
	{
		const auto remote = SupplyOutpost(*this,truck,origin,result,preferred);
		if (remote.amount) result = remote;
		else if (!result.amount || result.Distance(origin)>48 ||
			Pickup{0,0,origin,{}}.Distance(map.Home(unsigned(truck.team)))<60)
			result = RecoverSalvage(*this,truck,result);
	}
	if (result.id) truck.haul.escort = 0;
	return result;
}

void Mission::Dispatch(unsigned side, UnitMask mask, int source, int building)
{
	const auto target = KnownStock(side,source);
	if (source && !target.amount) return;
	if (building>=0 && (unsigned(building)>=buildings.size() || !buildings[unsigned(building)].AcceptsCargo(side))) return;
	bool assigned = false;
	for (unsigned slot=0;slot<teamSize;++slot)
	{
		auto& member = roster[side*teamSize+slot];
		auto* truck = member.tank;
		if (!mask.Contains(slot) || !member.Alive() || !truck || !truck->Collector() || member.pilot || member.soldier->facility>=0) continue;
		const bool unload = truck->cargo==Tank::capacity ||
			(truck->cargo && (building>=0 || (source && target.kind!=truck->cargoKind)));
		truck->haul = {.assigned=source,.stop=building,.returning=unload};
		member.order = {member.Position()};
		truck->patrol.target = member.Position();
		assigned = true;
	}
	if (side==Side()) Notify(!assigned ? "Select a dump truck" : source ?
		(target.kind==ResourceKind::Energy ? "Collecting energy" : "Collecting PLASTIK") :
		building>=0 ? "Resource depot selected" : "Automatic collection");
}

void Mission::Collect(Tank& truck)
{
	auto& h = truck.haul;
	// Transfer one whole unit at a time. Interruptions and wrecks keep
	// only what actually left the source, even when trucks share a pile.
	if (truck.cargo>=Tank::capacity || !h.source) return;
	bool depleted;
	if (h.source>0)
	{
		auto& resource = map.yard.resources[unsigned(h.source-1)];
		if (!resource.remaining || (truck.cargo && resource.kind!=truck.cargoKind)) return;
		truck.cargoKind = resource.kind;
		depleted = --resource.remaining==0;
		if (depleted)
		{
			map.physics.remove_kinematic_box(resource.body);
			RefreshRoutes();
		}
	}
	else
	{
		auto scrap = std::ranges::find(map.deposits,h.source,&Deposit::scrapId);
		if (scrap==map.deposits.end() || (truck.cargo && scrap->kind!=truck.cargoKind)) return;
		truck.cargoKind = scrap->kind;
		depleted = --scrap->worth==0;
		if (depleted) map.deposits.erase(scrap);
		if (truck.cargoKind==ResourceKind::Plastik) ++armies[unsigned(truck.team)].recycled;
	}
	++truck.cargo;
	if (!depleted && truck.cargo<Tank::capacity) return;
	h.returning = truck.cargo==Tank::capacity || h.stop>=0;
	h.progress = h.source = 0;
}

void Mission::Haul(SquadMember& driver)
{
	auto& truck = *driver.tank;
	auto& h = truck.haul;
	const auto here = driver.Position();
	const bool manual = driver.pilot;
	const auto side = unsigned(truck.team);
	truck.tipping = std::max(0.f,truck.tipping-.025f);
	if (!manual && (!h.automatic || ticks<h.retry)) return;
	if (manual && (driver.pilot->buttons & (Player::ForwardKey|Player::Back)))
	{
		h.progress = h.source = 0;
		h.returning = truck.cargo==Tank::capacity;
		h.stop = -1;
		return;
	}

	// Explicit orders and direct possession override self-preservation.
	// A truck under fire protects its cargo instead of making a detour.
	if (!manual && !h.assigned && h.lastArmor>truck.armor && h.source)
	{
		if (!truck.cargo)
		{
			h.escort = h.avoid = h.source;
			h.avoidUntil = ticks+25*60;
			h.retry = ticks+8*60;
			h.source = h.progress = 0;
			h.salvageBase = -1;
			h.outpost = false;
			h.course.clear();
			h.lastArmor = truck.armor;
			driver.order = {Ground(map.Home(side),true,truck.RoutePass())};
			truck.patrol.target = here;
			return;
		}
		h.returning = true;
		h.source = h.progress = 0;
	}
	h.lastArmor = truck.armor;
	// A patrol may cut across a long trip after dispatch. Check the next
	// leg once per second and only replan when something threatens it.
	const bool intercepted = !manual && !h.progress && !h.course.empty() && ticks%60==0 &&
		Danger(*this,truck,{0,0,h.course.back(),{}});
	if (!manual && (h.routeVersion!=tracks.version || intercepted))
	{
		h.routeVersion = tracks.version;
		h.course.clear();
		if (!h.progress) driver.order.commanded = false;
	}
	if (h.returning || truck.cargo==Tank::capacity)
	{
		h.returning = true;
		std::optional<DepotRoute> lane;
		if (h.stop<0 || !buildings[unsigned(h.stop)].AcceptsCargo(side) || manual)
		{
			h.stop = NearestDepot(*this,truck,manual,&lane);
			if (h.stop<0)
			{
				// Keep the load and park until a friendly depot is reachable.
				h.progress = 0;
				if (!manual)
				{
					driver.order = {here};
					truck.patrol.target = here;
					h.retry = ticks+90;
				}
				return;
			}
			if (!manual) driver.order = {};
		}
		const auto& b = buildings[unsigned(h.stop)];
		if (lane || !driver.order.commanded || tracks.Blocked(unsigned(tracks.Index(driver.order.goal)),truck.RoutePass()))
		{
			if (!lane) lane = DepotLane(tracks,map.navigation,b,here);
			if (!lane) { h.stop = -1; h.retry = ticks+30; return; }
			h.course.clear();
			if (!manual && h.AvoidThreats())
			{
				auto& roads = RecoveryRoads(*this,truck.team);
				if (auto safe = DepotLane(roads,map.navigation,b,here); safe && PlotCourse(truck,roads,safe->entry))
					lane = safe;
			}
			h.entry = lane->entry;
			h.exit = lane->exit;
			driver.order = {h.entry};
			driver.order.commanded = true;
		}
		// Keep the departing truck's ramp clear. Hold the opposite arrival
		// beside its entrance, then restore the chosen route when it opens.
		if (!manual && h.course.size()<=1 && b.passage.slot>=0 && b.passage.end==h.entry)
		{
			if (driver.order.goal==h.entry)
			{
				const auto wait = h.entry+Front(b.facing)*8;
				if (map.yard.Contains(wait) && tracks.ClearSegment(h.entry,wait,truck.RoutePass()))
					driver.order.goal = wait;
			}
			return;
		}
		driver.order.goal = h.entry;
		if (!manual) FollowCourse(driver);
		const auto delta = here-h.entry;
		// A player can drive past the approach marker and stop directly
		// on the deck. Admit only trucks aligned with the open ramp.
		const auto offset = here-b.point;
		const bool onRamp = manual && std::abs(dot(offset,Front(b.facing))-Passage::lane)<1.2f &&
			std::abs(dot(offset,Front(b.facing+1)))<=9.f;
		if (!onRamp && delta.x*delta.x+delta.z*delta.z>(manual ? 20.f : 4.f)) return;
		truck.patrol.target = here;
		if (b.passage.slot<0 && (manual || !GiveWayAtRamp(*this,driver,b)))
			Enter(driver,unsigned(h.stop),here,h.exit);
		return;
	}

	// Let a loaded truck coast onto the ramp and hand off to the depot.
	// A passing truck must slow down before it can start extracting.
	if (manual && std::abs(truck.drive.speed)>.5f) return;
	Pickup source = KnownStock(side,h.source);
	if (!source.amount || (manual && source.Distance(here)>loadingReach))
	{
		h.course.clear();
		h.progress = h.source = 0;
		if (manual && ticks%6) return;
		if (!manual && h.assigned)
		{
			source = KnownStock(side,h.assigned);
			if (!source.amount) h.assigned = 0;
		}
		if (!h.assigned || manual) source = FindPickup(truck,manual);
		if (!source.amount)
		{
			if (truck.cargo)
			{
				// No safe local pickup remains. Skip the empty-truck retry delay.
				h.returning = true;
				return;
			}
			h.retry = ticks+150;
			if (!manual)
			{
				// A broke team may have no infantry left to scout. Its
				// empty automatic truck can still search beyond the gate.
				auto goal = h.escort ? Ground(map.Home(side),true,truck.RoutePass()) : here;
				if (!Human(side) && !h.escort && armies[side].depotsBuilt)
					goal = ScoutGoal(side,here,true).value_or(here);
				driver.order = {goal};
			}
			return;
		}
		if (truck.cargo && source.kind!=truck.cargoKind)
		{
			h.returning = true;
			return;
		}
		h.source = source.id;
		if (!manual) driver.order.commanded = false;
	}
	if (!manual && !driver.order.commanded && !h.progress)
	{
		// A new recovery assignment already has a route. Rebuild it only
		// when the grid changes or we move to a second loading point.
		std::optional<Vec3> bay;
		if (!h.course.empty()) bay = h.course.back();
		else
		{
			auto& roads = h.AvoidThreats() ? RecoveryRoads(*this,truck.team) : tracks;
			bay = LoadingBay(roads,here,source,truck.RoutePass());
			if (bay && h.AvoidThreats() && !PlotCourse(truck,roads,*bay)) bay.reset();
		}
		if (!bay)
		{
			h.assigned = h.source = 0;
			h.retry = ticks+30;
			if (h.AvoidThreats())
			{
				// Do not coast into an ambush on the old waypoint.
				h.returning = truck.cargo>0;
				driver.order = {here};
				truck.patrol.target = here;
			}
			return;
		}
		driver.order = {*bay};
		driver.order.commanded = true;
	}
	if (source.Distance(here)>(manual ? loadingReach : 8.6f))
	{
		if (!manual) FollowCourse(driver);
		if (!manual && tracks.Blocked(unsigned(tracks.Index(driver.order.goal)),truck.RoutePass())) h.source = 0;
		h.progress = 0;
		return;
	}
	driver.order = {here};
	truck.patrol.target = here;
	h.beam = source.point;
	if (++h.progress==1) sounds.push_back({SoundEvent::Gather,here});
	if (h.progress%Tank::Haul::ticksPerUnit==0) Collect(truck);
}
