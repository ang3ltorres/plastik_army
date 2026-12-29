#include "armymen.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string_view>

void Uniform::Load(simplegl::Renderer3D& renderer, simplegl::AnimatedMeshData& asset, Rank rank)
{
	mesh = CreateTeamMesh(renderer,asset.mesh);
	std::span<const simplegl::Mat4> seated;
	for (auto& clip : asset.clips)
	{
		if (clip.name=="default") rest = std::move(clip);
		else if (clip.name=="move") move = std::move(clip);
		else if (clip.name.starts_with("melee"))
		{
			const bool special = clip.name.starts_with("melee_auto") || clip.name.starts_with("melee_unarmed");
			auto& pair = special ? alternate : melee;
			pair[clip.name.ends_with("_return")] = std::move(clip);
		}
		else if (clip.name=="driver") seated = std::span(clip.frames).first(clip.joint_count);
		else if (clip.name.starts_with("idle")) idles.push_back(std::move(clip));
		else if (clip.name.starts_with("select")) replies.push_back(std::move(clip));
		else if (clip.name=="prefire") raise = std::move(clip);
		else if (clip.name=="fire") fire = std::move(clip);
		else if (clip.name=="postfire") lower = std::move(clip);
	}
	const auto complete = [&](const auto& clips) {
		return std::ranges::all_of(clips,[&](const auto& clip){ return clip.joint_count==rest.joint_count; });
	};
	if (!rest.joint_count || !move.joint_count || idles.empty() || seated.size()!=asset.joints.size() ||
		!complete(melee) || ((rank==Rank::Grunt || rank==Rank::Sarge) && !complete(alternate)) ||
		(Spec(rank).weapon!=Weapon::None && (!fire.joint_count || !raise.joint_count || !lower.joint_count)))
		throw std::runtime_error(std::string("Incomplete infantry animation for ")+Spec(rank).name);
	std::ranges::sort(idles,{},&simplegl::AnimationClip::name);
	std::ranges::sort(replies,{},&simplegl::AnimationClip::name);
	for (unsigned i=0;i<asset.joints.size();++i)
	{
		const auto& name = asset.joints[i];
		if (rank==Rank::Grenadier) offhand[i] = name.ends_with("_r_wrist") || name=="Line193";
		else if (rank==Rank::Radio || rank==Rank::Mortar || rank==Rank::Sarge ||
			rank==Rank::Bazooka || rank==Rank::Gunner)
			offhand[i] = name.ends_with("_l_wrist") || name=="army_handset" || name=="army_shell02";
		const unsigned leg = name.find("_l_")!=std::string::npos ? 7u : 4u;
		auto& bone = bones[i];
		if (name.ends_with("_knee")) bone = leg+1;
		else if (name.ends_with("_ankle")) bone = leg+2;
		else if (name.ends_with("_thigh") || name.ends_with("_hip")) bone = leg;
		else if (name.ends_with("_cerv") || name.ends_with("_neck") || name=="leaf") bone = 2;
		else if (name.ends_with("_mid") || name.ends_with("_chest") || name.starts_with("ra-anten") || name.starts_with("ra_anten")) bone = 1;
		else if (name.ends_with("_root") || name.ends_with("_pelvis")) bone = 0;
		else bone = 3;
	}
	FitSleeves(asset);
	Split(renderer,asset.mesh,asset.joints,seated,rank==Rank::Sarge);
	if (waistJoint>=rest.joint_count)
		throw std::runtime_error(std::string("Missing infantry waist for ")+Spec(rank).name);
}

simplegl::Color Uniform::Tint(simplegl::Color team)
{
	// The cloth and webbing already carry shadows in their diffuse maps.
	const auto lift = [](int channel) { return std::uint8_t(std::min(255,18+channel*6/5)); };
	return {lift(team.r),lift(team.g),lift(team.b)};
}

