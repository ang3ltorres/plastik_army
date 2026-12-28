#include "commander_plan.hpp"
#include "logistics.hpp"

#include <algorithm>
#include <cmath>

using simplegl::Vec3;

// Overlapping 48 m squares keep a pile split by a cell boundary together.
// Each pickup touches four bins, regardless of the number of wrecks.
struct Survey
{
	static constexpr int step = 24;
	float extent;
	static constexpr int width = int(2*Yard::maxExtent)/step+2;
	struct Field
	{
		Vec3 sum{};
		int stock{};
		float savings{};
		Vec3 Center() const { return sum*(1.f/float(stock)); }
	};
	std::array<Field,width*width> fields{};

	void Add(Pickup source, float haul)
	{
		const unsigned x = unsigned((std::clamp(source.point.x,-extent,extent)+extent)/step);
		const unsigned z = unsigned((std::clamp(source.point.z,-extent,extent)+extent)/step);
		for (unsigned offset : {0u,1u,unsigned(width),unsigned(width+1)})
		{
			auto& field = fields[z*width+x+offset];
			field.sum = field.sum+source.point*float(source.amount);
			field.stock += source.amount;
			// Estimate one-way meters saved over all remaining truckloads.
			field.savings += (haul-step)*float(source.amount)/Tank::capacity;
		}
	}
};

static bool NearRival(const Mission& m, unsigned side, Vec3 point)
{
	for (unsigned i=0;i<m.armies.size();++i)
		if (i!=m.map.starts[side] && !m.vision[side].bases[i].Vacant() && GroundDistance(m.map.yard.homes[i],point)<70) return true;
	// A reservation belongs to its owner. Rivals only see foundations
	// after a bulldozer arrives and starts pouring the depot.
	for (const auto& b : m.buildings)
		if (m.Spotted(side,b) && b.type==Structure::Depot && GroundDistance(b.point,point)<48)
			return true;
	return false;
}

// Simulate a finished depot on the scratch road grid. A valid lane must
// still connect to the crew and to enough nearby stock to repay the trip.
// Stamping the footprint here prevents counting loads behind the new wall.
static bool CanDeliver(const Mission& m, NavigationGrid& roads, const Building& depot,
	Vec3 crew, int minimum)
{
	const auto pass = WorkerAccess(Team(depot.side));
	roads.Block(depot.point,{},depot.TrackRadius());
	roads.fields.clear();
	const auto lane = DepotLane(roads,m.map.navigation,depot,crew);
	if (!lane || lane->entry==lane->exit) return false;

	// The bulldozer can be on the far side of a closed road. Reuse the
	// ramp's loading field to check every truck without flooding per unit.
	const auto& routes = roads.Distances(roads.Index(lane->entry),pass);
	const auto units = std::span(m.roster).subspan(unsigned(depot.side)*Mission::teamSize,Mission::teamSize);
	if (std::ranges::none_of(units,[&](const SquadMember& u) {
		if (!u.Alive() || u.Passenger() || !u.tank || !u.tank->Collector()) return false;
		const auto cell = roads.Index(roads.NearestOpen(u.Position(),pass));
		return routes[unsigned(cell)]<=anyRoute;
	})) return false;

	int reachable = 0;
	ForEachPickup(m,unsigned(depot.side),[&](Pickup stock) {
		if (reachable>=minimum || stock.Distance(depot.point)>44) return;
		if (LoadingBay(roads,lane->entry,stock,pass,int(56/roads.step))) reachable += stock.amount;
	});
	return reachable>=minimum;
}

static bool BuildNear(Mission& m, unsigned side, SquadMember& crew, Vec3 center, int minimum)
{
	constexpr auto depot = Structure::Depot;
	const auto pass = WorkerAccess(Team(side));
	const auto start = crew.Position();
	const unsigned first = m.map.Facing(side,0);
	auto& roads = RecoveryRoads(m,Team(side));
	const auto origin = roads.NearestOpen(start,pass);
	const auto clear = [&](Vec3 point) {
		return m.map.yard.Contains(point) && !roads.Blocked(unsigned(roads.Index(point)),pass);
	};
	// Put the unloading lane on the field's near side, facing the supply.
	// Offset the deck away from the closest hostile base. Otherwise it
	// often sits right on the exposed inside bend of the assault route.
	const auto from = start-center;
	const unsigned near = std::abs(from.x)>std::abs(from.z) ? (from.x>0 ? 0u : 2u) : (from.z>0 ? 1u : 3u);
	Vec3 enemy{};
	float exposure = 165;
	for (unsigned i=0;i<m.armies.size();++i)
	{
		if (m.map.starts[side]==i || m.vision[side].bases[i].Vacant()) continue;
		const auto rival = m.map.yard.homes[i];
		const float distance = GroundDistance(center,rival);
		if (distance<exposure) { exposure = distance; enemy = rival; }
	}
	int trials = 0;
	for (float radius : {20.f,24.f,16.f,28.f})
		for (unsigned turn : {0u,1u,3u,2u})
		{
			const auto face = (near+turn+2)%4;
			const auto front = Front(face), right = Front(face+1);
			const float offset = dot(center-enemy,right);
			const float away = std::copysign(12.f,offset);
			const std::array shifts{away,0.f,8.f,-8.f};
			const auto skip = std::abs(offset)<32 || exposure>=165 ? 1u : 0u;
			for (float shift : std::span(shifts).subspan(skip))
			{
				const auto point = m.map.yard.Surface(Snap(center-front*radius+right*shift,depot));
				const auto deck = point+front*4;
				if (!clear(point) || !clear(deck+right*12) || !clear(deck-right*12)) continue;
				const Construction job{depot,point,(face+4-first)%4,0,1,side};
				if (!SuitableSite(m,job) || NearRival(m,side,point)) continue;
				// Full route floods are reserved for the best few candidates.
				if (CanDeliver(m,roads,{point,int(side),depot,face},origin,minimum))
				{
					const auto slot = unsigned(&crew-m.roster.data())%Mission::teamSize;
					if (m.Build(job,false,UnitMask::One(unsigned(slot)))) return true;
				}
				if (++trials==3) return false;
				RecoveryRoads(m,Team(side));
			}
		}
	return false;
}

