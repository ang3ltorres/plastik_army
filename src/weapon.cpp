#include "weapon.hpp"

#include "mission.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>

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
	// Prefer expired slots even when a slow mortar shell outlives its peers.
	for (std::size_t i=0;i<capacity && projectiles[next].remaining>0;++i)
		next = (next+1)%capacity;
	if (shot.weapon!=Weapon::Frag && shot.weapon!=Weapon::Flame)
	{
		flashes[nextFlash] = {shot.origin,.072f,shot.shell ? .99f : .35f};
		nextFlash = (nextFlash+1)%flashes.size();
	}
	projectiles[next] = {shot.origin, shot.origin, shot.direction, shot.Range(), 0, shot.team, shot.shell, shot.weapon, shot.source};
	next = (next + 1) % projectiles.size();
}

void Mission::HitVehicle(Tank& vehicle, Team attacker, int damage)
{
	if (!vehicle.armor || vehicle.team==attacker) return;
	if (vehicle.Collector() || vehicle.Builder())
		Warn(unsigned(vehicle.team),vehicle.Collector() ? Alarm::Truck : Alarm::Dozer,vehicle.patrol.position);
	vehicle.attacker = attacker;
	vehicle.Damage(damage);
}

void ShotEffects::Update(Mission& mission, float seconds)
{
	auto& map = mission.map;
	impact_count = 0;
	for (auto& fx : flashes) if (fx.life>0) fx.life -= seconds;
	for (auto& fx : bursts)
		if (fx.blast.radius>0 && (fx.age+=seconds)>=1.55f) fx.blast.radius = 0;
	for (auto& projectile : projectiles)
	{
		if (projectile.remaining<=0) continue;
		projectile.age += seconds;
		projectile.previous = projectile.position;
		if (mission.armies[unsigned(projectile.team)].eliminated)
		{
			projectile.remaining = 0;
			continue;
		}
		const auto& spec = Spec(projectile.weapon);
		const float radius = projectile.shell ? 4.2f : spec.blast;
		const float distance = std::min(spec.speed * seconds, projectile.remaining);
		const auto step = Travel(spec,projectile.direction,distance);
		// Sweep only this tick's travel so thin walls still stop the projectile.
		std::optional<std::size_t> body;
		ArmyMen* target = nullptr;
		auto hit = Trace(mission,projectile.position,step,projectile.team,projectile.source,target,&body);
		const bool hurt = target!=nullptr;
		if (!hit && radius && projectile.remaining <= distance) hit = 1.f;
		if (hit)
		{
			if (target)
			{
				target->attacker = projectile.team;
				target->lastHit = projectile.direction * (projectile.shell ? 6.f : 3.f);
				const int damage = projectile.shell || projectile.weapon==Weapon::Sniper ? 4 :
					projectile.weapon==Weapon::M60 || projectile.weapon==Weapon::Sidearm ? 2 : 1;
				for (int i = 0; i < damage; ++i) target->Hit();
			}
			else if (body)
			{
				for (const auto& tank : map.tanks)
					if ((*body == tank.hull || *body == tank.turret) && projectile.team != tank.actor->team)
					{
						if (projectile.shell || projectile.weapon==Weapon::Bazooka)
							tank.actor->Impulse(projectile.direction*(projectile.shell ? 2900.f : 1700.f),
								projectile.position+step*(*hit));
						mission.HitVehicle(*tank.actor,projectile.team,
							projectile.shell ? 5 : projectile.weapon == Weapon::Bazooka ? 10 : 1);
						break;
					}
			}

			projectile.position = projectile.position + step * *hit;
			if (body || radius)
			{
				const int damage = projectile.shell ? 15 : projectile.weapon==Weapon::Bazooka ? 24 :
					projectile.weapon==Weapon::Mortar ? 18 : projectile.weapon==Weapon::Frag ? 10 :
					projectile.weapon==Weapon::M60 ? 2 : 1;
				mission.Strike(projectile.team,target ? std::nullopt : body,
					projectile.position-projectile.direction*.08f,damage,radius);
			}
			if (radius)
				mission.Splash(projectile.team,projectile.position-projectile.direction*.08f,
					radius,projectile.weapon==Weapon::Flame ? 0 : 6,radius>=2 ? 4 : 0);
			projectile.remaining = 0.0f;
			const auto point = projectile.position - projectile.direction*.08f;
			if (radius>=2.f) Explode({point,radius});
			else
			{
				flashes[nextFlash] = {point,.095f,projectile.weapon==Weapon::Flame ? .62f : .29f};
				nextFlash = (nextFlash+1)%flashes.size();
			}
			impacts[impact_count++] = {projectile.position,hurt,projectile.shell,0,radius};
		}
		else
		{
			projectile.position = projectile.position + step;
			projectile.remaining -= distance;
		}
	}
}

WeaponView::WeaponView(simplegl::Renderer3D& scene, const char* rifle_path)
{
	const auto folder = std::filesystem::path(rifle_path).parent_path();
	for (unsigned i=1; i<meshes.size(); ++i)
	{
		if (i == unsigned(Weapon::Auto) || i == unsigned(Weapon::Sniper) || i==unsigned(Weapon::Sidearm)) continue;
		const auto path = folder / (std::string(arsenal[i].mesh)+".glb");
		auto data = simplegl::load_gltf(path.c_str(), {.load_normals = true, .load_textures = true});
		meshes[i] = CreateTeamMesh(scene,data);
	}
}

void WeaponView::DrawHeld(const DrawContext& context, Weapon equipped, simplegl::Color tint, const simplegl::Mat4& body) const
{
	if (equipped == Weapon::None) return;

	// Match the grip and forearm of the soldier's baked pose.
	static const auto mount = simplegl::translation({0.043f, 1.28f, -0.37f})
		* simplegl::rotation_y(0.41f) * simplegl::scaling({0.85f, 0.85f, 0.85f});
	context.DrawMesh(meshes[unsigned(equipped == Weapon::Auto || equipped == Weapon::Sniper || equipped==Weapon::Sidearm ? Weapon::Rifle : equipped)], body * mount, tint, false);
}

// An obstruction absorbs the splash. A vehicle's own collider is a valid
// hit, so the ray may stop on either hull or turret. Flying aircraft clear
// a ground blast by altitude without a separate immunity rule.
void Mission::Splash(Team side, simplegl::Vec3 point, float radius, int damage, int armorDamage)
{
	const auto hit = [&](ArmyMen& unit) {
		if (!unit.health || unit.team==side) return;
		const auto delta = unit.character.feet()+simplegl::Vec3{0,.8f,0}-point;
		const float d2 = dot(delta,delta);
		if (d2>=radius*radius || map.physics.cast_ray(point,delta)) return;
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
		if (!actor.armor || actor.team==side) continue;
		const auto delta = actor.patrol.position+simplegl::Vec3{0,1,0}-point;
		if (dot(delta,delta)>radius*radius) continue;
		std::optional<std::size_t> blocker;
		if (map.physics.cast_ray(point,delta,&blocker) && blocker!=vehicle.hull && blocker!=vehicle.turret) continue;
		HitVehicle(actor,side,armorDamage);
		if (actor.armor && armorDamage>4)
			actor.Impulse({0,2100,0},point);
	}
}