void Uniform::DrawPose(const DrawContext& context, const simplegl::Mat4& root, simplegl::Color tint,
	std::span<const simplegl::Mat4,10> physics, float dissolve) const
{
	// Remap by joint name once on load. No per-instance skeleton or dynamic mesh.
	const auto bind = Bind();
	std::array<simplegl::Mat4,simplegl::max_skin_joints> skin;
	for (unsigned i=0;i<bind.size();++i) skin[i] = physics[bones[i]]*bind[i];
	context.DrawMesh(mesh,root,Uniform::Tint(tint),false,std::span(skin).first(bind.size()),{},dissolve);
}

// The converter fits the regulars to 1.80 m and Sarge to 2 m. Work in
// the regular's space so both hands and the complete weapon stay together.
static constexpr float regularSize = 1.8f/2.f;

void Uniform::FitCaptain(const Uniform& leader, const simplegl::AnimatedMeshData& captain,
	const simplegl::AnimatedMeshData& specialist)
{
	const auto fit = simplegl::scaling({regularSize,regularSize,regularSize});
	captainFit.reserve(captain.joints.size());
	for (unsigned i=0;i<captain.joints.size();++i)
	{
		// Each uniform prefixes its joints differently, e.g. s_r_wrist and g_r_wrist.
		auto suffix = std::string_view(captain.joints[i]);
		// The pistol is stripped from the alternate body. Scorch's compact
		// rig has no weighted root, so his pelvis carries that joint.
		if (suffix=="army_sarge_gun") suffix = "_r_wrist";
		else if (suffix.starts_with("s_")) suffix.remove_prefix(1);
		const auto find = [&](std::string_view key) {
			return std::ranges::find_if(specialist.joints,[&](const auto& name) { return name.ends_with(key); });
		};
		auto joint = find(suffix);
		if (joint==specialist.joints.end() && suffix=="_root") joint = find("_pelvis");
		if (joint==specialist.joints.end())
			throw std::runtime_error("Missing infantry joint for "+captain.joints[i]);
		const auto source = unsigned(joint-specialist.joints.begin());
		const auto offset = RelativePose(specialist.inverse_bind[source],fit*captain.inverse_bind[i]);
		captainFit.push_back({source,offset});
	}
	// Wrist pivots line up, but the palms reach different distances past
	// the joint. Correct the grip once in bind space for the entire clip.
	for (const auto& hand : leader.anchors)
	{
		if (!hand.wrist) continue;
		auto& link = captainFit[hand.joint];
		const auto grip = std::ranges::find(anchors,link.source,&Anchor::joint);
		if (grip==anchors.end()) throw std::runtime_error("Missing infantry grip");
		const auto p = (link.offset*simplegl::translation(hand.center)).values;
		link.offset = simplegl::translation(grip->center-simplegl::Vec3{p[12],p[13],p[14]})*link.offset;
	}
}

void Uniform::CaptainPose(std::span<simplegl::Mat4> result, std::span<const simplegl::Mat4> pose) const
{
	for (unsigned i=0;i<captainFit.size();++i)
		result[i] = pose[captainFit[i].source]*captainFit[i].offset;
}

SoldierModel::SoldierModel(simplegl::Renderer3D& renderer, const std::string& assets)
{
	const auto load = [&](Rank rank) {
		auto rig = simplegl::load_animated_gltf((assets+"unit_"+Spec(rank).asset+".glb").c_str(),true);
		uniforms[unsigned(rank)].Load(renderer,rig,rank);
		return rig;
	};
	load(Rank::Radio);
	load(Rank::Paratrooper);
	const auto captain = load(Rank::Sarge);
	for (unsigned i=0;i<unsigned(Rank::Sarge);++i)
	{
		const auto specialist = load(Rank(i));
		if (infantry[i].weapon!=Weapon::None)
			uniforms[i].FitCaptain(uniforms[unsigned(Rank::Sarge)],captain,specialist);
	}
}

