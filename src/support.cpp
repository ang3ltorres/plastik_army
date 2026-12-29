#include "mission.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

using simplegl::Vec3;

bool SquadMember::OutOfAmmo() const
{
	if (tank) return tank->Armed() && !tank->shells && !tank->magazines && tank->reload<=0;
	return Actor().OutOfAmmo();
}

// Leave a metre inside the ring for the movement stop tolerance. These
// are valid stopping points for vehicles, infantry and landing aircraft.
template<class Visit>
static void VisitTentCells(const Mission& mission, int side, Structure type, const NavigationGrid& grid, unsigned pass, Visit visit)
{
	constexpr float radius = Mission::tentRadius-1.f;
	const Vec3 span{radius,0,radius};
	for (const auto& tent : mission.buildings)
	{
		if (tent.type!=type || tent.side!=side || !tent.Ready()) continue;
		const int lo = grid.Index(tent.point-span), hi = grid.Index(tent.point+span);
		for (int z=lo/grid.width;z<=hi/grid.width;++z)
			for (int x=lo%grid.width;x<=hi%grid.width;++x)
			{
				const unsigned cell = unsigned(z*grid.width+x);
				if (grid.Blocked(cell,pass)) continue;
				const auto d = grid.Position(int(cell))-tent.point;
				if (d.x*d.x+d.z*d.z<=radius*radius) visit(cell);
			}
	}
}

// Spread destinations outward in route order. An empty field also caches
// the absence of a usable tent until construction or destruction changes it.
static void RefreshTentField(const Mission& mission, int side, Structure type, NavigationGrid& grid, unsigned pass, TentField& field)
{
	constexpr auto unreachable = std::numeric_limits<unsigned>::max();
	field.version = grid.version;
	auto& dest = field.destination;
	dest.clear();
	unsigned tail = 0;
	VisitTentCells(mission,side,type,grid,pass,[&](unsigned cell) {
		if (dest.empty()) dest.assign(grid.blocked.size(),unreachable);
		if (dest[cell]!=unreachable) return;
		dest[cell] = cell;
		grid.queue[tail++] = dest[cell];
	});
	// NavigationGrid keeps its outer border blocked and owns a reusable queue.
	const auto stride = unsigned(grid.width);
	for (unsigned head=0;head<tail;++head)
	{
		const unsigned cell = grid.queue[head];
		for (unsigned next : {cell-1,cell+1,cell-stride,cell+stride})
		{
			if (grid.Blocked(next,pass) || dest[next]!=unreachable) continue;
			dest[next] = dest[cell];
			grid.queue[tail++] = next;
		}
	}
}

static std::optional<Vec3> GroundGoal(Mission& m, SquadMember& member, Structure type)
{
	const auto side = unsigned(member.soldier->team);
	auto& force = m.armies[side];
	auto& grid = member.tank ? m.tracks : m.map.navigation;
	const auto pass = member.RoutePass();
	auto& fields = type==Structure::Clinic ? force.clinicRoutes : force.ammoRoutes;
	auto& field = fields[member.tank ? 1+unsigned(member.tank->kind) : 0];
	if (field.version!=grid.version) RefreshTentField(m,int(side),type,grid,pass,field);
	if (field.destination.empty()) return {};
	const auto from = grid.Index(grid.NearestOpen(member.Position(),pass));
	const auto goal = field.destination[unsigned(from)];
	if (goal>=grid.blocked.size()) return {};
	return grid.Position(int(goal));
}

// Aircraft can cross walls, but clinics only service units near the ground.
// Choose a clear landing cell in the ring, away from the tent itself.
static std::optional<Vec3> LandingSpot(const Mission& m, const SquadMember& member)
{
	const auto here = member.Position();
	const auto& grid = m.tracks;
	std::optional<Vec3> spot;
	float best = std::numeric_limits<float>::max();
	VisitTentCells(m,int(member.soldier->team),Structure::Clinic,grid,0,[&](unsigned cell) {
		const auto p = grid.Position(int(cell));
		const auto delta = p-here;
		const float distance = delta.x*delta.x+delta.z*delta.z;
		if (distance<best) { best = distance; spot = p; }
	});
	return spot;
}

