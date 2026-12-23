#include "mission.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

using simplegl::Vec3;

bool SquadMember::OutOfAmmo() const
{
	if (tank) return tank->Armed() && !tank->shells && !tank->magazines && tank->reload<=0;
	const auto& unit = Actor();
	return unit.equipped_weapon!=Weapon::None && !unit.rounds && !unit.magazines && unit.reload<=0;
}

// Start at every open cell inside a friendly supply ring, leaving room for
// the movement stop tolerance. Spread its destination to reachable cells
// in increasing route length. A sealed outpost never attracts a squad.
static void RefreshAmmoField(const Mission& mission, int side, NavigationGrid& grid, AmmoField& field)
{
	constexpr auto unreachable = std::numeric_limits<std::uint16_t>::max();
	field.version = grid.version;
	auto& dest = field.destination;
	dest.assign(grid.blocked.size(),unreachable);
	unsigned tail = 0;
	constexpr float radius = ringRadius-1.f;
	const Vec3 span{radius,0,radius};
	for (const auto& tent : mission.buildings)
	{
		if (tent.type!=Structure::AmmoTent || tent.side!=side || !tent.Ready()) continue;
		const int lo = grid.Index(tent.point-span), hi = grid.Index(tent.point+span);
		for (int z=lo/grid.width;z<=hi/grid.width;++z)
			for (int x=lo%grid.width;x<=hi%grid.width;++x)
			{
				const unsigned cell = unsigned(z*grid.width+x);
				if (grid.blocked[cell] || dest[cell]!=unreachable) continue;
				const auto d = grid.Position(int(cell))-tent.point;
				if (d.x*d.x+d.z*d.z>radius*radius) continue;
				dest[cell] = std::uint16_t(cell);
				grid.queue[tail++] = dest[cell];
			}
	}
	// NavigationGrid keeps its outer border blocked and owns a reusable queue.
	const auto stride = unsigned(grid.width);
	for (unsigned head=0;head<tail;++head)
	{
		const unsigned cell = grid.queue[head];
		for (unsigned next : {cell-1,cell+1,cell-stride,cell+stride})
		{
			if (grid.blocked[next] || dest[next]!=unreachable) continue;
			dest[next] = dest[cell];
			grid.queue[tail++] = std::uint16_t(next);
		}
	}
}

void Mission::SeekAmmo(SquadMember& member)
{
	auto* tank = member.tank;
	if (!member.ammoGoal && !member.OutOfAmmo()) return;
	const bool ready = tank ? tank->shells && tank->magazines==Tank::reserves :
		member.Actor().rounds && member.Actor().magazines==ArmyMen::reserves;
	member.ammoGoal.reset();
	if (ready) return;

	const auto here = member.Position();
	const auto side = unsigned(member.soldier->team);
	if (tank && tank->Airborne())
	{
		float best = std::numeric_limits<float>::max();
		for (const auto& tent : buildings)
		{
			if (tent.type!=Structure::AmmoTent || unsigned(tent.side)!=side || !tent.Ready()) continue;
			const auto d = here-tent.point;
			const float distance = d.x*d.x+d.z*d.z;
			if (distance<best) { best = distance; member.ammoGoal = tent.point; }
		}
		return;
	}
	auto& grid = tank ? tracks : map.navigation;
	auto& field = tank ? armies[side].groundAmmo : armies[side].footAmmo;
	if (field.version!=grid.version || field.destination.empty()) RefreshAmmoField(*this,int(side),grid,field);
	const auto goal = field.destination[unsigned(grid.Index(grid.NearestOpen(here)))];
	if (goal<grid.blocked.size()) member.ammoGoal = grid.Position(goal);
}

// Add one spare without discarding a partly used magazine. An empty
// weapon still goes through its normal reload before it can fire again.
static bool Refill(SquadMember& member, bool rapid)
{
	bool changed = false;
	if (auto* tank = member.tank; tank && !member.Passenger() && tank->Armed())
	{
		if (tank->magazines<Tank::reserves) { ++tank->magazines; changed = true; }
		if (!tank->shells) tank->Reload();
	}
	if (member.tank && (!rapid || !member.tank->Seats())) return changed;
	auto& unit = member.Actor();
	if (!unit.health) return changed;
	if (unit.equipped_weapon!=Weapon::None && unit.magazines<ArmyMen::reserves)
	{
		++unit.magazines;
		changed = true;
	}
	if (!unit.rounds) unit.Reload();
	if (rapid && unit.rank==Rank::Sarge)
		for (unsigned i=1;i<unit.inventory.size();++i)
		{
			auto& spare = unit.inventory[i];
			if (i!=unsigned(unit.equipped_weapon) && spare.magazines<ArmyMen::reserves)
			{
				++spare.magazines;
				changed = true;
			}
		}
	return changed;
}