void Uniform::BuildPoses(const std::array<simplegl::Vec3,10>& centers, bool captain)
{
	// The RTS rigs have different heights and strides. Fit the missing poses
	// once per uniform, keeping the leg segments connected at each hinge.
	using namespace simplegl;
	constexpr float quarter = std::numbers::pi_v<float>*.5f;
	const float hip = captain ? 1.05f : .90f;
	const float shoulder = captain ? 1.61f : 1.43f;
	const auto bend = [](Vec3 point, float angle) {
		return translation(point)*rotation_x(angle)*translation(point*-1);
	};
	crouching.fill(translation({0,-.42f,0}));
	prone.fill(translation({0,.23f,0})*rotation_x(-quarter)*translation({0,-hip,0}));
	prone[2] = translation({0,.36f-shoulder,-.78f});
	const float lift = std::clamp((shoulder-Wrist(Bind()).y)*2.f,0.f,1.25f);
	prone[3] = translation({0,.37f,-.52f})*rotation_x(lift)*translation({0,-shoulder,0});
	for (unsigned leg : {4u,7u})
	{
		const Vec3 pivot{0,hip,centers[leg].z};
		const Vec3 knee{0,hip*.53f,centers[leg+1].z};
		const Vec3 ankle{0,.10f,centers[leg+2].z};
		const float upper = sim::atan2(pivot.z-knee.z,pivot.y-knee.y);
		const float shinAngle = sim::atan2(knee.z-ankle.z,knee.y-ankle.y);
		const auto flex = [&](Pose& pose,float thigh,float shin,float foot) {
			pose[leg] = pose[0]*bend(pivot,thigh-upper);
			pose[leg+1] = pose[leg]*bend(knee,shin-shinAngle-thigh+upper);
			pose[leg+2] = pose[leg+1]*bend(ankle,foot-shin+shinAngle);
		};
		const float squat = captain ? .99f : 1.09f;
		flex(crouching,squat,-squat,0);
		flex(prone,-.14f,-.04f,0);
	}
}

unsigned SoldierModel::Equipment(Rank rank, Weapon weapon)
{
	if (rank!=Rank::Sarge || weapon==Weapon::None) return unsigned(rank);
	if (weapon==Weapon::Auto) return unsigned(Rank::Grunt);
	return unsigned(std::ranges::find(infantry,weapon,&InfantrySpec::weapon)-std::begin(infantry));
}

simplegl::Vec3 Uniform::Wrist(std::span<const simplegl::Mat4> pose, bool left) const
{
	for (const auto& joint : anchors)
		if (joint.wrist && (joint.target.x<0)==left)
		{
			const auto m = pose[joint.joint]*simplegl::translation(joint.center);
			return {m.values[12],m.values[13],m.values[14]};
		}
	return {};
}

// Keep the legs in their stride when the weapon clip was authored standing
// or kneeling. Translate the whole upper body as one piece to keep the grip.
void Uniform::UpperBody(std::span<simplegl::Mat4> stride, const simplegl::AnimationClip& action,
	float seconds, float weight) const
{
	if (weight<=0) return;
	std::array<simplegl::Mat4,simplegl::max_skin_joints> pose;
	action.sample_clamped(seconds,std::span(pose).first(stride.size()));
	const auto pivot = simplegl::translation(waistCenter);
	const auto to = (stride[waistJoint]*pivot).values;
	const auto from = (pose[waistJoint]*pivot).values;
	for (unsigned i=0;i<stride.size();++i)
	{
		if (bones[i]==0 || bones[i]>=4) continue;
		auto& m = pose[i].values;
		for (unsigned j=12;j<15;++j) m[j] += to[j]-from[j];
		if (weight>=1) stride[i] = pose[i];
		else
		{
			for (unsigned j=0;j<16;++j)
				stride[i].values[j] = std::lerp(stride[i].values[j],m[j],weight);
		}
	}
}

static void BlendFrom(std::span<simplegl::Mat4> pose, std::span<const simplegl::Mat4> from, float weight)
{
	// The joint matrices are finite and the weight is clamped. Match
	// the clip sampler's arithmetic so GCC can blend a column at once.
	for (unsigned i=0;i<pose.size();++i)
		for (unsigned j=0;j<16;++j)
		{
			const float start = from[i].values[j];
			pose[i].values[j] = start+weight*(pose[i].values[j]-start);
		}
}

