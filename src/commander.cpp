#include "commander_plan.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

using simplegl::Vec3;

static constexpr Strategy plans[]{
	{9,30,44,44,120,210, 1, 8,2, 25,4},
	{6,16,26,28, 78,162, 2,14,3, 55,5},
	{4, 4,14,18, 48,114, 3,20,3, 80,6},
	{2, 1, 9,14, 38, 96, 3,23,3, 80,6},
	{1, 0, 5,11, 32, 82, 3,28,3, 85,6}
};
static_assert(std::size(plans)==std::size(difficulties));

static float Distance(Vec3 a, Vec3 b)
{
	return std::hypot(a.x-b.x,a.z-b.z);
}

ArmyReport::ArmyReport(const Mission& m, unsigned side)
{
	const auto home = Map::Home(side);
	const auto right = Front(Facing(side,1));
	const auto sector = [&](Vec3 at) -> Flank& { return flanks[unsigned(dot(at-home,right)>0)]; };
	const auto record = [&](Structure type, Vec3 at, int count) {
		bases[unsigned(type)] += count;
		if (Distance(at,home)>75) return;
		auto& flank = sector(at);
		if (type==Structure::Tower) ++flank.tower;
		if (type==Structure::Pillbox) ++flank.pillbox;
		if (type==Structure::Turret) ++flank.aa;
	};
	for (const auto& b : m.buildings)
		if (b.Ready() && unsigned(b.side)==side) record(b.type,b.point,1);
	// An unfinished site is already paid for. A second dozer can open
	// another line without ordering a duplicate replacement.
	for (const auto& [id,job] : m.projects)
		if (job.side==side) record(job.type,job.point,int(job.sections));
	float nearest = 60;
	for (unsigned i=0;i<m.roster.size();++i)
	{
		const auto& u = m.roster[i];
		if (!u.Alive() || u.Passenger()) continue;
		const auto at = u.Position();
		if (i/Mission::squad!=side)
		{
			if ((u.tank ? !u.tank->Combat() : u.Actor().rank==Rank::Sweeper) || u.OutOfAmmo()) continue;
			const float range = Distance(at,home);
			if (u.tank && u.tank->Airborne())
			{
				if (range<125) ++sector(at).air;
			}
			else if (range<75) sector(at).danger += u.tank ? 2 : 1;
			if (u.tank && u.tank->kind==VehicleKind::Jeep) enemyJeep = true;
			if (range<60) ++invaders;
			if (range<nearest) { nearest = range; threat = int(i); }
			continue;
		}
		if (u.OutOfAmmo() && !u.ammoGoal) ++empty;
		const int hp = u.tank ? u.tank->armor : u.Actor().health;
		const int full = u.tank ? u.tank->spec.armor : u.Actor().MaxHealth();
		if (2*hp<=full) ++wounded;
		if (u.tank)
		{
			Count(u.tank->kind);
			if (u.tank->Collector() && u.tank->haul.escort) escort = u.tank->haul.escort;
			if (!u.tank->Combat()) continue;
		}
		else Count({.rank=u.Actor().rank});
		if (u.pilot || u.ServiceGoal() || u.order.clearing || u.soldier->facility>=0 || u.OutOfAmmo() ||
			(!u.tank && u.Actor().rank==Rank::Sweeper)) continue;
		if (Distance(at,home)<60) ++defenders;
		const auto bit = std::uint64_t{1}<<(i%Mission::squad);
		ready |= bit;
		if (!u.tank && u.Actor().rank==Rank::Mortar) mortars |= bit;
	}
	for (const auto& site : m.armies[side].sites)
	{
		if (site.built && site.upgraded) Count({.upgrade=true,.upgradeSite=site.type});
		for (const auto& item : site.queue) Count(item);
	}
}

