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
	return {{1.80f, radius}, 1.65f, 4.0f, true};
}

bool ArmyMen::TrySetMotion(Motion next)
{
	// Keep animation and camera unchanged if the new body cannot fit.
	if (!character.try_set_capsule(StanceFor(next).capsule)) return false;
	motion = next;
	return true;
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
	simplegl::Vec3 position, PatrolArea bounds) :
	ArmyMen(world, position, assigned_team), model(soldier), area(bounds), target(position), last_position(position)
{
	// Stagger the patrols so the soldiers do not march in lockstep.
	animation.phase_offset = std::abs(position.x * 0.31 + position.z * 0.17);
}

void Marksman::Update(float seconds, std::minstd_rand& random)
{
	if (pause > 0.0f)
	{
		pause -= seconds;
		character.move({});
		return;
	}
	if (!StanceFor(motion).upright && !TrySetMotion(Motion::Standing)) return;
	// Stand still relative to a vehicle while riding it.
	if (character.on_platform())
	{
		motion = Motion::Standing;
		character.move({});
		decision_time = 0;
		return;
	}

	// Steer at 10 Hz. Jolt handles collisions and gravity at the full physics rate.
	decision_time -= seconds;
	if (decision_time <= 0)
	{
		constexpr float interval = 0.1f;
		decision_time += interval;
		const auto feet = character.feet();
		auto offset = target - feet;
		offset.y = 0;
		const auto progress = feet - last_position;
		const bool arrived = simplegl::dot(offset, offset) <= speed * speed * interval * interval;
		if (arrived || simplegl::dot(progress, progress) < 0.001f)
		{
			// Reconsider the waypoint when it is reached or blocked.
			target = area.RandomPoint(feet.y, random);
			offset = target - feet;
			speed = std::bernoulli_distribution(0.25)(random) ? 4.0f : 2.0f;
			// Occasionally stop to watch the road at a waypoint.
			if (arrived && motion != Motion::Standing && std::bernoulli_distribution(0.4)(random))
			{
				constexpr std::array stops{Motion::Standing, Motion::Crouch, Motion::Prone};
				const auto next = stops[std::uniform_int_distribution<std::size_t>(0, stops.size() - 1)(random)];
				if (!TrySetMotion(next)) motion = Motion::Standing;
				pause = 2.0f;
				decision_time = 0;
				character.move({});
				return;
			}
		}
		last_position = feet;
		const float distance = std::sqrt(simplegl::dot(offset, offset));
		walk_velocity = offset * (speed / std::max(distance, speed * interval));
		heading = std::atan2(offset.x, offset.z);
	}
	motion = speed > 2.0f ? Motion::Running : Motion::Walking;
	character.move(walk_velocity);
}

void Marksman::Draw(const DrawContext& context) const
{
	const auto color = team == Team::Ally ? simplegl::Color{8, 156, 14} : simplegl::Color{198, 73, 4};
	// Patrol points along +Z. The avatar and rifle use -Z as their forward axis.
	const auto body = simplegl::translation(character.feet(context.interpolation))
		* simplegl::rotation_y(heading + std::numbers::pi_v<float>);
	animation.Draw(context, model, body, color, equipped_weapon, motion);
}

ActorPose Marksman::NetworkPose() const
{
	return {.position = character.feet(), .heading = heading, .equipped = equipped_weapon, .motion = motion};
}

void Marksman::SetNetworkPose(const ActorPose& pose)
{
	character.set_external_position(pose.position, StanceFor(pose.motion).capsule);
	motion = pose.motion;
	heading = pose.heading;
	decision_time = 0;
	equipped_weapon = pose.equipped;
}
