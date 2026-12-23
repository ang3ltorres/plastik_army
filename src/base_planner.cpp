#include "commander_plan.hpp"

#include <algorithm>
#include <cmath>

using simplegl::Vec3;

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

static bool Develop(Mission& m, unsigned side, const ArmyReport& report, const Strategy& plan, int age, int spare)
{
	const auto skill = m.difficulty;
	if (!report.Has(Structure::Barracks)) return Place(m,side,Structure::Barracks,-18,14);
	// Every difficulty can answer a shortage. Stock the road to the
	// ramp preemptively once the first wave is ready to march.
	const bool mobilized = report.fighters>=4 && age>=plan.advance && spare>=95;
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

static Rank ChooseRecruit(const Commander& bot, const ArmyReport& report, bool advanced, bool attacking)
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

static void TrainForces(Mission& m, Commander& bot, unsigned side, const Strategy& plan, ArmyReport& report, int age, int reserve)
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

void ProduceArmy(Mission& m, Commander& bot, unsigned side, const Strategy& plan, ArmyReport& report, int age)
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
			const bool built = Develop(m,side,report,plan,age,spare);
			const int delay = spare>=220 ? plan.reaction : plan.construction;
			bot.nextBuild = m.ticks+60*(built ? delay : std::max(plan.reaction,5));
		}
	}

	TrainForces(m,bot,side,plan,report,age,reserve);
}