// Send idle crews beyond the local repair radius. Keep one crew per call
// for help, with HQ survival and the last unloading point taking priority.
static void SendRepairCrews(Mission& m, unsigned side)
{
	if (!m.armies[side].builders) return;
	auto units = std::span(m.roster).subspan(side*Mission::squad,Mission::squad);
	for (auto& u : units)
	{
		if (!u.Alive() || !u.tank || !u.tank->Builder() || !u.autoRepair || u.work || u.pilot ||
			u.clinicGoal || u.soldier->facility>=0 || u.order.repair>=0 || u.order.Yielding() ||
			u.order.patrol || u.order.hold || Distance(u.Position(),u.order.goal)>1.1f) continue;
		std::vector<std::pair<float,int>> calls;
		for (unsigned i=0;i<m.buildings.size();++i)
		{
			const auto& b = m.buildings[i];
			if (unsigned(b.side)!=side || !b.Ready() || b.health==b.MaxHealth() || b.RepairCost()>m.RepairBudget(b)) continue;
			if (std::ranges::any_of(units,[&](const auto& other){ return other.order.repair==int(i); })) continue;
			const float priority = b.type==Structure::HQ ? 2000.f :
				b.type==Structure::Depot && m.armies[side].depotsBuilt==1 ? 1000.f : 0.f;
			const float damage = 100.f*(1.f-float(b.health)/float(b.MaxHealth()));
			calls.emplace_back(Distance(b.point,u.Position())-priority-damage,int(i));
		}
		std::ranges::sort(calls);
		for (const auto& [score,index] : calls)
			if (m.SendToRepair(u,index)) break;
	}
}

// Favor patients over healthy escorts. The jeep heals only mobile units.
static void SendMedic(Mission& m, unsigned side, unsigned slot)
{
	auto& medic = m.roster[side*Mission::squad+slot];
	int leader = -1;
	float best = -1e6f;
	for (unsigned i=side*Mission::squad;i<(side+1)*Mission::squad;++i)
	{
		const auto& other = m.roster[i];
		if (!other.Alive() || other.Passenger() || other.order.escort>=0 || &other==&medic) continue;
		if (other.tank && (other.tank->Airborne() || other.tank->Medic())) continue;
		const float importance = other.tank ? other.tank->Combat() ? 25.f : -20.f : 0.f;
		const int hp = other.tank ? other.tank->armor : other.Actor().health;
		const int full = other.tank ? other.tank->spec.armor : other.Actor().MaxHealth();
		const float loss = 1.f-float(hp)/float(full);
		const float travel = Distance(other.Position(),medic.Position());
		const float score = loss>0 ? 200.f+loss*150.f-travel :
			importance+(other.order.structure>=0 ? 40.f : 0.f)-.2f*travel;
		if (score>best) { leader = int(i); best = score; }
	}
	if (leader>=0 && leader!=medic.order.escort) m.Escort(side,1ULL<<slot,leader);
}

// Reserve actual soldiers for a sortie. A queued tank or a soldier in the
// clinic must never make the commander believe a squad is ready to march.
using Squad = std::uint64_t;

static Squad Closest(const Mission& m, unsigned side, Squad available, int count, Vec3 point)
{
	Squad chosen = 0;
	while (count-- && available)
	{
		float best = 1e9f;
		unsigned slot = 0;
		for (auto bits=available; bits; bits&=bits-1)
		{
			const auto i = unsigned(std::countr_zero(bits));
			const auto delta = m.roster[side*Mission::squad+i].Position()-point;
			const float distance = dot(delta,delta);
			if (distance<best) { best = distance; slot = i; }
		}
		chosen |= Squad{1}<<slot;
		available &= ~chosen;
	}
	return chosen;
}

