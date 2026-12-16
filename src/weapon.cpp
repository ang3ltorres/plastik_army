#include "weapon.hpp"

#include "map.hpp"

#include <algorithm>
#include <cmath>

void ShotEffects::Add(const Shot& shot)
{
	projectiles[next] = {shot.origin, shot.origin, shot.direction, Shot::range};
	next = (next + 1) % projectiles.size();
}

void ShotEffects::Update(Map& map, float seconds, bool apply_damage)
{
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
		auto hit = map.Physics().cast_ray(projectile.position, step);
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
		if (hit)
		{
			if (target && apply_damage) target->Hit();
			projectile.position = projectile.position + step * *hit;
			projectile.remaining = 0.0f;
			projectile.impact_time = 0.12f;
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
		const float travel = Shot::range - projectile.remaining - simplegl::dot(projectile.position - head, axis);
		const float length = std::clamp(travel, 0.0f, 0.65f);
		if (length < 0.001f) continue;
		const auto line = axis * length;
		const auto tail = head - line;
		const auto reference = std::abs(axis.y) < 0.95f ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
		auto side = simplegl::cross(reference, axis);
		side = side * (0.045f / std::sqrt(simplegl::dot(side, side)));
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

void WeaponView::Draw(simplegl::Renderer& renderer, simplegl::Renderer3D& scene, Weapon equipped, float aspect, bool aiming) const
{
	if (equipped == Weapon::None) return;

	// Use camera space and a fresh depth buffer so walls cannot hide the held model.
	renderer.clear_depth();
	const auto projection = simplegl::perspective(aiming ? 0.86f : 1.06f, aspect, 0.03f, 4.0f);
	const auto model = aiming ? simplegl::translation({0.0f, -0.04f, -0.57f})
		: simplegl::translation({0.25f, -0.255f, -0.62f}) * simplegl::rotation_y(0.22f);
	constexpr simplegl::PhongLighting light{
		.toward_light = {-0.5f, 0.8f, 0.6f},
		.ambient = 0.62f,
		.diffuse = 0.68f,
		.specular = 0.32f,
		.shininess = 14.0f
	};
	scene.draw_lit(rifle, model, projection, {}, light, {}, true);
}

void WeaponView::DrawHeld(const DrawContext& context, Weapon equipped, const simplegl::Mat4& body, float width) const
{
	if (equipped != Weapon::Rifle) return;

	// Mount the rifle alongside the right shoulder with its muzzle facing forward (-Z).
	const auto mount = simplegl::translation({width * 0.5f + 0.12f, 1.17f, -0.25f});
	context.DrawMesh(rifle, body * mount * simplegl::scaling({0.85f, 0.85f, 0.85f}));
}
