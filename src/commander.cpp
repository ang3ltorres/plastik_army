#include "mission.hpp"

#include <algorithm>
#include <cmath>

using simplegl::Vec3;

// Difficulty changes planning cadence and priorities. Every commander uses
// the same queues, build rules, weapons and finite stock as a human player.
struct Strategy
{
	int reaction, firstOrder, construction, infantry, armor, advance;
	int trucks, formation, garrison, reserve, claimDelay;
};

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

// Snapshot once per decision. Counts include queued units so several factories
// cannot independently order the same last truck or construction crew.
struct Report
{
	int trucks{}, dozers{}, medics{}, guns{}, fighters{}, air{}, heavy{}, empty{}, wounded{};
	int invaders{}, threat = -1, nearHill{}, upgrades{}, enemyAir{}, escort{};
	bool claiming{}, enemyJeep{};
	std::array<int,unsigned(Structure::HQ)+1> bases{};
	std::array<int,std::size(infantry)> roles{};

	void Count(VehicleKind kind)
	{
		if (kind==VehicleKind::Truck) ++trucks;
		else if (kind==VehicleKind::Bulldozer) ++dozers;
		else if (kind==VehicleKind::Medic) ++medics;
		else
		{
			++fighters;
			++guns;
			if (kind==VehicleKind::Huey || kind==VehicleKind::Plane) ++air;
		}
	}

	void Count(Recruitment card)
	{
		if (card.upgrade) ++upgrades;
		else if (card.vehicle) Count(*card.vehicle);
		else
		{
			++fighters;
			++roles[unsigned(card.rank)];
			if (card.rank==Rank::Bazooka || card.rank==Rank::Mortar) ++heavy;
		}
	}

