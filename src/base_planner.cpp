#include "commander_plan.hpp"
#include "logistics.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

using simplegl::Vec3;

// Reserve an exit for every production line, including foundations whose
// collision boxes have not been placed yet. Truck clearance on the track
// grid is larger than the set of cells the building actually occupies.
static bool BlocksExit(const Building& site, const Building& obstacle)
{
	const auto front = Front(site.facing), right = Front(site.facing+1);
	const bool onFoot = site.type==Structure::Barracks;
	const float clearance = onFoot ? obstacle.Radius()+.9f : obstacle.TrackRadius();
	const auto blocked = [&](Vec3 pad) {
		const auto d = obstacle.point-pad;
		return std::max(std::abs(d.x),std::abs(d.z))<clearance;
	};
	if (site.type==Structure::Door)
	{
		const auto normal = WallGrid::Direction((site.facing+2)%8);
		return blocked(site.point+normal*10) || blocked(site.point-normal*10);
	}
	if (site.type==Structure::Depot)
	{
		const auto deck = site.point+front*4;
		return blocked(deck-right*12) || blocked(deck+right*12);
	}
	if (!site.Production()) return false;
	return blocked(onFoot ? site.point+front*8-right*3 : site.point+front*14);
}

static bool LeavesRoadsOpen(const Mission& m, const Building& candidate)
{
	// The home depot unloads across the road. Preserve the route from its
	// inner ramp at -6 to the center lane, even on mirrored starts.
	const auto forward = m.map.Facing(unsigned(candidate.side),0);
	const auto offset = candidate.point-m.map.Home(unsigned(candidate.side));
	const float lateral = dot(offset,Front(forward+1));
	if (std::abs(dot(offset,Front(forward)))<70 && std::abs(lateral+2)<candidate.Radius()+9) return false;
	const auto blocked = [&](const Building& other) {
		return BlocksExit(other,candidate) || BlocksExit(candidate,other);
	};
	for (const auto& b : m.buildings)
		if (b.side==candidate.side && b.Ready() && blocked(b)) return false;
	for (const auto& [id,job] : m.projects)
	{
		if (int(job.side)!=candidate.side) continue;
		const auto facing = job.type==Structure::Door ? job.turns : m.map.Facing(job.side,job.turns);
		for (unsigned i=0;i<job.sections;++i)
			if (blocked({job.Section(m.map,i),candidate.side,job.type,facing})) return false;
	}
	return true;
}

// A legal footprint can still close the last gap around its own dozer.
// Flood inward from the edge of a small window on the vehicle grid. An
// enclosed pocket created by this placement must touch its perimeter.
// Do this only for shortlisted sites, without invalidating live route fields.
static bool EnclosesRoad(const Mission& m, const Construction& site)
{
	const auto& grid = m.tracks;
	// A lane that needs the dozer to line up is still a way out.
	// Checking for parking space here can flag a gap that is already open.
	const auto pass = VehicleAccess(Team(site.side),VehicleKind::Bulldozer);
	constexpr int radius = 14, width = radius*2+1;
	const int center = grid.Index(site.Section(m.map,site.sections/2));
	const int column = center%grid.width, row = center/grid.width;
	enum Tile : unsigned char { Blocked, Open, NewSite };
	std::array<Tile,width*width> tiles{};
	std::array<unsigned,width*width> queue;
	unsigned head = 0, tail = 0;
	const auto visit = [&](unsigned cell) {
		if (tiles[cell]==Open)
		{
			tiles[cell] = Blocked;
			queue[tail++] = cell;
		}
	};
	for (int z=0;z<width;++z)
		for (int x=0;x<width;++x)
		{
			const int gx = column+x-radius, gz = row+z-radius;
			if (gx>=0 && gx<grid.width && gz>=0 && gz<grid.height &&
				!grid.Blocked(unsigned(gz*grid.width+gx),pass))
				tiles[unsigned(z*width+x)] = Open;
		}
	const auto block = [&](const Construction& job, Tile mark) {
		const int half = int(Building{job.point,int(job.side),job.type}.TrackRadius()/grid.step);
		for (unsigned i=0;i<job.sections;++i)
		{
			const int cell = grid.Index(job.Section(m.map,i));
			const int x = radius+cell%grid.width-column, z = radius+cell/grid.width-row;
			for (int j=std::max(0,z-half);j<=std::min(width-1,z+half);++j)
				for (int k=std::max(0,x-half);k<=std::min(width-1,x+half);++k)
					tiles[unsigned(j*width+k)] = mark;
		}
	};
	for (const auto& [id,job] : m.projects)
		if (job.side==site.side && (!job.progress || job.sections>1)) block(job,Blocked);
	block(site,NewSite);
	for (unsigned i=0;i<width;++i)
	{
		visit(i); visit(width*(width-1)+i);
		visit(i*width); visit(i*width+width-1);
	}
	while (head<tail)
	{
		const unsigned cell = queue[head++];
		if (cell>=width) visit(cell-width);
		if (cell+width<tiles.size()) visit(cell+width);
		if (cell%width) visit(cell-1);
		if (cell%width+1<width) visit(cell+1);
	}
	// Only the unvisited interior cells can belong to a sealed pocket.
	for (unsigned i=width+1;i<tiles.size()-width-1;++i)
		if (tiles[i]==Open && (tiles[i-1]==NewSite || tiles[i+1]==NewSite ||
			tiles[i-width]==NewSite || tiles[i+width]==NewSite)) return true;
	return false;
}

