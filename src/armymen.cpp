#include "armymen.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <filesystem>
#include <stdexcept>

void Uniform::Load(simplegl::Renderer3D& renderer, const char* path)
{
	asset = simplegl::load_animated_gltf(renderer,path,nullptr,true);
	constexpr std::array names{"default","move","idle","fire"};
	for (unsigned i=0;i<names.size();++i)
	{
		const auto it = std::ranges::find(asset.clips,names[i],&simplegl::AnimationClip::name);
		if (it==asset.clips.end() && i!=3) throw std::runtime_error("Missing infantry animation");
		actions[i] = it==asset.clips.end() ? actions[0] : unsigned(it-asset.clips.begin());
	}
	for (unsigned i=0;i<asset.joints.size();++i)
	{
		const auto& name = asset.joints[i];
		const unsigned leg = name.find("_l_")!=std::string::npos ? 7u : 4u;
		auto& bone = bones[i];
		if (name.ends_with("_knee")) bone = leg+1;
		else if (name.ends_with("_ankle")) bone = leg+2;
		else if (name.ends_with("_thigh") || name.ends_with("_hip")) bone = leg;
		else if (name.ends_with("_cerv") || name.ends_with("_neck") || name=="leaf") bone = 2;
		else if (name.ends_with("_mid") || name.ends_with("_chest")) bone = 1;
		else if (name.ends_with("_root") || name.ends_with("_pelvis")) bone = 0;
		else bone = 3;
	}
}

static simplegl::Color UniformTint(simplegl::Color team)
{
	// The cloth and webbing already carry shadows in their diffuse maps.
	const auto lift = [](int channel) { return std::uint8_t(std::min(255,18+channel*6/5)); };
	return {lift(team.r),lift(team.g),lift(team.b)};
}

void Uniform::DrawPose(const DrawContext& context, const simplegl::Mat4& root, simplegl::Color tint,
	std::span<const simplegl::Mat4,10> physics, float dissolve) const
{
	// Remap by joint name once on load. No per-instance skeleton or dynamic mesh.
	const auto& bind = asset.clips[actions[0]].frames;
	std::array<simplegl::Mat4,simplegl::max_skin_joints> skin;
	for (unsigned i=0;i<asset.joints.size();++i) skin[i] = physics[bones[i]]*bind[i];
	context.renderer.draw_lit(asset.mesh,root,context.view_projection,context.eye,context.light,UniformTint(tint),false,
		context.fog,std::span(skin).first(asset.joints.size()),dissolve);
}

SoldierModel::SoldierModel(simplegl::Renderer3D& renderer, const char* path)
{
	const auto folder = std::filesystem::path(path).parent_path();
	for (unsigned i=0;i<uniforms.size();++i)
		uniforms[i].Load(renderer,(folder/("unit_"+std::string(infantry[i].asset)+".glb")).c_str());
	simplegl::MeshData source;
	asset = simplegl::load_animated_gltf(renderer,path,&source);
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

	// Fold each thigh forward at the hip. The shin and boot translate with
	// the knee but stay vertical. Share this bind-space pose across jeeps.
	const auto bend = [](float y,float z,float angle) {
		return simplegl::translation({0,y,z})*simplegl::rotation_x(angle)*simplegl::translation({0,-y,-z});
	};
	if (asset.joints.size()!=seated.size() || asset.joints[2]!="Head" || grip!=3 || asset.joints[4]!="Thigh.L" || asset.joints[7]!="Thigh.R")
		throw std::runtime_error("Unexpected Sarge driving rig");
	// Split by dominant joint once. Drop the neck seam entirely so no
	// triangles stretch across the local camera when the head moves.
	simplegl::MeshData torso, sleeves;
	std::vector<unsigned> remap(source.vertices.size(),~0u);
	for (auto* part : {&torso,&sleeves})
	{
		const bool armsOnly = part==&sleeves;
		std::ranges::fill(remap,~0u);
		part->bounds = source.bounds;
		for (std::size_t i=0;i<source.indices.size();i+=3)
		{
			auto face = std::span(source.indices).subspan(i,3);
			auto jointOf = [&](unsigned v){ return source.skin[v].joints[0]; };
			if (std::ranges::any_of(face,[&](unsigned v){ return jointOf(v)==2; })) continue;
			if (armsOnly && !std::ranges::all_of(face,[&](unsigned v){ return jointOf(v)==grip; })) continue;
			if (!armsOnly && std::ranges::any_of(face,[&](unsigned v){ return jointOf(v)==grip; })) continue;
			for (unsigned v : face)
			{
				if (remap[v]==~0u)
				{
					remap[v] = unsigned(part->vertices.size());
					part->vertices.push_back(source.vertices[v]);
					if (armsOnly)
					{
						// Lower the elbows toward the bottom corners of the view.
						auto& p = part->vertices.back().position;
						const float elbow = p.x>0 && p.z>-.3f ? .21f : .35f;
						p.y -= std::max(0.f,p.z+elbow)*1.6f;
					}
					else
					{
						auto& p = part->vertices.back().position;
						// Tuck the shoulders behind the view as the player looks down.
						p.z += std::max(0.f,p.y-1.05f)*.36f;
					}
					part->normals.push_back(source.normals[v]);
					if (!armsOnly) part->skin.push_back(source.skin[v]);
				}
				part->indices.push_back(remap[v]);
			}
		}
	}
	body = renderer.create_mesh(torso);
	arms = renderer.create_mesh(sleeves);
	seated[grip] = bend(1.414f,0,-.20f);
	for (unsigned thigh : {4u,7u})
	{
		seated[thigh] = bend(.93f,.02f,std::numbers::pi_v<float>*.5f);
		seated[thigh+1] = seated[thigh+2] = simplegl::translation({0,.42f,-.42f});
	}
}

