#include "mission.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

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
		return {id,site.remaining,site.shape.center,site.shape.half};
	}
	if (id<0)
		for (const auto& scrap : map.deposits)
			if (scrap.scrapId==id) return {id,scrap.worth,scrap.origin,{}};
	return {};
}

// A model can have a blocked near face and a clear loading bay on its far
// side. Look at all reachable cells along the perimeter. A single cached
// distance field from the truck covers every source and depot considered.
static constexpr int anyRoute = std::numeric_limits<NavigationGrid::Distance>::max()-1;
static std::optional<Vec3> Approach(NavigationGrid& grid, Vec3 from, Pickup target, unsigned pass, int hops = anyRoute)
{
	if (target.Distance(from)<=7.5f) return from;
	const auto span = target.half+Vec3{7.5f,0,7.5f};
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
			if (target.Distance(p)>7.5f) continue;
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
	const auto road = target.point-start;
	const float inv = 1.f/std::max(simplegl::dot(road,road),1.f);
	int danger = 0, guards = 0;
	for (const auto& u : m.roster)
	{
		if (!u.Alive() || u.Passenger() || (u.tank && !u.tank->Combat())) continue;
		const auto point = u.Position();
		const int power = u.tank ? 2 : 1;
		if (truck.team==u.Actor().team)
		{
			if (target.Distance(point)<32) guards += power;
			continue;
		}
		const float range = u.tank ? 48.f : Spec(u.Actor().rank).reach;
		if (target.Distance(point)<range+3.f) danger += power;
		else
		{
			const float t = std::clamp(simplegl::dot(point-start,road)*inv,0.f,1.f);
			const auto delta = start+road*t-point;
			if (dot(delta,delta)<range*range*.6f) danger += power;
		}
	}
	for (const auto& b : m.buildings)
		if (const auto* spec = Defense(b.type); spec && b.Ready() && target.Distance(b.point)<spec->range+4.f)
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
struct Lane { Vec3 entry, exit; float length; };
static std::optional<Lane> DepotLane(Mission& m, const Building& depot, Vec3 from)
{
	auto& grid = m.tracks;
	const auto center = depot.point+Front(depot.facing)*4;
	const auto right = Front(depot.facing+1);
	const auto pass = Access(Team(depot.side));
	const auto& routes = grid.Distances(grid.Index(grid.NearestOpen(from,pass)),pass);
	const auto gate = [&](float sign) -> std::optional<Vec3> {
		// The truck grid includes the depot's own turning clearance.
		// Use the tighter grid for the last straight stretch to its deck.
		const auto ramp = center+right*(8*sign);
		const auto& ground = m.map.navigation;
		if (!Yard::Contains(ramp) || ground.blocked[unsigned(ground.Index(ramp))]) return {};
		for (float side : {12.f,14.f,10.f})
			for (float offset : {0.f,2.f,-2.f,4.f})
			{
				const auto point = center+right*(side*sign)+Front(depot.facing)*offset;
				const int cell = grid.Index(point);
				if (Yard::Contains(point) && routes[unsigned(cell)]<=anyRoute && !grid.blocked[unsigned(cell)] &&
					ground.ClearSegment(ramp,point))
					return grid.Position(cell);
			}
		return {};
	};
	const auto positive = gate(1), negative = gate(-1);
	if (!positive && !negative) return {};

	// A clear diagonal is cheaper than a staircase of grid hops. Include
	// the final alignment with the deck when a gate is offset by cover.
	const auto length = [&](Vec3 p) {
		const auto road = from-p, deck = center-p;
		const float approach = grid.ClearSegment(from,p,pass) ? std::hypot(road.x,road.z) :
			float(routes[unsigned(grid.Index(p))])*grid.step;
		return approach+std::hypot(deck.x,deck.z);
	};
	if (!positive) return Lane{*negative,*negative,length(*negative)};
	if (!negative) return Lane{*positive,*positive,length(*positive)};
	const float leftCost = length(*negative), rightCost = length(*positive);
	if (leftCost<rightCost) return Lane{*negative,*positive,leftCost};
	return Lane{*positive,*negative,rightCost};
}

static int NearestDepot(Mission& mission, const Tank& truck, bool manual, std::optional<Lane>* delivery = nullptr)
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
		const auto lane = DepotLane(mission,b,here);
		if (!lane) continue;
		const float cost = delivery ? lane->length : range;
		if (cost>=nearest) continue;
		nearest = cost;
		if (delivery) *delivery = lane;
		depot = int(i);
	}
	return depot;
}

Pickup Mission::FindPickup(Tank& truck, bool manual)
{
	// Partly loaded trucks make short detours only. Limit both the distance
	// to the object's edge and the route to a reachable loading position.
	constexpr float nearby = 6*cellSize;
	const bool toppingUp = truck.cargo>0;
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
		if (candidate.amount<=0) return;
		const float reach = candidate.Distance(here);
		if ((manual && reach>=7.5f) || (toppingUp && reach>nearby)) return;
		const float distance = manual ? reach : DistanceSquared(origin,candidate);
		if (distance>=best) return;
		if (!manual)
		{
			if (truck.haul.avoid==candidate.id && ticks<truck.haul.avoidUntil) return;
			const int risk = Danger(*this,truck,candidate);
			if (risk)
			{
				if (toppingUp) return;
				const float cost = std::sqrt(distance)+float(risk)*55;
				if (cost<contested && Approach(tracks,here,candidate,Access(truck.team)))
				{
					contested = cost;
					truck.haul.escort = candidate.id;
				}
				return;
			}
			if (!Approach(tracks,here,candidate,Access(truck.team),maxHops)) return;
		}
		best = distance;
		result = candidate;
	};
	for (unsigned i=0;i<map.yard.resources.size();++i) consider(Stock(int(i)+1));
	for (auto& scrap : map.deposits)
		consider({scrap.scrapId,scrap.worth,scrap.origin,{}});
	if (result.id) truck.haul.escort = 0;
	return result;
}

