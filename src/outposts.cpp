#include "commander_plan.hpp"
#include "logistics.hpp"

#include <algorithm>

using simplegl::Vec3;

// A depot already provides evidence of traffic and an anchor for construction.
// Re-evaluate it from the live world so a lost or exhausted site can be abandoned.
struct Outpost
{
	Vec3 depot{};
	Structure next{};
	unsigned facing{}, worker{};
	float score{};
	const Building* tower{};
};

static std::optional<Outpost> SurveyOutpost(Mission& m, const Building& depot,
	const ArmyReport& report, int spare)
{
	const auto side = unsigned(depot.side);
	const auto at = depot.point;
	const auto home = m.map.Home(side);
	if (GroundDistance(home,at)<76 || depot.delivered<Tank::capacity || depot.health*4<depot.MaxHealth()*3)
		return {};

	// Expand towards a surviving opponent. A safe mine behind our base
	// still deserves protection but makes a poor infantry staging area.
	float distance = 1e6f;
	Vec3 target{};
	for (unsigned enemy=0;enemy<m.armies.size();++enemy)
	{
		if (enemy==side || m.armies[enemy].eliminated) continue;
		const auto rival = m.map.Home(enemy);
		const float range = GroundDistance(rival,at);
		if (range<distance) { target = rival; distance = range; }
	}
	if (distance<70 || distance>2*m.map.yard.extent) return {};
	const auto bearing = target-at;
	const unsigned facing = std::abs(bearing.x)>std::abs(bearing.z) ?
		(bearing.x>0 ? 0u : 2u) : (bearing.z>0 ? 1u : 3u);

	const Building* tower = nullptr;
	bool line = false, supply = false;
	for (const auto& b : m.buildings)
	{
		if (!b.Ready()) continue;
		if (b.side!=depot.side)
		{
			if (const auto* gun = Defense(b.type); gun && GroundDistance(at,b.point)<gun->range+18) return {};
			continue;
		}
		if (GroundDistance(at,b.point)>36) continue;
		if (b.type==Structure::Tower) tower = &b;
		line |= b.type==Structure::Barracks;
		supply |= b.type==Structure::AmmoTent;
	}
	for (const auto& [id,job] : m.projects)
		if (job.side==side && GroundDistance(at,job.point)<36) return {};

	unsigned worker = 0;
	float trip = 1e6f;
	int traffic = 0;
	for (unsigned i=0;i<m.roster.size();++i)
	{
		const auto& u = m.roster[i];
		if (!u.Alive() || u.Passenger()) continue;
		const float range = GroundDistance(u.Position(),at);
		if (i/Mission::squad!=side)
		{
			if (range<52 && (u.tank ? u.tank->Combat() : u.Actor().rank!=Rank::Sweeper)) return {};
			continue;
		}
		if (u.tank && u.tank->Builder())
		{
			if (u.work || u.order.repair>=0 || u.pilot || u.clinicGoal || u.order.Yielding() || u.soldier->facility>=0) continue;
			if (range<trip) { trip = range; worker = i; }
		}
		else if (range<64) traffic += u.tank && u.tank->Collector() ? 2 : 1;
	}
	if (trip>220 || !traffic) return {};

	// Pay for a firing position first. Only open another production line
	// if it will shorten a march and we can afford its first recruit.
	Structure type = Structure::Tower;
	if (tower)
	{
		if (!line && depot.delivered>=200 && GroundDistance(home,target)>distance+32 &&
			report.remote[unsigned(Structure::Barracks)]==0) type = Structure::Barracks;
		else if (!supply && report.AtHome(Structure::AmmoTent) && traffic>=3) type = Structure::AmmoTent;
		else if (depot.delivered>=200 && traffic>=2 && spare>=3*Cost(Structure::Wall)+Spec(Rank::Grunt).price)
			type = Structure::Wall;
		else return {};
	}
	if (spare<Cost(type)+Spec(Rank::Grunt).price) return {};

	// Inspect reachable loads only. A pile on the far bank may be close
	// in a straight line but take a truck all the way around the creek.
	const auto lane = DepotLane(m.tracks,m.map.navigation,depot,m.roster[worker].Position());
	if (!lane || lane->entry==lane->exit) return {};
	int stock = 0;
	ForEachPickup(m,[&](Pickup source) {
		if (stock<500 && source.Distance(at)<68 &&
			LoadingBay(m.tracks,lane->entry,source,Access(Team(side)),int(90/m.tracks.step))) stock += source.amount;
	});
	if (stock<Tank::capacity && !(tower && traffic>=3 && depot.delivered>=300)) return {};
	const float value = float(std::min(stock,500)+std::min(depot.delivered,300)+30*std::min(traffic,6));
	return Outpost{at,type,facing,worker,value-trip,tower};
}

bool DevelopOutpost(Mission& m, unsigned side, const ArmyReport& report, int spare)
{
	const auto& army = m.armies[side];
	const auto& bot = m.commanders[side];
	if (report.invaders || bot.watch.Holding(m.ticks) || (bot.rally.Active(m.ticks) && spare<300) ||
		army.builders<2 || report.trucks<2 || report.fighters<6 || !report.defenders ||
		!report.AtHome(Structure::Barracks) || !report.AtHome(Structure::Tower) ||
		m.buildings[army.Headquarters().building].health<120) return false;
	// A new guard tower or a productive factory takes priority over
	// adding sandbags to an already defended route.
	std::optional<Outpost> site, cover;
	for (const auto& b : m.buildings)
		if (b.AcceptsCargo(side))
			if (auto plan = SurveyOutpost(m,b,report,spare))
			{
				auto& preferred = plan->next==Structure::Wall ? cover : site;
				if (!preferred || plan->score>preferred->score) preferred = plan;
			}
	const auto& best = site ? site : cover;
	if (!best) return false;

	const auto& [depot,type,facing,worker,score,tower] = *best;
	const auto front = Front(facing), right = Front(facing+1);
	const auto turns = (facing+4-m.map.Facing(side,0))%4;
	const auto mask = std::uint64_t{1}<<(worker%Mission::squad);
	if (type==Structure::Wall)
		return Fortify(m,*tower,spare-Spec(Rank::Grunt).price,false,mask);
	int trials = 0;
	// A tower faces the likely approach. Production and resupply go
	// beside the traffic lane, with their front towards the battlefield.
	for (float radius : {20.f,24.f,16.f,28.f})
		for (float offset : {0.f,8.f,-8.f,12.f,-12.f})
			for (float sign : {1.f,-1.f})
			{
				if (type==Structure::Tower && sign<0) continue;
				const auto shift = type==Structure::Tower ? front*radius+right*offset :
					right*(radius*sign)+front*offset;
				const auto point = m.map.yard.Surface(Snap(depot+shift,type));
				const Construction job{type,point,turns,0,1,side};
				if (GroundDistance(point,m.map.Home(side))<=75 || !SuitableSite(m,job)) continue;
				if (PreservesAccess(m,job) && m.Build(job,false,mask)) return true;
				if (++trials>=4) return false;
			}
	return false;
}
