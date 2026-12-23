#include "mission.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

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

static bool Receives(const Building& b, unsigned side)
{
	return b.health && unsigned(b.side)==side && (b.type==Structure::Depot || b.type==Structure::HQ);
}

static Vec3 Approach(const NavigationGrid& grid, Vec3 from, Pickup target)
{
	const auto span = target.half+Vec3{5.1f,0,5.1f};
	auto d = from-target.point;
	const auto scale = std::max(std::abs(d.x)/span.x,std::abs(d.z)/span.z);
	if (scale>0) d = d*(1/scale);
	return grid.NearestOpen(target.point+d);
}

Pickup Mission::FindPickup(const Tank& truck, bool manual)
{
	Pickup result;
	float best = manual ? 7.5f : std::numeric_limits<float>::max();
	const auto here = truck.patrol.position;
	const unsigned side = unsigned(truck.team);
	const auto consider = [&](Pickup candidate) {
		if (candidate.amount<=0) return;
		float cost = candidate.Distance(here);
		if (cost>=best) return;
		if (!manual)
		{
			// Spread automatic routes across nearby sources. A direct order
			// always takes priority, even when another driver is en route.
			for (const auto& vehicle : map.tanks)
			{
				const auto* other = vehicle.actor;
				if (other!=&truck && other->armor && other->team==truck.team && other->haul.source==candidate.id)
					cost += 24;
			}
			if (candidate.id<0 && candidate.amount<Tank::capacity) cost += 8;
			for (unsigned i=0;i<roster.size();++i)
			{
				const auto& enemy = roster[i];
				if (i/squad==side || !enemy.Alive() || enemy.Passenger()) continue;
				if (candidate.Distance(enemy.Position())<35) cost += 36;
			}
			if (cost>=best) return;
			const auto goal = Approach(tracks,here,candidate);
			if (candidate.Distance(goal)>7.5f ||
				(!tracks.ClearSegment(here,goal) && tracks.Distances(tracks.Index(goal))[unsigned(tracks.Index(here))]>10000)) return;
		}
		best = cost;
		result = candidate;
	};
	for (unsigned i=0;i<map.yard.resources.size();++i) consider(Stock(int(i)+1));
	for (auto& scrap : map.deposits)
		consider({scrap.scrapId,scrap.worth,scrap.origin,{}});
	return result;
}

void Mission::Dispatch(unsigned side, std::uint64_t mask, int source, int building)
{
	if (source && !Stock(source).amount) return;
	if (building>=0 && (unsigned(building)>=buildings.size() || !Receives(buildings[unsigned(building)],side))) return;
	bool assigned = false;
	for (unsigned slot=0;slot<squad;++slot)
	{
		auto& member = roster[side*squad+slot];
		auto* truck = member.tank;
		if (!(mask & (1ULL<<slot)) || !member.Alive() || !truck || !truck->Collector() || member.pilot) continue;
		truck->haul = {.assigned=source,.stop=building,.returning=truck->cargo>0};
		member.order = {member.Position()};
		truck->patrol.target = member.Position();
		assigned = true;
	}
	if (side==Side()) Notify(!assigned ? "Select a dump truck" : source ? "Collecting PLASTIK" : "Automatic collection");
}

void Mission::Collect(Tank& truck)
{
	auto& h = truck.haul;
	const int amount = std::min(Tank::capacity-truck.cargo,Stock(h.source).amount);
	if (amount<=0) return;
	truck.cargo += amount;
	if (h.source>0)
	{
		auto& resource = map.yard.resources[unsigned(h.source-1)];
		resource.remaining -= amount;
		if (!resource.remaining)
		{
			map.physics.remove_kinematic_box(resource.body);
			RefreshRoutes();
		}
	}
	else
	{
		auto scrap = std::ranges::find(map.deposits,h.source,&Deposit::scrapId);
		scrap->worth -= amount;
		if (!scrap->worth) map.deposits.erase(scrap);
		armies[unsigned(truck.team)].recycled += amount;
	}
	h.returning = true;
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
		h.returning = truck.cargo>0;
		h.stop = -1;
		return;
	}

	if (h.returning || truck.cargo==Tank::capacity)
	{
		if (h.stop<0 || !Receives(buildings[unsigned(h.stop)],side) || manual)
		{
			h.stop = -1;
			float nearest = manual ? 8.f : std::numeric_limits<float>::max();
			for (unsigned i=0;i<buildings.size();++i)
			{
				const auto& b = buildings[i];
				if (!Receives(b,side) || (!manual && armies[side].depotsBuilt && b.type==Structure::HQ)) continue;
				const Pickup receiver{0,0,b.point,{b.Radius(),0,b.Radius()}};
				const float distance = receiver.Distance(here);
				if (distance>=nearest) continue;
				if (!manual)
				{
					const auto goal = Approach(tracks,here,receiver);
					if (receiver.Distance(goal)>8 || (!tracks.ClearSegment(here,goal) &&
						tracks.Distances(tracks.Index(goal))[unsigned(tracks.Index(here))]>10000)) continue;
				}
				nearest = distance;
				h.stop = int(i);
			}
			if (h.stop<0) { h.progress = 0; h.retry = ticks+90; return; }
			if (!manual) driver.order = {};
		}
		const auto& b = buildings[unsigned(h.stop)];
		const Pickup receiver{0,0,b.point,{b.Radius(),0,b.Radius()}};
		if (!manual && (!driver.order.commanded || tracks.blocked[unsigned(tracks.Index(driver.order.goal))]))
		{
			driver.order = {Approach(tracks,here,receiver)};
			driver.order.commanded = true;
		}
		if (receiver.Distance(here)>9.1f) { h.progress = 0; return; }
		driver.order = {here};
		truck.patrol.target = here;
		h.beam = b.point+Vec3{0,2,0};
		truck.tipping = .92f*std::sin(float(++h.progress)*std::numbers::pi_v<float>/Tank::Haul::unloading);
		if (h.progress<Tank::Haul::unloading) return;
		auto& force = armies[side];
		force.plastik += truck.cargo;
		force.delivered += truck.cargo;
		++force.trips;
		sounds.push_back({SoundEvent::Deposit,here});
		truck.cargo = 0;
		h = {.assigned=h.assigned};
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
			h.retry = ticks+90;
			if (!manual) driver.order = {here};
			return;
		}
		h.source = source.id;
		if (!manual)
		{
			driver.order = {Approach(tracks,here,source)};
			driver.order.commanded = true;
		}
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
	if (h.progress>=Tank::Haul::loading) Collect(truck);
}
