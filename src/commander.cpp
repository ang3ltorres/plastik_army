#include "commander_plan.hpp"

#include <algorithm>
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

unsigned Commander::OpeningTarget(const Mission& m, unsigned side) const
{
	// Raid a neighbouring start, even when the opposing colors move.
	constexpr unsigned clockwise[]{3,2,0,1};
	return clockwise[m.map.starts[side]]^((doctrine+side)&1);
}

ArmyReport::ArmyReport(const Mission& m, unsigned side)
{
	const auto home = m.map.Home(side);
	const auto right = Front(m.map.Facing(side,1));
	const auto sector = [&](Vec3 at) -> Flank& { return flanks[unsigned(dot(at-home,right)>0)]; };
	const auto record = [&](Structure type, Vec3 at, int count) {
		bases[unsigned(type)] += count;
		if (GroundDistance(at,home)>75)
		{
			remote[unsigned(type)] += count;
			return;
		}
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
		if (i/Mission::teamSize!=side)
		{
			if (!m.vision[side].Visible(at)) continue;
			if (u.tank ? !u.tank->Combat() : Spec(u.Actor().rank).weapon==Weapon::None) continue;
			const float range = GroundDistance(at,home);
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
			if (u.tank->Collector())
			{
				const auto& haul = u.tank->haul;
				// Getting hit on the road says nothing about the deposit.
				// Send a squad only for a contested pickup the truck can visit.
				if (haul.escort && !haul.Avoids(haul.escort,m.ticks)) escort = haul.escort;
				if (haul.automatic && !u.pilot) collector = int(i);
			}
			if (!u.tank->Combat()) continue;
		}
		else Count({.rank=u.Actor().rank});
		if (u.pilot || u.ServiceGoal() || u.order.clearing || u.soldier->facility>=0 || u.OutOfAmmo() ||
			(!u.tank && Spec(u.Actor().rank).weapon==Weapon::None)) continue;
		if (GroundDistance(at,home)<60) ++defenders;
		const auto bit = UnitMask::One(i%Mission::teamSize);
		if (m.commanders[side].contact.units & bit) continue;
		ready |= bit;
		if (!u.tank && u.Actor().rank==Rank::Mortar) mortars |= bit;
	}
	const auto& sites = m.armies[side].sites;
	for (std::size_t i=0;i<sites.size();++i)
	{
		const auto& site = sites[i];
		if (site.built && site.type==Facility::Barracks && GroundDistance(site.point,home)>75) forwardBarracks = i;
		if (site.built && site.type!=Facility::HQ && site.Upgraded()) Count({.upgrade=true,.upgradeSite=site.type});
		for (const auto& item : site.queue) Count(item);
	}
}

// Send idle crews beyond the local repair radius. Keep one crew per call
// for help, with HQ survival and the last unloading point taking priority.
static void SendRepairCrews(Mission& m, unsigned side)
{
	if (!m.armies[side].builders) return;
	auto units = std::span(m.roster).subspan(side*Mission::teamSize,Mission::teamSize);
	for (auto& u : units)
	{
		if (!u.Alive() || !u.tank || !u.tank->Builder() || !u.autoRepair || u.work || u.pilot ||
			u.clinicGoal || u.soldier->facility>=0 || u.order.repair>=0 || u.order.Yielding() ||
			u.order.patrol || u.order.hold || GroundDistance(u.Position(),u.order.goal)>1.1f) continue;
		std::vector<std::pair<float,int>> calls;
		for (unsigned i=0;i<m.buildings.size();++i)
		{
			const auto& b = m.buildings[i];
			if (unsigned(b.side)!=side || !b.Ready() || b.health==b.MaxHealth() || b.RepairCost()>m.RepairBudget(b)) continue;
			if (std::ranges::any_of(units,[&](const auto& other){ return other.order.repair==int(i); })) continue;
			const float priority = b.type==Structure::HQ ? 2000.f :
				b.type==Structure::Depot && m.armies[side].depotsBuilt==1 ? 1000.f : 0.f;
			const float damage = 100.f*(1.f-float(b.health)/float(b.MaxHealth()));
			calls.emplace_back(GroundDistance(b.point,u.Position())-priority-damage,int(i));
		}
		std::ranges::sort(calls);
		for (const auto& [score,index] : calls)
			if (m.SendToRepair(u,index)) break;
	}
}