void SoldierAnimation::Draw(const DrawContext& context, const SoldierModel& model, const simplegl::Mat4& body,
	simplegl::Color tint, Weapon equipped, Motion motion, float kick, Rank rank, float shotAge, bool local)
{
	if (motion != current)
	{
		previous = current;
		current = motion;
		changed = context.seconds;
	}
	if (!local && motion<=Motion::Running && equipped==Spec(rank).weapon)
	{
		const auto& uniform = model.uniforms[unsigned(rank)];
		const auto& mesh = uniform.asset;
		std::array<simplegl::Mat4,simplegl::max_skin_joints> palette;
		auto pose = std::span(palette).first(mesh.joints.size());
		const double time = context.seconds+phase_offset;
		const auto animate = [&](Motion state,std::span<simplegl::Mat4> target) {
			const auto& fire = mesh.clips[uniform.actions[3]];
			const auto& idle = mesh.clips[uniform.actions[2]];
			const float rest = float(std::fmod(time,16.0));
			if (shotAge<fire.duration && equipped!=Weapon::None) fire.sample(shotAge,target);
			else if (state==Motion::Standing && shotAge>5 && rest<idle.duration) idle.sample(rest,target);
			else
			{
				const auto& clip = mesh.clips[uniform.actions[state==Motion::Walking || state==Motion::Running]];
				const float rate = state==Motion::Walking ? .74f : state==Motion::Running ? 1.32f : 1.f;
				clip.sample(float(std::fmod(time*rate,clip.duration)),target);
			}
		};
		animate(current,pose);
		const float blend = std::clamp(float((context.seconds-changed)/.14),0.f,1.f);
		if (blend<1 && shotAge>2)
		{
			std::array<simplegl::Mat4,simplegl::max_skin_joints> from;
			animate(previous,std::span(from).first(pose.size()));
			for (unsigned i=0;i<pose.size();++i)
				for (unsigned j=0;j<16;++j)
					pose[i].values[j]=std::lerp(from[i].values[j],pose[i].values[j],blend);
		}
		context.renderer.draw_lit(mesh.mesh,body,context.view_projection,context.eye,context.light,UniformTint(tint),false,context.fog,pose);
		return;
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
	context.renderer.draw_lit(local ? model.body : model.asset.mesh, body, context.view_projection, context.eye,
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
	jump_requested = false;
	character.set_external_position(spawn - simplegl::Vec3{0,100,0});
}

void ArmyMen::ResetAt(simplegl::Vec3 point)
{
	spawn = point;
	health = MaxHealth();
	inventory = {};
	equipped_weapon = Spec(rank).weapon;
	shotAge = 10;
	rounds = Spec(equipped_weapon).capacity;
	magazines = reserves;
	cooldown = recoil = reload = 0;
	attacker = team;
	jump_requested = false;
	motion = Motion::Standing;
	character.set_external_position(point, StanceFor(motion).capsule);
	character.respawn(point);
}

void ArmyMen::Tick(float seconds)
{
	if (reload > 0 && (reload -= seconds) <= 0)
	{
		reload = 0;
		rounds = Spec(equipped_weapon).capacity;
	}
	shotAge += seconds;
	cooldown = std::max(0.f,cooldown-seconds);
	recoil *= std::exp(-10.f*seconds);
	if (recoil < 0.001f) recoil = 0;
}

std::optional<Shot> ArmyMen::FireRifle(simplegl::Vec3 eye, simplegl::Vec3 aim,
	bool aiming, std::minstd_rand& random, bool solveArc)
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
	const float spread = (aiming ? (equipped_weapon==Weapon::Sniper ? .001f : .004f) : .013f)*support*movement + recoil*0.009f;
	std::uniform_real_distribution<float> uniform(0.f,1.f);
	const float radius = spread*std::sqrt(uniform(random));
	const float angle = uniform(random)*2.f*std::numbers::pi_v<float>;
	const Vec3 delta = aim + eye - origin;
	auto direction = delta*(1.f/std::max(length(delta),0.001f))
		+ right*(radius*std::cos(angle)) + up*(radius*std::sin(angle) + recoil*0.044f);
	const auto& spec = Spec(equipped_weapon);
	if (spec.gravity && solveArc)
	{
		// Select the low grenade arc or high mortar arc. Don't spend a shell
		// when the target is beyond the ballistic envelope on an uphill slope.
		const float horizontal = std::hypot(delta.x,delta.z);
		const float v2 = spec.speed*spec.speed;
		const float g = spec.gravity;
		const float square = v2*v2-g*(g*horizontal*horizontal+2*delta.y*v2);
		if (square<0 || horizontal<.1f) return {};
		const float pitch = std::atan2(v2+(equipped_weapon==Weapon::Mortar ? 1.f : -1.f)*std::sqrt(square),g*horizontal);
		const float scale = std::cos(pitch)/horizontal;
		direction = {delta.x*scale,std::sin(pitch),delta.z*scale};
	}
	recoil = std::min(1.f, recoil + support*(aiming ? 0.45f : 0.76f));
	shotAge = 0;
	cooldown = spec.interval;
	if (--rounds == 0) Reload();
	auto launch = direction*(1.f/length(direction));
	if (spec.gravity && !solveArc)
	{
		// Add elevation to the sight line, retaining vertical aiming control.
		const float pitch = std::clamp(std::asin(std::clamp(launch.y,-1.f,1.f)) +
			(equipped_weapon == Weapon::Mortar ? 1.05f : .42f),-1.5f,1.5f);
		launch = Vec3{right.z*std::cos(pitch),std::sin(pitch),-right.x*std::cos(pitch)};
	}
	return Shot{origin, launch, team, false, equipped_weapon};
}

Player::Player(simplegl::PhysicsWorld& world, WeaponView& view, Team assigned) :
	ArmyMen(world, {0,-120,0}, assigned), mounted(true), weapon_view(view)
{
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

void Player::Update(float seconds)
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
	// Game draws the local body and weapon after the world pass.
}

void Player::DrawFirstPerson(const SoldierModel& model, simplegl::Renderer& renderer, simplegl::Renderer3D& scene, float aspect, bool aiming) const
{
	if (!health) return;
	const float bob = motion == Motion::Running ? 0.022f : motion == Motion::Walking ? 0.011f : 0.f;
	const simplegl::Vec3 sway{0.004f*std::sin(breath) + bob*std::sin(stride),
		0.005f*std::cos(breath) + bob*0.6f*std::sin(2.f*stride),0};
	weapon_view.Draw(renderer, scene, model.arms, equipped_weapon, TeamColor(team), aspect, aiming, sway, recoil);
}

Marksman::Marksman(simplegl::PhysicsWorld& world, const SoldierModel& soldier, Team assigned_team,
	simplegl::Vec3 position) :
	ArmyMen(world, position, assigned_team), model(soldier)
{
	animation.phase_offset = std::abs(position.x * 0.31 + position.z * 0.17);
}

bool Marksman::Active() const
{
	return !parked && health>0;
}

void Marksman::Hit()
{
	if (Active()) ArmyMen::Hit();
}

void Marksman::Kill()
{
	if (!Active() || !health) return;
	ArmyMen::Kill();
	brain = {};
}

void Marksman::Update(float seconds)
{
	if (parked) return;
	Tick(seconds);
	if (!health) return;
	if (brain.jump) RequestJump();
	// The planner runs at 10 Hz. Ease velocity and yaw on physics ticks so
	// a new path corner can't snap a soldier through a quarter turn.
	brain.moving = brain.moving+(brain.velocity-brain.moving)*std::min(1.f,18.f*seconds);
	if (simplegl::dot(brain.moving,brain.moving)<.0001f) brain.moving = {};
	if (brain.turning)
	{
		const float angle = std::remainder(brain.facing-heading,2.f*std::numbers::pi_v<float>);
		heading += std::clamp(angle,-12.f*seconds,12.f*seconds);
		if (std::abs(angle)<.01f) { heading = brain.facing; brain.turning = false; }
	}
	character.move(brain.moving, jump_requested);
	jump_requested = false;
	brain.jump = false;
}

void Marksman::Draw(const DrawContext& context) const
{
	if (!Active()) return;
	const auto body = simplegl::translation(character.feet(context.interpolation))
		* simplegl::rotation_y(heading + std::numbers::pi_v<float>);
	animation.Draw(context, model, body,
		TeamColor(team), equipped_weapon, motion, recoil, rank, shotAge);
}
