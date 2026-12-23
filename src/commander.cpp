#include "commander_plan.hpp"

#include <algorithm>
#include <cmath>

using simplegl::Vec3;

static constexpr Strategy plans[]{
	{9,30,44,44,120,250, 1, 8,3, 25,65},
	{6,16,30,32, 96,200, 1,12,3, 45,34},
	{4, 4,16,21, 65,145, 2,18,3, 80,10},
	{2, 1, 9,15, 52,105, 3,23,4,100, 4},
	{1, 0, 5,11, 38, 78, 3,28,4,115, 0}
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
		if (Distance(at,Yard::summit)<48)
		{
			if (Defense(type)) ++hillGuns;
			return;
		}
		auto& flank = sector(at);
		if (type==Structure::Tower) ++flank.tower;
		if (type==Structure::Pillbox) ++flank.pillbox;
		if (type==Structure::Turret) ++flank.aa;
		if (type==Structure::Wall) flank.wall += count;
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
			if (u.tank && !u.tank->Armed()) continue;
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
			if (u.work && m.projects.at(u.work).type==Structure::HQ) claiming = true;
			if (!u.tank->Armed()) continue;
		}
		else Count({.rank=u.Actor().rank});
		if (Distance(at,Yard::summit)<48) ++nearHill;
	}
	for (const auto& site : m.armies[side].sites)
	{
		if (site.upgraded) ++upgrades;
		for (const auto& item : site.queue) Count(item);
	}
}

// Send idle crews beyond the local repair radius. Keep one crew per call
// for help, with HQ survival and the last unloading point taking priority.
static void SendRepairCrews(Mission& m, unsigned side)
{
	const int budget = m.RepairBudget(side);
	if (budget<0 || !m.armies[side].builders) return;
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
			if (unsigned(b.side)!=side || !b.Ready() || b.health==b.MaxHealth() || b.RepairCost()>budget) continue;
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
		const bool claiming = other.work && m.projects.at(other.work).type==Structure::HQ;
		if (other.tank && (other.tank->Airborne() || other.tank->Medic())) continue;
		const float importance = other.tank ? other.tank->Armed() ? 25.f : -20.f : 0.f;
		const int hp = other.tank ? other.tank->armor : other.Actor().health;
		const int full = other.tank ? other.tank->spec.armor : other.Actor().MaxHealth();
		const float loss = 1.f-float(hp)/float(full);
		const float travel = Distance(other.Position(),medic.Position());
		const float score = loss>0 ? 200.f+loss*150.f-travel :
			claiming ? 120.f : importance-Distance(other.order.goal,Yard::summit)-.2f*travel;
		if (score>best) { leader = int(i); best = score; }
	}
	if (leader>=0 && leader!=medic.order.escort) m.Escort(side,1ULL<<slot,leader);
}