// Keep a short guard after contact and remember the exposed approach
// long enough for the first builder or the next delivery to come home.
void Commander::UnderAttack(int ticks, unsigned flank, bool aircraft)
{
	if (!watch.Holding(ticks)) nextBuild = nextSquads = nextRecruit = 0;
	watch = {ticks+12*60,ticks+60*60,flank,aircraft};
}

// Keep the operator with the HQ. A strike needs live sight when ordered
// even when an older raid still remembers the enemy's base.
static void RequestSupport(Mission& m, unsigned side, const ArmyReport& report)
{
	auto& force = m.armies[side];
	const bool supplied = force.depotsBuilt && report.trucks;
	const int reserve = m.commanders[side].supplyReserve;
	if (!report.roles[unsigned(Rank::Radio)])
	{
		if (force.HQLevel()==3 && force.Headquarters().queue.empty() && report.fighters>=7 &&
			supplied && report.dozers && force.plastik>=900 && force.plastik-reserve>=Spec(Rank::Radio).price &&
			force.energy>=200 && !report.invaders)
			m.Recruit(int(side),Rank::Radio);
		return;
	}
	for (int i=int(side)*Mission::teamSize;i<int(side+1)*Mission::teamSize;++i)
	{
		if (!m.Operator(i) || m.roster[unsigned(i)].pilot) continue;
		const auto* call = force.PendingCall(i);
		if (!call)
		{
			if (!supplied) continue;
			const auto afford = [&](RadioPower power) {
				const auto& spec = Spec(power);
				return force.plastik-reserve>=spec.plastik && force.energy>=spec.energy;
			};
			const bool drop = force.FreeSlots()>=5 && force.plastik>=700 && afford(RadioPower::Paratroopers) &&
				(report.invaders || report.fighters<9 || force.energy<400);
			if (drop) m.PrepareCall(i,RadioPower::Paratroopers);
			else if (force.plastik>=450 && afford(RadioPower::BombingRun))
				m.PrepareCall(i,RadioPower::BombingRun);
			else if (force.plastik>=300 && afford(RadioPower::Magnifier)) m.PrepareCall(i,RadioPower::Magnifier);
			continue;
		}
		if (call->ready>m.ticks) continue;
		const bool drop = call->power==RadioPower::Paratroopers;
		const auto home = m.map.Home(side);
		int best = 0;
		Vec3 target{};
		for (const auto& b : m.buildings)
		{
			if (!m.Spotted(side,b) || b.type==Structure::Wall || b.type==Structure::Door) continue;
			const int value = b.type==Structure::HQ ? 10 : Defense(b.type) ? 8 : b.Production() ? 6 : 4;
			if (value>best) { best = value; target = b.point; }
		}
		for (const auto& u : m.roster)
		{
			if (!m.Spotted(side,u) || (u.tank && u.tank->Airborne())) continue;
			const bool invading = GroundDistance(home,u.Position())<55;
			const int value = (invading ? 9 : 1)+(u.tank ? 3 : 0);
			if (value>best) { best = value; target = u.Position(); }
		}
		if (!best) continue;
		if (drop)
		{
			// Land on our side of the fight, outside the target footprint.
			const auto direction = home-target;
			const auto at = target+direction*(14/std::max(15.f,GroundDistance(home,target)));
			if (m.vision[side].Visible(at)) target = at;
		}
		else if (best<4 && m.ticks-call->ready<30*60) continue;
		m.LaunchCall(i,call->power,target);
	}
}

void Commander::Update(Mission& m, unsigned side)
{
	const auto& plan = plans[unsigned(m.difficulty)];
	const int age = m.ticks/60;
	nextThink = m.ticks+plan.reaction*60;
	if (age<plan.firstOrder) return;
	ArmyReport report(m,side);
	if (report.invaders>=2 && 2*report.invaders>=report.defenders)
	{
		const auto& a = report.flanks[0];
		const auto& b = report.flanks[1];
		const bool air = (a.air+b.air)*2>a.danger+b.danger;
		UnderAttack(m.ticks,unsigned(air ? b.air>a.air : b.danger>a.danger),air);
	}
	ExitPlan exit;
	if (!RestoreExit(m,side,report,exit)) ProduceArmy(m,*this,side,plan,report,age);
	RequestSupport(m,side,report);
	SendRepairCrews(m,side);
	CommandSquads(m,*this,side,plan,report,exit,age);
}