void SoldierAnimation::Sample(const Uniform& uniform, std::span<simplegl::Mat4> target, double now,
	Motion state, float shotAge, View view, Weapon equipped) const
{
	if (state==Motion::Crouch || state==Motion::Prone)
	{
		const auto& stance = uniform.Stance(state);
		const auto bind = uniform.Bind();
		for (unsigned i=0;i<target.size();++i) target[i] = stance[uniform.bones[i]]*bind[i];
		return;
	}
	const bool world = view!=View::FirstPerson;
	const bool moving = state!=Motion::Standing;
	const double time = now+phase_offset;
	if (moving)
	{
		const auto& clip = uniform.move;
		const float rate = state==Motion::Walking ? .74f : 1.32f;
		clip.sample(float(std::fmod(time*rate,clip.duration)),target);
	}
	// A shot has immediate priority. Hold a split-second between shots in
	// the same burst, then play the matching return from the firing stance.
	if (world && equipped!=Weapon::None && uniform.fire.joint_count)
	{
		const auto play = [&](const simplegl::AnimationClip& clip,float t,float weight=1.f) {
			if (moving) uniform.UpperBody(target,clip,t,weight);
			else clip.sample_clamped(t,target);
		};
		const float after = shotAge-std::max(.42f,uniform.fire.duration);
		const float aimAge = float(now-aimChanged);
		if (after<0) return play(uniform.fire,shotAge);
		if (view==View::Aiming)
		{
			if (after<=aimAge) return play(uniform.fire,uniform.fire.duration);
			return play(uniform.raise,aimAge,aimAge/.14f);
		}
		const float finish = std::min(after,aimAge);
		if (finish<uniform.lower.duration)
			return play(uniform.lower,finish,(uniform.lower.duration-finish)/.14f);
	}
	if (moving) return;
	// All idle variations start and end at rest. Skip this turn if the
	// soldier was busy when it started. Never enter halfway through a gesture.
	constexpr double interval = 17;
	const double elapsed = std::fmod(time,interval);
	const double started = state==current ? changed : previousChanged;
	const auto stand = [&](std::span<simplegl::Mat4> pose, bool gesture) {
		if (gesture && now-started>=elapsed && shotAge>=elapsed+4 && now-aimChanged>=elapsed+2)
		{
			const auto turn = std::size_t(time/interval)+std::size_t(phase_offset);
			const auto& clip = uniform.idles[turn%uniform.idles.size()];
			if (elapsed<clip.duration) return clip.sample_clamped(float(elapsed),pose);
		}
		uniform.rest.sample(float(std::fmod(time,uniform.rest.duration)),pose);
	};
	if (!world || replyAt<0 || reply>=uniform.replies.size()) return stand(target,world);

	// A response may interrupt a gesture, but never resume halfway through
	// one after a move, aim or shot. Only the transition needs two samples.
	const auto& clip = uniform.replies[reply];
	const float age = std::max(0.f,float(now-replyAt));
	if (age>=clip.duration || started>replyAt || aimChanged>replyAt || shotAge<=age)
		return stand(target,age>=clip.duration+elapsed);
	clip.sample_clamped(age,target);
	constexpr float fade = .18f;
	const float edge = std::min(age,clip.duration-age);
	if (edge<fade)
	{
		std::array<simplegl::Mat4,simplegl::max_skin_joints> from;
		stand(std::span(from).first(target.size()),age<fade);
		BlendFrom(target,from,edge/fade);
	}
}

float Swing::Time(float interpolation) const
{
	float frame = std::max(0.f,float(age)-1+interpolation);
	// Let a landed blow hang for two ticks. The follow-through still
	// ends at the same time as a miss, without stopping the simulation.
	if (hit && frame>contact)
		frame = contact+std::max(0.f,frame-contact-2)*(duration-contact)/(duration-contact-2);
	return frame/simplegl::PhysicsWorld::ticks_per_second;
}

