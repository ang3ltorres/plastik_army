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
	simplegl::Color tint, Weapon equipped, Motion motion, float kick)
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
	// Move the grip and the arms it controls together, around the shoulder.
	if (equipped != Weapon::None && kick > 0)
	{
		auto& grip = pose[model.grip];
		grip = grip * simplegl::translation({0,1.414f,0.055f*kick})
			* simplegl::rotation_x(0.10f*kick) * simplegl::translation({0,-1.414f,0});
	}
	context.renderer.draw_lit(model.asset.mesh, body, context.view_projection, context.eye,
		context.light, tint, true, context.fog, pose);
	context.weapon_view.DrawHeld(context, equipped, tint, body * pose[model.grip]);
}

ArmyMen::Stance ArmyMen::StanceFor(Motion state) noexcept
{
	// Walking, running and idle share the same upright body.
	constexpr float radius = 0.30f;
	if (state == Motion::Crouch) return {{1.38f, radius}, 1.20f, 1.8f, false};
	if (state == Motion::Prone) return {{0.64f, radius}, 0.49f, 0.75f, false};
	constexpr float walk = 2.4f;
	return {{1.80f, radius}, 1.65f, state == Motion::Running ? 5.f*walk : walk, true};
}

bool ArmyMen::TrySetMotion(Motion next)
{
	// Keep animation and camera unchanged if the new body cannot fit.
	if (!character.try_set_capsule(StanceFor(next).capsule)) return false;
	motion = next;
	return true;
}

void ArmyMen::Equip(Weapon weapon)
{
	if (weapon == equipped_weapon || reload > 0) return;
	inventory[unsigned(equipped_weapon)] = {rounds,magazines};
	const auto ammo = inventory[unsigned(weapon)];
	equipped_weapon = weapon;
	rounds = ammo.rounds < 0 ? Spec(weapon).capacity : ammo.rounds;
	magazines = ammo.magazines;
}

void ArmyMen::Reload()
{
	if (!health || equipped_weapon == Weapon::None || rounds == Spec(equipped_weapon).capacity || !magazines || reload > 0) return;
	// A partial magazine is discarded as soon as the reload starts.
	rounds = 0;
	--magazines;
	reload = 1.8f;
}

void ArmyMen::Hit()
{
	if (health==1) Kill();
	else if (health>1) --health;
}

void ArmyMen::Kill()
{
	if (!health) return;
	health = 0;
	fallen = character.feet();
	recovery = 3.f;
	jump_requested = false;
	character.set_external_position(spawn - simplegl::Vec3{0,100,0});
}

void ArmyMen::Tick(float seconds)
{
	if (recovery > 0 && (recovery -= seconds) <= 0)
	{
		health = MaxHealth();
		inventory = {};
		equipped_weapon = sarge ? Weapon::M60 : Weapon::Rifle;
		rounds = Spec(equipped_weapon).capacity;
		magazines = reserves;
		cooldown = recoil = reload = recovery = 0;
		motion = Motion::Standing;
		character.set_external_position(spawn, StanceFor(motion).capsule);
		character.respawn(spawn);
	}
	if (reload > 0 && (reload -= seconds) <= 0)
	{
		reload = 0;
		rounds = Spec(equipped_weapon).capacity;
	}
	cooldown = std::max(0.f,cooldown-seconds);
	recoil *= std::exp(-10.f*seconds);
	if (recoil < 0.001f) recoil = 0;
}

std::optional<Shot> ArmyMen::FireRifle(simplegl::Vec3 eye, simplegl::Vec3 aim,
	bool aiming, std::minstd_rand& random)
{
	if (!health || equipped_weapon == Weapon::None || reload > 0 || !rounds || cooldown > 0.0001f)
		return {};
	using simplegl::Vec3;
	const auto length = [](Vec3 v) { return std::sqrt(simplegl::dot(v,v)); };
	if (length(aim) < 0.001f) return {};
	const Vec3 forward = aim * (1.f/length(aim));
	auto right = simplegl::cross(forward,{0,1,0});
	right = length(right) > 0.001f ? right*(1.f/length(right)) : Vec3{1,0,0};
	const auto up = simplegl::cross(right,forward);
	const auto origin = eye + forward*0.18f + right*(aiming ? 0.02f : 0.21f) - up*(aiming ? 0.06f : 0.22f);

	// Sample a disk around the sight line. Prior shots lift the next round.
	const float movement = motion == Motion::Running ? 3.f : motion == Motion::Walking ? 1.6f : 1.f;
	const float support = motion == Motion::Prone ? 0.55f : motion == Motion::Crouch ? 0.75f : 1.f;
	const float spread = (aiming ? 0.004f : 0.013f)*support*movement + recoil*0.009f;
	std::uniform_real_distribution<float> uniform(0.f,1.f);
	const float radius = spread*std::sqrt(uniform(random));
	const float angle = uniform(random)*2.f*std::numbers::pi_v<float>;
	const Vec3 delta = aim + eye - origin;
	const auto direction = delta*(1.f/std::max(length(delta),0.001f))
		+ right*(radius*std::cos(angle)) + up*(radius*std::sin(angle) + recoil*0.044f);
	recoil = std::min(1.f, recoil + support*(aiming ? 0.45f : 0.76f));
	const auto& spec = Spec(equipped_weapon);
	cooldown = spec.interval;
	if (--rounds == 0) Reload();
	auto launch = direction*(1.f/length(direction));
	if (spec.gravity)
	{
		// Add elevation to the sight line, retaining vertical aiming control.
		const float pitch = std::clamp(std::asin(std::clamp(launch.y,-1.f,1.f)) +
			(equipped_weapon == Weapon::Mortar ? 1.05f : .42f),-1.5f,1.5f);
		launch = Vec3{right.z*std::cos(pitch),std::sin(pitch),-right.x*std::cos(pitch)};
	}
	return Shot{origin, launch, team, false, equipped_weapon};
}

