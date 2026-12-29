#include "weapon.hpp"

#include "mission.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

float Shot::Range(float extent) const
{
	if (!CrossesYard()) return tower ? towerRange : Ballistics().range;

	// Clip once at launch. A near-vertical shot also leaves the playable
	// volume, even if it would never cross a side of the yard.
	const auto exit = [extent](float start, float axis) {
		if (axis==0) return std::numeric_limits<float>::infinity();
		return (std::copysign(extent,axis)-start)/axis;
	};
	const float edge = std::min(exit(origin.x,direction.x),exit(origin.z,direction.z));
	const auto& spec = Ballistics();
	if (!spec.FiresInArc()) return std::min(edge,exit(origin.y,direction.y));
	// A lob comes back down. The positive root is its time to the bottom
	// of the world, expressed as travel at the original muzzle speed.
	const float vy = spec.speed*direction.y;
	const float fall = (vy+std::sqrt(vy*vy+2*spec.gravity*(origin.y+extent)))/spec.gravity;
	return std::min(edge,fall*spec.speed);
}

// No character moves between round sweeps in the same tick. Cache their
// capsules once, but recheck casualties before accepting a hit. A pilot
// replaces a parked soldier, so there is at most one entry per roster slot.
struct ShotTargets
{
	struct Soldier { ArmyMen* unit; simplegl::Vec3 feet; float height; };
	Mission& mission;
	std::array<Soldier,maxArmies*Mission::teamSize> soldiers;
	unsigned count{};

	explicit ShotTargets(Mission& world) : mission(world)
	{
		const auto add = [&](ArmyMen& unit) {
			soldiers[count++] = {&unit,unit.character.feet(),ArmyMen::StanceFor(unit.motion).capsule.height};
		};
		for (auto* unit : world.map.units)
			if (unit->Active()) add(*unit);
		for (auto& pilot : world.pilots)
			if (pilot->health && !pilot->mounted) add(*pilot);
	}

	// Chase sight, ballistic previews and live rounds use the same trace.
	std::optional<float> Trace(const Shot& shot, simplegl::Vec3 origin, simplegl::Vec3 step,
		ArmyMen** target = nullptr, std::optional<std::size_t>* body = nullptr) const
	{
		auto hit = mission.map.physics.cast_ray(origin,step,body,shot.source.Excluded());
		const auto center = origin+step*.5f;
		const float halfX = std::abs(step.x)*.5f+.31f, halfZ = std::abs(step.z)*.5f+.31f;
		const float length2 = std::max(1e-8f,step.x*step.x+step.z*step.z);
		for (auto& [unit,feet,height] : std::span(soldiers).first(count))
		{
			// Reject distant capsules before loading the actor or doing a division.
			if (std::abs(center.x-feet.x)>halfX || std::abs(center.z-feet.z)>halfZ) continue;
			if (unit->team==shot.team || !unit->health || mission.armies[unsigned(unit->team)].eliminated) continue;
			const auto local = origin-feet;
			const float t = std::clamp(-(local.x*step.x+local.z*step.z)/length2,0.f,1.f);
			const auto point = local+step*t;
			if ((hit && t>=*hit) || point.y<0 || point.y>height || point.x*point.x+point.z*point.z>.09f) continue;
			hit = t;
			if (target) *target = unit;
		}
		return hit;
	}
};

// Integrate displacement exactly over the segment and update the tangent.
// Distance here measures time at the original muzzle speed.
static simplegl::Vec3 Travel(const WeaponSpec& spec, simplegl::Vec3& direction, float distance)
{
	const float drop = spec.gravity*distance/(spec.speed*spec.speed);
	const auto step = (direction-simplegl::Vec3{0,.5f*drop,0})*distance;
	direction.y -= drop;
	return step;
}

// Only a visible impact can guide the gunner or receive a squad order.
// Cache the targets once. Cannon previews use three ticks per sweep,
// keeping the arc within 4 mm of the shell while limiting ray casts.
std::optional<simplegl::Vec3> Shot::SightHit(Mission& mission, float distance) const
{
	const ShotTargets targets(mission);
	const auto& spec = Ballistics();
	const float stride = shell ? spec.speed*.05f : distance;
	auto point = origin, tangent = direction;
	while (distance>0)
	{
		const float length = std::min(stride,distance);
		const auto step = shell ? Travel(spec,tangent,length) : tangent*length;
		if (const auto hit = targets.Trace(*this,point,step))
		{
			point = point+step*(*hit);
			if (mission.vision[unsigned(team)].Visible(point)) return point;
			return {};
		}
		point = point+step;
		distance -= length;
	}
	return {};
}

simplegl::Vec3 Shot::AimPoint(Mission& mission) const
{
	const float distance = Range(mission.map.yard.extent);
	if (const auto hit = SightHit(mission,distance)) return *hit;
	auto tangent = direction;
	return origin+(shell ? Travel(cannon,tangent,distance) : direction*distance);
}