float Swing::Blend(float time)
{
	const float frame = time*simplegl::PhysicsWorld::ticks_per_second;
	const float t = std::clamp(std::min(frame/7.f,(duration-frame)/9.f),0.f,1.f);
	return t*t*(3-2*t);
}

void SoldierAnimation::Draw(const DrawContext& context, const SoldierModel& model, const simplegl::Mat4& body,
	simplegl::Color tint, Weapon equipped, Motion motion, Rank rank, float shotAge, View view, Swing swing)
{
	using namespace simplegl;
	const bool local = view==View::FirstPerson;
	if (aiming!=(view==View::Aiming))
	{
		aiming = view==View::Aiming;
		aimChanged = context.seconds;
	}
	if (motion!=current)
	{
		previous = current;
		current = motion;
		previousChanged = changed;
		changed = context.seconds;
	}
	// Motion transitions still advance off screen. Five metres covers the
	// tallest stance, gun and the extended prone pose of the current rigs.
	const auto& root = body.values;
	if (!local && !context.bounds.Visible({root[12],root[13],root[14]},5)) return;
	const bool swap = !local && rank==Rank::Sarge && equipped!=Weapon::Sidearm;
	const auto& uniform = model.uniforms[swap ? SoldierModel::Equipment(rank,equipped) : unsigned(rank)];
	std::array<Mat4,max_skin_joints> palette;
	auto pose = std::span(palette).first(uniform.rest.joint_count);
	const float t = swing.Busy() && !local ? swing.Time(context.interpolation) : 0.f;
	const float weight = t>0 ? Swing::Blend(t) : 0.f;
	// During the middle of a standing attack the action supplies every
	// joint. Skip sampling a second pose that would have zero influence.
	const bool fullStrike = weight==1 && current==Motion::Standing;
	if (!fullStrike)
	{
		shotAge = std::max(0.f,shotAge-(1-context.interpolation)/simplegl::PhysicsWorld::ticks_per_second);
		Sample(uniform,pose,context.seconds,current,shotAge,view,equipped);
		const float blend = std::clamp(float((context.seconds-changed)/.14),0.f,1.f);
		if (blend<1 && previous!=current)
		{
			std::array<Mat4,max_skin_joints> from;
			Sample(uniform,std::span(from).first(pose.size()),context.seconds,previous,shotAge,view,equipped);
			BlendFrom(pose,from,blend);
		}
	}
	if (fullStrike) uniform.Strike(equipped,swing.second).sample_clamped(t,pose);
	else if (weight>0)
	{
		const auto& action = uniform.Strike(equipped,swing.second);
		if (current==Motion::Walking || current==Motion::Running)
			uniform.UpperBody(pose,action,t,weight);
		else
		{
			std::array<Mat4,max_skin_joints> strike;
			auto sample = std::span(strike).first(pose.size());
			action.sample_clamped(t,sample);
			// Crouching and crawling must keep the feet, head and chest
			// inside the short capsule. Only the arms follow the action.
			if (current==Motion::Prone || current==Motion::Crouch)
			{
				const float shoulder = rank==Rank::Sarge && (!swap || equipped==Weapon::None) ? 1.61f : 1.43f;
				const auto shift = translation(current==Motion::Prone ? Vec3{0,.37f-shoulder,-.52f} : Vec3{0,-.42f,0});
				for (unsigned i=0;i<pose.size();++i)
					sample[i] = uniform.bones[i]==3 ? shift*sample[i] : pose[i];
			}
			BlendFrom(pose,sample,1-weight);
		}
	}
	// A hit rocks the shoulders away from the contact without knocking
	// the feet off a path, moving the capsule or disturbing local aim.
	const float sinceHit = float(context.seconds-hitAt);
	if (!local && sinceHit>=0 && sinceHit<.28f && current!=Motion::Prone)
	{
		const auto axis = hitDirection;
		const float angle = sim::atan2(root[0]*axis.x+root[2]*axis.z,root[8]*axis.x+root[10]*axis.z);
		const auto pivot = (pose[uniform.waistJoint]*translation(uniform.waistCenter)).values;
		const Vec3 waist{pivot[12],pivot[13],pivot[14]};
		const float f = sinceHit/.28f;
		const float tilt = .51f*(1-f)*(1-f)*sim::sin(5*f);
		const auto bend = translation(waist)*rotation_y(angle)*rotation_x(tilt)*rotation_y(-angle)*translation(waist*-1);
		for (unsigned i=0;i<pose.size();++i)
			if (uniform.bones[i]>=1 && uniform.bones[i]<=3) pose[i] = bend*pose[i];
	}
	if (!swap || equipped==Weapon::None)
	{
		const auto& geometry = local ? uniform.body : swap ? uniform.unarmed : uniform.mesh;
		return context.DrawMesh(geometry,body,Uniform::Tint(tint),false,pose);
	}
	// Sample the specialist only once. The weapon follows its original
	// joints and Sarge wears the same pose with his own face and uniform.
	const auto& captain = model.uniforms[unsigned(Rank::Sarge)];
	std::array<Mat4,max_skin_joints> fitted;
	auto soldier = std::span(fitted).first(captain.rest.joint_count);
	uniform.CaptainPose(soldier,pose);
	constexpr float size = 1/regularSize;
	const auto rootFit = body*scaling({size,size,size});
	context.DrawMesh(captain.unarmed,rootFit,Uniform::Tint(tint),false,soldier);
	context.DrawMesh(uniform.gear,rootFit,Uniform::Tint(tint),false,pose);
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
	// This is also the authority for replayed LAN and passenger orders.
	if (rank!=Rank::Sarge || unsigned(weapon)>=std::size(arsenal) || weapon==equipped_weapon || reload>0 || swing.Busy()) return;
	inventory[unsigned(equipped_weapon)] = {rounds,magazines};
	const auto ammo = inventory[unsigned(weapon)];
	equipped_weapon = weapon;
	rounds = ammo.rounds < 0 ? Spec(weapon).capacity : ammo.rounds;
	magazines = ammo.magazines;
}

