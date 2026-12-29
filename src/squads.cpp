#include "commander_plan.hpp"

#include <algorithm>
#include <limits>
#include <utility>

using simplegl::Vec3;

// Favor patients over healthy escorts. The jeep heals only mobile units.
static void SendMedic(Mission& m, unsigned side, unsigned slot)
{
	auto& medic = m.roster[side*Mission::teamSize+slot];
	int leader = -1;
	float best = -1e6f;
	for (unsigned i=side*Mission::teamSize;i<(side+1)*Mission::teamSize;++i)
	{
		const auto& other = m.roster[i];
		if (!other.Alive() || other.Passenger() || other.order.escort>=0 || &other==&medic) continue;
		if (other.tank && (other.tank->Airborne() || other.tank->Medic())) continue;
		const float importance = other.tank ? other.tank->Combat() ? 25.f : -20.f : 0.f;
		const int hp = other.tank ? other.tank->armor : other.Actor().health;
		const int full = other.tank ? other.tank->spec.armor : other.Actor().MaxHealth();
		const float loss = 1.f-float(hp)/float(full);
		const float travel = GroundDistance(other.Position(),medic.Position());
		const float score = loss>0 ? 200.f+loss*150.f-travel :
			importance+(other.order.structure>=0 ? 40.f : 0.f)-.2f*travel;
		if (score>best) { leader = int(i); best = score; }
	}
	if (leader>=0 && leader!=medic.order.escort) m.Escort(side,UnitMask::One(unsigned(slot)),leader);
}

// Reserve actual soldiers for a sortie. A queued tank or a soldier in the
// clinic must never make the commander believe a squad is ready to march.

static UnitMask Closest(const Mission& m, unsigned side, UnitMask available, int count, Vec3 point)
{
	if (count<=0) return {};
	if (count>=available.Count()) return available;

	// Measure each candidate once. The slot breaks ties, so the resulting
	// set stays deterministic regardless of the partition order.
	std::array<std::pair<float,unsigned>,Mission::teamSize> candidates;
	auto end = candidates.begin();
	for (;available;available.DropFirst())
	{
		const auto slot = available.First();
		const auto delta = m.roster[side*Mission::teamSize+slot].Position()-point;
		*end++ = {dot(delta,delta),slot};
	}
	std::nth_element(candidates.begin(),candidates.begin()+count,end);
	UnitMask chosen;
	for (int i=0;i<count;++i) chosen.Add(candidates[unsigned(i)].second);
	return chosen;
}

// An escort follows the moving truck through the same order as a player.
// A guard sent to a resource point would miss the loaded return trip.
static UnitMask ScreenTruck(Mission& m, unsigned side, const ArmyReport& report, UnitMask local)
{
	if (!report.NeedsEscort(m.armies[side].plastik) || report.invaders>1) return 0;
	const int available = local.Count();
	if (available<2+report.invaders) return 0;
	const auto screen = Closest(m,side,local & ~report.mortars,available>=6 ? 2 : 1,m.Position(report.collector));
	if (screen && m.Escort(side,screen,report.collector)) return screen;
	return 0;
}

// Count only defenders the team can actually see on this approach.
static int Resistance(const Mission& m, unsigned side, Vec3 at)
{
	int risk = 0;
	for (const auto& b : m.buildings)
		if (Defense(b.type) && b.Ready() && m.Spotted(side,b) && GroundDistance(at,b.point)<65)
			risk += b.type==Structure::Tower ? 4 : 2;
	for (const auto& u : m.roster)
		if (m.Spotted(side,u) && GroundDistance(u.Position(),at)<65)
			risk += u.tank ? (u.tank->Combat() ? 2 : 0) : 1;
	return risk;
}

// Start in a different direction for each army. Later waves can cross
// the yard to finish an exposed HQ even if both neighbors are gone.
static unsigned RaidStart(const Mission& m, unsigned side, const Commander& bot)
{
	const auto neighbor = bot.OpeningTarget(m,side);
	const auto& bases = m.vision[side].bases;
	if (!bot.raid.next && !bases[neighbor].Vacant()) return neighbor;
	unsigned target = m.map.starts[side];
	int best = 10000;
	for (unsigned i=0;i<bases.size();++i)
	{
		if (i==m.map.starts[side] || bases[i].Vacant()) continue;
		const auto at = m.map.yard.homes[i];
		int risk = bases[i].health/15+int(GroundDistance(m.map.Home(side),at)/30);
		if (bot.rally.start==int(i) && bases[i].health>45) risk += 3*bot.rally.failures;
		risk += Resistance(m,side,at);
		if (risk<best || (risk==best && i==neighbor)) { best = risk; target = i; }
	}
	return target;
}

