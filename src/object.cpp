#include "object.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using simplegl::Vec3;

void Object::Update(float, std::minstd_rand&)
{
	// Static props have no per-tick movement.
}

PetrolBarrel::PetrolBarrel(Vec3 start, const simplegl::Mesh3D& intact_model,
	const simplegl::Mesh3D& destroyed_model, const simplegl::Mesh3D& particle_model) :
	Object(start), intact_mesh(intact_model), destroyed_mesh(destroyed_model), particle(particle_model)
{
}

std::optional<float> PetrolBarrel::ShotIntersection(Vec3 start, Vec3 step) const
{
	if (phase > 0) return {};

	// Clip this tick's segment against the five sides and caps of GLB root "0".
	// Each plane keeps points where dot(normal, local_position) <= limit.
	struct Plane { Vec3 normal; float limit; };
	static constexpr Plane planes[] = {
		{{0, 1, 0}, 1.2f}, {{0, -1, 0}, 0}, {{-1, 0, 0}, 0.3f},
		{{4, 0, 3}, 1.6f}, {{4, 0, -3}, 1.6f}, {{-1, 0, 2}, 0.7f}, {{-1, 0, -2}, 0.7f}
	};

	const auto local = start - position;
	float enter = 0, exit = 1;
	for (const auto& [normal, limit] : planes)
	{
		const float gap = limit - simplegl::dot(normal, local);
		const float travel = simplegl::dot(normal, step);
		if (travel < 0) enter = std::max(enter, gap / travel);
		else if (travel > 0) exit = std::min(exit, gap / travel);
		else if (gap < 0) return {};
		if (enter > exit) return {};
	}
	return enter;
}

void PetrolBarrel::Hit()
{
	if (phase == 0 && ++hits == hits_to_destroy) Explode();
}

void PetrolBarrel::Explode() noexcept
{
	if (phase == 0) phase = 0.01f;
}

void PetrolBarrel::Destroy() noexcept
{
	phase = 1.0f;
}

void PetrolBarrel::Update(float seconds, std::minstd_rand&)
{
	if (phase > 0 && phase < 1) phase = std::min(1.0f, phase + seconds / 0.45f);
}

ActorPose PetrolBarrel::NetworkPose() const
{
	return {.position = position, .phase = phase};
}

void PetrolBarrel::SetNetworkPose(const ActorPose& pose)
{
	// The host counts hits. Clients only need the current animation phase.
	phase = pose.phase;
}

void PetrolBarrel::Draw(const DrawContext& context) const
{
	context.DrawMesh(phase == 0 ? intact_mesh : destroyed_mesh, simplegl::translation(position), {}, false);
	if (phase <= 0 || phase >= 1) return;

	// Reuse the shared cube for a short flash and a ring of rising embers.
	const auto center = position + Vec3{0.05f, 0.55f, 0};
	const auto draw = [&](Vec3 point, float size, simplegl::Color color) {
		const auto model = simplegl::translation(point - Vec3{0, size * 0.5f, 0}) * simplegl::scaling({size, size, size});
		context.renderer.draw(particle, context.view_projection * model, color);
	};
	if (phase < 0.5f) draw(center, 1.1f * (1 - 2 * phase), {255, 222, 90});
	for (int i = 0; i < 10; ++i)
	{
		const float angle = static_cast<float>(i) * std::numbers::pi_v<float> / 5;
		const float rise = (i % 2 ? 2.8f : 1.6f) - 1.9f * phase;
		const Vec3 offset{std::cos(angle), rise, std::sin(angle)};
		draw(center + offset * phase, 0.32f * (1 - phase), {255, 100, 20});
	}
}
