#include "mission.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <cmath>

using simplegl::Vec3;

static float Distance2(Vec3 a, Vec3 b)
{
	const auto d = a-b;
	return d.x*d.x+d.z*d.z;
}

// Cycle opposite pairs of frontiers. The same bonus visits each frontier
// over six waves. Team colors and gameplay random streams are irrelevant.
void Mission::DropPair(unsigned wave)
{
	auto starts = map.yard.homes;
	// On duels use the two flanks as the other ends of the supply lanes.
	if (map.yard.rules.Teams()==2)
	{
		starts.resize(4);
		const auto flank = Front(map.Facing(0,1));
		starts[2] = flank*float(std::min(map.yard.rules.halfWidth,map.yard.rules.extent)-10);
		starts[3] = starts[2]*-1;
	}
	std::ranges::sort(starts,{},[](Vec3 p) { return sim::atan2(p.z,p.x); });
	constexpr float spread[]{.76f, .98f, .54f};
	for (unsigned i=wave%2;i<starts.size();i+=2)
	{
		auto& drop = drops[i];
		drop = {};
		const auto middle = (starts[i]+starts[(i+1)%starts.size()])*.5f;
		// A Hose Too Far has a wide creek at one midpoint. Anchor the
		// search to dry, connected terrain before testing temporary hazards.
		const auto target = tracks.NearestOpen(middle*spread[(wave/2)%std::size(spread)],0,map.salvageBlocked);
		// Search only the local road network. A player can build over a
		// prospective landing site, but cannot force a drop inside a base.
		float best = 24*24;
		const int cell = tracks.Index(target);
		for (int z=-12;z<=12;++z) for (int x=-12;x<=12;++x)
		{
			const int at = cell+z*tracks.width+x;
			if (unsigned(at)>=tracks.blocked.size() || tracks.blocked[unsigned(at)] || map.salvageBlocked[unsigned(at)]) continue;
			const auto p = tracks.Position(at);
			const auto d = Distance2(p,target);
			if (d>=best || !map.yard.Contains(p,6)) continue;
			best = d;
			drop = {p,Kit(wave%std::size(fieldKits)),ticks+FieldDrop::fall};
		}
	}
}

const FieldDrop* Mission::DropAt(unsigned side, Vec3 point, float radius) const
{
	for (const auto& drop : drops)
		if (drop.Present(ticks) && Distance2(point,drop.point)<=radius*radius && vision[side].Visible(drop.point))
			return &drop;
	return nullptr;
}

void Mission::Claim(FieldDrop& drop, unsigned side)
{
	auto& supplies = armies[side].supplies;
	drop.taken = ticks;
	++supplies.collected;
	supplies.lastClaim = ticks;
	switch (drop.kind)
	{
	case Kit::DoubleTime: supplies.speedUntil = ticks+FieldSupplies::duration; break;
	case Kit::RapidFire:  supplies.rapidUntil = ticks+FieldSupplies::duration; break;
	case Kit::FirstAid:
		// A roster slot and its current pilot represent the same soldier.
		// Empty vehicles, casualties and structures have no active crew.
		for (auto& u : std::span(roster).subspan(side*teamSize,teamSize))
		{
			if (!u.Alive()) continue;
			if (u.tank) u.tank->armor = u.tank->spec.armor;
			auto& actor = u.Actor();
			if (actor.health) actor.health = actor.MaxHealth();
			// SeekClinic retires the trip at the next decision. It also
			// stops a human captain who had been running without an order.
		}
		break;
	}
	if (!Observing() && Side()==side)
		Notify(std::string(Spec(drop.kind).name)+"   /   "+Spec(drop.kind).effect);
}

static bool CanDivert(const SquadMember& u)
{
	if (!u.Alive() || u.pilot || u.Passenger() || u.soldier->facility>=0 ||
		u.ServiceGoal() || u.boardGoal || u.order.hold || u.order.Yielding() || u.order.escort>=0) return false;
	if (u.tank) return u.tank->Armed() && !u.tank->Airborne();
	return u.soldier->rank!=Rank::Radio && u.soldier->rank!=Rank::Sweeper;
}

std::optional<Vec3> Mission::Detour(int index) const
{
	const auto side = unsigned(index/teamSize);
	const auto& supplies = armies[side].supplies;
	if (index!=supplies.runner || Human(side) || ticks>=supplies.deadline) return {};
	const auto& drop = drops[unsigned(supplies.destination)];
	if (!drop.Present(ticks) || !vision[side].Visible(drop.point) || !CanDivert(roster[unsigned(index)])) return {};
	return drop.point;
}

void Mission::FindRunner(unsigned side)
{
	auto& supplies = armies[side].supplies;
	const auto& bot = commanders[side];
	if (bot.watch.Holding(ticks))
	{
		supplies.runner = -1;
		return;
	}
	// A short detour must not take over the whole squad, reveal a case
	// in the dark, or change a guard's assignment after the case is gone.
	if (supplies.runner>=0 && Detour(supplies.runner)) return;
	supplies.runner = -1;
	float closest = 36*36;
	for (unsigned i=0;i<drops.size();++i)
	{
		const auto& drop = drops[i];
		if (!drop.Present(ticks) || !vision[side].Visible(drop.point)) continue;
		if ((drop.kind==Kit::DoubleTime && supplies.speedUntil>ticks) ||
			(drop.kind==Kit::RapidFire && supplies.rapidUntil>ticks)) continue;
		for (unsigned slot=0;slot<teamSize;++slot)
		{
			const unsigned id = side*teamSize+slot;
			const auto& u = roster[id];
			if (!CanDivert(u) || bot.contact.units.Contains(slot)) continue;
			const auto from = u.Position();
			const auto distance = Distance2(from,drop.point);
			if (distance>=closest) continue;
			const auto& grid = u.tank ? tracks : map.navigation;
			if (!grid.ClearSegment(from,drop.point,Access(Team(side)))) continue;
			supplies.runner = int(id);
			supplies.destination = int(i);
			supplies.deadline = ticks+18*60;
			closest = distance;
		}
	}
}

void Mission::UpdateDrops()
{
	if (ticks>=FieldDrop::first && (ticks-FieldDrop::first)%FieldDrop::interval==0)
		DropPair(unsigned((ticks-FieldDrop::first)/FieldDrop::interval));
	if (ticks%6) return;

	for (auto& drop : drops)
	{
		if (!drop.Present(ticks)) continue;
		// Building over an unclaimed case removes it. Kits never reserve
		// placement cells, interfere with exits or become path obstacles.
		if (map.navigation.blocked[unsigned(map.navigation.Index(drop.point))])
		{
			drop = {};
			continue;
		}
		if (!drop.Available(ticks)) continue;
		unsigned owner = maxArmies;
		drop.contested = false;
		for (unsigned i=0;i<roster.size();++i)
		{
			const auto& u = roster[i];
			const auto side = i/teamSize;
			if (owner==side || !u.Alive() || u.soldier->facility>=0 || u.Passenger() ||
				(u.tank && u.tank->Airborne())) continue;
			const auto p = u.Position();
			if (Distance2(p,drop.point)>FieldDrop::reach*FieldDrop::reach || std::abs(p.y-drop.point.y)>3) continue;
			if (!map.navigation.ClearSegment(p,drop.point,Access(Team(side)))) continue;
			if (owner!=maxArmies) { drop.contested = true; break; }
			owner = side;
		}
		if (!drop.contested && owner<armies.size()) Claim(drop,owner);
	}
	if (ticks%30==0)
		for (unsigned side=0;side<armies.size();++side)
			if (!Human(side) && !armies[side].eliminated) FindRunner(side);
}