// Both deck ramps can be free while a wall cuts off the last loading
// spot at a nearby toy. Repeat the truck's own search on the preview.
static bool LeavesStockOpen(Mission& m, NavigationGrid& preview, const Building& depot, Vec3 yard)
{
	const auto lane = DepotLane(m.tracks,m.map.navigation,depot,yard);
	if (!lane) return true;
	const auto proposed = DepotLane(preview,m.map.navigation,depot,yard);
	if (!proposed || (lane->entry!=lane->exit && proposed->entry==proposed->exit)) return false;
	const auto pass = TruckAccess(Team(depot.side));
	bool open = true;
	ForEachPickup(m,unsigned(depot.side),[&](Pickup source) {
		if (!open || source.Distance(depot.point)>68) return;
		if (LoadingBay(m.tracks,lane->entry,source,pass,int(90/m.tracks.step)) &&
			!LoadingBay(preview,proposed->entry,source,pass,int(110/preview.step))) open = false;
	});
	return open;
}

// A clear launch pad can still be trapped behind a wall. Compare the
// vehicle routes before and after the full run, including paid sections
// the other builder has yet to pour. Only shortlisted sites need a flood.
bool PreservesAccess(Mission& m, const Construction& job)
{
	const auto side = job.side;
	const auto pass = Access(Team(side));
	const auto home = m.map.Home(side);
	const auto front = Front(m.map.Facing(side,0));
	auto& grid = m.tracks;
	auto& preview = m.PreviewTracks();
	const auto block = [&](const Construction& site) {
		const float radius = Building{site.point,int(side),site.type}.TrackRadius();
		for (unsigned i=0;i<site.sections;++i) preview.Block(site.Section(m.map,i),{},radius);
	};
	for (const auto& [id,paid] : m.projects)
		if (paid.side==side && paid.type!=Structure::Door) block(paid);
	block(job);
	const int yard = grid.Index(grid.NearestOpen(home+front*6,pass));
	if (preview.Blocked(unsigned(yard),pass)) return false;
	const auto& before = grid.Distances(yard,pass);
	const auto& after = preview.Distances(yard,pass);
	constexpr auto unreachable = std::numeric_limits<NavigationGrid::Distance>::max();
	if (job.type==Structure::Barracks)
	{
		const auto facing = m.map.Facing(side,job.turns);
		const auto launch = job.point+Front(facing)*14;
		const auto porch = job.point+Front(facing)*8-Front(facing+1)*3;
		if (!m.map.yard.Contains(launch) || after[unsigned(grid.Index(launch))]==unreachable ||
			!m.map.navigation.ClearSegment(porch,launch,pass)) return false;
	}
	// A dozer can reach each section during construction and still lose
	// access to the middle when both ends are complete. Keep a work spot
	// on either face for replacing a section after a battle.
	for (unsigned i=1;i+1<job.sections;++i)
	{
		const auto point = job.Section(m.map,i);
		bool serviceable = false;
		for (unsigned turn=0;turn<4 && !serviceable;++turn)
			for (float offset : {0.f,6.f,-6.f})
			{
				const auto at = point+Front(turn)*8+Front(turn+1)*offset;
				if (after[unsigned(grid.Index(at))]!=unreachable) { serviceable = true; break; }
			}
		if (!serviceable) return false;
	}
	const auto cell = [&](Vec3 point) { return unsigned(grid.Index(grid.NearestOpen(point,pass))); };
	const auto acceptable = [](int oldCost, int newCost) {
		// Permit a short adjustment around a factory or up to a quarter
		// of the drive on longer roads, capped at four seconds by truck.
		const int allowance = std::clamp(oldCost/4,4,16);
		return oldCost==unreachable || (newCost!=unreachable && newCost<=oldCost+allowance);
	};
	const auto clear = [&](Vec3 p) { const auto i = cell(p); return acceptable(before[i],after[i]); };
	for (auto road : BaseRoads(m.map,side)) if (!clear(road)) return false;
	for (const auto& b : m.buildings)
	{
		if (!b.Ready() || unsigned(b.side)!=side) continue;
		if (b.type==Structure::Depot)
		{
			const auto deck = b.point+Front(b.facing)*4, ramp = Front(b.facing+1)*12;
			// A truck can enter from either end. Preserve both connections
			// and compare the trip to the nearer usable ramp.
			const auto a = cell(deck+ramp), c = cell(deck-ramp);
			if ((before[a]!=unreachable && after[a]==unreachable) ||
				(before[c]!=unreachable && after[c]==unreachable) ||
				!acceptable(std::min(before[a],before[c]),std::min(after[a],after[c]))) return false;
			if (GroundDistance(b.point,job.point)<60 && !LeavesStockOpen(m,preview,b,grid.Position(yard))) return false;
		}
		if (b.Production() && b.type!=Structure::Barracks && !clear(b.point+Front(b.facing)*14)) return false;
	}
	return true;
}