void ArmyMen::Reload()
{
	if (!health || swing.Busy() || equipped_weapon == Weapon::None || rounds == Spec(equipped_weapon).capacity || !magazines || reload > 0) return;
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
	swing = {};
	fallen = character.feet();
	jump_requested = false;
	character.set_external_position(spawn - simplegl::Vec3{0,100,0});
}

void ArmyMen::ResetAt(simplegl::Vec3 point, double now)
{
	spawn = point;
	swing = {};
	glue = {};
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
	// Keep an individual rhythm, but leave the previous life’s pose behind.
	animation = {.changed=now,.phase_offset=animation.phase_offset};
	character.set_external_position(point, StanceFor(motion).capsule);
	character.respawn(point);
}

void ArmyMen::Tick(float seconds)
{
	glue.Step();
	if (reload > 0 && !swing.Busy() && (reload -= seconds) <= 0)
	{
		reload = 0;
		rounds = Spec(equipped_weapon).capacity;
	}
	shotAge += seconds;
	cooldown = std::max(0.f,cooldown-seconds*rates.fire);
	recoil *= float(std::exp(-10.0*seconds));
	if (recoil < 0.001f) recoil = 0;
}

std::optional<Shot> ArmyMen::Launch(simplegl::Vec3 eye, simplegl::Vec3 aim, bool aiming,
	float radius, float angle, bool solveArc) const
{
	using simplegl::Vec3;
	const auto length = [](Vec3 v) { return std::sqrt(simplegl::dot(v,v)); };
	if (length(aim) < 0.001f) return {};
	const Vec3 forward = aim * (1.f/length(aim));
	auto right = simplegl::cross(forward,{0,1,0});
	right = length(right) > 0.001f ? right*(1.f/length(right)) : Vec3{1,0,0};
	const auto up = simplegl::cross(right,forward);
	const auto origin = eye + forward*0.18f + right*(aiming ? 0.02f : 0.21f) - up*(aiming ? 0.06f : 0.22f);

	const Vec3 delta = aim + eye - origin;
	auto direction = delta*(1.f/std::max(length(delta),0.001f))
		+ right*(radius*sim::cos(angle)) + up*(radius*sim::sin(angle) + recoil*0.044f);
	const auto& spec = Spec(equipped_weapon);
	if (spec.FiresInArc() && solveArc)
	{
		// Select the low grenade arc or high mortar arc. Don't spend a shell
		// when the target is beyond the ballistic envelope on an uphill slope.
		const float horizontal = sim::hypot(delta.x,delta.z);
		const float v2 = spec.speed*spec.speed;
		const float g = spec.gravity;
		const float square = v2*v2-g*(g*horizontal*horizontal+2*delta.y*v2);
		if (square<0 || horizontal<.1f) return {};
		const float pitch = sim::atan2(v2+(equipped_weapon==Weapon::Mortar ? 1.f : -1.f)*std::sqrt(square),g*horizontal);
		const float scale = sim::cos(pitch)/horizontal;
		direction = {delta.x*scale,sim::sin(pitch),delta.z*scale};
	}
	auto launch = direction*(1.f/length(direction));
	if (spec.FiresInArc() && !solveArc)
	{
		// Add elevation to the sight line, retaining vertical aiming control.
		const float pitch = std::clamp(sim::asin(std::clamp(launch.y,-1.f,1.f)) +
			(equipped_weapon == Weapon::Mortar ? 1.05f : .42f),-1.5f,1.5f);
		launch = Vec3{right.z*sim::cos(pitch),sim::sin(pitch),-right.x*sim::cos(pitch)};
	}
	return Shot{origin, launch, team, false, equipped_weapon};
}