	Report(const Mission& m, unsigned side)
	{
		const auto home = Map::Home(side);
		float nearest = 60;
		for (const auto& b : m.buildings)
			if (b.Ready() && unsigned(b.side)==side) ++bases[unsigned(b.type)];
		// An unfinished site is already paid for. A second dozer can open
		// another line without ordering a duplicate replacement.
		for (const auto& [id,job] : m.projects)
			if (job.side==side) bases[unsigned(job.type)] += int(job.sections);
		for (unsigned i=0;i<m.roster.size();++i)
		{
			const auto& u = m.roster[i];
			if (!u.Alive() || u.Passenger()) continue;
			const auto at = u.Position();
			if (i/Mission::squad!=side)
			{
				if (u.tank && !u.tank->Armed()) continue;
				const float range = Distance(at,home);
				if (u.tank && u.tank->Airborne() && range<125) ++enemyAir;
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

	int Planned(Structure type) const { return bases[unsigned(type)]; }
	bool Has(Structure type) const { return Planned(type)>0; }
};

// Reserve an exit for every production line, including foundations whose
// collision boxes have not been placed yet. Truck clearance on the track
// grid is larger than the set of cells the building actually occupies.
static bool BlocksExit(const Building& site, const Building& obstacle)
{
	const auto front = Front(site.facing), right = Front(site.facing+1);
	const bool onFoot = site.type==Structure::Barracks;
	const float clearance = obstacle.Radius()+(onFoot ? 1.f : 5.f);
	const auto blocked = [&](Vec3 pad) {
		const auto d = obstacle.point-pad;
		return std::max(std::abs(d.x),std::abs(d.z))<clearance;
	};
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
	const auto right = Front(Facing(unsigned(candidate.side),1));
	const float lateral = dot(candidate.point,right);
	if (std::abs(lateral+2)<candidate.Radius()+9) return false;
	const auto blocked = [&](const Building& other) {
		return BlocksExit(other,candidate) || BlocksExit(candidate,other);
	};
	for (const auto& b : m.buildings)
		if (b.side==candidate.side && b.Ready() && blocked(b)) return false;
	for (const auto& [id,job] : m.projects)
	{
		if (int(job.side)!=candidate.side) continue;
		for (unsigned i=0;i<job.sections;++i)
			if (blocked({job.Section(i),candidate.side,job.type,Facing(job.side,job.turns)})) return false;
	}
	return true;
}

// Search outward from an intended function of the base. Production faces
// the battlefield, defenses cover the mouth of the road, and logistics stay
// behind it. Rotate this layout into each of the four different home frames.
static bool Place(Mission& m, unsigned side, Structure type, float lateral, float advance)
{
	auto& force = m.armies[side];
	if (force.plastik<Cost(type)) return false;
	const auto facing = Facing(side,0);
	const auto f = Front(facing), r = Front(facing+1);
	const auto target = Snap(Map::Home(side)+f*advance+r*lateral,type);
	for (int radius=0;radius<=8;++radius)
		for (int x=-radius;x<=radius;++x)
			for (int z=-radius;z<=radius;++z)
			{
				if (std::max(std::abs(x),std::abs(z))!=radius) continue;
				const auto p = target+r*float(4*x)+f*float(4*z);
				if (!LeavesRoadsOpen(m,{p,int(side),type,facing})) continue;
				if (m.Build(int(side),p,type)) return true;
			}
	return false;
}

static bool Develop(Mission& m, unsigned side, const Report& report, int age, int spare)
{
	const auto skill = m.difficulty;
	if (!report.Has(Structure::Barracks)) return Place(m,side,Structure::Barracks,-18,14);
	// Every difficulty can answer a shortage. Stock the road to the
	// ramp preemptively once the first wave is ready to march.
	const bool mobilized = report.fighters>=4 && age>=plans[unsigned(skill)].advance && spare>=95;
	if (mobilized && !report.Has(Structure::AmmoTent))
		if (Place(m,side,Structure::AmmoTent,-12,32)) return true;
	// Extra factories pay for themselves only when we can feed their
	// queues as well. Leave room for trucks on both sides of the depot.
	const int barracks = report.Planned(Structure::Barracks);
	const int garages = report.Planned(Structure::Garage);
	if (barracks==1 && spare>=(skill<Difficulty::Normal ? 330 : 180) && age>=35)
		if (Place(m,side,Structure::Barracks,14,18)) return true;
	if (!garages && spare>=95 && age>(skill==Difficulty::VeryEasy ? 145 : 38))
		if (Place(m,side,Structure::Garage,34,-4)) return true;
	if (garages==1 && skill>=Difficulty::Easy && spare>=360 && age>=64)
		if (Place(m,side,Structure::Garage,-46,-6)) return true;
	if (barracks==2 && skill>=Difficulty::Normal && spare>=480 && age>=80)
		if (Place(m,side,Structure::Barracks,-34,14)) return true;
	if (!report.Has(Structure::Tower) && spare>=75 && (age>80 || report.invaders))
		if (Place(m,side,Structure::Tower,24,26)) return true;
	if (skill<Difficulty::Normal && spare<300) return false;
	// A second unloading point near the ramp cuts the salvage round trip.
	if (report.Planned(Structure::Depot)<2 && report.trucks>=2 && age>=185 && spare>=180)
		if (Place(m,side,Structure::Depot,18,40)) return true;
	if (!report.Has(Structure::Turret) && report.enemyAir && spare>=85)
		if (Place(m,side,Structure::Turret,-14,26)) return true;
	if (!report.Has(Structure::Airfield) && spare>=115 && age>105)
		if (Place(m,side,Structure::Airfield,52,-6)) return true;
	if (skill>=Difficulty::Normal && report.Planned(Structure::Airfield)==1 && spare>=580 && age>=140)
		if (Place(m,side,Structure::Airfield,-64,-6)) return true;
	if (!report.Has(Structure::Clinic) && spare>=100 && age>140)
		if (Place(m,side,Structure::Clinic,28,16)) return true;
	if (!report.Has(Structure::Wall) && age>165 && age<235 && spare>=90)
	{
		const unsigned facing = Facing(side,0);
		const auto corner = Map::Home(side)+Front(facing)*28-Front(facing+1)*18;
		if (m.Build(int(side),corner,Structure::Wall,false,{},0,3)) return true;
	}
	if (skill>=Difficulty::Hard && !report.Has(Structure::Pillbox) && age>165 && spare>=100)
		return Place(m,side,Structure::Pillbox,-26,24);
	return false;
}

static Rank ChooseRecruit(const Commander& bot, const Report& report, bool advanced, bool attacking)
{
	if (!advanced) return bot.infantryOrders%3==1 ? Rank::Grenadier : Rank::Grunt;
	if (report.heavy==0) return Rank::Bazooka;
	if (attacking && !report.roles[unsigned(Rank::Mortar)]) return Rank::Mortar;
	if (!report.roles[unsigned(Rank::Gunner)]) return Rank::Gunner;
	if (!report.roles[unsigned(Rank::Sniper)]) return Rank::Sniper;
	constexpr Rank rotation[]{Rank::Grunt,Rank::Bazooka,Rank::Gunner,Rank::Grunt,Rank::Mortar,Rank::Grenadier,Rank::Sniper};
	return rotation[(bot.infantryOrders+bot.doctrine)%std::size(rotation)];
}

// Keep one paid order per factory. With a surplus we can also cover the
// last few seconds before the next planning tick, without locking the whole
// treasury into long queues that cannot defend a damaged base.
static bool Available(const ProductionSite& site, const Strategy& plan, int spare)
{
	return site.built && (site.queue.empty() || (spare>=300 && site.queue.size()==1 &&
		!site.Upgrading() && site.production<=float(plan.reaction)));
}

static void TrainForces(Mission& m, Commander& bot, unsigned side, const Strategy& plan, Report& report, int age, int reserve)
{
	auto& force = m.armies[side];
	const bool attacking = m.Open() && m.King()!=int(side);
	const auto spare = [&] { return force.plastik-reserve; };
	// Count accepted orders immediately. Another factory on this same tick
	// must see the new balance, composition and reserved population slot.
	const auto train = [&](ProductionSite& site, Recruitment card) {
		if (card.Cost()>spare() || !m.Train(side,site,card)) return false;
		report.Count(card);
		return true;
	};
	const bool needMedic = report.wounded>=2 ||
		(m.difficulty>=Difficulty::Normal && report.guns && report.fighters>=7 && age>=120);
	if (needMedic && !report.medics && spare()>=120)
		for (auto& site : force.sites)
			if (site.built && site.type==Facility::Garage && site.queue.empty() && train(site,{VehicleKind::Medic})) break;

	// Keep a line producing basic troops while the first upgrade is underway.
	// Additional specialist lines are worthwhile only with sustained income.
	if (m.difficulty>=Difficulty::Easy && age>=(m.difficulty==Difficulty::Easy ? 155 : 68) &&
		report.fighters>=4 && spare()>=(report.upgrades ? 650 : 125))
		for (auto& site : force.sites)
			if (site.type==Facility::Barracks && site.built && !site.upgraded && site.queue.empty() &&
				train(site,{.upgrade=true})) break;

	// At low income follow the difficulty's ordinary recruitment rhythm.
	// When flush, run all idle production lines and grow past the usual
	// standing force. The same 64 slots and actual training times still apply.
	const auto mobilize = [&] { return report.fighters<plan.formation || spare()>=160; };
	const bool armor = m.ticks>=bot.nextVehicle;
	for (auto& site : force.sites)
	{
		if (!mobilize() || !force.HasSlot() || report.guns>=1+report.fighters/3) break;
		if (site.type!=Facility::Garage && site.type!=Facility::Airfield) continue;
		if ((!armor && spare()<220) || !Available(site,plan,spare())) continue;
		const auto cycle = bot.vehicleOrders+bot.doctrine;
		VehicleKind kind;
		if (site.type==Facility::Airfield)
		{
			if (report.air>report.guns/2) continue;
			kind = cycle%2 ? VehicleKind::Huey : VehicleKind::Plane;
		}
		else kind = (report.heavy+report.guns && cycle%3==0) || spare()<fleet[unsigned(VehicleKind::Tank)].price ?
			VehicleKind::Jeep : VehicleKind::Tank;
		if (train(site,{kind}))
		{
			++bot.vehicleOrders;
			bot.nextVehicle = m.ticks+plan.armor*60;
		}
	}
	const bool recruit = m.ticks>=bot.nextRecruit;
	for (auto& site : force.sites)
	{
		if (!mobilize() || !force.HasSlot() || (!recruit && spare()<150)) break;
		if (site.type!=Facility::Barracks || !Available(site,plan,spare())) continue;
		auto rank = ChooseRecruit(bot,report,site.upgraded,attacking);
		if (!report.roles[unsigned(Rank::Sweeper)] && report.fighters>=4 &&
			(force.mineAlert>m.ticks || (report.enemyJeep && m.difficulty>=Difficulty::Hard)))
			rank = Rank::Sweeper;
		if (Spec(rank).price>spare()) rank = Rank::Grunt;
		if (train(site,{.rank=rank}))
		{
			++bot.infantryOrders;
			bot.nextRecruit = m.ticks+plan.infantry*60;
		}
	}
}

static void ProduceArmy(Mission& m, Commander& bot, unsigned side, const Strategy& plan, Report& report, int age)
{
	auto& force = m.armies[side];
	auto& hq = force.Site(Facility::HQ);
	const int id = int(side);
	if (!hq.built) return;
	const bool attack = m.Open() && m.King()!=id;
	const bool claim = attack && m.hill<0;
	const int claimCost = Cost(Structure::HQ);
	constexpr int replacement = fleet[unsigned(VehicleKind::Truck)].price;
	constexpr int dozer = fleet[unsigned(VehicleKind::Bulldozer)].price;
	// Restore unloading before spending the remaining plastik on expansion.
	// A paid foundation can be resumed even when the treasury is empty.
	if (!force.depotsBuilt && report.trucks)
	{
		if (!report.dozers)
		{
			if (hq.queue.empty() && force.HasSlot()) m.Purchase(id,VehicleKind::Bulldozer,hq.rally);
			return;
		}
		const auto crew = m.Builders(side,{});
		if (!crew) return;
		for (const auto& [project,job] : m.projects)
			if (job.side==side && job.type==Structure::Depot)
			{
				m.Assign(side,project,crew);
				return;
			}
		Place(m,side,Structure::Depot,-16,-8);
		return;
	}
	// Economic recovery comes first. A truck is the only source of income.
	if (hq.queue.empty() && force.HasSlot())
	{
		if (!report.trucks)
		{
			// A defenseless HQ under attack is a bad place to spend the
			// last truck. Let the garrison clear its exit before deploying.
			if (!report.invaders || report.fighters>=report.invaders || force.plastik>=2*replacement)
				m.Purchase(id,VehicleKind::Truck,hq.rally);
			return;
		}
		if (!report.dozers)
		{
			if (force.plastik>=dozer+replacement) m.Purchase(id,VehicleKind::Bulldozer,hq.rally);
			return;
		}
		if (report.trucks<plan.trucks && (age<540 || report.trucks==1) && !report.escort && force.plastik>125)
			m.Purchase(id,VehicleKind::Truck,hq.rally);
		else if (report.dozers==1 && age>=35 && (force.plastik>=360 ||
			(m.difficulty>=Difficulty::Normal && age>=175 && force.plastik>=240)))
			m.Purchase(id,VehicleKind::Bulldozer,hq.rally);
	}
	// Retain enough to replace lost collectors and make a fresh attempt
	// on the summit. Extra savings are useful only while deliveries continue.
	const bool lowSupply = report.trucks==1 && age>360 && report.fighters<5;
	const int fallback = lowSupply ? replacement : std::max(replacement,plan.reserve);
	const bool staging = !m.Open() && age>=Mission::openTime-32;
	const int reserve = (staging || claim) && !report.claiming ? claimCost+replacement : fallback;
	// Stage a construction crew just below the ramp. On the higher settings
	// wait for an escort before sending another dozer into an occupied ring.
	if (auto* builder=m.Builder(side))
	{
		// A replacement crew should finish paid foundations after a casualty.
		bool resumed = false;
		for (const auto& [project,job] : m.projects)
		{
			if (job.side!=side || std::ranges::any_of(m.roster,[&](const auto& u){ return u.work==project; })) continue;
			if (m.Assign(side,project,m.Builders(side,{}))) { resumed = true; break; }
		}
		if (resumed) bot.nextSquads = 0;
		else if (claim && !report.claiming && age>=Mission::openTime+plan.claimDelay && force.plastik>=claimCost+replacement &&
			(m.difficulty<Difficulty::Hard || report.nearHill || age<Mission::openTime+15 || report.fighters<=2))
		{
			if (m.Build(id,Yard::summit,Structure::HQ)) bot.nextSquads = 0;
		}
		// All difficulties react to casualties before discretionary expansion.
		// One clinic can treat the entire squad. Keep a replacement truck fund.
		else if (report.wounded && !report.Has(Structure::Clinic) &&
			m.ticks>=bot.nextBuild && force.plastik>=replacement+Cost(Structure::Clinic))
		{
			const bool built = Place(m,side,Structure::Clinic,28,16);
			bot.nextBuild = m.ticks+60*(built ? plan.construction : std::max(plan.reaction,5));
		}
		else if (report.empty && !report.Has(Structure::AmmoTent) &&
			m.ticks>=bot.nextBuild && force.plastik>=replacement+Cost(Structure::AmmoTent))
		{
			const bool built = Place(m,side,Structure::AmmoTent,-12,32);
			bot.nextBuild = m.ticks+60*(built ? plan.construction : std::max(plan.reaction,5));
		}
		else if (staging && m.difficulty>=Difficulty::Normal)
		{
			const auto post = m.Ground(Front(Facing(side,0))*-78+Front(Facing(side,1))*6,true);
			if (builder->order.goal!=post) builder->order = {post};
		}
		else if (m.ticks>=bot.nextBuild && force.plastik>=reserve+60 && (!claim || report.fighters>5 || !report.Has(Structure::Barracks)))
		{
			const int spare = force.plastik-reserve;
			const bool built = Develop(m,side,report,age,spare);
			const int delay = spare>=220 ? plan.reaction : plan.construction;
			bot.nextBuild = m.ticks+60*(built ? delay : std::max(plan.reaction,5));
		}
	}

	TrainForces(m,bot,side,plan,report,age,reserve);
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
static void DirectArmy(Mission& m, Commander& bot, unsigned side, const Strategy& plan, const Report& report, int age)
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
	Report report(m,side);
	ProduceArmy(m,*this,side,plan,report,age);
	SendRepairCrews(m,side);
	if (m.ticks>=nextSquads || report.invaders) DirectArmy(m,*this,side,plan,report,age);
}