bool SuitableSite(const Mission& m, const Construction& job)
{
	if (m.armies[job.side].plastik<job.Value()) return false;
	for (unsigned i=0;i<job.sections;++i)
	{
		const auto point = job.Section(m.map,i);
		if (!LeavesRoadsOpen(m,{point,int(job.side),job.type,m.map.Facing(job.side,job.turns)}) ||
			!m.CanBuild(int(job.side),point,job.type)) return false;
	}
	if (EnclosesRoad(m,job)) return false;
	return true;
}

// Search outward from an intended function of the base. Production faces
// the battlefield, defenses cover the mouth of the road, and logistics stay
// behind it. Rotate this layout into each of the four different home frames.
static bool Place(Mission& m, unsigned side, Structure type, float lateral, float advance)
{
	const auto& army = m.armies[side];
	if (army.Requirement(type) || army.plastik<Cost(type) || army.energy<BlueprintFor(type).energy) return false;
	const auto facing = m.map.Facing(side,0);
	const auto f = Front(facing), r = Front(facing+1);
	const auto target = Snap(m.map.Home(side)+f*advance+r*lateral,type);
	for (int radius=0;radius<=8;++radius)
		for (int x=-radius;x<=radius;++x)
			for (int z=-radius;z<=radius;++z)
			{
				if (std::max(std::abs(x),std::abs(z))!=radius) continue;
				const auto p = target+r*float(cellSize*x)+f*float(cellSize*z);
				const Construction job{type,m.map.yard.Surface(p),0,0,1,side};
				if (SuitableSite(m,job) && m.Build(job,false)) return true;
			}
	return false;
}

static bool CoverFlank(Mission& m, unsigned side, unsigned flank, Structure type, int spare, bool underAttack)
{
	const auto home = m.map.Home(side);
	const auto outward = Front(m.map.Facing(side,1))*(flank ? 1.f : -1.f);
	for (const auto& gun : m.buildings)
	{
		if (gun.type!=type || unsigned(gun.side)!=side || !gun.Ready()) continue;
		if (dot(gun.point-home,outward)>0 && GroundDistance(gun.point,home)<=75 &&
			Fortify(m,gun,spare,underAttack)) return true;
	}
	return false;
}

// Towers cover the approach roads. Short-range pillboxes protect the
// flanks, where a raider can get between a factory and its unloading ramp.
static bool GuardFlank(Mission& m, unsigned side, Structure type, unsigned flank)
{
	const float sign = flank ? 1.f : -1.f;
	// Vary the depth and width of each wing independently. Keep the
	// inner approach clear and the gun within range of the home lane.
	const unsigned plan = m.commanders[side].layout>>(16+flank*7);
	switch (type)
	{
	case Structure::Tower:
	{
		constexpr struct { float lateral, advance; } posts[]{
			{26,26},{26,30},{30,26},{22,34},{34,22},{30,34},{34,30},{26,22}
		};
		const auto post = posts[plan%std::size(posts)];
		return Place(m,side,type,sign*post.lateral,post.advance);
	}
	case Structure::Pillbox: return Place(m,side,type,sign*(40+4*float(plan%3)),4+4*float((plan/3)%3));
	case Structure::Turret: return Place(m,side,type,sign*20,-14);
	default: return false;
	}
}

// Cover the threatened approach first. A tower cannot hit aircraft and an
// AA gun cannot stop a jeep, even when they guard the same stretch of road.
static bool RespondToRaid(Mission& m, unsigned side, const ArmyReport& report, int spare)
{
	const auto& flank = report.flanks;
	// Preserve the last depot reserve during a ground probe. If enemy
	// aircraft arrive too, prioritize firing back on both fronts.
	const auto& army = m.armies[side];
	const int reserve = fleet[unsigned(VehicleKind::Truck)].price+
		(army.depotsBuilt==1 && report.trucks==1 && !flank[0].air && !flank[1].air ? Cost(Structure::Depot) : 0);
	const int emergency = army.plastik-reserve;
	const unsigned sky = unsigned(flank[1].air>flank[0].air);
	if (flank[sky].air && !flank[sky].aa && emergency>=Cost(Structure::Turret))
		if (GuardFlank(m,side,Structure::Turret,sky)) return true;
	const unsigned road = unsigned(flank[1].danger>flank[0].danger);
	if (!flank[road].danger)
	{
		const auto& watch = m.commanders[side].watch;
		if (!watch.Recent(m.ticks)) return false;
		const auto& gap = flank[watch.flank];
		const auto gun = watch.air ? Structure::Turret : Structure::Tower;
		if (!(watch.air ? gap.aa : gap.tower))
			return spare>=Cost(gun) && GuardFlank(m,side,gun,watch.flank);
		if (!watch.air && report.fighters>=3 && spare>=80 &&
			CoverFlank(m,side,watch.flank,Structure::Tower,spare,true)) return true;
		if (!watch.air && !gap.pillbox && spare>=Cost(Structure::Pillbox) && report.fighters>=5)
			return GuardFlank(m,side,Structure::Pillbox,watch.flank);
		if (!watch.air && gap.pillbox && report.fighters>=4 && spare>=80)
			return CoverFlank(m,side,watch.flank,Structure::Pillbox,spare,true);
		return false;
	}
	if (!flank[road].tower && emergency>=Cost(Structure::Tower))
		return GuardFlank(m,side,Structure::Tower,road);
	if (!flank[road].pillbox && spare>=Cost(Structure::Pillbox))
		return GuardFlank(m,side,Structure::Pillbox,road);
	if (flank[road].tower && report.fighters>=3 && CoverFlank(m,side,road,Structure::Tower,spare,true))
		return true;
	if (flank[road].tower && flank[road].pillbox && spare>=90 && report.fighters>=4)
		return CoverFlank(m,side,road,Structure::Pillbox,spare,true);
	return false;
}

