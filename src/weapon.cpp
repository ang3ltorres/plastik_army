#include "weapon.hpp"

#include "mission.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>

// Chase sight and live bullets must agree on cover, crew and friendly fire.
static std::optional<float> Trace(Mission& mission, simplegl::Vec3 origin, simplegl::Vec3 step,
	Team team, const Tank* source, std::optional<std::size_t> emplacement,
	ArmyMen*& target, std::optional<std::size_t>* body)
{
	auto& map = mission.map;
	const auto excluded = source ? std::span<const std::size_t>(source->colliders) :
		emplacement ? std::span<const std::size_t>{&*emplacement,1} : std::span<const std::size_t>{};
	auto hit = map.Physics().cast_ray(origin, step, body, excluded);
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
	return origin+ray*Trace(mission,origin,ray,team,source,emplacement,target,nullptr).value_or(1.f);
}

void ShotEffects::Add(const Shot& shot)
{
	projectiles[next] = {shot.origin, shot.origin, shot.direction, shot.Range(), 0, shot.team, shot.shell, shot.weapon, shot.source, shot.emplacement};
	next = (next + 1) % projectiles.size();
}

void ShotEffects::Update(Mission& mission, float seconds)
{
	auto& map = mission.map;
	impact_count = 0;
	for (auto& projectile : projectiles)
	{
		if (projectile.remaining <= 0.0f)
		{
			if (projectile.impact_time > 0.0f) projectile.impact_time -= seconds;
			continue;
		}

		projectile.previous = projectile.position;
		if (mission.armies[unsigned(projectile.team)].eliminated)
		{
			projectile.remaining = 0;
			continue;
		}
		const auto& spec = Spec(projectile.weapon);
		const float distance = std::min(spec.speed * seconds, projectile.remaining);
		projectile.direction.y -= spec.gravity*seconds/spec.speed;
		const auto step = projectile.direction * distance;
		// Sweep only this tick's travel so thin walls still stop the projectile.
		std::optional<std::size_t> body;
		ArmyMen* target = nullptr;
		auto hit = Trace(mission,projectile.position,step,projectile.team,projectile.source,projectile.emplacement,target,&body);
		const bool hurt = target!=nullptr;
		if (!hit && spec.blast && projectile.remaining <= distance) hit = 1.f;
		if (hit)
		{
			if (target)
			{
				target->attacker = projectile.team;
				target->lastHit = projectile.direction * (projectile.shell ? 6.f : 3.f);
				const int damage = projectile.shell ? (hurt ? ArmyMen::full_health : 5) : projectile.weapon == Weapon::Sniper ? 4 : projectile.weapon == Weapon::M60 ? 2 : 1;
				for (int i = 0; i < damage; ++i) target->Hit();
			}
			else if (body)
			{
				for (const auto& tank : map.tanks)
					if ((*body == tank.hull || *body == tank.turret) && projectile.team != tank.actor->team)
						{
							tank.actor->attacker = projectile.team;
							if (projectile.shell || projectile.weapon==Weapon::Bazooka)
								tank.actor->Impulse(projectile.direction*(projectile.shell ? 2900.f : 1700.f),
									projectile.position+step*(*hit));
							tank.actor->Damage(projectile.shell ? 5 : projectile.weapon == Weapon::Bazooka ? 10 : 1);
						}
			}

			projectile.position = projectile.position + step * *hit;
			if (body || spec.blast)
			{
				const int damage = projectile.shell ? 15 : projectile.weapon==Weapon::Bazooka ? 24 :
					projectile.weapon==Weapon::Mortar ? 18 : projectile.weapon==Weapon::Frag ? 10 :
					projectile.weapon==Weapon::M60 ? 2 : 1;
				mission.Strike(projectile.team,target ? std::nullopt : body,
					projectile.position-projectile.direction*.08f,damage,spec.blast);
			}
			if (spec.blast)
			{
				const auto blast = projectile.position - projectile.direction*.08f;
				const auto splash = [&](ArmyMen& unit) {
					if (!unit.health || unit.team == projectile.team) return;
					const auto delta = unit.character.feet()+simplegl::Vec3{0,.8f,0}-blast;
					const float d = std::sqrt(simplegl::dot(delta,delta));
					if (d >= spec.blast || map.Physics().cast_ray(blast,delta)) return;
					unit.attacker = projectile.team;
					unit.lastHit = delta*(5.f/std::max(d,.1f));
					const int damage = projectile.weapon == Weapon::Flame ? 1 : int(6*(1-d/spec.blast))+1;
					for (int i=0; i<damage; ++i) unit.Hit();
				};
				for (auto* unit : map.units) if (unit->Active()) splash(*unit);
				for (auto& pilot : mission.pilots) if (!pilot->mounted) splash(*pilot);
				for (auto& vehicle : map.tanks)
				{
					auto& actor = *vehicle.actor;
					if (!actor.armor || actor.team == projectile.team || spec.blast < 2) continue;
					const auto delta = actor.patrol.position+simplegl::Vec3{0,1,0}-blast;
					if (simplegl::dot(delta,delta) > spec.blast*spec.blast) continue;
					std::optional<std::size_t> blocker;
					if (map.Physics().cast_ray(blast,delta,&blocker) && blocker != vehicle.hull && blocker != vehicle.turret) continue;
					actor.attacker = projectile.team;
					actor.Damage(4);
				}
			}
			projectile.remaining = 0.0f;
			projectile.impact_time = 0.12f;
			impacts[impact_count++] = {projectile.position, hurt, projectile.shell};
		}
		else
		{
			projectile.position = projectile.position + step;
			projectile.remaining -= distance;
		}
	}
}