static int RaidTarget(const Mission& m, unsigned side, Vec3 destination, Vec3 corner)
{
	int target = -1;
	float best = 1e6f;
	for (unsigned i=0;i<m.buildings.size();++i)
	{
		const auto& b = m.buildings[i];
		// The march already handles fences that actually block the road.
		if (!m.Spotted(side,b) || b.type==Structure::Wall || b.type==Structure::WirePost ||
			b.door || GroundDistance(destination,b.point)>70) continue;
		if (b.type==Structure::HQ && (b.health<=30 || m.Skill(side)>=Difficulty::Normal)) return int(i);
		// Strike at the guns and supply line until scouts reveal HQ.
		const float priority = b.type==Structure::Depot ? 25.f : b.type==Structure::HQ ? 30.f :
			Defense(b.type) ? 12.f : b.type==Structure::Radar ? 8.f : b.Production() ? 5.f : 0.f;
		const float score = GroundDistance(corner,b.point)-priority;
		if (score<best) { best = score; target = int(i); }
	}
	return target;
}

struct RaidOrder
{
	Vec3 point{};
	int target = -1;
};

// A wave can lose half its strength opening an otherwise empty base.
// Protect the survivors on the road, but exploit a clear breach when
// enough of the remaining force is already in position to do damage.
static bool CanPress(const Mission& m, const Commander::Raid& raid, unsigned side)
{
	if (m.Skill(side)<Difficulty::Normal || raid.units.Count()<3) return false;
	const auto target = m.map.yard.homes[unsigned(raid.start)];
	if (!m.vision[side].Visible(target)) return false;
	int power = 0, nearby = 0;
	for (auto bits=raid.units & ~raid.strikers;bits;bits.DropFirst())
	{
		const auto& u = m.roster[side*Mission::teamSize+bits.First()];
		if (GroundDistance(u.Position(),target)>76) continue;
		++nearby;
		const auto rank = u.Actor().rank;
		power += u.tank || rank==Rank::Mortar || rank==Rank::Bazooka ? 2 : 1;
	}
	return nearby>=3 && power>Resistance(m,side,target);
}

static void ReviewRaid(const Mission& m, Commander& bot, unsigned side, const ArmyReport& report,
	const Strategy& plan)
{
	auto& raid = bot.raid;
	if (raid.start<0) return;
	raid.units &= report.ready;
	const auto& base = m.vision[side].bases[unsigned(raid.start)];
	const bool cutOff = !report.trucks || !m.armies[side].depotsBuilt;
	const int left = raid.units.Count();
	const int reserves = report.ready.Count()-left;
	const bool overrun = report.invaders>=std::max(3,reserves) ||
		(cutOff && 2*report.invaders>report.defenders);
	// A badly damaged HQ justifies a last push. At half strength,
	// otherwise only a local advantage can justify staying.
	const int health = base.health;
	const bool breakthrough = health<=30 || (health+45<=raid.initialHealth && left>=2);
	const bool broken = 2*left<raid.strength && !breakthrough &&
		(report.invaders || !CanPress(m,raid,side));
	const bool recall = bot.watch.Holding(m.ticks) && reserves<2 && !breakthrough;
	if (!base.Vacant() && !overrun && !recall && !broken && left && m.ticks<raid.end) return;

	if (base.Vacant()) bot.rally = {};
	else if (broken || !left || m.ticks>=raid.end)
	{
		auto& rally = bot.rally;
		rally.failures = std::min(3,rally.failures+1);
		rally.start = raid.start;
		// Set a real troop target. Let the normal minimum take over again
		// if a poor economy cannot support a large wave indefinitely.
		const int limit = std::min(16,plan.formation-2);
		rally.minimum = std::min(limit,std::max(raid.strength+2,plan.assault+2*rally.failures));
		rally.until = m.ticks+60*(95+4*plan.reaction);
		bot.nextRecruit = bot.nextVehicle = m.ticks;
	}
	raid = {.next=m.ticks+60*(base.Vacant() ? 10 : 28)};
}

