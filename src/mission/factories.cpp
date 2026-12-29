#include "../mission.hpp"
#include "../simulation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <vector>

using simplegl::Vec3;

// AI and setup code can request the first live factory of a given type.
// Each type has a permanent starting slot, even before it is built.
ProductionSite& Force::Site(Facility type)
{
	for (auto& site : sites)
		if (site.built && site.type==type) return site;
	return sites[unsigned(type)];
}

ProductionSite& Force::OpenSite(Facility type)
{
	for (auto& site : sites)
		if (!site.built && site.type==type) return site;
	return sites.emplace_back(type);
}

ProductionSite* Force::FindSite(std::size_t building)
{
	for (auto& site : sites)
		if (site.built && site.building==building) return &site;
	return nullptr;
}

int Force::FreeSlots() const
{
	int reserved = strength + (sargeWait>0);
	for (const auto& call : calls) reserved += call.Slots();
	for (const auto& site : sites) reserved += int(site.queue.size()) - site.Upgrading();
	return eliminated ? 0 : Map::teamSize-reserved;
}

bool Force::HasSlot() const
{
	return FreeSlots()>0;
}

// Check the owning army as well as the selected line. Orders already
// paid for continue when a prerequisite is lost, and can still be cancelled.
const char* Force::Requirement(Recruitment order) const
{
	if (order.hqLevel)
	{
		if (order.hqLevel!=HQLevel()+1) return "Check HQ level";
		if (!HasBarracks()) return "Finish a barracks first";
		if (order.hqLevel==3 && !std::ranges::any_of(sites,[](const auto& site) {
			return site.built && site.type==Facility::Garage;
		})) return "Finish a garage first";
	}
	else if (order.upgrade)
	{
		if (order.upgradeSite==Facility::Garage && HQLevel()<3) return "Requires HQ level 3";
		if (order.upgradeSite==Facility::Barracks && HQLevel()<2) return "Requires HQ level 2";
	}
	if (order.rank==Rank::Radio && HQLevel()<3) return "Requires HQ level 3";
	if (order.vehicle==VehicleKind::Huey && !SuperGarage()) return "Requires Super garage";
	return nullptr;
}

void Force::Enqueue(ProductionSite& site, Recruitment order)
{
	if (site.queue.empty()) site.production = float(order.Seconds());
	site.queue.push_back(order);
	plastik -= order.Cost();
	energy -= order.Energy();
}

// Remove the newest matching card so a repeated click cannot reset the
// progress of an identical unit already being trained.
bool Force::Cancel(ProductionSite& site, Recruitment order)
{
	if (!site.built) return false;
	auto& queue = site.queue;
	for (auto it=queue.end(); it!=queue.begin();)
	{
		--it;
		if (it->Code()!=order.Code()) continue;
		plastik += it->Cost();
		energy += it->Energy();
		if (it==queue.begin()) site.PopFront();
		else queue.erase(it);
		return true;
	}
	return false;
}

bool Mission::YardClear(Vec3 yard, float clearance) const
{
	for (const auto& body : map.tanks)
	{
		const auto at = body.actor->patrol.position;
		if (body.actor->armor && at.y-yard.y<=6 && GroundDistance(at,yard)<clearance+body.actor->spec.clearance) return false;
	}
	for (int i=0; i<int(roster.size()); ++i)
		if (!roster[unsigned(i)].tank && roster[unsigned(i)].Alive() && GroundDistance(Position(i),yard)<clearance) return false;
	return true;
}

bool Mission::Purchase(int side, VehicleKind kind, Vec3 point, bool preview)
{
	auto& force = armies[unsigned(side)];
	const auto& spec = fleet[unsigned(kind)];
	const auto line = std::ranges::find_if(force.sites,[&](const auto& site) { return site.Offers({kind}); });
	if (line==force.sites.end() || !force.HasSlot() || force.plastik < spec.price) return false;
	if (force.energy<spec.energy || force.Requirement({kind})) return false;

	if (!map.yard.Contains(point) || tracks.Blocked(unsigned(tracks.Index(point)),VehicleAccess(Team(side),kind))) return false;
	if (preview) return true;
	line->rally = tracks.Position(tracks.Index(point));
	return Train(unsigned(side),*line,{kind});
}

void Mission::Produce(unsigned side, float dt)
{
	for (auto& site : armies[side].sites)
	{
		if (site.rallyLeader>=0 && !CanLead(side,site.rallyLeader)) site.rallyLeader = -1;
		if (!site.queue.empty()) Deliver(side,site,dt);
	}
}

