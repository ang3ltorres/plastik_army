#include "weapon.hpp"

#include "mission.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

float Shot::Range() const
{
	if (!CrossesYard()) return tower ? towerRange : shell ? shellRange : Spec(weapon).range;

	// Clip once at launch. A near-vertical shot also leaves the playable
	// volume, even if it would never cross a side of the yard.
	const auto exit = [](float start, float axis) {
		if (!axis) return std::numeric_limits<float>::infinity();
		return (std::copysign(Yard::extent,axis)-start)/axis;
	};
	const float edge = std::min(exit(origin.x,direction.x),exit(origin.z,direction.z));
	const auto& spec = Spec(weapon);
	if (!spec.gravity) return std::min(edge,exit(origin.y,direction.y));
	// A lob comes back down. The positive root is its time to the bottom
	// of the world, expressed as travel at the original muzzle speed.
	const float vy = spec.speed*direction.y;
	const float fall = (vy+std::sqrt(vy*vy+2*spec.gravity*(origin.y+Yard::extent)))/spec.gravity;
	return std::min(edge,fall*spec.speed);
}

// Chase sight and live bullets must agree on cover, crew and friendly fire.
static std::optional<float> Trace(Mission& mission, simplegl::Vec3 origin, simplegl::Vec3 step,
	Team team, const ShotSource& source,
	ArmyMen*& target, std::optional<std::size_t>* body)
{
	auto& map = mission.map;
	auto hit = map.Physics().cast_ray(origin, step, body, source.Excluded());
	// Clip the swept bullet against the nearest opposing soldier.
	const auto intersect = [&](Team other, simplegl::Vec3 feet, float height) {
		if (other == team) return false;
		const auto local = origin - feet;
		const float t = std::clamp(-(local.x*step.x + local.z*step.z) /
			std::max(1e-8f, step.x*step.x + step.z*step.z), 0.f, 1.f);
		const auto point = local + step*t;
		if ((hit && t >= *hit) || point.y < 0 || point.y > height ||
			point.x*point.x + point.z*point.z > 0.09f) return false;
		hit = t;
		return true;
	};
	for (auto* unit : map.units)
	{
		if (unit->Active() && intersect(unit->team, unit->character.feet(),
			ArmyMen::StanceFor(unit->motion).capsule.height))
			target = unit;
	}
	for (auto& pilot : mission.pilots)
		if (pilot->health && !pilot->mounted && intersect(pilot->team,pilot->character.feet(),
			ArmyMen::StanceFor(pilot->motion).capsule.height))
		{
			target = pilot.get();
		}
	return hit;
}

simplegl::Vec3 Shot::AimPoint(Mission& mission) const
{
	const auto ray = direction*Range();
	ArmyMen* target = nullptr;
	return origin+ray*Trace(mission,origin,ray,team,source,target,nullptr).value_or(1.f);
}

// Integrate displacement exactly over the segment and update the tangent.
// Distance here measures time at the original muzzle speed.
static simplegl::Vec3 Travel(const WeaponSpec& spec, simplegl::Vec3& direction, float distance)
{
	const float drop = spec.gravity*distance/(spec.speed*spec.speed);
	const auto step = (direction-simplegl::Vec3{0,.5f*drop,0})*distance;
	direction.y -= drop;
	return step;
}

Trajectory::Trajectory(Mission& mission, const Shot& shot)
{
	const auto& spec = Spec(shot.weapon);
	auto direction = shot.direction, point = shot.origin;
	float left = shot.Range();
	while (left>0 && count<points.size())
	{
		const float distance = std::min(left,spec.speed*.1f);
		const auto step = Travel(spec,direction,distance);
		ArmyMen* target{};
		const auto hit = Trace(mission,point,step,shot.team,shot.source,target,nullptr);
		const float fraction = hit.value_or(1.f);
		seconds += distance*fraction/spec.speed;
		point = point+step*fraction;
		points[count++] = point;
		if (hit) break;
		left -= distance;
	}
}

void ShotEffects::Add(const Shot& shot)
{
	if (shot.weapon==Weapon::None) return;
	const float travel = shot.Range();
	if (travel<=0 || !std::isfinite(travel)) return;
	if (shot.weapon!=Weapon::Frag && shot.weapon!=Weapon::Flame)
	{
		flashes[nextFlash] = {shot.origin,.072f,shot.shell ? .99f : .35f};
		nextFlash = (nextFlash+1)%flashes.size();
	}
	projectiles.push_back({shot,shot.origin,shot.origin,travel});
}

void Mission::HitVehicle(Tank& vehicle, Team attacker, int damage)
{
	if (!vehicle.armor || vehicle.team==attacker) return;
	if (vehicle.Collector() || vehicle.Builder())
		Warn(unsigned(vehicle.team),vehicle.Collector() ? Alarm::Truck : Alarm::Dozer,vehicle.patrol.position);
	vehicle.attacker = attacker;
	vehicle.Damage(damage);
}

struct HitDamage
{
	int infantry = 1, armor = 1, building = 1;
	int splash{}, armorSplash{};
};

static HitDamage DamageFor(const ShotEffects::Projectile& shot)
{
	if (shot.shell) return {4,5,15,6,4};
	switch (shot.weapon)
	{
	case Weapon::Missile: return {2,2,6,3,2};
	case Weapon::Bazooka: return {1,10,24,6,4};
	case Weapon::Mortar: return {1,1,18,6,4};
	case Weapon::Frag: return {1,1,10,6,4};
	case Weapon::M60: return {2,1,2};
	case Weapon::Sidearm: return {2};
	case Weapon::Sniper: return {4};
	default: return {};
	}
}