// Another line at home only saves time if there are orders for it.
// A large delivery can finance a batch immediately, even if the existing
// lines are between orders when the construction decision is made.
static bool NeedsCapacity(const Force& army, const ArmyReport& report, const Strategy& plan,
	Structure type, int spare)
{
	const auto facility = SiteType(type);
	int idle = 0;
	for (const auto& site : army.sites)
		if (site.built && site.type==facility && site.queue.empty()) ++idle;
	if (army.FreeSlots()<=idle || (report.fighters>=plan.formation && spare<Cost(type)+160)) return false;
	if (facility!=Facility::Barracks)
	{
		if (report.guns>=1+report.fighters/3 || army.energy<100*(idle+1)) return false;
		if (facility==Facility::Airfield && report.air>report.guns/2) return false;
	}
	if (!idle) return true;
	const int price = facility==Facility::Barracks ? Spec(Rank::Grunt).price :
		fleet[unsigned(facility==Facility::Garage ? VehicleKind::Tank : VehicleKind::Plane)].price;
	return spare>=Cost(type)+price*idle+(facility==Facility::Barracks ? 150 : 220);
}

// Count gaps in the watch around this base. Sample map bounds and our
// own sight only. Hidden units and deposits must not influence this order.
bool NeedsRadar(const Mission& m, unsigned side, Vec3 center, int spare)
{
	const auto& army = m.armies[side];
	if (army.Requirement(Structure::Radar) || army.energy<BlueprintFor(Structure::Radar).energy) return false;
	if (spare<Cost(Structure::Radar)+Spec(Rank::Grunt).price || m.commanders[side].watch.Holding(m.ticks))
		return false;
	const auto nearby = [&](Vec3 p) { return GroundDistance(center,p)<Building::radarSight*.8f; };
	for (const auto& b : m.buildings)
		if (b.type==Structure::Radar && b.Ready() && unsigned(b.side)==side && nearby(b.point)) return false;
	for (const auto& [id,job] : m.projects)
		if (job.type==Structure::Radar && job.side==side && nearby(job.point)) return false;

	// Eight compass points at 90% of the range. Look for a useful sector
	// beyond ordinary towers, ignoring the part outside the battlefield.
	int gaps = 0;
	for (unsigned i=0;i<8;++i)
	{
		const auto p = center+WallGrid::Direction(i)*(.9f*Building::radarSight);
		if (m.map.yard.Contains(p) && !m.vision[side].Visible(p)) ++gaps;
	}
	return gaps>=2;
}

