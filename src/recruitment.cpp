#include "commander_plan.hpp"

#include <algorithm>

static Rank ChooseRecruit(const Commander& bot, const ArmyReport& report, bool advanced, bool attacking)
{
	if (!advanced) return bot.infantryOrders%3==1 ? Rank::Grenadier : Rank::Grunt;
	if (report.heavy==0 || (attacking && report.heavy*5<report.fighters)) return Rank::Bazooka;
	if (attacking && !report.roles[unsigned(Rank::Mortar)]) return Rank::Mortar;
	if (!report.roles[unsigned(Rank::Scorch)] && report.fighters>=6 && (report.invaders || bot.raid.units || attacking))
		return Rank::Scorch;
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

static bool FacingTowers(const Mission& m, const Commander& bot, unsigned side, int age)
{
	const int enemy = bot.rally.start;
	if (enemy<0 || bot.rally.failures<2 || m.vision[side].bases[unsigned(enemy)].Vacant()) return false;
	if (age<(m.Skill(side)==Difficulty::VeryEasy ? 420 : 210)) return false;
	return m.vision[side].bases[unsigned(enemy)].tower>=0;
}

// Place support between urgent construction and ordinary recruitment.
// Save across several deliveries while the base is safe. After 20 s
// without a PLASTIK delivery, only count a load already on its way
// home. Energy-only traffic must never hold back recruitment.
static int ReserveSupport(Mission& m, unsigned side, const ArmyReport& report, int reserve)
{
	auto& force = m.armies[side];
	if (force.HQLevel()<3 || !force.depotsBuilt || !report.trucks || !force.calls.empty()) return 0;
	const auto drop = RadioPower::Paratroopers;
	if (force.energy<Spec(drop).energy) return 0;
	const int available = force.plastik-reserve;
	const bool steady = !report.invaders && report.fighters>=7 && force.lastPlastikDelivery &&
		m.ticks-force.lastPlastikDelivery<20*60;
	const int incoming = steady ? 2*Tank::capacity : std::min(report.incomingPlastik,Tank::capacity);
	if (!report.roles[unsigned(Rank::Radio)])
	{
		if (report.invaders || !report.dozers || report.fighters<7 || !force.Headquarters().queue.empty() ||
			!force.HasSlot()) return 0;
		const int price = Spec(Rank::Radio).price;
		// Even on a multi-depot route keep two truck replacements safe.
		const int budget = price+std::max(reserve,2*fleet[unsigned(VehicleKind::Truck)].price);
		if (force.plastik>=budget) m.Recruit(int(side),Rank::Radio);
		else if (force.plastik+incoming>=budget) return budget-reserve;
		return 0;
	}
	const int i = report.operatorId;
	if (i<0) return 0;
	// Airborne commanders with multiple trucks can wait one extra load
	// for a landing party instead of spending it on a cheaper strike.
	const bool airborne = !report.roles[unsigned(Rank::Paratrooper)] && m.commanders[side].doctrine%2;
	const bool reinforce = airborne || report.invaders || report.fighters<9 || force.energy<Spec(RadioPower::BombingRun).energy;
	const int budget = Spec(drop).plastik+std::max(reserve,fleet[unsigned(VehicleKind::Bulldozer)].price);
	const int saving = incoming+(steady && airborne && report.trucks>=2 ? Tank::capacity : 0);
	if (reinforce && force.FreeSlots()>=Spec(drop).count && force.plastik+saving>=budget)
	{
		if (force.plastik<budget) return budget-reserve;
		m.PrepareCall(i,drop);
	}
	else if (available>=Spec(RadioPower::BombingRun).plastik && force.plastik>=450 &&
		force.energy>=Spec(RadioPower::BombingRun).energy)
		m.PrepareCall(i,RadioPower::BombingRun);
	else if (available>=Spec(RadioPower::Magnifier).plastik && force.plastik>=300 &&
		force.energy>=Spec(RadioPower::Magnifier).energy)
		m.PrepareCall(i,RadioPower::Magnifier);
	return 0;
}

void TrainForces(Mission& m, Commander& bot, unsigned side, const Strategy& plan, ArmyReport& report, int age, int reserve)
{
	auto& force = m.armies[side];
	reserve += ReserveSupport(m,side,report,reserve);
	const bool attacking = age>=plan.advance && !report.invaders;
	const bool rebuilding = bot.rally.Active(m.ticks) && report.fighters<bot.rally.minimum+plan.garrison;
	const auto spare = [&] { return force.plastik-reserve; };
	// Count accepted orders immediately. Another factory on this same tick
	// must see the new balance, composition and reserved population slot.
	const auto train = [&](ProductionSite& site, Recruitment card) {
		if (card.Cost()>spare() || !m.Train(side,site,card)) return false;
		report.Count(card);
		return true;
	};
	// Two failed pushes against towers justify saving for a mortar. Even
	// the slowest commander can buy the real technology after seven minutes.
	// Release any waiting funds when the rally expires or HQ is threatened.
	if (attacking && report.fighters>=5 && !report.roles[unsigned(Rank::Mortar)] &&
		force.HasBarracks() && FacingTowers(m,bot,side,age))
	{
		const Recruitment mortar{.rank=Rank::Mortar};
		const auto counter = report.upgrades ? mortar : Recruitment{.upgrade=true};
		for (auto& site : force.sites)
			if (site.queue.empty() && site.Offers(counter) && train(site,counter)) break;
		if (bot.rally.Active(m.ticks) && !report.roles[unsigned(Rank::Mortar)])
			reserve += report.upgrades ? mortar.Cost() : counter.Cost();
	}
	const bool needMedic = report.wounded>=2 ||
		(!rebuilding && m.Skill(side)>=Difficulty::Normal && report.guns && report.fighters>=7 && age>=120);
	if (needMedic && !report.medics && spare()>=120)
		for (auto& site : force.sites)
			if (site.built && site.type==Facility::Garage && site.queue.empty() && train(site,{VehicleKind::Medic})) break;

	// Keep a line producing basic troops while the first upgrade is underway.
	// Additional specialist lines are worthwhile only with sustained income.
	const bool canUpgrade = !rebuilding || std::ranges::count_if(force.sites,[](const ProductionSite& site) {
		return site.built && site.type==Facility::Barracks && !site.Upgrading();
	})>1;
	const int upgradeCost = Recruitment{.upgrade=true}.Cost();
	if (force.HQLevel()>=2 && canUpgrade && report.upgrades && report.fighters>=4 && spare()>=upgradeCost+500)
		for (auto& site : force.sites)
			if (site.type==Facility::Barracks && site.built && !site.Upgraded() && site.queue.empty() &&
				train(site,{.upgrade=true})) break;

	// Only duplicate specialist lines with a substantial surplus. The
	// first one has its own reservation in the base planner.
	if (report.superGarages && !rebuilding && report.fighters>=7 && spare()>=upgradeCost+600)
		for (auto& site : force.sites)
			if (site.type==Facility::Garage && site.built && !site.Upgraded() && site.queue.empty() &&
				train(site,{.upgrade=true,.upgradeSite=Facility::Garage})) break;

	// At low income follow the difficulty's ordinary recruitment rhythm.
	// When flush, run all idle production lines and grow past the usual
	// standing force. The same roster limit and actual training times still apply.
	const auto mobilize = [&] { return report.fighters<plan.formation || spare()>=160; };
	// Give flight crews the first chance at an air order. Iterating the
	// site list just once lets the older garage spend every cooldown.
	const bool armor = m.ticks>=bot.nextVehicle;
	const bool fly = report.guns>0 && report.air*3<report.guns+1;
	const auto first = fly ? Facility::Airfield : Facility::Garage;
	const auto second = fly ? Facility::Garage : Facility::Airfield;
	for (const auto type : {first,second})
		for (auto& site : force.sites)
		{
			if (!mobilize() || !force.HasSlot() || report.guns>=1+report.fighters/3) break;
			if (site.type!=type || (!armor && spare()<220) || !Available(site,plan,spare())) continue;
			const auto cycle = bot.vehicleOrders+bot.doctrine;
			VehicleKind kind;
			if (type==Facility::Airfield)
			{
				if (report.air>report.guns/2) continue;
				kind = cycle%2 && force.SuperGarage() ? VehicleKind::Huey : VehicleKind::Plane;
			}
			else if (site.Upgraded() && !report.air && report.guns && force.energy>=fleet[unsigned(VehicleKind::Huey)].energy)
				kind = VehicleKind::Huey;
			else if (!report.halftracks && (report.flanks[0].air || report.flanks[1].air || cycle%4==2))
				kind = VehicleKind::Halftrack;
			else if (site.Upgraded() && !report.robots && (attacking || bot.raid.units || report.invaders>=3) && report.guns>=1)
				kind = VehicleKind::Dumdum;
			else kind = (report.guns && cycle%3==0) || spare()<fleet[unsigned(VehicleKind::Tank)].price ?
				VehicleKind::Jeep : VehicleKind::Tank;
			if (type==Facility::Garage && force.energy<fleet[unsigned(kind)].energy) kind = VehicleKind::Jeep;
			if (train(site,{kind}))
			{
				++bot.vehicleOrders;
				bot.nextVehicle = m.ticks+plan.armor*60;
			}
		}
	const bool recruit = rebuilding || m.ticks>=bot.nextRecruit;
	const auto fill = [&](ProductionSite& site) {
		if (!mobilize() || !force.HasSlot() || (!recruit && spare()<150)) return;
		if (!Available(site,plan,spare())) return;
		auto rank = ChooseRecruit(bot,report,site.Upgraded(),attacking);
		if (!report.roles[unsigned(Rank::Sweeper)] && report.fighters>=4 &&
			(force.mineAlert>m.ticks || (report.enemyJeep && m.Skill(side)>=Difficulty::Hard)))
			rank = Rank::Sweeper;
		if (Spec(rank).price>spare()) rank = Rank::Grunt;
		if (train(site,{.rank=rank}))
		{
			++bot.infantryOrders;
			bot.nextRecruit = m.ticks+plan.infantry*60;
		}
	};
	// Give a safe forward line first use of a small delivery. Fall back
	// to the established factories when the home garrison is thin.
	ProductionSite* field = nullptr;
	if (report.forwardBarracks && report.defenders>=plan.garrison && !report.invaders && !bot.watch.Holding(m.ticks))
	{
		field = &force.sites[*report.forwardBarracks];
		fill(*field);
	}
	for (auto& site : force.sites)
		if (site.type==Facility::Barracks && &site!=field) fill(site);
}