std::optional<Shot> ArmyMen::FireRifle(simplegl::Vec3 eye, simplegl::Vec3 aim,
	bool aiming, std::minstd_rand& random, bool solveArc)
{
	if (!health || glue.Stuck() || swing.Busy() || equipped_weapon == Weapon::None || reload > 0 || !rounds || cooldown > 0.0001f)
		return {};
	// Sample a disk around the sight line. Prior shots lift the next round.
	const float movement = motion == Motion::Running ? 3.f : motion == Motion::Walking ? 1.6f : 1.f;
	const float support = motion == Motion::Prone ? 0.55f : motion == Motion::Crouch ? 0.75f : 1.f;
	const float spread = (aiming ? (equipped_weapon==Weapon::Sniper ? .001f : .004f) : .013f)*support*movement + recoil*0.009f;
	const float radius = spread*std::sqrt(UnitRoll(random));
	const float angle = UnitRoll(random)*2.f*std::numbers::pi_v<float>;
	const auto shot = Launch(eye,aim,aiming,radius,angle,solveArc);
	if (!shot) return {};
	const auto& spec = Spec(equipped_weapon);
	recoil = std::min(1.f, recoil + support*(aiming ? 0.45f : 0.76f));
	shotAge = 0;
	cooldown = spec.interval;
	if (--rounds == 0) Reload();
	return shot;
}

simplegl::Vec3 Player::ArcTarget(Mission& mission) const
{
	const auto view = View(1);
	return Shot{view.eye,view.direction,team,false,equipped_weapon}.AimPoint(mission);
}

Player::Player(simplegl::PhysicsWorld& world, Team assigned) :
	ArmyMen(world, {0,-120,0}, assigned), mounted(true)
{
}

simplegl::Vec3 Player::Forward() const
{
	return {sim::sin(yaw), 0, -sim::cos(yaw)};
}

static constexpr unsigned sidewaysShift = 10, forwardShift = 17, axisMask = 127;

unsigned Player::Stick(float right, float forward)
{
	const auto axis = [](float value, Button positive, Button negative, unsigned shift) {
		const auto strength = unsigned(std::min(std::abs(value),1.f)*axisMask+.5f);
		if (!strength) return 0u;
		// Full stick is exactly the same command as a keyboard press.
		return (value>0 ? positive : negative) | (strength==axisMask ? 0u : strength<<shift);
	};
	return axis(right,Right,Left,sidewaysShift) | axis(forward,ForwardKey,Back,forwardShift);
}