static bool Develop(Mission& m, unsigned side, const ArmyReport& report, const Strategy& plan, int age, int spare)
{
	const auto skill = m.Skill(side);
	const auto& left = report.flanks[0];
	const auto& right = report.flanks[1];
	const int towers = left.tower+right.tower;
	const int barracks = report.AtHome(Structure::Barracks);
	const int garages = report.AtHome(Structure::Garage);
	const auto need = [&](Structure type) { return NeedsCapacity(m.armies[side],report,plan,type,spare); };
	if (!barracks) return spare>=Cost(Structure::Barracks) && Place(m,side,Structure::Barracks,-18,14);
	// Secure a working garage before committing to secondary sites.
	// A barracks and a garage are both needed to advance the HQ again.
	if (!garages && m.armies[side].HQLevel()>=2 && spare>=Cost(Structure::Garage))
		if (Place(m,side,Structure::Garage,34,-4)) return true;

	// Stagger fortifications with production. Guard the depot first, then
	// the opposite approach. Replace the lost side even after a rebuild.
	if (!towers && age>=55 && spare>=Cost(Structure::Tower))
		if (GuardFlank(m,side,Structure::Tower,0)) return true;
	// Cover the base and keep the last production line running before
	// putting a thin reserve into optional facilities and more sandbags.
	if (m.commanders[side].rally.Active(m.ticks) && spare<180) return false;
	if (report.fighters>=4 && age>=plan.advance && spare>=Cost(Structure::AmmoTent) && !report.AtHome(Structure::AmmoTent))
		if (Place(m,side,Structure::AmmoTent,-12,32)) return true;
	if (barracks==1 && spare>=Cost(Structure::Barracks)+100 && age>=35 && need(Structure::Barracks))
		if (Place(m,side,Structure::Barracks,14,18)) return true;

	// Protect the first tower before spending the next delivery on
	// expansion. A second tower can receive its own wing later.
	if (towers && report.fighters>=4 && age>=80 && spare>=80)
	{
		const unsigned first = unsigned(right.danger>left.danger);
		for (unsigned flank : {first,1-first})
			if (report.flanks[flank].tower && CoverFlank(m,side,flank,Structure::Tower,spare,report.invaders>0)) return true;
	}

	// Place an unarmed lookout behind a finished gun. Wait for income,
	// a garrison and a reserve so it never replaces the opening defense.
	if (towers && !report.AtHome(Structure::Radar) && !report.invaders && report.defenders &&
		report.fighters>=5 && report.trucks && age>=std::max(85,plan.advance*2/3) &&
		m.armies[side].depotsBuilt && NeedsRadar(m,side,m.map.Home(side),spare))
	{
		const auto home = m.map.Home(side);
		const auto forward = m.map.Facing(side,0);
		for (const auto& gun : m.buildings)
		{
			if (gun.type!=Structure::Tower || unsigned(gun.side)!=side || !gun.Ready() ||
				GroundDistance(gun.point,home)>75) continue;
			const auto offset = gun.point-home;
			if (Place(m,side,Structure::Radar,dot(offset,Front(forward+1)),dot(offset,Front(forward))-12)) return true;
		}
	}

	// Surplus income funds more parallel lines without crowding out their
	// first orders. The higher levels also cover both roads on a lean budget.
	if (towers<2 && age>=95 && spare>=Cost(Structure::Tower))
		if (GuardFlank(m,side,Structure::Tower,unsigned(left.tower>0))) return true;
	if (garages==1 && skill>=Difficulty::Easy && spare>=Cost(Structure::Garage) && age>=64 && need(Structure::Garage))
		if (Place(m,side,Structure::Garage,-46,-6)) return true;
	if (barracks==2 && skill>=Difficulty::Normal && spare>=480 && age>=80 && need(Structure::Barracks))
		if (Place(m,side,Structure::Barracks,-34,14)) return true;
	if (skill<Difficulty::Normal && spare<220) return false;
	if (!report.Has(Structure::Airfield) && spare>=Cost(Structure::Airfield) && age>105 && m.armies[side].energy>=BlueprintFor(Structure::Airfield).energy+fleet[unsigned(VehicleKind::Plane)].energy)
		if (Place(m,side,Structure::Airfield,52,-6)) return true;
	if (!report.AtHome(Structure::Clinic) && spare>=Cost(Structure::Clinic) && age>140)
		if (Place(m,side,Structure::Clinic,28,16)) return true;

	if (age>=120 && !left.pillbox && spare>=Cost(Structure::Pillbox))
		if (GuardFlank(m,side,Structure::Pillbox,0)) return true;
	if (age>=130 && left.pillbox && spare>=80 && report.fighters>=5)
		if (CoverFlank(m,side,0,Structure::Pillbox,spare,report.invaders>0)) return true;
	if (age>=155 && !report.AtHome(Structure::Turret) && spare>=Cost(Structure::Turret))
		if (GuardFlank(m,side,Structure::Turret,1)) return true;
	if (skill>=Difficulty::Normal && report.Planned(Structure::Airfield)==1 && spare>=400 && age>=135 && need(Structure::Airfield))
		if (Place(m,side,Structure::Airfield,-64,-6)) return true;
	if (age>=155 && !right.pillbox && spare>=Cost(Structure::Pillbox))
		if (GuardFlank(m,side,Structure::Pillbox,1)) return true;
	// Short runs shelter each gun without sealing the road out of the base.
	if (age>=155 && right.pillbox && spare>=80 && report.fighters>=5)
		if (CoverFlank(m,side,1,Structure::Pillbox,spare,report.invaders>0)) return true;
	return false;
}

// A trapped team or one without income can still have paid orders. Reclaim
// the least work first, and only when the entire supply line can be restored.
bool RecoverBudget(Mission& m, unsigned side, int need, int slots, bool releaseSites)
{
	auto& army = m.armies[side];
	int available = army.FreeSlots();
	if (army.plastik>=need && available>=slots) return true;

	struct Refund { ProductionSite* site; Recruitment order; float work; };
	std::vector<Refund> options;
	int funds = army.plastik, space = available;
	for (auto& site : army.sites)
	{
		// Release optional research before giving up the last supply line.
		if (!site.built) continue;
		for (unsigned i=0;i<site.queue.size();++i)
		{
			const auto& order = site.queue[i];
			if (site.type==Facility::HQ && order.vehicle) continue;
			const float work = i==0 ? float(order.Seconds())-site.production : 0.f;
			options.push_back({&site,order,work});
			funds += order.Cost();
			space += !order.upgrade;
		}
	}
	// An unlaunched drop can tie up the entire cost of a replacement
	// depot and five roster slots. A plane in flight cannot be recalled.
	std::vector<int> support;
	if (releaseSites && (funds<need || space<slots))
		for (const auto& call : army.calls)
			if (call.Pending())
			{
				support.push_back(call.caller);
				funds += call.Material();
				space += call.Slots();
			}
	if (space<slots) return false;
	// Protect depots and doors. A damaged foundation only returns the
	// material that has not already fallen onto the ground.
	std::vector<std::pair<float,int>> sites;
	if (releaseSites && funds<need)
		for (const auto& [id,job] : m.projects)
		{
			if (job.side!=side || job.type==Structure::Depot || job.type==Structure::Door) continue;
			sites.emplace_back(job.Fraction(),id);
			funds += job.Value();
		}
	// As a last resort sell spare lines, preserving the best factory of
	// each kind and all defenses. Never start a sale that cannot restore
	// the full chain, including the crew, ramp and first delivery truck.
	std::vector<MeltOffer> spare;
	if (releaseSites && funds<need)
	{
		std::array<const ProductionSite*,std::size(siteNames)> keep{};
		for (const auto& site : army.sites)
		{
			if (!site.built) continue;
			auto& best = keep[unsigned(site.type)];
			if (!best || site.level>best->level) best = &site;
		}
		for (const auto& site : army.sites)
		{
			if (!site.built || keep[unsigned(site.type)]==&site) continue;
			if (const auto offer = m.MeltValue(side,site.building); offer && offer->plastik)
			{
				spare.push_back(*offer);
				funds += offer->plastik;
			}
		}
	}
	if (funds<need) return false;
	std::stable_sort(options.begin(),options.end(),[](const auto& a, const auto& b) { return a.work<b.work; });
	for (const auto& item : options)
	{
		if (army.plastik>=need && available>=slots) break;
		if (army.plastik>=need && item.order.upgrade) continue;
		if (army.Cancel(*item.site,item.order)) available += !item.order.upgrade;
	}
	for (int caller : support)
	{
		if (army.plastik>=need && available>=slots) break;
		m.CancelCall(caller);
		available = army.FreeSlots();
	}
	std::ranges::sort(sites);
	for (const auto& [progress,id] : sites)
	{
		if (army.plastik>=need) break;
		m.EndProject(id,Mission::ProjectEnd::Cancelled);
	}
	// Use the smallest single refund that covers the shortfall. If one
	// line is insufficient, take the largest and re-evaluate the gap.
	while (army.plastik<need && !spare.empty())
	{
		const int gap = need-army.plastik;
		const auto best = std::ranges::min_element(spare,{},[gap](MeltOffer sale) {
			return std::pair{sale.plastik<gap,sale.plastik<gap ? -sale.plastik : sale.plastik};
		});
		m.MeltBuilding(side,best->building);
		spare.erase(best);
	}
	return army.plastik>=need && available>=slots;
}