// Start in a different direction for each army. Later waves can cross
// the yard to finish an exposed HQ even if both neighbors are gone.
static unsigned RaidSide(const Mission& m, unsigned side, const Commander& bot)
{
	const unsigned neighbor = bot.OpeningTarget(side);
	if (!bot.raid.next && !m.armies[neighbor].eliminated) return neighbor;
	unsigned target = side;
	int best = 10000;
	for (unsigned i=0;i<m.armies.size();++i)
	{
		if (side==i || m.armies[i].eliminated) continue;
		const auto& hq = m.buildings[m.armies[i].Headquarters().building];
		int risk = hq.health/15+int(Distance(Map::Home(side),hq.point)/30);
		if (bot.rally.enemy==int(i) && hq.health>45) risk += 3*bot.rally.failures;
		for (const auto& b : m.buildings)
			if (b.Ready() && unsigned(b.side)==i && Defense(b.type) && Distance(hq.point,b.point)<65)
				risk += b.type==Structure::Tower ? 4 : 2;
		for (const auto& u : std::span(m.roster).subspan(i*Mission::squad,Mission::squad))
			if (u.Alive() && !u.Passenger() && Distance(u.Position(),hq.point)<65)
				risk += u.tank ? (u.tank->Combat() ? 2 : 0) : 1;
		if (risk<best || (risk==best && i==neighbor)) { best = risk; target = i; }
	}
	return target;
}

static int RaidTarget(const Mission& m, unsigned enemy, Vec3 corner)
{
	int target = -1;
	float best = 1e6f;
	for (unsigned i=0;i<m.buildings.size();++i)
	{
		const auto& b = m.buildings[i];
		if (unsigned(b.side)!=enemy || !b.health || b.type==Structure::Wall || b.door || Distance(Map::Home(enemy),b.point)>70) continue;
		if (b.type==Structure::HQ && b.health<=30) return int(i);
		// Knock out the exposed guns and supply line before driving through
		// them to reach HQ. Re-evaluate after every demolition.
		const float priority = b.type==Structure::Depot ? 25.f : b.type==Structure::HQ ? 30.f :
			Defense(b.type) ? 12.f : b.Production() ? 5.f : 0.f;
		const float score = Distance(corner,b.point)-priority;
		if (score<best) { best = score; target = int(i); }
	}
	return target;
}

struct RaidOrder
{
	Vec3 point{};
	int target = -1;
};

static void ReviewRaid(const Mission& m, Commander& bot, unsigned side, const ArmyReport& report,
	const Strategy& plan)
{
	auto& raid = bot.raid;
	if (raid.enemy<0) return;
	raid.units &= report.ready;
	const auto& enemy = m.armies[unsigned(raid.enemy)];
	const bool cutOff = !report.trucks || !m.armies[side].depotsBuilt;
	const int left = std::popcount(raid.units);
	const bool overrun = report.invaders>=std::max(3,std::popcount(report.ready)-left) ||
		(cutOff && 2*report.invaders>report.defenders);
	// An assault can still finish a damaged HQ. Otherwise, preserve the
	// survivors once the formation has lost more than half its strength.
	const int health = enemy.eliminated ? 0 : m.buildings[enemy.Headquarters().building].health;
	const bool breakthrough = health<=30 || (health+45<=raid.initialHealth && left>=2);
	const bool broken = 2*left<raid.strength && !breakthrough;
	if (!enemy.eliminated && !overrun && !broken && left && m.ticks<raid.end) return;

	if (enemy.eliminated) bot.rally = {};
	else if (broken || !left || m.ticks>=raid.end)
	{
		auto& rally = bot.rally;
		rally.failures = std::min(3,rally.failures+1);
		rally.enemy = raid.enemy;
		// Set a real troop target. Let the normal minimum take over again
		// if a poor economy cannot support a large wave indefinitely.
		const int limit = std::min(16,plan.formation-2);
		rally.minimum = std::min(limit,std::max(raid.strength+2,plan.assault+2*rally.failures));
		rally.until = m.ticks+60*(95+4*plan.reaction);
		bot.nextRecruit = bot.nextVehicle = m.ticks;
	}
	raid = {.next=m.ticks+60*(enemy.eliminated ? 10 : 28)};
}