void ShotEffects::Draw(const DrawContext& context, const simplegl::Mesh3D& cube) const
{
	using simplegl::Vec3;
	for (const auto& projectile : projectiles)
	{
		const auto axis = projectile.direction;
		if (projectile.impact_time > 0.0f)
		{
			const float size = .11f+Spec(projectile.weapon).blast*projectile.impact_time*3;
			const Vec3 spark_size{size,size,size};
			const auto point = projectile.position - axis * 0.035f - Vec3{0, spark_size.y * 0.5f, 0};
			const auto spark = simplegl::translation(point) * simplegl::scaling(spark_size);
			context.renderer.draw(cube, context.view_projection * spark, {255, 233, 153});
		}
		if (projectile.remaining <= 0.0f) continue;

		const auto head = projectile.previous + (projectile.position - projectile.previous) * context.interpolation;
		// Keep the near end of a vehicle tracer from filling the sight.
		const auto toEye = context.eye-head;
		if ((projectile.source || projectile.emplacement) && simplegl::dot(toEye,toEye)<16.f) continue;
		if (projectile.weapon == Weapon::Flame)
		{
			const float size = .24f+(14-projectile.remaining)*.056f;
			context.renderer.draw(cube,context.view_projection*simplegl::translation(head)*simplegl::scaling({size,size,size}),{255,91,15});
			continue;
		}
		const float travel = (projectile.shell ? 300.f : Spec(projectile.weapon).range) - projectile.remaining - simplegl::dot(projectile.position - head, axis);
		const float length = std::clamp(travel, 0.0f, projectile.shell ? 0.65f : 0.17f);
		if (length < 0.001f) continue;
		const auto line = axis * length;
		const auto tail = head - line;
		const auto reference = std::abs(axis.y) < 0.95f ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
		auto side = simplegl::cross(reference, axis);
		side = side * ((projectile.shell ? 0.045f : 0.022f) / std::sqrt(simplegl::dot(side, side)));
		const auto normal = simplegl::cross(axis, side);
		// Stretch the unit cube from the short trail's tail to the projectile head.
		const simplegl::Mat4 beam{{normal.x, normal.y, normal.z, 0, line.x, line.y, line.z, 0,
			side.x, side.y, side.z, 0, tail.x, tail.y, tail.z, 1}};
		context.renderer.draw(cube, context.view_projection * beam, {255, 194, 88});
	}
}

WeaponView::WeaponView(simplegl::Renderer3D& scene, const char* rifle_path)
{
	const auto folder = std::filesystem::path(rifle_path).parent_path();
	for (unsigned i=1; i<meshes.size(); ++i)
	{
		if (i == unsigned(Weapon::Auto) || i == unsigned(Weapon::Sniper)) continue;
		const auto path = folder / (std::string(arsenal[i].mesh)+".glb");
		auto data = simplegl::load_gltf(path.c_str(), {.load_normals = true, .load_textures = true});
		meshes[i] = CreateTeamMesh(scene,data);
	}
}

void WeaponView::Draw(simplegl::Renderer& renderer, simplegl::Renderer3D& scene, const simplegl::Mesh3D& arms, Weapon equipped, simplegl::Color tint, float aspect, bool aiming, simplegl::Vec3 sway, float recoil) const
{
	// Use camera space and a fresh depth buffer so walls cannot hide the held model.
	renderer.clear_depth();
	const auto projection = simplegl::perspective(aiming ? 0.86f : 1.06f, aspect, 0.03f, 4.0f);
	const auto rest = aiming ? simplegl::translation({0.0f, -0.19f, -0.79f})
		: simplegl::translation({0.25f, -0.255f, -0.78f}) * simplegl::rotation_y(0.22f);
	// Pull the stock back toward the shoulder as the muzzle rises.
	const auto model = simplegl::translation(sway*(aiming ? 0.2f : 1.f) + simplegl::Vec3{0,0,0.085f*recoil})
		* rest * simplegl::rotation_x(0.115f*recoil);
	constexpr simplegl::PhongLighting light{
		.toward_light = {-0.5f, 0.8f, 0.6f},
		.ambient = 0.62f,
		.diffuse = 0.68f,
		.specular = 0.32f,
		.shininess = 14.0f
	};
	// Invert the third-person grip mount so hands and gun share sway and kick.
	static const auto grip = simplegl::scaling({1.17647f,1.17647f,1.17647f})
		* simplegl::rotation_y(-.41f)*simplegl::translation({-.043f,-1.22f,.31f});
	const auto hands = equipped==Weapon::None ?
		simplegl::translation(sway+simplegl::Vec3{0,-1.41f,-.20f}) : model*grip;
	scene.draw_lit(arms,hands,projection,{},light,tint,false);
	if (equipped==Weapon::None) return;
	const auto& mesh = meshes[unsigned(equipped == Weapon::Auto || equipped == Weapon::Sniper ? Weapon::Rifle : equipped)];
	scene.draw_lit(mesh, model, projection, {}, light, tint, false);
}

void WeaponView::DrawHeld(const DrawContext& context, Weapon equipped, simplegl::Color tint, const simplegl::Mat4& body) const
{
	if (equipped == Weapon::None) return;

	// Match the grip and forearm of the soldier's baked pose.
	static const auto mount = simplegl::translation({0.043f, 1.28f, -0.37f})
		* simplegl::rotation_y(0.41f) * simplegl::scaling({0.85f, 0.85f, 0.85f});
	context.DrawMesh(meshes[unsigned(equipped == Weapon::Auto || equipped == Weapon::Sniper ? Weapon::Rifle : equipped)], body * mount, tint, false);
}