static void RestoreSupply(Mission& m, unsigned side, const ArmyReport& report)
{
	auto& army = m.armies[side];
	auto& hq = army.Site(Facility::HQ);
	constexpr int truck = fleet[unsigned(VehicleKind::Truck)].price;
	int depot = 0, cost = 0;
	if (!army.depotsBuilt)
	{
		cost = Cost(Structure::Depot);
		for (const auto& [id,job] : m.projects)
			if (job.side==side && job.type==Structure::Depot && (!depot || job.missing<cost))
			{
				depot = id;
				cost = job.missing;
			}
	}
	const bool underway = depot && m.projects.at(depot).Started();
	const bool needsCrew = !army.depotsBuilt && !underway && !report.dozers;
	const int labor = needsCrew ? fleet[unsigned(VehicleKind::Bulldozer)].price : 0;
	const int price = cost+labor+(report.trucks ? 0 : truck);
	m.commanders[side].supplyReserve = price;
	// Do not send the last affordable replacement straight into an
	// ambush. Only combatants physically at home can cover the exit.
	if (report.defenders<2*report.invaders && army.plastik<price+truck) return;
	if (!RecoverBudget(m,side,price,int(needsCrew)+!report.trucks,true)) return;
	if (!report.trucks || needsCrew)
	{
		if (!hq.queue.empty() || !army.HasSlot()) return;
		if (needsCrew) m.Purchase(int(side),VehicleKind::Bulldozer,hq.rally);
		else m.Purchase(int(side),VehicleKind::Truck,hq.rally);
		return;
	}

	// A stalled wall cannot be allowed to hold the last builder forever.
	// Leaving the assignment keeps its paid foundation available to resume.
	if (underway || army.plastik<cost) return;
	if (!m.Builder(side))
	{
		for (auto& u : std::span(m.roster).subspan(side*Mission::teamSize,Mission::teamSize))
		{
			if (!u.work || u.pilot || u.clinicGoal) continue;
			if (u.work==depot) return;
			u.LeaveWork();
			break;
		}
	}
	if (depot) m.Assign(side,depot,m.BuildCrew(m.projects.at(depot)));
	else if (m.Builder(side)) Place(m,side,Structure::Depot,-16,-8);
}

// After a raid the next delivery may be the only chance to cover the
// exposed road. An optional truck and a grunt together cost more than a
// tower. Don't let those purchases consume the same income first.
static int DefenseBudget(const Commander::Watch& watch, const ArmyReport& report, int ticks)
{
	if (!watch.Recent(ticks) || report.invaders || !report.dozers || report.fighters<3 ||
		!report.Has(Structure::Barracks)) return 0;
	const auto& gap = report.flanks[watch.flank];
	if (watch.air) return gap.aa ? 0 : Cost(Structure::Turret);
	return gap.tower ? 0 : Cost(Structure::Tower);
}

static void RecallForRepairs(Mission& m, unsigned side, std::size_t index)
{
	const auto& base = m.buildings[index];
	// Divert a dozer en route. Its reservation survives and the
	// normal crew assignment below resumes it after the attack.
	SquadMember* closest = nullptr;
	float distance = 12*cellSize;
	for (auto& u : std::span(m.roster).subspan(side*Mission::teamSize,Mission::teamSize))
	{
		if (!u.work || !u.Alive() || !u.tank || !u.tank->Builder() || !u.autoRepair || u.pilot ||
			u.clinicGoal || u.order.Yielding() || !u.buildQueue.empty() || u.soldier->facility>=0) continue;
		const auto& job = m.projects.at(u.work);
		if (job.type==Structure::Depot || job.type==Structure::Door) continue;
		const auto travel = GroundDistance(u.Position(),base.point);
		if (travel<distance) { distance = travel; closest = &u; }
	}
	if (closest) m.SendToRepair(*closest,int(index));
}

