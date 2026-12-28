#include "commander_plan.hpp"
#include "logistics.hpp"

#include <algorithm>

using simplegl::Vec3;

// Several projects at a depot can make sense. If a factory does not fit,
// the same survey can still fund a screen for its unloading road.
struct Proposal
{
	Vec3 depot{};
	Structure type{};
	unsigned facing{}, worker{};
	int priority{};
	float value{};
	const Building* tower{};
};

static void SurveyOutpost(Mission& m, unsigned index, const ArmyReport& report,
	int spare, std::vector<Proposal>& choices)
{
	const auto& depot = m.buildings[index];
	const auto side = unsigned(depot.side);
	const auto at = depot.point;
	const auto home = m.map.Home(side);
	if (GroundDistance(home,at)<=75 || depot.health*4<depot.MaxHealth()*3) return;
	for (const auto& [id,job] : m.projects)
		if (job.side==side && GroundDistance(at,job.point)<36) return;

	// Expand towards a surviving opponent. A safe mine behind our base
	// still deserves protection but makes a poor infantry staging area.
	float distance = 1e6f;
	Vec3 target{};
	for (unsigned enemy=0;enemy<m.armies.size();++enemy)
	{
		if (enemy==m.map.starts[side] || m.vision[side].bases[enemy].Vacant()) continue;
		const auto rival = m.map.yard.homes[enemy];
		const float range = GroundDistance(rival,at);
		if (range<distance) { target = rival; distance = range; }
	}
	if (distance<70 || distance>2*m.map.yard.extent) return;
	const auto bearing = target-at;
	const unsigned facing = std::abs(bearing.x)>std::abs(bearing.z) ?
		(bearing.x>0 ? 0u : 2u) : (bearing.z>0 ? 1u : 3u);

	const Building* tower = nullptr;
	bool line = false, supply = false, aa = false, pillbox = false;
	for (const auto& b : m.buildings)
	{
		if (!b.Ready()) continue;
		if (b.side!=depot.side)
		{
			if (const auto* gun = Defense(b.type); gun && m.vision[side].Visible(b.point) && GroundDistance(at,b.point)<gun->range+18) return;
			continue;
		}
		if (GroundDistance(at,b.point)>36) continue;
		if (b.type==Structure::Tower) tower = &b;
		line |= b.type==Structure::Barracks;
		supply |= b.type==Structure::AmmoTent;
		aa |= b.type==Structure::Turret;
		pillbox |= b.type==Structure::Pillbox;
	}

	unsigned worker = 0;
	float trip = 1e6f;
	int traffic = 0, inbound = 0;
	bool aircraft = false;
	for (unsigned i=0;i<m.roster.size();++i)
	{
		const auto& u = m.roster[i];
		if (!u.Alive() || u.Passenger()) continue;
		const float range = GroundDistance(u.Position(),at);
		if (i/Mission::teamSize!=side)
		{
			if (!m.vision[side].Visible(u.Position())) continue;
			if (range<52 && (u.tank ? u.tank->Combat() : Spec(u.Actor().rank).weapon!=Weapon::None)) return;
			aircraft |= range<115 && u.tank && u.tank->Airborne();
			continue;
		}
		if (u.tank && u.tank->Builder())
		{
			// An idle worker stepping aside for a recruit can take the
			// next local job. Keep active construction exits protected.
			if (u.work || u.order.repair>=0 || u.pilot || u.clinicGoal || u.order.clearing || u.soldier->facility>=0) continue;
			if (range<trip) { trip = range; worker = i; }
		}
		else if (u.tank && u.tank->Collector())
		{
			if (u.tank->haul.stop==int(index)) inbound += u.tank->cargo;
			if (range<64) traffic += 2;
		}
		else if (range<64) ++traffic;
	}
	// Keep the local worker on site for the first loaded truck, even if
	// the unloading animation has not yet added that load to the balance.
	const int delivered = depot.Unloaded();
	if (trip>260 || delivered+inbound<Tank::capacity) return;
	const bool active = inbound || (delivered && m.ticks-depot.lastDelivery[side]<60*60);
	if (!active && !line) return;

	// Inspect reachable loads only. A pile on the far bank may be close
	// in a straight line but take a truck all the way around the creek.
	const auto lane = DepotLane(m.tracks,m.map.navigation,depot,m.roster[worker].Position());
	if (!lane || lane->entry==lane->exit) return;
	int stock = 0;
	ForEachPickup(m,side,[&](Pickup source) {
		if (stock<500 && source.Distance(at)<68 &&
			LoadingBay(m.tracks,lane->entry,source,TruckAccess(Team(side)),int(90/m.tracks.step))) stock += source.amount;
	});
	if (stock<Tank::capacity && !line && !(tower && traffic>=3 && delivered>=300)) return;
	const float value = float(std::min(stock,500)+std::min(delivered,300)+30*std::min(traffic,6))-trip;
	const auto propose = [&](Structure type, int priority) {
		const int cost = Cost(type)*(type==Structure::Wall ? 3 : 1);
		if (!m.armies[side].Requirement(type) && m.armies[side].energy>=BlueprintFor(type).energy &&
			spare>=cost+Spec(Rank::Grunt).price)
			choices.push_back({at,type,facing,worker,priority,value,tower});
	};
	if (!tower)
	{
		propose(Structure::Tower,6);
		return;
	}
	// A front line replaces a long walk. Where it would only duplicate a
	// home factory, spend the same delivery on cover. Keep the ramps open.
	if (aircraft && !aa) propose(Structure::Turret,5);
	if (!line && delivered>=2*Tank::capacity && GroundDistance(home,target)>distance+32 &&
		!report.remote[unsigned(Structure::Barracks)] && m.armies[side].HasSlot())
		propose(Structure::Barracks,4);
	if (!supply && report.AtHome(Structure::AmmoTent) && traffic>=3) propose(Structure::AmmoTent,3);
	// A working forward ramp can watch the haul road beyond home sight.
	if (active && delivered>=2*Tank::capacity && NeedsRadar(m,side,at,spare))
		propose(Structure::Radar,3);
	if (active || traffic>=2) propose(Structure::Wall,2);
	if (!pillbox && (depot.health<depot.MaxHealth() || tower->health<tower->MaxHealth()))
		propose(Structure::Pillbox,1);
}

