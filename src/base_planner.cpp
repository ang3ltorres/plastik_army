#include "commander_plan.hpp"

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
	const auto forward = Facing(unsigned(candidate.side),0);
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
		const auto facing = job.type==Structure::Door ? job.turns : Facing(job.side,job.turns);
		for (unsigned i=0;i<job.sections;++i)
			if (blocked({job.Section(i),candidate.side,job.type,facing})) return false;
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
	constexpr int radius = 14, width = radius*2+1;
	const int center = grid.Index(site.Section(site.sections/2));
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
				!grid.Blocked(unsigned(gz*grid.width+gx),Access(Team(site.side))))
				tiles[unsigned(z*width+x)] = Open;
		}
	const auto block = [&](const Construction& job, Tile mark) {
		const int half = int(Building{job.point,int(job.side),job.type}.TrackRadius()/grid.step);
		for (unsigned i=0;i<job.sections;++i)
		{
			const int cell = grid.Index(job.Section(i));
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

// A clear launch pad can still be trapped behind a wall. Compare the
// vehicle routes before and after the full run, including paid sections
// the other builder has yet to pour. Only shortlisted sites need a flood.
bool PreservesAccess(Mission& m, const Construction& job)
{
	const auto side = job.side;
	const auto pass = Access(Team(side));
	const auto home = m.map.Home(side);
	const auto front = Front(Facing(side,0)), right = Front(Facing(side,1));
	auto& grid = m.tracks;
	auto& preview = m.PreviewTracks();
	const auto block = [&](const Construction& site) {
		const float radius = Building{site.point,int(side),site.type}.TrackRadius();
		for (unsigned i=0;i<site.sections;++i) preview.Block(site.Section(i),{},radius);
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
		const auto facing = Facing(side,job.turns);
		const auto launch = job.point+Front(facing)*14;
		const auto porch = job.point+Front(facing)*8-Front(facing+1)*3;
		if (!Yard::Contains(launch) || after[unsigned(grid.Index(launch))]==unreachable ||
			!m.map.navigation.ClearSegment(porch,launch,pass)) return false;
	}
	// A dozer can reach each section during construction and still lose
	// access to the middle when both ends are complete. Keep a work spot
	// on either face for replacing a section after a battle.
	for (unsigned i=1;i+1<job.sections;++i)
	{
		const auto point = job.Section(i);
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
	if (!clear(home+front*52) || !clear(home+front*22+right*96) || !clear(home+front*22-right*96)) return false;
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
		const auto point = job.Section(i);
		if (!LeavesRoadsOpen(m,{point,int(job.side),job.type,Facing(job.side,job.turns)}) ||
			!m.CanBuild(int(job.side),point,job.type)) return false;
	}
	if (EnclosesRoad(m,job)) return false;
	return true;
}

static bool TrySite(Mission& m, const Construction& job)
{
	if (!SuitableSite(m,job)) return false;
	if (job.type==Structure::Wall && !PreservesAccess(m,job)) return false;
	return m.Build(job,false);
}

// Search outward from an intended function of the base. Production faces
// the battlefield, defenses cover the mouth of the road, and logistics stay
// behind it. Rotate this layout into each of the four different home frames.
static bool Place(Mission& m, unsigned side, Structure type, float lateral, float advance)
{
	if (m.armies[side].plastik<Cost(type)) return false;
	const auto facing = Facing(side,0);
	const auto f = Front(facing), r = Front(facing+1);
	const auto target = Snap(m.map.Home(side)+f*advance+r*lateral,type);
	for (int radius=0;radius<=8;++radius)
		for (int x=-radius;x<=radius;++x)
			for (int z=-radius;z<=radius;++z)
			{
				if (std::max(std::abs(x),std::abs(z))!=radius) continue;
				const auto p = target+r*float(cellSize*x)+f*float(cellSize*z);
				if (TrySite(m,{type,m.map.yard.Surface(p),0,0,1,side})) return true;
			}
	return false;
}

// The tower fires from above the wall. Shelter the road-facing side
// and slope the outer end back toward the base. The gap between wings
// stays open for trucks and reinforcements.
static bool CoverTower(Mission& m, unsigned side, unsigned flank, int spare, bool raided)
{
	const auto front = Front(Facing(side,0));
	const auto outward = Front(Facing(side,1))*(flank ? 1.f : -1.f);
	const int length = 3+int(m.difficulty>=Difficulty::Easy)+int(m.difficulty>=Difficulty::Hard);
	if (spare<length*Cost(Structure::Wall)) return false;
	for (const auto& gun : m.buildings)
	{
		if (gun.type!=Structure::Tower || unsigned(gun.side)!=side || !gun.Ready()) continue;
		const auto offset = gun.point-m.map.Home(side);
		if (dot(offset,outward)<=0 || dot(offset,offset)>75*75) continue;
		const auto covers = [&](Vec3 point) {
			const auto delta = point-gun.point;
			const float ahead = dot(delta,front);
			return ahead>=2 && ahead<=18 && std::abs(dot(delta,outward))<=14;
		};
		for (const auto& [id,job] : m.projects)
			if (job.side==side && job.type==Structure::Wall && covers(job.point)) return false;

		// Patch a breach between surviving posts after a raid. Leave a
		// gate intact and never pay for a second line over an existing one.
		Vec3 first{}, last{};
		int standing = 0;
		for (const auto& b : m.buildings)
		{
			if (b.side!=gun.side || !b.Ready() || !covers(b.point)) continue;
			if (b.door) return false;
			if (b.type!=Structure::Wall) continue;
			if (!standing || dot(b.point-first,outward)<0) first = b.point;
			if (!standing || dot(b.point-last,outward)>0) last = b.point;
			++standing;
		}
		if (standing)
		{
			if (raided || standing<2 || dot(last-first,outward)!=float(standing*cellSize)) return false;
			const auto patch = m.PlanWall(side,first,last);
			return patch.sections==1 && TrySite(m,patch);
		}

		// Keep room for a dozer between the tower and the wall. Try a
		// compact wing if the long one would close a road. Each candidate
		// can require a route search, so bound the alternatives.
		const auto start = gun.point+front*14-outward*6;
		const auto place = [&](int cells, int bend) {
			const auto end = start+outward*float(cellSize*(cells-1))-front*float(cellSize*bend);
			const auto job = m.PlanWall(side,start,end);
			return job.sections==unsigned(cells) && TrySite(m,job);
		};
		if (place(length,2) || place(length,1) || place(length,0)) return true;
		if (length>3 && place(3,1)) return true;
	}
	return false;
}

// A low pillbox can't shoot over sandbags. Cover its outside corner,
// leaving both the road ahead and the lane across its flank in sight.
// Skip the investment if all of the close positions obstruct traffic.
static bool CoverGun(Mission& m, unsigned side, unsigned flank)
{
	const auto forward = Front(Facing(side,0));
	const auto outward = Front(Facing(side,1))*(flank ? 1.f : -1.f);
	for (const auto& gun : m.buildings)
	{
		if (gun.type!=Structure::Pillbox || unsigned(gun.side)!=side || !gun.Ready()) continue;
		const auto offset = gun.point-m.map.Home(side);
		if (dot(offset,outward)<=0 || dot(offset,offset)>75*75) continue;
		const auto close = [&](Vec3 p) {
			const auto delta = p-gun.point;
			return dot(delta,delta)<22*22;
		};
		for (const auto& b : m.buildings)
			if (b.side==gun.side && b.Ready() && (b.type==Structure::Wall || b.door) && close(b.point)) return false;
		for (const auto& [id,job] : m.projects)
			if (job.side==side && job.type==Structure::Wall && close(job.point)) return false;

		for (float lateral : {10.f,14.f})
			for (float advance : {6.f,10.f})
			{
				const auto start = gun.point+outward*lateral+forward*advance;
				for (float bend : {float(cellSize),0.f})
				{
					const auto job = m.PlanWall(side,start,start+forward*(2*cellSize)-outward*bend);
					if (job.sections==3 && TrySite(m,job)) return true;
				}
			}
	}
	return false;
}

// Towers cover the approach roads. Short-range pillboxes protect the
// flanks, where a raider can get between a factory and its unloading ramp.
static bool GuardFlank(Mission& m, unsigned side, Structure type, unsigned flank)
{
	const float sign = flank ? 1.f : -1.f;
	switch (type)
	{
	case Structure::Tower: return Place(m,side,type,sign*26,26);
	case Structure::Pillbox: return Place(m,side,type,sign*44,8);
	case Structure::Turret: return Place(m,side,type,sign*20,-14);
	default: return false;
	}
}

// Cover the threatened approach first. A tower cannot hit aircraft and an
// AA gun cannot stop a jeep, even when they guard the same stretch of road.
static bool RespondToRaid(Mission& m, unsigned side, const ArmyReport& report, int spare)
{
	const auto& flank = report.flanks;
	// A first gun facing a real incursion protects the very route
	// the extra reserve would pay to rebuild.
	const int emergency = m.armies[side].plastik-fleet[unsigned(VehicleKind::Truck)].price;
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
		if (!watch.air && !gap.pillbox && spare>=120 && report.fighters>=5)
			return GuardFlank(m,side,Structure::Pillbox,watch.flank);
		return false;
	}
	if (!flank[road].tower && emergency>=Cost(Structure::Tower))
		return GuardFlank(m,side,Structure::Tower,road);
	if (!flank[road].pillbox && spare>=Cost(Structure::Pillbox))
		return GuardFlank(m,side,Structure::Pillbox,road);
	if (flank[road].tower && report.fighters>=3 && CoverTower(m,side,road,spare,true))
		return true;
	if (flank[road].tower && flank[road].pillbox && spare>=90 && report.fighters>=4)
		return CoverGun(m,side,road);
	return false;
}

static bool Develop(Mission& m, unsigned side, const ArmyReport& report, const Strategy& plan, int age, int spare)
{
	const auto skill = m.difficulty;
	const auto& left = report.flanks[0];
	const auto& right = report.flanks[1];
	const int towers = left.tower+right.tower;
	const int barracks = report.AtHome(Structure::Barracks);
	const int garages = report.Planned(Structure::Garage);
	if (!barracks) return Place(m,side,Structure::Barracks,-18,14);

	// Stagger fortifications with production. Guard the depot first, then
	// the opposite approach. Replace the lost side even after a rebuild.
	if (!towers && age>=55 && spare>=Cost(Structure::Tower))
		if (GuardFlank(m,side,Structure::Tower,0)) return true;
	// Cover the base and keep the last production line running before
	// putting a thin reserve into optional facilities and more sandbags.
	if (m.commanders[side].rally.Active(m.ticks) && spare<180) return false;
	if (report.fighters>=4 && age>=plan.advance && spare>=65 && !report.AtHome(Structure::AmmoTent))
		if (Place(m,side,Structure::AmmoTent,-12,32)) return true;
	if (barracks==1 && spare>=(skill<Difficulty::Normal ? 330 : 180) && age>=35)
		if (Place(m,side,Structure::Barracks,14,18)) return true;
	if (!garages && spare>=95 && age>(skill==Difficulty::VeryEasy ? 145 : 38))
		if (Place(m,side,Structure::Garage,34,-4)) return true;

	// Protect the first tower before spending the next delivery on
	// expansion. A second tower can receive its own wing later.
	if (towers && report.fighters>=4 && age>=90 && spare>=90)
	{
		const unsigned first = unsigned(right.danger>left.danger);
		for (unsigned flank : {first,1-first})
			if (report.flanks[flank].tower && CoverTower(m,side,flank,spare,report.invaders>0)) return true;
	}

	// Surplus income funds more parallel lines without crowding out their
	// first orders. The higher levels also cover both roads on a lean budget.
	if (towers<2 && age>=95 && spare>=(skill<Difficulty::Normal ? 180 : 85))
		if (GuardFlank(m,side,Structure::Tower,unsigned(left.tower>0))) return true;
	if (garages==1 && skill>=Difficulty::Easy && spare>=360 && age>=64)
		if (Place(m,side,Structure::Garage,-46,-6)) return true;
	if (barracks==2 && skill>=Difficulty::Normal && spare>=480 && age>=80)
		if (Place(m,side,Structure::Barracks,-34,14)) return true;
	if (skill<Difficulty::Normal && spare<220) return false;
	if (!report.Has(Structure::Airfield) && spare>=115 && age>105)
		if (Place(m,side,Structure::Airfield,52,-6)) return true;
	if (!report.AtHome(Structure::Clinic) && spare>=100 && age>140)
		if (Place(m,side,Structure::Clinic,28,16)) return true;

	if (age>=140 && !left.pillbox && spare>=90)
		if (GuardFlank(m,side,Structure::Pillbox,0)) return true;
	if (age>=155 && !report.Has(Structure::Turret) && spare>=135)
		if (GuardFlank(m,side,Structure::Turret,1)) return true;
	if (skill>=Difficulty::Normal && report.Planned(Structure::Airfield)==1 && spare>=400 && age>=135)
		if (Place(m,side,Structure::Airfield,-64,-6)) return true;
	if (age>=175 && !right.pillbox && spare>=150)
		if (GuardFlank(m,side,Structure::Pillbox,1)) return true;
	// Short runs shelter each gun without sealing the road out of the base.
	if (age>=155 && spare>=80 && report.fighters>=6)
	{
		if (left.pillbox && CoverGun(m,side,0)) return true;
		if (right.pillbox && CoverGun(m,side,1)) return true;
	}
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
		// Orders at HQ are the replacement trucks and dozers themselves.
		if (!site.built || site.type==Facility::HQ) continue;
		for (unsigned i=0;i<site.queue.size();++i)
		{
			const auto& order = site.queue[i];
			const float work = i==0 ? float(order.Seconds())-site.production : 0.f;
			options.push_back({&site,order,work});
			funds += order.Cost();
			space += !order.upgrade;
		}
	}
	if (space<slots) return false;
	// A last-resort refund can come from a paid site. Keep the supply
	// line itself and any door needed to reach it. Never dismantle a
	// completed building, and charge for damage already dealt to a site.
	std::vector<std::pair<float,int>> sites;
	if (releaseSites && funds<need)
		for (const auto& [id,job] : m.projects)
		{
			if (job.side!=side || job.type==Structure::Depot || job.type==Structure::Door) continue;
			sites.emplace_back(job.Fraction(),id);
			funds += job.Value();
		}
	if (funds<need) return false;
	std::stable_sort(options.begin(),options.end(),[](const auto& a, const auto& b) { return a.work<b.work; });
	for (const auto& item : options)
	{
		if (army.plastik>=need && available>=slots) break;
		if (army.plastik>=need && item.order.upgrade) continue;
		if (army.Cancel(*item.site,item.order)) available += !item.order.upgrade;
	}
	std::ranges::sort(sites);
	for (const auto& [progress,id] : sites)
	{
		if (army.plastik>=need) break;
		m.EndProject(id,Mission::ProjectEnd::Cancelled);
	}
	return army.plastik>=need && available>=slots;
}