static Vec3 FlankEntry(Vec3 target, Vec3 bend)
{
	return target*.8f+bend*.39f;
}

// Opposite HQs funnel both armies through the same approaches. After
// a defeat, assemble on a vacant outer road and hit the weaker flank.
// Test each road once at launch. The whole squad shares the decision.
static int FlankingRoad(Mission& m, unsigned side, unsigned start, const Commander::Rally& last)
{
	const auto home = m.map.Home(side), target = m.map.yard.homes[start];
	const auto count = m.map.yard.rules.padCount;
	const auto opposite = count==4 ? m.map.starts[side]^1u : (m.map.starts[side]+count/2)%count;
	if (last.start!=int(start) || opposite!=start || m.vision[side].bases[start].health<=45) return -1;
	const auto pass = Access(Team(side));
	int road = -1, best = 10000;
	for (unsigned i=0;i<m.armies.size();++i)
	{
		if (!m.vision[side].bases[i].Vacant()) continue;
		const auto bend = m.map.yard.homes[i]*.82f;
		const auto entry = FlankEntry(target,bend);
		const auto clear = [&](NavigationGrid& grid) {
			const auto turn = grid.NearestOpen(bend,pass);
			if (GroundDistance(turn,bend)>12) return false;
			const auto& routes = grid.Distances(grid.Index(turn),pass);
			const auto reaches = [&](Vec3 p) {
				const auto cell = unsigned(grid.Index(grid.NearestOpen(p,pass)));
				return routes[cell]!=std::numeric_limits<NavigationGrid::Distance>::max();
			};
			return reaches(home*.84f) && reaches(entry);
		};
		if (!clear(m.tracks) || !clear(m.map.navigation)) continue;
		int risk = last.road==int(i) ? 5 : 0;
		for (const auto& b : m.buildings)
		{
			if (!m.Spotted(side,b) || !b.Ready() || GroundDistance(b.point,entry)>54) continue;
			if (b.type==Structure::Tower) risk += 6;
			if (b.type==Structure::Pillbox) risk += 3;
			if (b.type==Structure::Depot && b.lastDelivery[side]) risk -= 2;
		}
		for (const auto& u : m.roster)
			if (m.Spotted(side,u) && GroundDistance(u.Position(),entry)<44)
				risk += u.tank ? (u.tank->Combat() ? 2 : 0) : 1;
		if (risk<best) { best = risk; road = int(i); }
	}
	return road;
}