// A busy factory would otherwise buy another unit every time its current
// order is nearly ready. Put the first upgrade behind one paid unit, using
// the shortest queue. Keep the other lines open for reinforcements.
static int Research(Mission& m, unsigned side, ArmyReport& report, const Strategy& plan, int age, int spare)
{
	auto& force = m.armies[side];
	const auto& hq = force.Headquarters();
	if (report.invaders || m.commanders[side].watch.Holding(m.ticks) || !report.dozers) return 0;

	Recruitment next;
	if (hq.level==1 && !hq.Upgrading() && age>=std::max(46,plan.advance/2))
		next = Recruitment::HQ(2);
	else if (hq.level==2 && !hq.Upgrading() && report.fighters>=4 && age>=plan.advance+30 &&
		force.Site(Facility::Garage).built)
		next = Recruitment::HQ(3);
	else if (hq.level==3 && !report.superGarages && report.fighters>=5 && report.guns)
		next = {.upgrade=true,.upgradeSite=Facility::Garage};
	else if (hq.level>=2 && !report.upgrades && report.fighters>=4 &&
		force.Site(Facility::Garage).built && age>=std::max(68,plan.advance-48))
		next = {.upgrade=true};
	else return 0;
	if (force.Requirement(next)) return 0;
	ProductionSite* best = nullptr;
	for (auto& site : force.sites)
		if (site.Offers(next) && !site.Upgrading() && site.queue.size()<=1 && (!best || site.production<best->production))
			best = &site;
	if (!best) return 0;
	if (spare<next.Cost()) return next.Cost();
	if (m.Train(side,*best,next)) report.Count(next);
	return 0;
}