// Crew commands occupy bits 0-10. Replicate recoil without growing LAN snapshots.
std::uint32_t ArmyMen::CombatState() const
{
	return (unsigned(recoil*255.f)<<11) | (health ? 0u : dead_bit);
}

float ArmyMen::RemoteKick(std::uint32_t state)
{
	return float((state>>11)&255u)/255.f;
}

Player::Player(simplegl::PhysicsWorld& world, simplegl::Renderer3D& scene, const char* rifle_path, simplegl::Vec3 start) :
	ArmyMen(world, start, Team::Green), weapon_view(scene, rifle_path)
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
	const float speed = StanceFor(motion).move_speed * (motion==Motion::Running ? pace : 1.f);
	walk_velocity = length_squared > 0 ? direction * (speed / std::sqrt(length_squared)) : simplegl::Vec3{};
}

void ArmyMen::ToggleStance(Motion stance)
{
	const auto next = motion == stance ? Motion::Standing : stance;
	if (TrySetMotion(next)) jump_requested = false;
}

void ArmyMen::RequestJump() noexcept
{
	jump_requested = StanceFor(motion).upright;
}

void Player::ClearInput() noexcept
{
	if (motion == Motion::Walking || motion == Motion::Running) motion = Motion::Standing;
	walk_velocity = {};
	jump_requested = false;
}

void Player::Update(float seconds, std::minstd_rand&)
{
	if (!health) return;
	constexpr float cycle = 2.f*std::numbers::pi_v<float>;
	breath = std::fmod(breath + seconds*1.96f,cycle);
	if (simplegl::dot(walk_velocity,walk_velocity) > 0)
		stride = std::fmod(stride + seconds*(motion == Motion::Running ? 10.f : 6.7f),cycle);
	// Consume the queued jump once, even when a frame needs several physics ticks.
	character.move(walk_velocity, jump_requested);
	jump_requested = false;
}

PlayerView Player::View(float interpolation) const
{
	const float eye_height = StanceFor(motion).eye_height;
	const auto feet = health ? character.feet(interpolation) : spawn;
	const float elevation = pitch + recoil*0.044f;
	return {
		feet,
		feet + simplegl::Vec3{0, eye_height, 0},
		Forward() * std::cos(elevation) + simplegl::Vec3{0, std::sin(elevation), 0}
	};
}

void Player::Draw(const DrawContext&) const
{
	// The first-person player is represented by the camera.
}

void Player::DrawFirstPerson(simplegl::Renderer& renderer, simplegl::Renderer3D& scene, float aspect, bool aiming) const
{
	if (!health) return;
	const float bob = motion == Motion::Running ? 0.022f : motion == Motion::Walking ? 0.011f : 0.f;
	const simplegl::Vec3 sway{0.004f*std::sin(breath) + bob*std::sin(stride),
		0.005f*std::cos(breath) + bob*0.6f*std::sin(2.f*stride),0};
	weapon_view.Draw(renderer, scene, equipped_weapon, TeamColor(team), aspect, aiming, sway, recoil);
}

Marksman::Marksman(simplegl::PhysicsWorld& world, const SoldierModel& soldier, Team assigned_team,
	simplegl::Vec3 position) :
	ArmyMen(world, position, assigned_team), model(soldier)
{
	animation.phase_offset = std::abs(position.x * 0.31 + position.z * 0.17);
}

bool Marksman::Active() const
{
	return !parked && brain.task != Agent::Task::Drive && brain.task != Agent::Task::Recover;
}

void Marksman::Hit()
{
	if (Active()) ArmyMen::Hit();
}

void Marksman::Kill()
{
	if (!Active() || !health) return;
	ArmyMen::Kill();
	brain.task = Agent::Task::Recover;
	brain.velocity = {};
}

void Marksman::Update(float seconds, std::minstd_rand&)
{
	if (parked) return;
	Tick(seconds);
	if (!health) return;
	if (brain.task == Agent::Task::Recover) brain = {};
	if (brain.task == Agent::Task::Drive)
	{
		character.set_external_position(spawn - simplegl::Vec3{0,100,0});
		return;
	}
	if (brain.jump) RequestJump();
	character.move(brain.velocity, jump_requested);
	jump_requested = false;
	brain.jump = false;
}

void Marksman::Draw(const DrawContext& context) const
{
	if (!Active()) return;
	const auto body = simplegl::translation(character.feet(context.interpolation))
		* simplegl::rotation_y(heading + std::numbers::pi_v<float>);
	animation.Draw(context, model, sarge ? body*simplegl::scaling({1.12f,1.12f,1.12f}) : body,
		TeamColor(team), equipped_weapon, motion, recoil);
}

ActorPose Marksman::NetworkPose() const
{
	return {.position = character.feet(), .heading = heading, .phase = Active() ? 0.f : 1.f,
		.equipped = equipped_weapon, .motion = motion, .state = CombatState()};
}

void Marksman::SetNetworkPose(const ActorPose& pose)
{
	if (Active() && (pose.state & dead_bit)) fallen = character.feet();
	character.set_external_position(pose.position, StanceFor(pose.motion).capsule);
	brain.task = pose.phase > 0.5f ? Agent::Task::Recover : Agent::Task::Seek;
	recoil = RemoteKick(pose.state);
	motion = pose.motion;
	heading = pose.heading;
	equipped_weapon = pose.equipped;
}