static void RestoreSupply(Mission& m, unsigned side, const ArmyReport& report)
{
	auto& army = m.armies[side];
	auto& hq = army.Site(Facility::HQ);
	constexpr int truck = fleet[unsigned(VehicleKind::Truck)].price;
	const bool needsCrew = !army.depotsBuilt && !report.dozers;
	const int labor = needsCrew ? fleet[unsigned(VehicleKind::Bulldozer)].price : 0;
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
	if (army.plastik<cost) return;
	if (!m.Builder(side))
	{
		for (auto& u : std::span(m.roster).subspan(side*Mission::squad,Mission::squad))
		{
			if (!u.work || u.pilot || u.clinicGoal) continue;
			if (u.work==depot) return;
			u.LeaveWork();
			break;
		}
	}
	if (depot) m.Assign(side,depot,m.Builders(side,{}));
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
		// costs five more than the truck. During a raid plan for both.
		const int driver = report.trucks==1 ? replacement : 0;
		const int builder = report.dozers<=1 ? dozer : 0;
		safety = Cost(Structure::Depot)+(report.invaders ? driver+builder : std::max(driver,builder));
	}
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
		const bool rebuilding = bot.rally.Active(m.ticks) && force.plastik<300;
		// Give a second depot its own crew. Once a second truck is on
		// order we can spend the first truck's reserve on that backup.
		const bool split = force.depotsBuilt>1 && report.trucks==1;
		const int truckBudget = split ? Cost(Structure::Depot) : safety;
		if (!threatened && (report.trucks<plan.trucks || split) && (!rebuilding || report.trucks<2) &&
			(age<540 || report.trucks==1) && !report.escort &&
			force.plastik>125 && force.plastik>=truckBudget+defense+replacement)
			m.Purchase(id,VehicleKind::Truck,hq.rally);
		else if (!threatened && !rebuilding && report.dozers==1 && age>=35 &&
			force.plastik>=safety+defense+dozer && (force.plastik>=360 ||
			(m.difficulty>=Difficulty::Normal && age>=175 && force.plastik>=240)))
			m.Purchase(id,VehicleKind::Bulldozer,hq.rally);
	}
	const bool lowSupply = report.trucks==1 && age>360 && report.fighters<5;
	const int reserve = lowSupply ? safety : std::max(safety,plan.reserve);
	if (m.Builder(side))
	{
		// A replacement crew should finish paid foundations after a casualty.
		bool resumed = false;
		for (const auto& [project,job] : m.projects)
		{
			if (job.side!=side || std::ranges::any_of(m.roster,[&](const auto& u){ return u.work==project; })) continue;
			if (m.Assign(side,project,m.Builders(side,{}))) { resumed = true; break; }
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
			m.ticks>=bot.nextBuild && force.plastik>=replacement+Cost(Structure::Clinic))
		{
			const bool built = Place(m,side,Structure::Clinic,28,16);
			bot.nextBuild = m.ticks+60*(built ? plan.construction : std::max(plan.reaction,5));
		}
		else if (report.empty && !report.AtHome(Structure::AmmoTent) &&
			m.ticks>=bot.nextBuild && force.plastik>=replacement+Cost(Structure::AmmoTent))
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
			if (age>=std::max(72,plan.advance*2/3) && m.ticks>=bot.nextSurvey &&
				report.Has(Structure::Barracks) && report.fighters>=4 && !report.invaders)
			{
				built = ExpandSupply(m,side,report);
				bot.nextSurvey = m.ticks+60*(built ? 48 : 12);
			}
			if (!built && force.depotsBuilt>1 && age>=std::max(100,plan.advance) && m.ticks>=bot.nextOutpost)
			{
				built = DevelopOutpost(m,side,report,spare);
				bot.nextOutpost = m.ticks+60*(built ? 30 : 8);
			}
			if (!built) built = Develop(m,side,report,plan,age,spare);
			const int delay = spare>=220 ? plan.reaction : plan.construction;
			bot.nextBuild = m.ticks+60*(built ? delay : std::max(plan.reaction,5));
		}
	}

	TrainForces(m,bot,side,plan,report,age,reserve+defense);
}