// Run twice a second. Collect coverage first so overlapping tents never
// multiply the refill rate and the result is independent of build order.
void Mission::ServiceTents()
{
	const bool healing = ticks%300==0;
	struct Coverage { bool clinic{}, ammo{}; };
	std::array<Coverage,std::tuple_size_v<decltype(roster)>> coverage{};
	for (const auto& tent : buildings)
	{
		const bool ammo = tent.type==Structure::AmmoTent;
		if (!tent.Ready() || (!ammo && (!healing || tent.type!=Structure::Clinic))) continue;
		const int first = tent.side*squad;
		for (int i=first;i<first+squad;++i)
		{
			auto& area = coverage[unsigned(i)];
			const auto& member = roster[unsigned(i)];
			if ((ammo ? area.ammo : area.clinic) || !member.Alive()) continue;
			const auto point = member.Position();
			const auto d = point-tent.point;
			if (d.x*d.x+d.z*d.z>ringRadius*ringRadius) continue;
			if (ammo) area.ammo = true;
			else if (!member.Passenger() && point.y-map.yard.Surface(point).y<=4) area.clinic = true;
		}
	}
	for (unsigned i=0;i<roster.size();++i)
	{
		const auto [clinic,ammo] = coverage[i];
		if (!clinic && !ammo) continue;
		auto& member = roster[i];
		if (clinic)
		{
			if (auto* tank = member.tank) tank->armor = std::min(tank->spec.armor,tank->armor+2);
			else
			{
				auto& unit = member.Actor();
				unit.health = std::min(unit.MaxHealth(),unit.health+1);
			}
		}
		if (Refill(member,ammo) && ammo)
		{
			member.refillUntil = ticks+24;
			sounds.push_back({SoundEvent::Refill,member.Position()});
		}
	}
}

bool Mission::Escort(unsigned side, std::uint64_t mask, int leader)
{
	if (unsigned(leader)>=roster.size() || unsigned(leader)/squad!=side) return false;
	const auto& guard = roster[unsigned(leader)];
	if (!guard.Alive() || guard.Passenger() || guard.order.escort>=0) return false;
	unsigned count = 0;
	for (unsigned slot=0;slot<squad;++slot)
	{
		if (!(mask & (1ULL<<slot))) continue;
		auto& u = roster[side*squad+slot];
		if (&u==&guard || !u.Alive() || u.Passenger() || u.pilot) continue;
		if (u.tank && (u.tank->Builder() || u.tank->Collector())) continue;
		// Space the escort around the unit. A persistent offset keeps the
		// path stable when a truck changes heading to unload or reverse.
		const float radius = u.tank ? 9.f : guard.tank ? 7.f : 4.f;
		const float angle = float(count++)*2.3999632f;
		const Vec3 offset{radius*std::cos(angle),0,radius*std::sin(angle)};
		u.order = {Ground(guard.Position()+offset,u.tank!=nullptr),offset};
		u.order.escort = leader;
		u.order.commanded = true;
	}
	return count>0;
}

// One repair pulse per occupied medic every 1.5 s. Pick the largest
// proportional loss within reach, and let walls block the service beam.
void Mission::Assist(Tank& jeep)
{
	if (!jeep.Medic() || !jeep.armor || !jeep.crew[0]) return;
	const auto side = unsigned(jeep.team);
	const auto origin = jeep.patrol.position+Vec3{0,2.9f,0};
	float priority = 0;
	int* repair = nullptr;
	int gain = 0;
	const auto consider = [&](int& hp, int full, int amount, Vec3 at, float reach,
		std::span<const std::size_t> receivers) {
		if (hp<=0 || hp>=full) return;
		const float loss = float(full-hp)/float(full);
		const auto delta = at-origin;
		const float d2 = simplegl::dot(delta,delta);
		if (loss<=priority || d2>reach*reach) return;
		std::optional<std::size_t> body;
		if (d2>.001f && map.physics.cast_ray(origin,delta,&body,jeep.colliders) &&
			(!body || std::ranges::find(receivers,*body)==receivers.end())) return;
		priority = loss;
		repair = &hp;
		gain = std::min(full-hp,amount);
		jeep.aidPoint = at;
	};
	for (auto& u : std::span(roster).subspan(side*squad,squad))
	{
		if (!u.Alive() || u.Passenger() || u.tank==&jeep) continue;
		if (auto* v = u.tank)
		{
			if (v->Airborne() && u.Position().y-map.yard.Surface(u.Position()).y>2) continue;
			consider(v->armor,v->spec.armor,2,u.Position()+Vec3{0,1.5f,0},Tank::serviceRadius,v->colliders);
		}
		else
			consider(u.Actor().health,u.Actor().MaxHealth(),1,u.Position()+Vec3{0,1,0},Tank::serviceRadius,{});
	}
	for (auto& b : buildings)
		if (b.side==int(side) && b.Ready())
			consider(b.health,b.MaxHealth(),5,b.point+Vec3{0,b.Height()*.5f,0},Tank::serviceRadius+b.Radius(),{&b.body,1});
	if (repair)
	{
		*repair += gain;
		jeep.aidUntil = ticks+35;
	}
}
