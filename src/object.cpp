#include "object.hpp"

#include <cmath>

void DrawContext::DrawMesh(const simplegl::Mesh3D& mesh, const simplegl::Mat4& transform,
	simplegl::Color tint, bool cull_back_faces) const
{
	renderer.draw_lit(mesh, transform, view_projection, eye, light, tint, cull_back_faces);
}

Patrol::Patrol(simplegl::Vec3 start, PatrolArea bounds, float move_speed) :
	previous(start), position(start), target(start), area(bounds), speed(move_speed)
{
}

void Patrol::Update(float seconds, std::minstd_rand& random)
{
	previous = position;
	if (position == target)
	{
		target.x = std::uniform_real_distribution<float>(area.min_x, area.max_x)(random);
		target.z = std::uniform_real_distribution<float>(area.min_z, area.max_z)(random);
		heading = std::atan2(target.x - position.x, target.z - position.z);
	}

	const auto offset = target - position;
	const float distance = std::sqrt(simplegl::dot(offset, offset));
	const float step = speed * seconds;
	// Snap to the waypoint if the next step reaches it, so short paths never overshoot.
	position = distance <= step ? target : position + offset * (step / distance);
}

simplegl::Mat4 Patrol::Transform(float interpolation, simplegl::Vec3 size) const
{
	const auto interpolated_position = previous + (position - previous) * interpolation;
	return simplegl::translation(interpolated_position) * simplegl::rotation_y(heading) * simplegl::scaling(size);
}

void Object::Update(float, std::minstd_rand&)
{
	// Static props change state through interactions and have no per-tick movement.
}

PetrolBarrel::PetrolBarrel(simplegl::Vec3 start, const simplegl::Mesh3D& intact_model,
	const simplegl::Mesh3D& destroyed_model) :
	Object(start), intact_mesh(intact_model), destroyed_mesh(destroyed_model)
{
}

void PetrolBarrel::Destroy() noexcept
{
	state = State::Destroyed;
}

void PetrolBarrel::Draw(const DrawContext& context) const
{
	const auto& mesh = state == State::Destroyed ? destroyed_mesh : intact_mesh;
	// The damaged barrel includes cutout, two-sided geometry.
	context.DrawMesh(mesh, simplegl::translation(position), {}, false);
}
