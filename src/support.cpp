#include "mission.hpp"

#include <algorithm>
#include <cmath>

using simplegl::Vec3;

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
