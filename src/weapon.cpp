#include "weapon.hpp"

#include "map.hpp"

#include <algorithm>
#include <cmath>

void ShotEffects::Add(const Shot& shot)
{
	projectiles[next] = {shot.origin, shot.origin, shot.direction, shot.shell ? 300.f : Shot::range, 0, shot.team, shot.shell};
	next = (next + 1) % projectiles.size();
}

void ShotEffects::Update(Map& map, float seconds, bool apply_damage, Player& player,
	std::span<const PlayerTarget> remotes)
{
	impact_count = 0;
	for (auto& projectile : projectiles)
	{
		if (projectile.remaining <= 0.0f)
		{
			if (projectile.impact_time > 0.0f) projectile.impact_time -= seconds;
			continue;
		}

		projectile.previous = projectile.position;
		const float distance = std::min(Shot::speed * seconds, projectile.remaining);
		const auto step = projectile.direction * distance;
		// Sweep only this tick's travel so thin walls still stop the projectile.
		std::optional<std::size_t> body;
		auto hit = map.Physics().cast_ray(projectile.position, step, &body);
		WorldEntity* target = nullptr;
		for (const auto& entity : map.Entities())
		{
			const auto fraction = entity->ShotIntersection(projectile.position, step);
			if (fraction && (!hit || *fraction < *hit))
			{
				hit = fraction;
				target = entity.get();
			}
		}
		// Clip the swept bullet against the nearest opposing soldier.
		const auto intersect = [&](Team team, simplegl::Vec3 feet, float height) {
			if (team == projectile.team) return false;
			const auto local = projectile.position - feet;
			const float t = std::clamp(-(local.x*step.x + local.z*step.z) /
				std::max(1e-8f, step.x*step.x + step.z*step.z), 0.f, 1.f);
			const auto point = local + step*t;
			if ((hit && t >= *hit) || point.y < 0 || point.y > height ||
				point.x*point.x + point.z*point.z > 0.09f) return false;
			hit = t;
			return true;
		};
		bool hurt = false;
		std::size_t remote_slot = 0;
		for (auto* unit : map.units)
		{
			if (!unit->Active() || !intersect(unit->team, unit->character.feet(),
				ArmyMen::StanceFor(unit->motion).capsule.height)) continue;
			target = unit;
			hurt = true;
		}
		for (const auto& remote : remotes)
		{
			if (!intersect(remote.team, remote.feet, remote.height)) continue;
			target = nullptr;
			body.reset();
			hurt = true;
			remote_slot = remote.slot;
		}
		if (player.health && !player.mounted && intersect(player.team, player.character.feet(),
			ArmyMen::StanceFor(player.motion).capsule.height))
		{
			target = &player;
			hurt = true;
			remote_slot = 0;
		}
		if (hit)
		{
			if (apply_damage && target)
			{
				if (hurt) static_cast<ArmyMen*>(target)->lastHit = projectile.direction * (projectile.shell ? 6.f : 3.f);
				const int damage = projectile.shell ? (hurt ? ArmyMen::full_health : 5) : 1;
				for (int i = 0; i < damage; ++i) target->Hit();
			}
			else if (apply_damage && body)
			{
				for (const auto& tank : map.tanks)
					if ((*body == tank.hull || *body == tank.turret) && projectile.team != tank.actor->team)
						tank.actor->Damage(projectile.shell ? 5 : 1);
			}

			projectile.position = projectile.position + step * *hit;
			projectile.remaining = 0.0f;
			projectile.impact_time = 0.12f;
			if (apply_damage) impacts[impact_count++] = {projectile.position, hurt, projectile.shell, remote_slot};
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
			constexpr Vec3 spark_size{0.11f, 0.11f, 0.11f};
			const auto point = projectile.position - axis * 0.035f - Vec3{0, spark_size.y * 0.5f, 0};
			const auto spark = simplegl::translation(point) * simplegl::scaling(spark_size);
			context.renderer.draw(cube, context.view_projection * spark, {255, 233, 153});
		}
		if (projectile.remaining <= 0.0f) continue;

		const auto head = projectile.previous + (projectile.position - projectile.previous) * context.interpolation;
		const float travel = (projectile.shell ? 300.f : Shot::range) - projectile.remaining - simplegl::dot(projectile.position - head, axis);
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

WeaponView::WeaponView(simplegl::Renderer3D& scene, const char* rifle_path) :
	rifle(scene.create_mesh(simplegl::load_gltf(rifle_path, {.load_normals = true, .load_textures = true})))
{
}

void WeaponView::Draw(simplegl::Renderer& renderer, simplegl::Renderer3D& scene, Weapon equipped, float aspect, bool aiming, simplegl::Vec3 sway, float recoil) const
{
	if (equipped == Weapon::None) return;

	// Use camera space and a fresh depth buffer so walls cannot hide the held model.
	renderer.clear_depth();
	const auto projection = simplegl::perspective(aiming ? 0.86f : 1.06f, aspect, 0.03f, 4.0f);
	const auto rest = aiming ? simplegl::translation({0.0f, -0.04f, -0.57f})
		: simplegl::translation({0.25f, -0.255f, -0.62f}) * simplegl::rotation_y(0.22f);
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
	scene.draw_lit(rifle, model, projection, {}, light, {}, true);
}

void WeaponView::DrawHeld(const DrawContext& context, Weapon equipped, const simplegl::Mat4& body) const
{
	if (equipped != Weapon::Rifle) return;

	// Match the grip and forearm of the soldier's baked pose.
	static const auto mount = simplegl::translation({0.043f, 1.28f, -0.37f})
		* simplegl::rotation_y(0.41f) * simplegl::scaling({0.85f, 0.85f, 0.85f});
	context.DrawMesh(rifle, body * mount);
}