void ProduceArmy(Mission& m, Commander& bot, unsigned side, const Strategy& plan, ArmyReport& report, int age)
{
	auto& force = m.armies[side];
	auto& hq = force.Site(Facility::HQ);
	const int id = int(side);
	if (!hq.built) return;
	constexpr int replacement = fleet[unsigned(VehicleKind::Truck)].price;
	constexpr int dozer = fleet[unsigned(VehicleKind::Bulldozer)].price;
	if (!force.depotsBuilt || !report.trucks)
	{
		RestoreSupply(m,side,report);
		return;
	}
	// A counterattack can take both trucks on a forward route. Keep
	// enough to reopen a ramp if the enemy follows them back to base.
	int safety = replacement;
	const bool regrouping = bot.watch.Recent(m.ticks) || bot.rally.Active(m.ticks);
	if ((report.trucks==1 && age>=plan.advance) || (report.trucks<=2 && regrouping))
		safety += Cost(Structure::Depot);
	if (force.depotsBuilt==1 && (report.invaders || age>=plan.advance))
	{
		// Either worker could fall before the next decision. The dozer
		// costs more than a truck. During a raid plan for both.
		const int driver = report.trucks==1 ? replacement : 0;
		const int builder = report.dozers<=1 ? dozer : 0;
		safety = Cost(Structure::Depot)+(report.invaders ? driver+builder : std::max(driver,builder));
	}
	// Avoid spending the last tent or critical repair on an optional truck.
	const auto& base = m.buildings[hq.building];
	int service = 0;
	if (report.wounded && !report.AtHome(Structure::Clinic) && force.energy>=BlueprintFor(Structure::Clinic).energy)
		service = Cost(Structure::Clinic);
	else if (report.empty && !report.AtHome(Structure::AmmoTent) && force.energy>=BlueprintFor(Structure::AmmoTent).energy)
		service = Cost(Structure::AmmoTent);
	const int repairs = base.ValueAt(base.MaxHealth())-base.Salvage();
	int defense = DefenseBudget(bot.watch,report,m.ticks);
	bot.supplyReserve = safety+defense;
	if (hq.queue.empty() && force.HasSlot())
	{
		if (!report.dozers)
		{
			if (force.plastik>=dozer+replacement) m.Purchase(id,VehicleKind::Bulldozer,hq.rally);
			return;
		}
		const bool threatened = report.invaders || bot.watch.Holding(m.ticks) || report.flanks[0].air || report.flanks[1].air;
		const bool rebuilding = bot.rally.Active(m.ticks) && force.plastik<safety+Recruitment{.upgrade=true}.Cost()+dozer;
		// Give a second depot its own crew. Once a second truck is on
		// order we can spend the first truck's reserve on that backup.
		const bool split = force.depotsBuilt>1 && report.trucks==1;
		const bool fieldCrew = report.remote[unsigned(Structure::Depot)] && report.trucks>=2 &&
			force.plastik>=safety+defense+dozer+Cost(Structure::Tower);
		const int truckBudget = std::max(split ? Cost(Structure::Depot)+Spec(Rank::Grunt).price : safety,replacement+service+repairs);
		// A third ramp can use one spare driver even after the opening.
		const bool network = force.depotsBuilt>=3 && report.fighters>=9 && m.Skill(side)>=Difficulty::Normal;
		if (!threatened && (report.trucks<plan.trucks+int(network) || split) && (!rebuilding || report.trucks<2) &&
			(age<540 || report.trucks==1 || force.depotsBuilt>1) && !report.escort &&
			force.plastik>=truckBudget+defense+replacement)
			m.Purchase(id,VehicleKind::Truck,hq.rally);
		else if (!threatened && !rebuilding && report.dozers==1 && age>=35 &&
			force.plastik>=std::max(safety,truckBudget)+defense+dozer && (fieldCrew || force.plastik>=360 ||
			(m.Skill(side)>=Difficulty::Normal && age>=175 && force.plastik>=240)))
			m.Purchase(id,VehicleKind::Bulldozer,hq.rally);
	}
	const bool lowSupply = report.trucks==1 && age>360 && report.fighters<5;
	int reserve = lowSupply ? safety : std::max(safety,plan.reserve);
	// Never spend the last depot or emergency defense reserve on research.
	// Reserve a single upgrade across deliveries so optional purchases
	// cannot eat every load just before the bank reaches the price.
	bot.supplyReserve = reserve+defense;
	reserve = std::max(reserve,replacement+service+repairs);
	reserve += Research(m,side,report,plan,age,force.plastik-reserve-defense);
	// Do the same for a missing prerequisite. Check the price in Develop
	// using the free construction budget, then exclude it from recruitment.
	int prerequisite = 0;
	if (!report.Has(Structure::Barracks)) prerequisite = Cost(Structure::Barracks);
	else if (hq.level>=2 && !report.Has(Structure::Garage) && !report.invaders && !bot.rally.Active(m.ticks)) prerequisite = Cost(Structure::Garage);
	// One worker can intercept an incoming volley while another keeps
	// repairing HQ. A hit on the new cover still counts as incoming fire.
	const auto* worker = m.Builder(side);
	const bool threat = bot.contact.ThreatensSite(m.ticks,base.point);
	if (!worker && threat && bot.contact.heavy && bot.contact.hits>=2 &&
		4*base.health<3*base.MaxHealth() && m.RepairBudget(base)>=base.RepairCost())
		RecallForRepairs(m,side,hq.building);
	else if (worker && threat && !report.invaders && ShieldHeadquarters(m,side,force.plastik-safety))
		bot.nextBuild = m.ticks+plan.reaction*60;
	else if (worker && !(threat && worker->order.repair==int(hq.building)))
	{
		// Dispatch a replacement only if the original dozer never made it.
		bool resumed = false;
		for (const auto& [project,job] : m.projects)
		{
			if (job.side!=side || job.Started() || std::ranges::any_of(m.roster,[&](const auto& u){ return u.work==project; })) continue;
			if (m.Assign(side,project,m.BuildCrew(job))) { resumed = true; break; }
		}
		if (resumed) bot.nextSquads = 0;
		else if (RespondToRaid(m,side,report,force.plastik-safety))
		{
			// This order has already been paid. Free its budget for the
			// rest of this decision and for active repair crews.
			defense = 0;
			bot.supplyReserve = safety;
			bot.nextBuild = m.ticks+plan.reaction*60;
		}
		// All difficulties react to casualties before discretionary expansion.
		// One clinic can treat the entire squad. Keep a replacement truck fund.
		else if (report.wounded && !report.AtHome(Structure::Clinic) &&
			m.ticks>=bot.nextBuild && force.energy>=BlueprintFor(Structure::Clinic).energy && force.plastik>=replacement+Cost(Structure::Clinic))
		{
			const bool built = Place(m,side,Structure::Clinic,28,16);
			bot.nextBuild = m.ticks+60*(built ? plan.construction : std::max(plan.reaction,5));
		}
		else if (report.empty && !report.AtHome(Structure::AmmoTent) &&
			m.ticks>=bot.nextBuild && force.energy>=BlueprintFor(Structure::AmmoTent).energy && force.plastik>=replacement+Cost(Structure::AmmoTent))
		{
			const bool built = Place(m,side,Structure::AmmoTent,-12,32);
			bot.nextBuild = m.ticks+60*(built ? plan.construction : std::max(plan.reaction,5));
		}
		else if (m.ticks>=bot.nextBuild && force.plastik>=reserve+defense+60)
		{
			const int spare = force.plastik-reserve-defense;
			bool built = false;
			// Survey once per planning interval, after local emergencies.
			// A failed survey must leave the builder free for other plans.
			if (!prerequisite && !hq.Upgrading() && age>=std::max(72,plan.advance*2/3) && m.ticks>=bot.nextSurvey &&
				report.Has(Structure::Barracks) && report.fighters>=4 && !report.invaders)
			{
				built = ExpandSupply(m,side,report);
				bot.nextSurvey = m.ticks+60*(built ? 48 : 12);
			}
			if (!built && force.depotsBuilt>1 && age>=std::max(100,plan.advance) && m.ticks>=bot.nextOutpost)
			{
				built = DevelopOutpost(m,side,report,spare);
				bot.nextOutpost = m.ticks+60*(built ? 14 : 8);
			}
			if (!built) built = Develop(m,side,report,plan,age,spare);
			const int delay = spare>=220 ? plan.reaction : plan.construction;
			bot.nextBuild = m.ticks+60*(built ? delay : std::max(plan.reaction,5));
		}
	}

	TrainForces(m,bot,side,plan,report,age,reserve+defense+prerequisite);
}