static RaidOrder DirectRaid(Mission& m, Commander& bot, unsigned side, const ArmyReport& report,
	const Strategy& plan, int age)
{
	auto& raid = bot.raid;
	const int available = std::popcount(report.ready);
	ReviewRaid(m,bot,side,report,plan);
	const auto assembly = [&](unsigned enemy) {
		const auto home = Map::Home(side);
		const auto other = Map::Home(enemy);
		const auto corner = home+other;
		const auto point = corner==Vec3{} ? home*.48f : corner*.81f;
		return m.Ground(point,true,Access(Team(side)));
	};
	if (raid.enemy<0)
	{
		const bool regroup = bot.rally.Active(m.ticks);
		const int guards = std::max(regroup ? 2 : 1,plan.garrison-report.flanks[0].tower-report.flanks[1].tower);
		const int minimum = regroup ? bot.rally.minimum : plan.assault;
		if (report.invaders || m.ticks<raid.next || age<plan.advance || available<minimum+guards) return {};
		const unsigned enemy = RaidSide(m,side,bot);
		if (enemy==side) return {};
		raid.enemy = int(enemy);
		const auto point = assembly(enemy);
		// Leave the home guard behind without stranding the only mortar
		// at its factory when the next wave needs it to outrange towers.
		const auto support = Closest(m,side,report.mortars,1,point);
		raid.units = support | Closest(m,side,report.ready & ~support,available-guards-std::popcount(support),point);
		raid.strength = std::popcount(raid.units);
		raid.initialHealth = m.buildings[m.armies[enemy].Headquarters().building].health;
		bot.rally.until = 0;
		raid.gather = m.ticks+60*24;
		raid.end = m.ticks+60*100;
	}
	const auto enemy = unsigned(raid.enemy);
	const auto rally = assembly(enemy);
	if (m.ticks<raid.gather)
	{
		// Wait for the infantry at the bend instead of losing the fastest
		// vehicle to the first tower. A straggler cannot stall the sortie.
		int together = 0;
		for (auto bits=raid.units;bits;bits&=bits-1)
		{
			const auto& u = m.roster[side*Mission::squad+unsigned(std::countr_zero(bits))];
			if (Distance(u.Position(),rally)<24) ++together;
		}
		if (together*3<std::popcount(raid.units)*2) return {rally};
		raid.gather = 0;
	}
	const int target = RaidTarget(m,enemy,rally);
	if (target<0) return {Map::Home(enemy)};
	const auto point = m.buildings[unsigned(target)].point;
	const auto approach = rally-point;
	return {point+approach*(10.f/std::max(1.f,Distance(point,rally))),target};
}