bool ExpandSupply(Mission& m, unsigned side, const ArmyReport& report)
{
	const auto& army = m.armies[side];
	constexpr int truck = fleet[unsigned(VehicleKind::Truck)].price;
	if (!army.depotsBuilt || report.Planned(Structure::Depot)>army.depotsBuilt || report.invaders ||
		!report.trucks || army.plastik<Cost(Structure::Depot)+truck) return false;
	auto* crew = m.Builder(side);
	if (!crew || crew->order.repair>=0 || crew->soldier->facility>=0) return false;

	// A large stain behind a wall looks abundant on the map. Count it
	// only if a truck can get from a working ramp to a loading position.
	// Cache the ramp once per depot and reuse its field across all pickups.
	const auto pass = WorkerAccess(Team(side));
	const auto from = report.collector>=0 ? m.roster[unsigned(report.collector)].Position() : crew->Position();
	std::vector<std::pair<Vec3,Vec3>> ramps;
	for (const auto& b : m.buildings)
		if (b.AcceptsCargo(side))
			if (const auto lane = DepotLane(m.tracks,m.map.navigation,b,from))
				ramps.emplace_back(b.point,lane->entry);

	Survey survey{m.map.yard.extent};
	int served = 0;
	ForEachPickup(m,side,[&](Pickup stock) {
		// A distant battery cannot pay for its own depot. Survey it only
		// when we have both a shortfall and the means to open a new lane.
		if (stock.kind==ResourceKind::Energy && (army.energy>=500 || army.plastik<2*Cost(Structure::Depot))) return;
		float distance = 2*m.map.yard.extent;
		for (const auto& [depot,ramp] : ramps)
		{
			const auto haul = stock.Distance(depot);
			if (haul<60 && LoadingBay(m.tracks,ramp,stock,pass,int(96/m.tracks.step)))
			{
				served += stock.amount;
				return;
			}
			distance = std::min(distance,haul);
		}
		if (distance>=60) survey.Add(stock,distance);
	});
	// A rich start can keep a single ramp occupied for most of the game.
	// Open a second route while it still pays, then require a working
	// first outpost and a third truck before splitting the crews again.
	const auto& bot = m.commanders[side];
	const bool surplus = served>=report.trucks*2*Tank::capacity;
	if (surplus)
	{
		if (report.trucks<=army.depotsBuilt || army.depotsBuilt>=3 || report.fighters<6 ||
			!report.AtHome(Structure::Tower) || !report.AtHome(Structure::Barracks) ||
			bot.watch.Holding(m.ticks) || bot.rally.Active(m.ticks) ||
			army.plastik<bot.supplyReserve+Cost(Structure::Depot)+Spec(Rank::Grunt).price) return false;
		if (army.depotsBuilt>1 && std::ranges::none_of(m.buildings,[&](const Building& b) {
			return b.AcceptsCargo(side) && GroundDistance(b.point,m.map.Home(side))>75 &&
				b.Unloaded()>=3*Tank::capacity && m.ticks-b.lastDelivery[side]<60*60;
		})) return false;
	}
	const int minimum = (surplus ? 6 : served<Tank::capacity ? 2 : 3)*Tank::capacity;
	const unsigned flank = bot.OpeningTarget(m,side);
	const bool opening = !bot.raid.next && bot.raid.start<0 && army.depotsBuilt==1 && !m.vision[side].bases[flank].Vacant();
	std::vector<std::pair<float,Vec3>> choices;
	for (const auto& field : survey.fields)
	{
		if (field.stock<minimum || field.savings<120) continue;
		const auto point = field.Center();
		if (NearRival(m,side,point) || (surplus && GroundDistance(m.map.Home(side),point)<76)) continue;
		// Prefer a short transfer for our trucks as well as our builder.
		// The first depot is often on the opposite flank from the crew.
		float transfer = 1e6f;
		for (const auto& b : m.buildings)
			if (b.AcceptsCargo(side)) transfer = std::min(transfer,GroundDistance(point,b.point));
		// When two fields are comparable, let the first assault protect
		// the new route instead of splitting the army between two flanks.
		const float support = opening && GroundDistance(point,m.map.yard.homes[flank])<165 ? 245.f : 0.f;
		const float score = float(std::min(field.stock,1000))+.25f*std::min(650.f,field.savings)
			-.6f*GroundDistance(point,crew->Position())-3.f*transfer+support;
		choices.emplace_back(score,point);
	}
	std::stable_sort(choices.begin(),choices.end(),[](const auto& a,const auto& b){ return a.first>b.first; });
	std::array<Vec3,3> tried{};
	unsigned count = 0;
	for (const auto& [score,point] : choices)
	{
		if (std::ranges::any_of(std::span(tried).first(count),[&](Vec3 p){return GroundDistance(p,point)<32;})) continue;
		if (BuildNear(m,side,*crew,point,minimum)) return true;
		tried[count++] = point;
		if (count==tried.size()) break;
	}
	return false;
}