void Mission::SeekClinic(SquadMember& member)
{
	const auto* tank = member.tank;
	const int hp = tank ? tank->armor : member.Actor().health;
	const int full = tank ? tank->spec.armor : member.Actor().MaxHealth();
	// Most infantry only have 3-5 HP. Their last point is the only
	// opportunity to run. Stay for a full recovery once a trip begins.
	if (!member.clinicGoal && hp>1 && hp*5>=full) return;
	if (hp>=full) member.clinicGoal.reset();
	else member.clinicGoal = tank && tank->Airborne() ? LandingSpot(*this,member) :
		GroundGoal(*this,member,Structure::Clinic);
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
	member.ammoGoal = GroundGoal(*this,member,Structure::AmmoTent);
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
	constexpr int interval = clinicSeconds*simplegl::PhysicsWorld::ticks_per_second;
	const bool healing = ticks%interval==0;
	struct Coverage { bool clinic{}, ammo{}; };
	std::array<Coverage,maxArmies*teamSize> coverage{};
	for (const auto& tent : buildings)
	{
		const bool ammo = tent.type==Structure::AmmoTent;
		if (!tent.Ready() || (!ammo && (!healing || tent.type!=Structure::Clinic))) continue;
		const int first = tent.side*teamSize;
		for (int i=first;i<first+teamSize;++i)
		{
			auto& area = coverage[unsigned(i)];
			const auto& member = roster[unsigned(i)];
			if ((ammo ? area.ammo : area.clinic) || !member.Alive()) continue;
			const auto point = member.Position();
			const auto d = point-tent.point;
			if (d.x*d.x+d.z*d.z>tentRadius*tentRadius) continue;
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

bool Mission::CanLead(unsigned side, int leader) const
{
	if (unsigned(leader)>=roster.size() || unsigned(leader)/teamSize!=side) return false;
	const auto& guard = roster[unsigned(leader)];
	return guard.Alive() && !guard.Passenger() && guard.order.escort<0;
}

bool Mission::Escort(unsigned side, UnitMask mask, int leader)
{
	if (!CanLead(side,leader)) return false;
	const auto& guard = roster[unsigned(leader)];
	// Factory exits release one reinforcement at a time. Fill empty
	// positions without reshuffling the rest of a moving escort.
	UnitMask occupied;
	for (unsigned slot=0;slot<teamSize;++slot)
	{
		const auto& order = roster[side*teamSize+slot].order;
		if (order.escort==leader && !mask.Contains(slot)) occupied.Add(order.escortSlot);
	}
	auto free = ~occupied;
	bool assigned = false;
	for (;mask;mask.DropFirst())
	{
		const unsigned slot = mask.First();
		auto& u = roster[side*teamSize+slot];
		if (&u==&guard || !u.Alive() || u.Passenger() || u.pilot) continue;
		if (u.tank && (u.tank->Builder() || u.tank->Collector())) continue;
		// Space the escort around the unit. A persistent offset keeps the
		// path stable when a truck changes heading to unload or reverse.
		const unsigned place = free.First();
		free.DropFirst();
		const float ring = float(place/8);
		const float radius = u.tank ? 9.f+ring*6.f : (guard.tank ? 7.f : 4.f)+ring*2.f;
		const float angle = float(place)*2.3999632f;
		const Vec3 offset{radius*sim::cos(angle),0,radius*sim::sin(angle)};
		u.order = {Ground(guard.Position()+offset,u.tank!=nullptr,u.RoutePass()),offset};
		u.order.escort = leader;
		u.order.escortSlot = std::uint8_t(place);
		u.order.commanded = true;
		assigned = true;
	}
	return assigned;
}

// One repair pulse per occupied medic every 1.5 s. Pick the largest
// proportional loss within reach, and check line of sight through walls.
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
	for (auto& u : std::span(roster).subspan(side*teamSize,teamSize))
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
	if (repair)
	{
		*repair += gain;
		jeep.aidUntil = ticks+35;
	}
}
