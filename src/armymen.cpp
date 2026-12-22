#include "armymen.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

SoldierModel::SoldierModel(simplegl::Renderer3D& renderer, const char* path) :
	asset(simplegl::load_animated_gltf(renderer, path))
{
	constexpr std::array names{"standing", "walking", "running", "crouch", "prone"};
	for (std::size_t i = 0; i < names.size(); ++i)
	{
		const auto clip = std::ranges::find(asset.clips, names[i], &simplegl::AnimationClip::name);
		if (clip == asset.clips.end()) throw std::runtime_error("Missing Sarge animation");
		clips[i] = static_cast<std::size_t>(clip - asset.clips.begin());
	}
	const auto joint = std::ranges::find(asset.joints, "Grip");
	if (joint == asset.joints.end()) throw std::runtime_error("Missing Sarge rifle grip");
	grip = static_cast<std::size_t>(joint - asset.joints.begin());
}

void SoldierAnimation::Draw(const DrawContext& context, const SoldierModel& model, const simplegl::Mat4& body,
	simplegl::Color tint, Weapon equipped, Motion motion)
{
	if (motion != current)
	{
		previous = current;
		current = motion;
		changed = context.seconds;
	}
	const auto sample = [&](Motion state, std::span<simplegl::Mat4> pose) {
		const auto& clip = model.asset.clips[model.clips[static_cast<std::size_t>(state)]];
		clip.sample(static_cast<float>(std::fmod(context.seconds + phase_offset, clip.duration)), pose);
	};
	std::array<simplegl::Mat4, simplegl::max_skin_joints> matrices;
	auto pose = std::span(matrices).first(model.asset.joints.size());
	sample(current, pose);
	// A short crossfade keeps the rifle and body together through stance changes.
	const float blend = static_cast<float>((context.seconds - changed) / 0.16);
	if (blend < 1.0f)
	{
		std::array<simplegl::Mat4, simplegl::max_skin_joints> from;
		sample(previous, std::span(from).first(pose.size()));
		for (std::size_t i = 0; i < pose.size(); ++i)
			for (std::size_t j = 0; j < 16; ++j)
				pose[i].values[j] = std::lerp(from[i].values[j], pose[i].values[j], blend);
	}
	context.renderer.draw_lit(model.asset.mesh, body, context.view_projection, context.eye,
		context.light, tint, true, context.fog, pose);
	context.weapon_view.DrawHeld(context, equipped, body * pose[model.grip]);
}

ArmyMen::Stance ArmyMen::StanceFor(Motion state) noexcept
{
	// Walking, running and idle share the same upright body.
	constexpr float radius = 0.30f;
	if (state == Motion::Crouch) return {{1.38f, radius}, 1.20f, 1.8f, false};
	if (state == Motion::Prone) return {{0.64f, radius}, 0.49f, 0.75f, false};
	return {{1.80f, radius}, 1.65f, 2.4f, true};
}

bool ArmyMen::TrySetMotion(Motion next)
{
	// Keep animation and camera unchanged if the new body cannot fit.
	if (!character.try_set_capsule(StanceFor(next).capsule)) return false;
	motion = next;
	return true;
}

Player::Player(simplegl::PhysicsWorld& world, simplegl::Renderer3D& scene, const char* rifle_path) :
	ArmyMen(world, {0, -1, 10}, Team::Green), weapon_view(scene, rifle_path)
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
	const auto stance = StanceFor(motion);
	const bool moving = advance != 0.0f || strafe != 0.0f;
	if (stance.upright)
		motion = !moving ? Motion::Standing : running ? Motion::Running : Motion::Walking;
	if (!moving)
	{
		walk_velocity = {};
		return;
	}

	// Keep movement horizontal and normalize diagonal input.
	const auto forward = Forward();
	const simplegl::Vec3 right{-forward.z, 0, forward.x};
	const auto direction = forward * advance + right * strafe;
	const float length_squared = simplegl::dot(direction, direction);
	const float speed = motion == Motion::Running ? stance.move_speed * 5.0f : stance.move_speed;
	walk_velocity = length_squared > 0 ? direction * (speed / std::sqrt(length_squared)) : simplegl::Vec3{};
}

void Player::ToggleStance(Motion stance)
{
	const auto next = motion == stance ? Motion::Standing : stance;
	if (TrySetMotion(next)) jump_requested = false;
}

void Player::RequestJump() noexcept
{
	jump_requested = StanceFor(motion).upright;
}

void Player::ClearInput() noexcept
{
	if (motion == Motion::Walking || motion == Motion::Running) motion = Motion::Standing;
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
	const float eye_height = StanceFor(motion).eye_height;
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

Marksman::Marksman(simplegl::PhysicsWorld& world, const SoldierModel& soldier, Team assigned_team,
	simplegl::Vec3 position) :
	ArmyMen(world, position, assigned_team), model(soldier), spawn(position)
{
	animation.phase_offset = std::abs(position.x * 0.31 + position.z * 0.17);
}

bool Marksman::Active() const
{
	return brain.task != Agent::Task::Drive && brain.task != Agent::Task::Recover;
}

void Marksman::Hit()
{
	if (Active() && --health == 0)
	{
		brain.task = Agent::Task::Recover;
		recovery = 3;
		brain.velocity = {};
	}
}

void Marksman::Update(float seconds, std::minstd_rand&)
{
	if (!Active())
	{
		// A seated or respawning soldier must not leave a solid capsule on the road.
		character.set_external_position(spawn - simplegl::Vec3{0,100,0});
		if (brain.task == Agent::Task::Recover && (recovery -= seconds) <= 0)
		{
			character.respawn(spawn);
			health = 4;
			brain = {};
			motion = Motion::Standing;
		}
		return;
	}
	character.move(brain.velocity, brain.jump);
	brain.jump = false;
}

void Marksman::Draw(const DrawContext& context) const
{
	if (!Active()) return;
	const auto body = simplegl::translation(character.feet(context.interpolation))
		* simplegl::rotation_y(heading + std::numbers::pi_v<float>);
	animation.Draw(context, model, body, TeamColor(team), equipped_weapon, motion);
}

ActorPose Marksman::NetworkPose() const
{
	return {.position = character.feet(), .heading = heading, .phase = Active() ? 0.f : 1.f,
		.equipped = equipped_weapon, .motion = motion};
}

void Marksman::SetNetworkPose(const ActorPose& pose)
{
	character.set_external_position(pose.position, StanceFor(pose.motion).capsule);
	brain.task = pose.phase > 0.5f ? Agent::Task::Recover : Agent::Task::Seek;
	motion = pose.motion;
	heading = pose.heading;
	equipped_weapon = pose.equipped;
}