void ShotEffects::Update(Mission& mission, float seconds)
{
	auto& map = mission.map;
	impacts.clear();
	for (auto& fx : flashes) if (fx.life>0) fx.life -= seconds;
	for (auto& fx : bursts)
		if (fx.blast.radius>0 && (fx.age+=seconds)>=fx.blast.Lifetime()) fx.blast.radius = 0;
	for (auto& mark : marks) if (mark.life>0) mark.life -= seconds;
	for (auto& projectile : projectiles)
	{
		projectile.age += seconds;
		projectile.previous = projectile.position;
		if (mission.armies[unsigned(projectile.team)].eliminated)
		{
			projectile.remaining = 0;
			continue;
		}
		const auto& spec = Spec(projectile.weapon);
		const float radius = projectile.shell ? 4.2f : spec.radius;
		const float distance = std::min(spec.speed * seconds, projectile.remaining);
		const auto step = Travel(spec,projectile.direction,distance);
		// Sweep only this tick's travel so thin walls still stop the projectile.
		std::optional<std::size_t> body;
		ArmyMen* target = nullptr;
		auto hit = Trace(mission,projectile.position,step,projectile.team,projectile.source,target,&body);
		const bool hurt = target!=nullptr;
		// A manual explosive still detonates at its sight limit. Crossing
		// the yard boundary silently retires a miss, without a phantom hit.
		if (!hit && radius && !projectile.CrossesYard() && projectile.remaining<=distance) hit = 1.f;
		if (hit)
		{
			const auto damage = DamageFor(projectile);
			if (target)
			{
				target->attacker = projectile.team;
				target->lastHit = projectile.direction * (projectile.shell ? 6.f : 3.f);
				for (int i=0;i<damage.infantry;++i) target->Hit();
			}
			else if (body)
			{
				for (const auto& tank : map.tanks)
					if ((*body == tank.hull || *body == tank.turret) && projectile.team != tank.actor->team)
					{
						if (projectile.shell || projectile.weapon==Weapon::Bazooka)
							tank.actor->Impulse(projectile.direction*(projectile.shell ? 2900.f : 1700.f),
								projectile.position+step*(*hit));
						mission.HitVehicle(*tank.actor,projectile.team,damage.armor);
						break;
					}
			}

			projectile.position = projectile.position + step * *hit;
			// Fire spreads to exposed infantry. Only explosive rounds
			// damage nearby armor or structures and produce a blast.
			const bool flame = projectile.weapon==Weapon::Flame;
			const float blast = flame ? 0.f : radius;
			const auto point = projectile.position - projectile.direction*.08f;
			if ((body && !target) || blast)
				mission.Strike(projectile.team,target ? std::nullopt : body,point,damage.building,blast);
			if (radius)
				mission.Splash(projectile.team,point,radius,damage.splash,damage.armorSplash);
			projectile.remaining = 0.0f;
			if (blast) Explode({point,blast});
			else
			{
				flashes[nextFlash] = {point,.095f,flame ? radius*.34f : .29f};
				nextFlash = (nextFlash+1)%flashes.size();
			}
			impacts.push_back({projectile.position,hurt,flame,0,blast});
		}
		else
		{
			projectile.position = projectile.position + step;
			projectile.remaining -= distance;
		}
	}
	std::erase_if(projectiles,[](const Projectile& p) { return p.remaining<=0; });
}

// An obstruction absorbs the splash. A vehicle's own collider is a valid
// hit, so the ray may stop on either hull or turret. A demolition robot
// ignores its own hull and only affects ground targets.
void Mission::Splash(Team side, simplegl::Vec3 point, float radius, int damage, int armorDamage,
	std::span<const std::size_t> groundSource)
{
	const auto hit = [&](ArmyMen& unit) {
		if (!unit.health || unit.team==side) return;
		const auto delta = unit.character.feet()+simplegl::Vec3{0,.8f,0}-point;
		const float d2 = dot(delta,delta);
		if (d2>=radius*radius || map.physics.cast_ray(point,delta,nullptr,groundSource)) return;
		const float d = std::sqrt(d2);
		unit.attacker = side;
		unit.lastHit = delta*(5.f/std::max(d,.1f));
		const int wounds = int(float(damage)*(1-d/radius))+1;
		for (int i=0;i<wounds;++i) unit.Hit();
	};
	for (auto* unit : map.units) if (unit->Active()) hit(*unit);
	for (auto& pilot : pilots) if (!pilot->mounted) hit(*pilot);
	if (!armorDamage) return;
	for (auto& vehicle : map.tanks)
	{
		auto& actor = *vehicle.actor;
		if (!actor.armor || actor.team==side || (!groundSource.empty() && actor.Airborne())) continue;
		const auto delta = actor.patrol.position+simplegl::Vec3{0,1,0}-point;
		if (dot(delta,delta)>radius*radius) continue;
		std::optional<std::size_t> blocker;
		if (map.physics.cast_ray(point,delta,&blocker,groundSource) && blocker!=vehicle.hull && blocker!=vehicle.turret) continue;
		HitVehicle(actor,side,armorDamage);
		if (actor.armor && armorDamage>4)
			actor.Impulse({0,2100,0},point);
	}
}