simplegl::Vec2 Player::Movement(unsigned buttons)
{
	const auto axis = [buttons](Button positive, Button negative, unsigned shift) {
		const auto strength = (buttons>>shift)&axisMask;
		const float sign = float(bool(buttons&positive))-float(bool(buttons&negative));
		return strength ? sign*float(strength)/axisMask : sign;
	};
	return {axis(Right,Left,sidewaysShift),axis(ForwardKey,Back,forwardShift)};
}

bool Player::ValidButtons(unsigned buttons)
{
	return buttons>>(forwardShift+7)==0 &&
		(!((buttons>>sidewaysShift)&axisMask) || (buttons&(Right|Left))) &&
		(!((buttons>>forwardShift)&axisMask) || (buttons&(ForwardKey|Back)));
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

	// Limit diagonals without amplifying a partial thumbstick deflection.
	const auto forward = Forward();
	const simplegl::Vec3 right{-forward.z, 0, forward.x};
	const auto direction = forward * advance + right * strafe;
	const float length_squared = simplegl::dot(direction, direction);
	const float speed = StanceFor(motion).move_speed * (motion==Motion::Running ? pace : 1.f);
	walk_velocity = direction * (speed / std::sqrt(std::max(1.f,length_squared)));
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
		stride = std::fmod(stride + seconds*rates.move*(motion == Motion::Running ? 10.f : 6.7f),cycle);
	// Consume the queued jump once, even when a frame needs several physics ticks.
	character.move(walk_velocity*(glue.Speed()*rates.move),jump_requested && !glue.Stuck());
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
		Forward() * sim::cos(elevation) + simplegl::Vec3{0, sim::sin(elevation), 0}
	};
}

void Player::Draw(const DrawContext&) const
{
	// Game draws the local body and weapon after the world pass.
}

Marksman::Marksman(simplegl::PhysicsWorld& world, const SoldierModel& soldier, Team assigned_team,
	simplegl::Vec3 position) :
	ArmyMen(world, position, assigned_team), model(soldier)
{
	animation.phase_offset = std::abs(position.x * 0.31 + position.z * 0.17);
}

void Marksman::Park()
{
	parked = true;
	character.set_external_position(spawn-simplegl::Vec3{0,100,0});
}

bool Marksman::Active() const
{
	return !parked && health>0;
}

// Single clicks are local feedback. They never issue orders or consume
// simulation randomness, even on a shared team.
void Marksman::Respond(double now)
{
	if (!Active() || swing.Busy() || facility>=0 || motion!=Motion::Standing || brain.aiming ||
		shotAge<3 || now-animation.aimChanged<1 || equipped_weapon!=Spec(rank).weapon) return;
	const auto& replies = model.uniforms[unsigned(rank)].replies;
	if (replies.empty()) return;
	if (animation.replyAt>=0)
	{
		if (now-animation.replyAt<replies[animation.reply].duration+.25) return;
		animation.reply = (animation.reply+1)%unsigned(replies.size());
	}
	animation.replyAt = now;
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
	if (!health || facility>=0) return;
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
	character.move(brain.moving*(glue.Speed()*rates.move),jump_requested && !glue.Stuck());
	jump_requested = false;
	brain.jump = false;
}

void Marksman::Draw(const DrawContext& context) const
{
	if (!Active()) return;
	const auto feet = character.feet(context.interpolation);
	if (!context.Seen(feet)) return;
	const auto body = simplegl::translation(feet)
		* simplegl::rotation_y(heading + std::numbers::pi_v<float>);
	animation.Draw(context, model, body,
		TeamColor(team), equipped_weapon, motion, rank, shotAge,
		brain.aiming ? SoldierAnimation::View::Aiming : SoldierAnimation::View::World,swing);
}