static RaidOrder DirectRaid(Mission& m, Commander& bot, unsigned side, const ArmyReport& report,
	const Strategy& plan, int age, UnitMask availableUnits, int guards)
{
	auto& raid = bot.raid;
	const int available = availableUnits.Count();
	const auto assembly = [&](unsigned start) {
		if (bot.rally.road>=0) return m.Ground(m.map.yard.homes[unsigned(bot.rally.road)]*.82f,true,Access(Team(side)));
		const auto home = m.map.Home(side);
		const auto other = m.map.yard.homes[start];
		// Assemble ahead of a closer factory when it is on the attack
		// route. Do not pull a whole army sideways to a remote mine.
		if (report.forwardBarracks)
		{
			const auto& site = m.armies[side].sites[*report.forwardBarracks];
			const auto direct = GroundDistance(home,other);
			const auto remaining = GroundDistance(site.yard,other);
			if (remaining+24<direct && GroundDistance(home,site.yard)+remaining<direct*1.4f)
				return m.Ground(site.yard,true,Access(Team(side)));
		}
		// In the corner layout, form up on our bank before crossing.
		// Adding two corner positions would send the squad off the map.
		if (home.x!=0 && home.z!=0)
		{
			auto rally = home;
			if (home.z*other.z<0) rally.z *= .48f;
			else rally.x = std::lerp(home.x,other.x,.32f);
			return m.Ground(rally,true,Access(Team(side)));
		}
		const auto corner = home+other;
		const auto point = corner==Vec3{} ? home*.48f : corner*.81f;
		return m.Ground(point,true,Access(Team(side)));
	};
	if (raid.start<0)
	{
		const bool regroup = bot.rally.Active(m.ticks);
		const int minimum = regroup ? bot.rally.minimum : plan.assault;
		if (report.invaders || bot.watch.Holding(m.ticks) || m.ticks<raid.next ||
			age<plan.advance || available<minimum+guards) return {};
		const unsigned start = RaidStart(m,side,bot);
		if (start==m.map.starts[side]) return {};
		raid.start = int(start);
		bot.rally.road = FlankingRoad(m,side,start,bot.rally);
		const auto point = assembly(start);
		// Leave the home guard behind without stranding the only mortar
		// at its factory when the next wave needs it to outrange towers.
		const auto support = Closest(m,side,report.mortars & availableUnits,1,point);
		const int size = std::min(Mission::squadLimit,available-guards);
		raid.units = support | Closest(m,side,availableUnits & ~support,size-support.Count(),point);
		raid.strength = raid.units.Count();
		raid.initialHealth = m.vision[side].bases[start].health;
		bot.rally.until = 0;
		raid.gather = m.ticks+60*(bot.rally.road>=0 ? 42 : 24);
		// Long crossings can exceed the whole raid clock on large maps.
		// Budget travel beyond a normal yard at infantry column speed.
		const float crossing = GroundDistance(m.map.Home(side),point)+GroundDistance(point,m.map.yard.homes[start]);
		const int extra = int(std::max(0.f,crossing-400.f)/5.f);
		raid.end = raid.gather+60*(76+extra);
	}
	const auto start = unsigned(raid.start);
	const auto rally = assembly(start);
	if (m.ticks<raid.gather)
	{
		// Wait for the infantry at the bend instead of losing the fastest
		// vehicle to the first tower. A straggler cannot stall the sortie.
		int together = 0;
		for (auto bits=raid.units;bits;bits.DropFirst())
		{
			const auto& u = m.roster[side*Mission::teamSize+bits.First()];
			if (GroundDistance(u.Position(),rally)<24) ++together;
		}
		if (together*3<raid.units.Count()*2) return {rally};
		raid.gather = 0;
	}
	// The shortest path from a bend to the HQ can cut straight back
	// through the defended center. Use the approach we checked for
	// threats until the column is level with the base's outer defenses.
	if (bot.rally.road>=0 && raid.end-m.ticks>12*60)
	{
		const auto home = m.map.yard.homes[start];
		const auto entry = FlankEntry(home,rally);
		const float outskirts = GroundDistance(entry,home)+12;
		int outside = 0;
		for (auto bits=raid.units;bits;bits.DropFirst())
			if (GroundDistance(m.roster[side*Mission::teamSize+bits.First()].Position(),home)>outskirts)
				++outside;
		if (outside*2>raid.units.Count()) return {m.Ground(entry,true,Access(Team(side)))};
	}
	const int target = RaidTarget(m,side,m.map.yard.homes[start],rally);
	if (target<0) return {m.map.yard.homes[start]};
	const auto point = m.buildings[unsigned(target)].point;
	const auto approach = rally-point;
	return {point+approach*(10.f/std::max(1.f,GroundDistance(point,rally))),target};
}

