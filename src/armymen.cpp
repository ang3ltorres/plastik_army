#include "armymen.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

void ArmyMen::DrawAvatar(const DrawContext& context, const simplegl::Mesh3D& mesh, const simplegl::Mat4& body,
	simplegl::Vec3 size, simplegl::Color tint, Weapon equipped)
{
	context.DrawMesh(mesh, body * simplegl::scaling(size), tint);
	context.weapon_view.DrawHeld(context, equipped, body, size.x);
}

Player::Player(simplegl::PhysicsWorld& world, simplegl::Renderer3D& scene, const char* rifle_path) :
	ArmyMen(world, {0, -1, 10}, Team::Ally), weapon_view(scene, rifle_path)
{
}

void Player::Look(float mouse_x, float mouse_y, bool aiming)
{
	const float mouse_sensitivity = 0.0028f * (aiming ? 0.7f : 1.0f);
	constexpr float pitch_limit = 85.0f * std::numbers::pi_v<float> / 180.0f;
	yaw = std::remainder(yaw + mouse_x * mouse_sensitivity, 2.0f * std::numbers::pi_v<float>);
	pitch = std::clamp(pitch - mouse_y * mouse_sensitivity, -pitch_limit, pitch_limit);
}

simplegl::Vec3 Player::Forward() const
{
	return {std::sin(yaw), 0, -std::cos(yaw)};
}

void Player::Move(float advance, float strafe, bool running)
{
	constexpr float walk_speed = 4.0f;
	constexpr float run_speed = walk_speed * 5.0f;

	if (advance == 0.0f && strafe == 0.0f)
	{
		walk_velocity = {};
		return;
	}

	// Keep movement horizontal and normalize diagonal input.
	const auto forward = Forward();
	const simplegl::Vec3 right{-forward.z, 0, forward.x};
	const auto direction = forward * advance + right * strafe;
	const float length_squared = simplegl::dot(direction, direction);
	const float speed = running ? run_speed : walk_speed;
	walk_velocity = length_squared > 0 ? direction * (speed / std::sqrt(length_squared)) : simplegl::Vec3{};
}

void Player::RequestJump() noexcept
{
	jump_requested = true;
}

void Player::ClearInput() noexcept
{
	walk_velocity = {};
	jump_requested = false;
}

void Player::Update(float, std::minstd_rand&)
{
	// Consume the queued jump once, even when a frame needs several physics ticks.
	character.move(walk_velocity, jump_requested);
	jump_requested = false;
}

PlayerView Player::View(float interpolation) const
{
	constexpr float eye_height = 1.65f;
	const auto feet = character.feet(interpolation);
	return {
		feet,
		feet + simplegl::Vec3{0, eye_height, 0},
		Forward() * std::cos(pitch) + simplegl::Vec3{0, std::sin(pitch), 0}
	};
}

void Player::Draw(const DrawContext&) const
{
	// The first-person player is represented by the camera.
}

void Player::DrawFirstPerson(simplegl::Renderer& renderer, simplegl::Renderer3D& scene, float aspect, bool aiming) const
{
	weapon_view.Draw(renderer, scene, equipped_weapon, aspect, aiming);
}

Marksman::Marksman(simplegl::PhysicsWorld& world, const simplegl::Mesh3D& model, Team assigned_team,
	simplegl::Vec3 position, PatrolArea bounds) :
	ArmyMen(world, position, assigned_team), mesh(model), area(bounds), target(position), last_position(position)
{
}

void Marksman::Update(float seconds, std::minstd_rand& random)
{
	// Stand still relative to a vehicle while riding it.
	if (character.on_platform())
	{
		character.move({});
		decision_time = 0;
		return;
	}

	// Steer at 10 Hz. Jolt handles collisions and gravity at the full physics rate.
	decision_time -= seconds;
	if (decision_time <= 0)
	{
		constexpr float interval = 0.1f;
		constexpr float speed = 2.0f;
		decision_time += interval;
		const auto feet = character.feet();
		auto offset = target - feet;
		offset.y = 0;
		const auto progress = feet - last_position;
		if (simplegl::dot(offset, offset) <= speed * speed * interval * interval ||
			simplegl::dot(progress, progress) < 0.001f)
		{
			// Reconsider the waypoint when it is reached or blocked.
			target = area.RandomPoint(feet.y, random);
			offset = target - feet;
		}
		last_position = feet;
		const float distance = std::sqrt(simplegl::dot(offset, offset));
		walk_velocity = offset * (speed / std::max(distance, speed * interval));
		heading = std::atan2(offset.x, offset.z);
	}
	character.move(walk_velocity);
}

void Marksman::Draw(const DrawContext& context) const
{
	const auto color = team == Team::Ally ? simplegl::Color{100, 185, 77} : simplegl::Color{217, 140, 79};
	// Patrol points along +Z. The avatar and rifle use -Z as their forward axis.
	const auto body = simplegl::translation(character.feet(context.interpolation))
		* simplegl::rotation_y(heading + std::numbers::pi_v<float>);
	DrawAvatar(context, mesh, body, {1.05f, 1.65f, 1.05f}, color, equipped_weapon);
}

ActorPose Marksman::NetworkPose() const
{
	return {.position = character.feet(), .heading = heading, .equipped = equipped_weapon};
}

void Marksman::SetNetworkPose(const ActorPose& pose)
{
	character.set_external_position(pose.position);
	heading = pose.heading;
	decision_time = 0;
	equipped_weapon = pose.equipped;
}