void Mission::Dispatch(unsigned side, std::uint64_t mask, int source, int building)
{
	if (source && !Stock(source).amount) return;
	if (building>=0 && (unsigned(building)>=buildings.size() || !buildings[unsigned(building)].AcceptsCargo(side))) return;
	bool assigned = false;
	for (unsigned slot=0;slot<squad;++slot)
	{
		auto& member = roster[side*squad+slot];
		auto* truck = member.tank;
		if (!(mask & (1ULL<<slot)) || !member.Alive() || !truck || !truck->Collector() || member.pilot || member.soldier->facility>=0) continue;
		const bool unload = truck->cargo==Tank::capacity || (building>=0 && truck->cargo>0);
		truck->haul = {.assigned=source,.stop=building,.returning=unload};
		member.order = {member.Position()};
		truck->patrol.target = member.Position();
		assigned = true;
	}
	if (side==Side()) Notify(!assigned ? "Select a dump truck" : source ? "Collecting PLASTIK" :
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
		if (!resource.remaining) return;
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
		if (scrap==map.deposits.end()) return;
		depleted = --scrap->worth==0;
		if (depleted) map.deposits.erase(scrap);
		++armies[unsigned(truck.team)].recycled;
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
			h.lastArmor = truck.armor;
			driver.order = {Ground(Map::Home(side),true)};
			truck.patrol.target = here;
			return;
		}
		h.returning = true;
		h.source = h.progress = 0;
	}
	h.lastArmor = truck.armor;
	if (!manual && h.routeVersion!=tracks.version)
	{
		h.routeVersion = tracks.version;
		if (!h.progress) driver.order.commanded = false;
	}
	if (h.returning || truck.cargo==Tank::capacity)
	{
		h.returning = true;
		std::optional<Lane> lane;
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
		if (lane || !driver.order.commanded || tracks.blocked[unsigned(tracks.Index(driver.order.goal))])
		{
			if (!lane) lane = DepotLane(*this,b,here);
			if (!lane) { h.stop = -1; h.retry = ticks+30; return; }
			h.entry = lane->entry;
			h.exit = lane->exit;
			driver.order = {h.entry};
			driver.order.commanded = true;
		}
		// Keep the departing truck's ramp clear. Hold the opposite arrival
		// beside its entrance, then restore the chosen route when it opens.
		if (!manual && b.passage.slot>=0 && b.passage.end==h.entry)
		{
			if (driver.order.goal==h.entry)
			{
				const auto wait = h.entry+Front(b.facing)*8;
				if (Yard::Contains(wait) && tracks.ClearSegment(h.entry,wait))
					driver.order.goal = wait;
			}
			return;
		}
		driver.order.goal = h.entry;
		const auto delta = here-driver.order.goal;
		// A player can drive past the approach marker and stop directly
		// on the deck. Admit only trucks aligned with the open ramp.
		const auto offset = here-b.point;
		const bool onRamp = manual && std::abs(dot(offset,Front(b.facing))-Passage::lane)<1.2f &&
			std::abs(dot(offset,Front(b.facing+1)))<=9.f;
		if (!onRamp && delta.x*delta.x+delta.z*delta.z>(manual ? 20.f : 4.f)) return;
		truck.patrol.target = here;
		if (b.passage.slot<0) Enter(driver,unsigned(h.stop),here,h.exit);
		return;
	}

	Pickup source = Stock(h.source);
	if (!source.amount || (manual && source.Distance(here)>7.5f))
	{
		h.progress = h.source = 0;
		if (manual && ticks%6) return;
		if (!manual && h.assigned)
		{
			source = Stock(h.assigned);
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
			if (!manual) driver.order = {h.escort ? Ground(Map::Home(side),true) : here};
			return;
		}
		h.source = source.id;
		if (!manual) driver.order.commanded = false;
	}
	if (!manual && !driver.order.commanded && !h.progress)
	{
		const auto bay = Approach(tracks,here,source,Access(truck.team));
		if (!bay) { h.assigned = h.source = 0; h.retry = ticks+30; return; }
		driver.order = {*bay};
		driver.order.commanded = true;
	}
	if (source.Distance(here)>(manual ? 7.5f : 8.6f))
	{
		if (!manual && tracks.blocked[unsigned(tracks.Index(driver.order.goal))]) h.source = 0;
		h.progress = 0;
		return;
	}
	driver.order = {here};
	truck.patrol.target = here;
	h.beam = source.point;
	if (++h.progress==1) sounds.push_back({SoundEvent::Gather,here});
	if (h.progress%Tank::Haul::ticksPerUnit==0) Collect(truck);
}
