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

static bool FacingTowers(const Mission& m, const Commander& bot, int age)
{
	const int enemy = bot.rally.enemy;
	if (enemy<0 || bot.rally.failures<2 || m.armies[unsigned(enemy)].eliminated) return false;
	if (age<(m.difficulty==Difficulty::VeryEasy ? 420 : 210)) return false;
	const auto home = m.map.Home(unsigned(enemy));
	return std::ranges::any_of(m.buildings,[&](const Building& b) {
		const auto delta = b.point-home;
		return b.side==enemy && b.type==Structure::Tower && b.Ready() && dot(delta,delta)<75*75;
	});
}

void TrainForces(Mission& m, Commander& bot, unsigned side, const Strategy& plan, ArmyReport& report, int age, int reserve)
{
	auto& force = m.armies[side];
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
		force.HasBarracks() && FacingTowers(m,bot,age))
	{
		const Recruitment mortar{.rank=Rank::Mortar};
		const auto counter = report.upgrades ? mortar : Recruitment{.upgrade=true};
		for (auto& site : force.sites)
			if (site.queue.empty() && site.Offers(counter) && train(site,counter)) break;
		if (bot.rally.Active(m.ticks) && !report.roles[unsigned(Rank::Mortar)])
			reserve += report.upgrades ? mortar.Cost() : counter.Cost();
	}
	const bool needMedic = report.wounded>=2 ||
		(!rebuilding && m.difficulty>=Difficulty::Normal && report.guns && report.fighters>=7 && age>=120);
	if (needMedic && !report.medics && spare()>=120)
		for (auto& site : force.sites)
			if (site.built && site.type==Facility::Garage && site.queue.empty() && train(site,{VehicleKind::Medic})) break;

	// Keep a line producing basic troops while the first upgrade is underway.
	// Additional specialist lines are worthwhile only with sustained income.
	const bool canUpgrade = !rebuilding || std::ranges::count_if(force.sites,[](const ProductionSite& site) {
		return site.built && site.type==Facility::Barracks && !site.Upgrading();
	})>1;
	if (canUpgrade && m.difficulty>=Difficulty::Easy && age>=(m.difficulty==Difficulty::Easy ? 155 : 68) &&
		report.fighters>=4 && spare()>=(report.upgrades ? 475 : 125))
		for (auto& site : force.sites)
			if (site.type==Facility::Barracks && site.built && !site.upgraded && site.queue.empty() &&
				train(site,{.upgrade=true})) break;

	// With an established supply line and a field army, release the
	// extra buffer for the first Super Garage.
	const bool secure = !report.invaders && report.trucks>=2 && report.upgrades &&
		report.guns>=2 && report.fighters>=9 && age>=155;
	const int garageBudget = report.superGarages ? 800 : secure ? 125 : 255;
	if (!rebuilding && m.difficulty>=Difficulty::Easy && age>=100 && report.fighters>=7 && report.guns && spare()>=garageBudget)
		for (auto& site : force.sites)
			if (site.type==Facility::Garage && site.built && !site.upgraded && site.queue.empty() &&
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
			else if (!report.halftracks && (report.flanks[0].air || report.flanks[1].air || cycle%4==2))
				kind = VehicleKind::Halftrack;
			else if (site.upgraded && !report.robots && (attacking || bot.raid.units || report.invaders>=3) && report.guns>=1)
				kind = VehicleKind::Dumdum;
			else kind = (report.guns && cycle%3==0) || spare()<fleet[unsigned(VehicleKind::Tank)].price ?
				VehicleKind::Jeep : VehicleKind::Tank;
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