// Only a passing column can spot a working depot. Commit at most a
// quarter of the wave, once, and keep Sarge and the mortars on the HQ.
static void CutSupplyLine(const Mission& m, Commander::Raid& raid, unsigned side, const ArmyReport& report)
{
	if (raid.start<0 || m.Skill(side)<Difficulty::Normal) return;
	const auto start = unsigned(raid.start);
	const auto& base = m.vision[side].bases[start];
	const int strength = raid.units.Count();
	raid.strikers &= raid.units;
	if (base.health<=45 || strength<8 || report.invaders)
	{
		raid.strikers = {};
		return;
	}
	if (raid.depot>=0)
	{
		const auto& target = m.buildings[unsigned(raid.depot)];
		if (!m.Spotted(side,target) || !target.Ready() || m.ticks>=raid.rejoin || raid.strikers.Count()<2)
			raid.strikers = {};
		return;
	}
	if (m.ticks<raid.gather || raid.end-m.ticks<12*60) return;

	const auto candidates = raid.units & ~report.mortars & ~UnitMask::One(0);
	float best = 80;
	for (unsigned id=0;id<m.buildings.size();++id)
	{
		const auto& b = m.buildings[id];
		if (b.type!=Structure::Depot || !m.Spotted(side,b) || !b.Ready() ||
			!b.lastDelivery[side] || m.ticks-b.lastDelivery[side]>60*60 ||
			GroundDistance(b.point,m.map.yard.homes[start])<=75) continue;
		UnitMask near;
		float nearest = best;
		for (auto bits=candidates;bits;bits.DropFirst())
		{
			const unsigned slot = bits.First();
			const auto& u = m.roster[side*Mission::teamSize+slot];
			if (u.tank && (u.tank->Airborne() || u.tank->Robot())) continue;
			const auto distance = GroundDistance(b.point,u.Position());
			if (distance>84) continue;
			near.Add(slot);
			if (distance>=nearest) continue;
			const auto except = u.tank ? std::span<const std::size_t>(u.tank->colliders) : std::span<const std::size_t>{};
			Vec3 aim{};
			if (b.VisibleFrom(m.map,u.Position()+Vec3{0,1.5f,0},except,aim)) nearest = distance;
		}
		const int count = std::min({strength/4,near.Count(),4});
		if (nearest>=best || count<2) continue;

		int guards = 0;
		for (const auto& gun : m.buildings)
			if (gun.Ready() && gun.side==b.side && m.Spotted(side,gun) && (gun.type==Structure::Tower || gun.type==Structure::Pillbox)
				&& GroundDistance(gun.point,b.point)<36) ++guards;
		for (const auto& u : m.roster)
			if (m.Spotted(side,u) && (!u.tank || u.tank->Combat()) && GroundDistance(u.Position(),b.point)<44) ++guards;
		if (guards>=count) continue;

		best = nearest;
		raid.depot = int(id);
		raid.rejoin = m.ticks+20*60;
		raid.strikers = Closest(m,side,near,count,b.point);
	}
}

// Measure the middle of the advancing ground column once per squad order.
// A lone scout near the objective and a late reinforcement at HQ should
// not pull the other vehicles away from their infantry cover.
struct Column
{
	Vec3 goal{}, airCover{};
	float middle{}, speed{};

	Column(const Mission& m, const Commander::Raid& raid, unsigned side, Vec3 destination)
	{
		if (m.Skill(side)<Difficulty::Normal || raid.units.Count()<4) return;
		std::array<std::pair<float,unsigned>,Mission::teamSize> ground;
		auto end = ground.begin();
		speed = std::numeric_limits<float>::max();
		for (auto bits=raid.units & ~raid.strikers;bits;bits.DropFirst())
		{
			const auto id = side*Mission::teamSize+bits.First();
			const auto& u = m.roster[id];
			if (u.tank && u.tank->Airborne()) continue;
			*end++ = {GroundDistance(u.Position(),destination),id};
			const float pace = u.tank ? u.tank->patrol.speed : ArmyMen::StanceFor(Motion::Running).move_speed*u.Actor().pace;
			speed = std::min(speed,pace);
		}
		if (end-ground.begin()<3) return;
		auto center = ground.begin()+(end-ground.begin())/2;
		std::nth_element(ground.begin(),center,end);
		if (center->first<112) return;
		goal = destination;
		middle = center->first;
		const auto lead = m.roster[center->second].Position();
		airCover = lead+(goal-lead)*(32/middle);
	}

	float Throttle(const SquadMember& member) const
	{
		if (middle==0 || !member.tank || member.tank->Airborne()) return 1;
		// A small lead lets armor screen the march. Ease off as the gap
		// grows, preserving steering, gunnery and the ability to catch up.
		const float lead = middle-GroundDistance(member.Position(),goal);
		const auto desired = speed+.18f*(12-lead);
		return std::clamp(desired/member.tank->patrol.speed,.08f,1.f);
	}
};

