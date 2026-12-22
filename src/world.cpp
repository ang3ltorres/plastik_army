#include "world.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

void DrawContext::DrawMesh(const simplegl::Mesh3D& mesh, const simplegl::Mat4& transform,
	simplegl::Color tint, bool cull_back_faces) const
{
	renderer.draw_lit(mesh, transform, view_projection, eye, light, tint, cull_back_faces, fog);
}

Patrol::Patrol(simplegl::Vec3 origin, simplegl::Vec3 destination, float move_speed, float radians_per_second) :
	previous(origin), position(origin), target(origin), start(origin), end(destination), speed(move_speed), turn_speed(radians_per_second)
{
}

void Patrol::Update(float seconds)
{
	previous = position;
	previous_heading = heading;

	const auto offset = target - position;
	const float distance = std::sqrt(simplegl::dot(offset, offset));
	if (distance == 0.0f) return;

	const float target_heading = std::atan2(offset.x, offset.z);
	float throttle = 1;
	if (turn_speed > 0.0f)
	{
		// Ease into the new course while keeping the hull on the cleared segment.
		constexpr float full_turn = 2.0f * std::numbers::pi_v<float>;
		const float difference = std::remainder(target_heading - heading, full_turn);
		const float turn_step = turn_speed * seconds;
		heading = std::remainder(heading + std::clamp(difference, -turn_step, turn_step), full_turn);
		if (std::abs(difference) > turn_step) throttle = std::max(0.f,std::cos(difference));
	}
	else
	{
		heading = previous_heading = target_heading;
	}

	const float step = speed * seconds * throttle;
	// Snap to the waypoint if the next step reaches it, so short paths never overshoot.
	position = distance <= step ? target : position + offset * (step / distance);
}

simplegl::Mat4 Patrol::Transform(float interpolation, simplegl::Vec3 size) const
{
	const auto interpolated_position = previous + (position - previous) * interpolation;
	constexpr float full_turn = 2.0f * std::numbers::pi_v<float>;
	const float interpolated_heading = previous_heading
		+ std::remainder(heading - previous_heading, full_turn) * interpolation;
	return simplegl::translation(interpolated_position) * simplegl::rotation_y(interpolated_heading)
		* simplegl::scaling(size);
}