// Use common approach cells for members of the same formation. The last
// few meters split into individual positions and leave a lane for trucks.
static void DirectArmy(Mission& m, Commander& bot, unsigned side, const Strategy& plan, const ArmyReport& report, int age)
{
	const auto facing = Facing(side,0);
	const auto f = Front(facing), r = Front(facing+1);
	const auto home = Map::Home(side);
	const bool holding = m.King()==int(side);
	const bool threatened = report.threat>=0;
	const auto escort = m.Stock(report.escort);
	const bool protect = !threatened && escort.amount && !holding && (!m.Open() || m.holdTicks<180*60);
	// Hold the next wave at the foot of the ramp after a wipe. Avoid
	// feeding fresh recruits to an entrenched enemy one soldier at a time.
	if (m.Open() && !holding && bot.regroupUntil==0 && report.nearHill==0 && report.fighters<5)
		bot.regroupUntil = m.ticks+38*60;
	const bool staging = !holding && m.King()>=0 && m.holdTicks<180*60 &&
		report.fighters<5 && m.ticks<bot.regroupUntil;
	if (holding || report.nearHill>0 || report.fighters>=5) bot.regroupUntil = 0;
	const int defend = threatened ? std::min(report.fighters,report.invaders*2+plan.garrison) :
		report.fighters>5 ? plan.garrison : report.fighters>2 ? 1 : 0;
	const unsigned neighbor = (side<2 ? 2u : 0u)+((side+bot.doctrine/2)%2);
	const bool raid = m.difficulty>=Difficulty::Hard && report.fighters>=9 && !holding &&
		!m.armies[neighbor].eliminated && age>plan.advance && age<Mission::openTime-35;
	int count = 0;
	for (unsigned slot=0;slot<Mission::squad;++slot)
	{
		auto& u = m.roster[side*Mission::squad+slot];
		if (!u.Alive() || u.pilot || u.Passenger() || u.ServiceGoal()) continue;
		if (u.tank && !u.tank->Armed())
		{
			if (u.tank->Medic()) SendMedic(m,side,slot);
			continue;
		}
		const bool vehicle = u.tank;
		if (vehicle && u.tank->kind==VehicleKind::Jeep && m.difficulty>=Difficulty::Normal &&
			m.ticks>=bot.nextTrap && m.armies[side].plastik>=plan.reserve+90)
		{
			const auto at = u.Position();
			const auto radius = Distance(at,Yard::summit);
			if (((radius<90 && radius>64) || (holding && radius>17 && radius<44)) && m.Plant(u))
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
			const auto destination = detected ? detected->point : f*(m.Open() ? -36.f : -78.f);
			u.order = {m.Ground(destination)};
			continue;
		}
		const auto lane = r*((count%2 ? -1.f : 1.f)*(4+4*float((count/2)%4)));
		const bool guard = count<defend && (slot!=0 || threatened || !m.Open());
		Vec3 anchor{};
		int building = -1, focus = -1;
		if (guard && threatened)
		{
			focus = report.threat;
			anchor = m.Position(focus);
		}
		else if (protect && count<std::clamp(report.fighters/4,1,3))
		{
			anchor = escort.point;
		}
		else if (guard || age<plan.advance)
			anchor = home+f*(24+float(count/5)*7);
		else if (raid && count>=defend && count<defend+3)
		{
			const auto& base = m.armies[neighbor].Site(Facility::HQ);
			anchor = base.point+Front(Facing(neighbor,0))*20;
			building = int(base.building);
		}
		else if (!m.Open() || staging)
			anchor = f*(-78.f-float((count/5)%3)*6);
		else
		{
			const bool ranged = !vehicle && (u.soldier->rank==Rank::Mortar || u.soldier->rank==Rank::Sniper);
			const float standoff = holding ? 22.f : ranged ? 38.f : vehicle ? 26.f : 16.f;
			anchor = f*(-standoff-float((count/5)%2)*5);
			if (!holding) building = m.hill;
		}
		auto target = anchor+lane;
		if (vehicle && u.tank->Airborne()) target = anchor+lane*1.5f;
		const auto goal = m.Ground(target,vehicle);
		const auto& grid = vehicle ? m.tracks : m.map.navigation;
		if (u.order.goal!=goal || u.order.structure!=building || u.order.focus!=focus)
		{
			u.order = {goal,u.Position(),focus};
			u.order.structure = building;
			u.order.approach = grid.Index(m.Ground(anchor,vehicle));
		}
		++count;
	}
	bot.nextSquads = m.ticks+60*(threatened ? plan.reaction : plan.reaction*2);
}

void Commander::Update(Mission& m, unsigned side)
{
	const auto& plan = plans[unsigned(m.difficulty)];
	const int age = m.ticks/60;
	nextThink = m.ticks+plan.reaction*60;
	if (age<plan.firstOrder) return;
	ArmyReport report(m,side);
	ProduceArmy(m,*this,side,plan,report,age);
	SendRepairCrews(m,side);
	if (m.ticks>=nextSquads || report.invaders) DirectArmy(m,*this,side,plan,report,age);
}