// Use common approach cells for members of the same formation. The last
// few meters split into individual positions and leave a lane for trucks.
static void DirectArmy(Mission& m, Commander& bot, unsigned side, const Strategy& plan, const ArmyReport& report, int age)
{
	const auto facing = m.map.Facing(side,0);
	const auto f = Front(facing), r = Front(facing+1);
	const auto home = m.map.Home(side);
	const bool threatened = report.threat>=0;
	const auto escort = m.KnownStock(side,report.escort);
	const int combatants = report.ready.Count();
	ReviewRaid(m,bot,side,report,plan);
	const bool regroup = bot.rally.Active(m.ticks);
	const bool escorting = report.NeedsEscort(m.armies[side].plastik);
	const int keep = regroup || bot.watch.Recent(m.ticks) || escorting ? 2 : 1;
	const int homeGuard = std::max(keep,plan.garrison-report.flanks[0].tower-report.flanks[1].tower);

	// Staff productive depots before launching a wave. Keep the attack
	// threshold intact and leave room for the last truck's escort.
	const UnitMask reserves = report.ready & ~bot.raid.units;
	const int spare = reserves.Count()-homeGuard-int(escorting);
	int budget = std::min(spare,(combatants+1)/5);
	if (threatened || bot.watch.Holding(m.ticks)) budget = 0;
	else if (bot.raid.start<0 && m.ticks>=bot.raid.next && age>=plan.advance)
	{
		const int minimum = regroup ? bot.rally.minimum : plan.assault;
		if (spare>=minimum) budget = std::min(budget,spare-minimum);
	}
	const auto posts = GuardOutposts(m,bot,side,report,reserves,budget);
	const auto raid = DirectRaid(m,bot,side,report,plan,age,report.ready & ~posts,homeGuard);
	CutSupplyLine(m,bot.raid,side,report);
	const Column column(m,bot.raid,side,raid.point);
	const auto convoy = ScreenTruck(m,side,report,report.ready & ~(bot.raid.units | posts));
	const UnitMask local = report.ready & ~(bot.raid.units | convoy | posts);
	const int available = local.Count();
	const bool protect = !threatened && !bot.rally.Active(m.ticks) && escort.amount && available>2;
	const int defend = threatened ? std::min({Mission::squadLimit,available,report.invaders*2+1}) : std::min(available,plan.garrison);
	const auto guards = Closest(m,side,local,defend,threatened ? m.Position(report.threat) : home);
	// One spare rifleman explores while the column forms. Reconsider the
	// assignment every decision so defense and full assaults take priority.
	bool scout = !threatened && !regroup && !bot.watch.Holding(m.ticks) && age>=plan.advance/2 &&
		available>defend+1 && !protect;
	int line = 0, wing = 0, base = 0;
	for (unsigned slot=0;slot<Mission::teamSize;++slot)
	{
		auto& u = m.roster[side*Mission::teamSize+slot];
		if (!u.Alive() || u.pilot || u.Passenger() || u.ServiceGoal() || u.order.clearing || u.soldier->facility>=0) continue;
		if (u.tank && !u.tank->Combat())
		{
			if (u.tank->Medic()) SendMedic(m,side,slot);
			continue;
		}
		const bool vehicle = u.tank;
		if (!vehicle && u.soldier->rank==Rank::Radio) continue;
		if (vehicle && u.tank->kind==VehicleKind::Jeep && m.Skill(side)>=Difficulty::Normal &&
			m.ticks>=bot.nextTrap && m.armies[side].plastik>=plan.reserve+90)
		{
			const auto at = u.Position();
			const auto radius = GroundDistance(at,home);
			if (radius>36 && radius<66)
			{
				const auto& force = m.armies[side];
				const bool armor = report.invaders && report.threat>=0 && m.roster[unsigned(report.threat)].tank;
				const bool funded = force.plastik>=plan.reserve+250;
				const auto kind = funded && armor && force.energy>=500 ? Trap::Tacks :
					funded && report.invaders>=2 ? Trap::Glue : Trap::Mine;
				if (m.Plant(u,kind)) bot.nextTrap = m.ticks+60*30;
			}
		}
		if (!vehicle && u.soldier->rank==Rank::Sweeper)
		{
			const Mine* detected = nullptr;
			float nearest = 80;
			for (const auto& mine : m.mines)
			{
				if (mine.side==side || !mine.Visible(side) || !m.vision[side].Visible(mine.point)) continue;
				const float d = GroundDistance(mine.point,u.Position());
				if (d<nearest) { nearest=d; detected=&mine; }
			}
			const auto destination = detected ? detected->point : home+f*42;
			u.order = {m.Ground(destination)};
			continue;
		}
		const auto bit = UnitMask::One(slot);
		if ((convoy | bot.contact.units | posts) & bit) continue;
		const bool raiding = (bot.raid.units & bit)!=0;
		const bool guard = (guards & bit)!=0;
		if (scout && !raiding && !guard && !vehicle && u.Actor().rank==Rank::Grunt)
		{
			scout = false;
			if (const auto goal = m.ScoutGoal(side,u.Position(),false))
			{
				u.order = {*goal};
				continue;
			}
		}
		const bool strike = bot.raid.strikers.Contains(slot);
		const int count = raiding ? wing++ : guard ? base++ : line++;
		const auto lane = r*((count%2 ? -1.f : 1.f)*(4+4*float((count/2)%4)));
		Vec3 anchor{};
		int building = -1, focus = -1;
		if (strike)
		{
			building = bot.raid.depot;
			anchor = m.buildings[unsigned(building)].point;
		}
		else if (raiding)
		{
			anchor = raid.point;
			building = raid.target;
		}
		else if (guard && threatened)
		{
			focus = report.threat;
			anchor = m.Position(focus);
		}
		else if (guard && bot.watch.Recent(m.ticks))
			anchor = home+f*18+r*(bot.watch.flank ? 22.f : -22.f);
		else if (!guard && protect && count<std::clamp(combatants/4,1,3))
		{
			anchor = escort.point;
		}
		else
			anchor = home+f*((guard ? 22.f : 32.f)+float(count/8)*5);
		// Small arms screen the heavy weapons until HQ is in sight.
		// Every crew still needs its own firing solution to hit it.
		if (!strike && building>=0 && m.Skill(side)>=Difficulty::Normal)
		{
			const auto rank = u.soldier->rank;
			const bool siege = vehicle ? u.tank->Robot() || u.tank->kind==VehicleKind::Tank :
				rank==Rank::Mortar || rank==Rank::Bazooka || rank==Rank::Grenadier;
			const auto& objective = m.buildings[unsigned(building)];
			if (!siege && objective.type!=Structure::HQ && objective.health>30) building = -1;
		}
		// Scorch must get within hose range. Keep him close to the
		// contested structure while ranged specialists cover the approach.
		const bool close = !vehicle && u.soldier->rank==Rank::Scorch && raiding && raid.target>=0;
		if (close && !strike)
		{
			anchor = raid.point;
			building = -1;
		}
		auto target = anchor+((close || strike) ? lane*.35f : lane);
		if (vehicle && u.tank->Airborne())
		{
			// Race ahead only when the column is about to engage. Planes
			// orbit and helicopters hover over the moving vanguard.
			const bool cover = raiding && !strike && column.middle>0;
			target = (cover ? column.airCover : anchor)+lane*1.5f;
			if (cover) building = -1;
		}
		if (vehicle && u.tank->Robot())
		{
			if (building>=0) target = m.buildings[unsigned(building)].point;
			else if (focus>=0) target = m.Position(focus);
		}
		const auto pass = u.RoutePass();
		const auto goal = m.Ground(target,vehicle,pass);
		const auto& grid = vehicle ? m.tracks : m.map.navigation;
		if (u.order.goal!=goal || u.order.structure!=building || u.order.focus!=focus || u.order.escort>=0)
		{
			u.order = {goal,u.Position(),focus};
			u.order.structure = building;
			u.order.approach = grid.Index(m.Ground(anchor,vehicle,pass));
		}
		u.order.throttle = raiding && !strike ? column.Throttle(u) : 1.f;
		u.order.attackMove = raiding && !strike && building<0 && m.Skill(side)>=Difficulty::Normal;
	}
	bot.nextSquads = m.ticks+60*(threatened || convoy || bot.raid.units ? plan.reaction : plan.reaction*2);
}

void CommandSquads(Mission& m, Commander& bot, unsigned side, const Strategy& plan,
	const ArmyReport& report, const ExitPlan& exit, int age)
{
	if (m.ticks>=bot.nextSquads || report.invaders) DirectArmy(m,bot,side,plan,report,age);
	if (exit.wall<0 || unsigned(m.buildings[unsigned(exit.wall)].side)==side) return;
	// Hostile walls cannot be upgraded. Concentrate a local fire team
	// on one section at a time until the vehicle route is clear.
	auto team = Closest(m,side,report.ready,4,exit.entry);
	for (;team;team.DropFirst())
	{
		auto& u = m.roster[side*Mission::teamSize+team.First()];
		u.order = {exit.entry};
		u.order.structure = exit.wall;
	}
	bot.nextSquads = 0;
}