Trajectory::Trajectory(Mission& mission, const Shot& shot)
{
	const auto& spec = shot.Ballistics();
	auto direction = shot.direction, point = shot.origin;
	float left = shot.Range(mission.map.yard.extent);
	const ShotTargets targets(mission);
	while (left>0 && count<points.size())
	{
		const float distance = std::min(left,spec.speed*.1f);
		const auto step = Travel(spec,direction,distance);
		const auto hit = targets.Trace(shot,point,step);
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
	const float travel = shot.Range(extent);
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
	const auto kind = vehicle.Collector() ? Alarm::Truck : vehicle.Builder() ? Alarm::Dozer : Alarm::Squad;
	Warn(unsigned(vehicle.team),kind,vehicle.patrol.position);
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
	for (auto& fx : clashes) if (fx.life>0) fx.life -= seconds;
	for (auto& fx : bursts)
		if (fx.blast.radius>0 && (fx.age+=seconds)>=fx.blast.Lifetime()) fx.blast.radius = 0;
	for (auto& mark : marks) if (mark.life>0) mark.life -= seconds;
	if (projectiles.empty()) return;
	const ShotTargets targets(mission);
	for (auto& projectile : projectiles)
	{
		projectile.age += seconds;
		projectile.previous = projectile.position;
		if (mission.armies[unsigned(projectile.team)].eliminated)
		{
			projectile.remaining = 0;
			continue;
		}
		const auto& spec = projectile.Ballistics();
		const float radius = spec.radius;
		const float distance = std::min(spec.speed * seconds, projectile.remaining);
		const auto step = Travel(spec,projectile.direction,distance);
		// Sweep only this tick's travel so thin walls still stop the projectile.
		std::optional<std::size_t> body;
		ArmyMen* target = nullptr;
		auto hit = targets.Trace(projectile,projectile.position,step,&target,&body);
		const bool hurt = target!=nullptr;
		// A manual explosive still detonates at its sight limit. Crossing
		// the yard boundary silently retires a miss, without a phantom hit.
		if (!hit && radius!=0 && !projectile.CrossesYard() && projectile.remaining<=distance) hit = 1.f;
		if (hit)
		{
			const auto damage = DamageFor(projectile);
			unsigned units = 0, sites = 0;
			if (target)
			{
				units |= 1u<<unsigned(target->team);
				mission.Warn(unsigned(target->team),Alarm::Squad,target->character.feet());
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
						if (tank.actor->armor) units |= 1u<<unsigned(tank.actor->team);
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
			if ((body && !target) || blast!=0)
				sites = mission.Strike(projectile.team,target ? std::nullopt : body,point,damage.building,blast);
			if (radius!=0)
				units |= mission.Splash(projectile.team,point,radius,damage.splash,damage.armorSplash);
			if (units || sites) mission.ReportFire(projectile,point,units,sites);
			projectile.remaining = 0.0f;
			if (blast!=0) Explode({point,blast});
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
unsigned Mission::Splash(Team side, simplegl::Vec3 point, float radius, int damage, int armorDamage,
	std::span<const std::size_t> groundSource)
{
	unsigned sides = 0;
	const auto hit = [&](ArmyMen& unit) {
		if (!unit.health || unit.team==side) return;
		const auto delta = unit.character.feet()+simplegl::Vec3{0,.8f,0}-point;
		const float d2 = dot(delta,delta);
		// An air strike may be centered exactly on a target. With no
		// distance to cover there is no intervening obstacle to test.
		if (d2>=radius*radius || (d2>.000001f && map.physics.cast_ray(point,delta,nullptr,groundSource))) return;
		const float d = std::sqrt(d2);
		sides |= 1u<<unsigned(unit.team);
		Warn(unsigned(unit.team),Alarm::Squad,unit.character.feet());
		unit.attacker = side;
		unit.lastHit = delta*(5.f/std::max(d,.1f));
		const int wounds = int(float(damage)*(1-d/radius))+1;
		for (int i=0;i<wounds;++i) unit.Hit();
	};
	for (auto* unit : map.units) if (unit->Active()) hit(*unit);
	for (auto& pilot : pilots) if (!pilot->mounted) hit(*pilot);
	if (!armorDamage) return sides;
	for (auto& vehicle : map.tanks)
	{
		auto& actor = *vehicle.actor;
		if (!actor.armor || actor.team==side || (!groundSource.empty() && actor.Airborne())) continue;
		const auto delta = actor.patrol.position+simplegl::Vec3{0,1,0}-point;
		const float d2 = dot(delta,delta);
		if (d2>radius*radius) continue;
		std::optional<std::size_t> blocker;
		if (d2>.000001f && map.physics.cast_ray(point,delta,&blocker,groundSource) && blocker!=vehicle.hull && blocker!=vehicle.turret) continue;
		sides |= 1u<<unsigned(actor.team);
		HitVehicle(actor,side,armorDamage);
		if (actor.armor && armorDamage>4)
			actor.Impulse({0,2100,0},point);
	}
	return sides;
}