// Use common approach cells for members of the same formation. The last
// few meters split into individual positions and leave a lane for trucks.
static void DirectArmy(Mission& m, Commander& bot, unsigned side, const Strategy& plan, const ArmyReport& report, int age)
{
	const auto facing = Facing(side,0);
	const auto f = Front(facing), r = Front(facing+1);
	const auto home = Map::Home(side);
	const bool threatened = report.threat>=0;
	const auto escort = m.Stock(report.escort);
	const int combatants = std::popcount(report.ready);
	const auto raid = DirectRaid(m,bot,side,report,plan,age);
	const Squad local = report.ready & ~bot.raid.units;
	const int available = std::popcount(local);
	const bool protect = !threatened && !bot.rally.Active(m.ticks) && escort.amount && available>2;
	const int defend = threatened ? std::min(available,report.invaders*2+1) : std::min(available,plan.garrison);
	const auto guards = Closest(m,side,local,defend,threatened ? m.Position(report.threat) : home);
	int line = 0, wing = 0, base = 0;
	for (unsigned slot=0;slot<Mission::squad;++slot)
	{
		auto& u = m.roster[side*Mission::squad+slot];
		if (!u.Alive() || u.pilot || u.Passenger() || u.ServiceGoal() || u.order.clearing || u.soldier->facility>=0) continue;
		if (u.tank && !u.tank->Combat())
		{
			if (u.tank->Medic()) SendMedic(m,side,slot);
			continue;
		}
		const bool vehicle = u.tank;
		if (vehicle && u.tank->kind==VehicleKind::Jeep && m.difficulty>=Difficulty::Normal &&
			m.ticks>=bot.nextTrap && m.armies[side].plastik>=plan.reserve+90)
		{
			const auto at = u.Position();
			const auto radius = Distance(at,home);
			if (radius>36 && radius<66 && m.Plant(u))
				bot.nextTrap = m.ticks+60*30;
		}
		if (!vehicle && u.soldier->rank==Rank::Sweeper)
		{
			const Mine* detected = nullptr;
			float nearest = 80;
			for (const auto& mine : m.mines)
			{
				if (mine.side==side || !mine.Visible(side)) continue;
				const float d = Distance(mine.point,u.Position());
				if (d<nearest) { nearest=d; detected=&mine; }
			}
			const auto destination = detected ? detected->point : home+f*42;
			u.order = {m.Ground(destination)};
			continue;
		}
		const auto bit = Squad{1}<<slot;
		const bool raiding = (bot.raid.units & bit)!=0;
		const bool guard = (guards & bit)!=0;
		const int count = raiding ? wing++ : guard ? base++ : line++;
		const auto lane = r*((count%2 ? -1.f : 1.f)*(4+4*float((count/2)%4)));
		Vec3 anchor{};
		int building = -1, focus = -1;
		if (raiding)
		{
			anchor = raid.point;
			building = raid.target;
		}
		else if (guard && threatened)
		{
			focus = report.threat;
			anchor = m.Position(focus);
		}
		else if (!guard && protect && count<std::clamp(combatants/4,1,3))
		{
			anchor = escort.point;
		}
		else
			anchor = home+f*((guard ? 22.f : 32.f)+float(count/8)*5);
		// Heavy weapons keep hitting the objective while small arms screen
		// them against defenders.
		if (building>=0 && m.difficulty>=Difficulty::Normal)
		{
			const auto rank = u.soldier->rank;
			const bool siege = vehicle ? u.tank->Robot() || u.tank->kind==VehicleKind::Tank :
				rank==Rank::Mortar || rank==Rank::Bazooka || rank==Rank::Grenadier;
			if (!siege && m.buildings[unsigned(building)].health>30) building = -1;
		}
		// Scorch must get within hose range. Keep him close to the
		// contested structure while ranged specialists cover the approach.
		const bool close = !vehicle && u.soldier->rank==Rank::Scorch && raiding && raid.target>=0;
		if (close)
		{
			anchor = raid.point;
			building = -1;
		}
		auto target = anchor+(close ? lane*.35f : lane);
		if (vehicle && u.tank->Airborne()) target = anchor+lane*1.5f;
		if (vehicle && u.tank->Robot())
		{
			if (building>=0) target = m.buildings[unsigned(building)].point;
			else if (focus>=0) target = m.Position(focus);
		}
		const auto pass = Access(Team(side));
		const auto goal = m.Ground(target,vehicle,pass);
		const auto& grid = vehicle ? m.tracks : m.map.navigation;
		if (u.order.goal!=goal || u.order.structure!=building || u.order.focus!=focus)
		{
			u.order = {goal,u.Position(),focus};
			u.order.structure = building;
			u.order.approach = grid.Index(m.Ground(anchor,vehicle,pass));
		}
	}
	bot.nextSquads = m.ticks+60*(threatened || bot.raid.units ? plan.reaction : plan.reaction*2);
}

void Commander::Update(Mission& m, unsigned side)
{
	const auto& plan = plans[unsigned(m.difficulty)];
	const int age = m.ticks/60;
	nextThink = m.ticks+plan.reaction*60;
	if (age<plan.firstOrder) return;
	ArmyReport report(m,side);
	ExitPlan exit;
	if (!RestoreExit(m,side,report,exit)) ProduceArmy(m,*this,side,plan,report,age);
	SendRepairCrews(m,side);
	if (m.ticks>=nextSquads || report.invaders) DirectArmy(m,*this,side,plan,report,age);
	if (exit.wall<0 || unsigned(m.buildings[unsigned(exit.wall)].side)==side) return;
	// Hostile walls cannot be upgraded. Concentrate a local fire team
	// on one section at a time until the vehicle route is clear.
	auto team = Closest(m,side,report.ready,4,exit.entry);
	for (;team;team&=team-1)
	{
		auto& u = m.roster[side*Mission::squad+unsigned(std::countr_zero(team))];
		u.order = {exit.entry};
		u.order.structure = exit.wall;
	}
	nextSquads = 0;
}
