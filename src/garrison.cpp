#include "commander_plan.hpp"

#include <algorithm>
#include <bit>

using simplegl::Vec3;

struct Station
{
	int depot = -1, score{}, threat = -1;
	Vec3 center{}, facing{};
	UnitMask veterans{};
	bool reinforce{};
};

// A lifetime delivery count cannot distinguish a busy mine from an empty
// corner of the map. A truck on its way in also counts before the first tip.
static Station Survey(const Mission& m, unsigned side, unsigned index, UnitMask veterans)
{
	const auto& depot = m.buildings[index];
	const auto at = depot.point;
	bool inbound = false;
	for (const auto& u : std::span(m.roster).subspan(side*Mission::teamSize,Mission::teamSize))
		if (u.Alive() && u.tank && u.tank->Collector() && u.tank->haul.stop==int(index) && u.tank->cargo)
			inbound = true;
	const int age = (m.ticks-depot.lastDelivery[side])/60;
	const bool working = (depot.Unloaded() && age<65) || inbound;
	bool gun = false, factory = false;
	Vec3 center = at;
	for (const auto& b : m.buildings)
	{
		if (b.side!=int(side) || !b.Ready() || GroundDistance(b.point,at)>36) continue;
		gun |= b.type==Structure::Tower || b.type==Structure::Pillbox;
		if (b.type==Structure::Barracks)
		{
			factory = true;
			center = (at+b.point)*.5f;
		}
	}
	if (!working && !factory) return {};

	// Look out towards the nearest live enemy. A contact draws guards to
	// that side of the depot, never onto a chase all the way back to its HQ.
	float nearest = 1e6f;
	Vec3 front{};
	for (unsigned enemy=0;enemy<m.armies.size();++enemy)
	{
		if (enemy==m.map.starts[side] || m.vision[side].bases[enemy].Vacant()) continue;
		const auto home = m.map.yard.homes[enemy];
		const float distance = GroundDistance(at,home);
		if (distance<nearest) { nearest=distance; front=home; }
	}
	int threat = -1, pressure = 0;
	nearest = 56;
	for (unsigned i=0;i<m.roster.size();++i)
	{
		if (i/Mission::teamSize==side) continue;
		const auto& u = m.roster[i];
		if (!m.Spotted(side,u) || (u.tank ? !u.tank->Combat() : Spec(u.Actor().rank).weapon==Weapon::None)) continue;
		const float distance = GroundDistance(at,u.Position());
		if (distance>56) continue;
		pressure += u.tank ? 2 : 1;
		if (distance<nearest) { nearest=distance; front=u.Position(); threat=int(i); }
	}
	// An unsupported pair cannot hold back an entire assault.
	if (pressure>(gun ? 8 : 5)) return {};
	const int value = (working ? 90 : 0) + (inbound ? 25 : 0) + (factory ? 35 : 0)
		+ (veterans ? 30 : 0) + (pressure ? 90 : 0) + (gun ? 0 : 15)
		+ std::max(0,45-age);
	const auto direction = (front-center)*(1.f/std::max(1.f,GroundDistance(front,center)));
	return {int(index),value,threat,center,direction,veterans,pressure || factory || !gun};
}

static UnitMask Assign(Mission& m, unsigned side, const Station& post, UnitMask candidates, bool second)
{
	// Keep a sentry at its post unless a much closer replacement is
	// available. Prefer ordinary infantry over scarce siege specialists.
	float best = 1e6f;
	unsigned slot = 0;
	for (auto bits=candidates;bits;bits.DropFirst())
	{
		const unsigned i = bits.First();
		const auto& u = m.roster[side*Mission::teamSize+i];
		if (u.boardGoal || (u.tank && (u.tank->Robot() || u.tank->Airborne()))) continue;
		const bool veteran = post.veterans.Contains(i);
		const float score = GroundDistance(u.Position(),post.center) - (veteran ? 55.f : 0.f)
			+ (u.tank || u.soldier->rank==Rank::Bazooka ? 18.f : 0.f);
		if (score<best) { best=score; slot=i; }
	}
	if (slot==0) return 0;
	auto& u = m.roster[side*Mission::teamSize+slot];
	const Vec3 right{-post.facing.z,0,post.facing.x};
	const auto& depot = m.buildings[unsigned(post.depot)];
	const auto ramp = depot.point+Front(depot.facing)*Passage::lane;
	const auto along = Front(depot.facing+1);
	// Take a step out of the truck lane on either side of the blender.
	// Cover the factory flank first so the new guard does not cross
	// the entire haul route to take the far post.
	const bool factoryOnRight = dot(post.center-depot.point,right)>=0;
	auto point = post.center+post.facing*12+right*(factoryOnRight!=second ? 9.f : -9.f);
	const auto offset = dot(point-ramp,Front(depot.facing));
	if (std::abs(offset)<7 && std::abs(dot(point-ramp,along))<19)
		point = point+Front(depot.facing)*((offset>=0 ? 8.f : -8.f)-offset);
	const auto goal = m.Ground(point,u.tank!=nullptr,u.RoutePass());
	if (u.order.goal!=goal || u.order.focus!=post.threat || u.order.structure>=0 || u.order.escort>=0)
		u.order = {goal,u.Position(),post.threat};
	return UnitMask::One(slot);
}

UnitMask GuardOutposts(Mission& m, Commander& bot, unsigned side, const ArmyReport& report,
	UnitMask reserves, int budget)
{
	const auto previous = bot.posts;
	bot.posts = {};
	// Sarge stays available for the main army and medics, engineers and
	// contact responders were already removed from the ready mask.
	auto free = reserves & ~report.mortars & ~UnitMask{1};
	if (budget<=0 || !free || !report.remote[unsigned(Structure::Depot)]) return 0;

	std::array<Station,Commander::maxPosts> sites{};
	for (unsigned i=0;i<m.buildings.size();++i)
	{
		const auto& b = m.buildings[i];
		if (!b.AcceptsCargo(side) || GroundDistance(m.map.Home(side),b.point)<=75) continue;
		UnitMask veterans = 0;
		for (const auto& post : previous) if (post.depot==int(i)) veterans = post.units & free;
		auto candidate = Survey(m,side,i,veterans);
		for (auto& site : sites) if (candidate.score>site.score) std::swap(site,candidate);
	}

	// Cover several routes before doubling up at a contested one.
	UnitMask deployed = 0;
	for (bool second : {false,true})
		for (unsigned i=0;i<sites.size() && budget && free;++i)
		{
			const auto& site = sites[i];
			if (site.depot<0 || (second && !site.reinforce)) continue;
			const auto chosen = Assign(m,side,site,free,second);
			if (!chosen) return deployed;
			bot.posts[i].depot = site.depot;
			bot.posts[i].units |= chosen;
			deployed |= chosen;
			free &= ~chosen;
			--budget;
		}
	return deployed;
}