static bool PlaceOutpost(Mission& m, unsigned side, const Proposal& choice, int spare, int& previews)
{
	const auto& [depot,type,facing,worker,priority,value,tower] = choice;
	const auto front = Front(facing), right = Front(facing+1);
	const auto turns = (facing+4-m.map.Facing(side,0))%4;
	const auto mask = UnitMask::One(worker%Mission::teamSize);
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
				if (!previews) return false;
				--previews;
				if (PreservesAccess(m,job) && m.Build(job,false,mask)) return true;
				if (++trials>=4) return false;
			}
	return false;
}

bool DevelopOutpost(Mission& m, unsigned side, const ArmyReport& report, int spare)
{
	const auto& army = m.armies[side];
	const auto& bot = m.commanders[side];
	if (report.invaders || bot.watch.Holding(m.ticks) || (bot.rally.Active(m.ticks) && spare<200) ||
		army.builders<2 || report.trucks<2 || report.fighters<5 || !report.defenders ||
		!report.AtHome(Structure::Barracks) || !report.AtHome(Structure::Tower) ||
		m.buildings[army.Headquarters().building].health<120) return false;
	std::vector<Proposal> choices;
	for (unsigned i=0;i<m.buildings.size();++i)
		if (m.buildings[i].AcceptsCargo(side)) SurveyOutpost(m,i,report,spare,choices);
	std::stable_sort(choices.begin(),choices.end(),[](const Proposal& a,const Proposal& b) {
		return a.priority!=b.priority ? a.priority>b.priority : a.value>b.value;
	});
	int previews = 6;
	for (const auto& choice : choices)
		if (PlaceOutpost(m,side,choice,spare,previews)) return true;
	return false;
}