// Try the painted front first, then both flanks and the rear. Check the
// strip from the door to the pad and the ground route to the rally point.
std::optional<Vec3> Mission::ExitPoint(const ProductionSite& site, std::optional<VehicleKind> vehicle)
{
	const auto& building = buildings[site.building];
	auto& grid = vehicle ? tracks : map.navigation;
	const float clearance = vehicle ? fleet[unsigned(*vehicle)].clearance : 1.f;
	const bool flying = vehicle && fleet[unsigned(*vehicle)].altitude>0;
	const auto team = Team(building.side);
	const auto pass = vehicle && !flying ? VehicleAccess(team,*vehicle) : Access(team);
	const float reach = vehicle ? 14.f : 8.f;
	std::array<float,13> offsets{0,2,-2,4,-4,6,-6,8,-8,10,-10,12,-12};
	if (building.type==Structure::Barracks) offsets[0] = -3.f;
	else if (!vehicle) std::swap(offsets[0],offsets[armies[unsigned(building.side)].deployments%7]);
	std::optional<Vec3> slope;
	const std::vector<NavigationGrid::Distance>* routes = nullptr;
	for (unsigned turn : {0u,1u,3u,2u})
	{
		const auto front = Front(building.facing+turn), right = Front(building.facing+turn+1);
		for (float offset : offsets)
		{
			if (std::abs(offset)>=reach) break;
			const auto door = site.point+front*8+right*std::clamp(offset,-4.f,4.f);
			const auto pad = map.yard.Surface(site.point+front*reach+right*offset);
			const auto cell = unsigned(grid.Index(pad));
			if (!map.yard.Contains(pad) || grid.Blocked(cell,pass) || map.navigation.blocked[unsigned(map.navigation.Index(door))] ||
				!map.navigation.ClearSegment(door,pad) || !YardClear(pad,clearance)) continue;
			if (!flying && !grid.ClearSegment(pad,site.rally,pass))
			{
				if (!routes) routes = &grid.Distances(grid.Index(site.rally),pass);
				if ((*routes)[cell]==std::numeric_limits<NavigationGrid::Distance>::max()) continue;
			}
			if (!vehicle) return pad+Vec3{0,.05f,0};
			// Prefer level ground under the wheels. Keep the first usable
			// slope as a fallback when every other lane is closed.
			bool level = true;
			for (unsigned axis=0;axis<4;++axis)
			{
				const auto edge = map.yard.Surface(pad+Front(axis)*clearance);
				if (std::abs(edge.y-pad.y)>.1f) { level = false; break; }
			}
			if (level) return pad;
			if (!slope) slope = pad;
		}
	}
	return slope;
}

void Mission::Deliver(unsigned side, ProductionSite& site, float dt)
{
	if (site.production<=0 || (site.production-=dt)>0) return;
	const auto order = site.queue.front();
	if (order.upgrade)
	{
		++site.level;
		sounds.push_back({SoundEvent::Complete,site.point});
		if (side==Side()) Notify(order.hqLevel==2 ? "Super HQ   /   Garage, AA, pillbox, radar and Super barracks unlocked" :
			order.hqLevel==3 ? "HQ 3   /   Radio operator, Super garage and airfield unlocked" :
			site.type==Facility::Garage ?
			"Super garage ready   /   Dumdum here   /   Helicopters at airfields" :
			"Super barracks ready   /   Specialists unlocked");
	}
	else if (buildings[site.building].passage.slot>=0) { site.production = .1f; return; }
	else if (const auto point = ExitPoint(site,order.vehicle))
	{
		auto* unit = Deploy(side,order,*point,site.rally);
		if (!unit) { site.production = 1.f; return; }
		if (site.rallyLeader>=0)
		{
			const auto slot = unsigned(unit-roster.data())%teamSize;
			Escort(side,UnitMask::One(slot),site.rallyLeader);
		}
		else if (site.attackRally)
		{
			unit->order.commanded = true;
			unit->order.attackMove = true;
		}
		const auto& b = buildings[site.building];
		const auto forward = Front(b.facing), right = Front(b.facing+1);
		Vec3 start = b.point;
		if (b.type==Structure::Barracks) start = start+forward*2.73f-right*2.96f;
		else if (b.type==Structure::HQ) start = start-forward*1.12f-right*1.49f;
		// When the painted door is sealed the existing exit search may
		// reserve a different side. Keep that escape route usable.
		if (dot(*point-b.point,forward)<7) start = b.point+(*point-b.point)*.52f;
		Enter(*unit,site.building,start,*point);
		++armies[side].trained;
	}
	else
	{
		site.production = 1.f;
		if (side==Side()) Notify(std::string("Clear an exit or change rally   /   ")+siteNames[unsigned(site.type)]);
		return;
	}
	armies[side].spentEnergy += order.Energy();
	site.PopFront();
	commanders[side].nextSquads = 0;
}

bool Mission::Train(unsigned side, ProductionSite& site, Recruitment order)
{
	auto& force = armies[side];
	if (!site.Offers(order) || force.plastik<order.Cost()) return false;
	if (force.energy<order.Energy() || force.Requirement(order)) return false;
	if (order.upgrade)
	{
		if (site.Upgrading()) return false;
	}
	else
	{
		if (!force.HasSlot()) return false;
		if (order.vehicle && tracks.Blocked(unsigned(tracks.Index(site.rally)),VehicleAccess(Team(side),*order.vehicle))) return false;
	}
	force.Enqueue(site,order);
	if (side==Side()) Notify(std::string(order.Name())+(order.upgrade ? " upgrade queued" : " ordered"));
	return true;
}

bool Mission::Recruit(int side, Rank rank)
{
	const Recruitment order{.rank=rank};
	return Train(unsigned(side),armies[unsigned(side)].Site(order.Site()),order);
}

bool Mission::Upgrade(unsigned side)
{
	return Train(side,armies[side].Site(Facility::Barracks),{.upgrade=true});
}

void Mission::UpdateFactories(float dt)
{
	for (unsigned side = 0; side < armies.size(); ++side)
	{
		auto& force = armies[side];
		if (force.eliminated) continue;
		auto& hq = force.Site(Facility::HQ);
		if (hq.built && force.sargeWait>0 && (force.sargeWait-=dt)<=0)
		{
			auto& captain = roster[side*teamSize];
			auto& unit = *captain.soldier;
			auto point = std::optional{unit.spawn};
			if (map.navigation.blocked[unsigned(map.navigation.Index(*point))] || !YardClear(*point,1.f))
				point = ExitPoint(hq,{});
			if (point)
			{
				force.sargeWait = 0;
				unit.ResetAt(*point,double(ticks)/60);
				unit.parked = false;
				captain.enlisted = true;
				captain.groups = captain.automaticGroup = 128;
				captain.order = {*point};
				++force.strength;
				if (side==Side()) Notify("Sarge is back at HQ");
			}
			else force.sargeWait = 1.f;
		}
		Produce(side,dt);
	}
}
