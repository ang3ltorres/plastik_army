#include "vehicle.hpp"
#include "mission.hpp"
#include "simulation.hpp"

#include <cmath>
#include <algorithm>
#include <numeric>
#include <numbers>
#include <stdexcept>

static constexpr float full_turn = 2.0f * std::numbers::pi_v<float>;

Vehicle::Vehicle(simplegl::Vec3 position, float speed, float turn_speed) :
	patrol(position, speed, turn_speed)
{
}

void TankModel::LoadRig(simplegl::Renderer3D& renderer, const char* path, VehicleKind kind)
{
	auto rig = simplegl::load_animated_gltf(path,true,"vehicle");
	const auto expected = kind==VehicleKind::Dumdum ? Palette{}.size() : bounds.size();
	const auto* action = kind==VehicleKind::Huey ? "default" :
		kind==VehicleKind::Tank || kind==VehicleKind::Halftrack ? "fire" : "move";
	if (rig.clips.size()!=1 || rig.joints.size()!=expected || rig.clips.front().name!=action)
		throw std::runtime_error(std::string("Unexpected vehicle rig in ")+path);
	motion = std::move(rig.clips.front());
	base = CreateTeamMesh(renderer,rig.mesh);
	// Keep the existing physical partitions. The extra robot joints belong
	// to its body, so swinging arms do not need individual Jolt objects.
	for (auto& box : bounds) box = {rig.mesh.bounds.max,rig.mesh.bounds.min};
	for (unsigned i=0;i<rig.mesh.vertices.size();++i)
	{
		const unsigned joint = rig.mesh.skin[i].joints[0];
		auto& [a,b] = bounds[joint<3 ? joint : 0];
		const auto p = rig.mesh.vertices[i].position;
		a = {std::min(p.x,a.x),std::min(p.y,a.y),std::min(p.z,a.z)};
		b = {std::max(p.x,b.x),std::max(p.y,b.y),std::max(p.z,b.z)};
	}
	for (const auto& box : bounds)
		if (box.min.x>box.max.x) throw std::runtime_error(std::string("Missing vehicle section in ")+path);
}

TankModel::TankModel(simplegl::Renderer3D& renderer, const char* path, VehicleKind kind)
{
	if (kind!=VehicleKind::Plane) LoadRig(renderer,path,kind);
	else
	{
		// The fighter is reconstructed from static wreckage.
		constexpr auto paint = Paint::GreenCanvas;
		auto data = simplegl::load_gltf(path,{.load_normals=true,.load_textures=true,.root_node="base"});
		base = CreateTeamMesh(renderer,data,paint);
		auto ring = simplegl::load_gltf(path,{.load_normals=true,.load_textures=true,.root_node="turret"});
		auto gun = simplegl::load_gltf(path,{.load_normals=true,.load_textures=true,.root_node="cannon"});
		bounds = {data.bounds,ring.bounds,gun.bounds};
		turret = CreateTeamMesh(renderer,ring,paint);
		cannon = CreateTeamMesh(renderer,gun,paint);
	}
	if (kind!=VehicleKind::Plane && kind!=VehicleKind::Huey && kind!=VehicleKind::Dumdum)
	{
		const bool belt = kind==VehicleKind::Tank || kind==VehicleKind::Bulldozer;
		auto gear = simplegl::load_gltf(path,{.load_normals=true,.load_textures=true,.root_node=belt ? "tracks" : "wheels"});
		if (belt) tracks = CreateTeamMesh(renderer,gear);
		else
		{
			// Both axles share one draw and one set of materials. Classify
			// the four disconnected tyres once in the model's bind space.
			std::array<simplegl::Bounds3D,4> tires;
			for (auto& tire : tires) tire = {gear.bounds.max,gear.bounds.min};
			gear.skin.reserve(gear.vertices.size());
			for (auto& vertex : gear.vertices)
			{
				auto p = vertex.position;
				const auto joint = std::uint8_t((p.x>0 ? 1 : 0) + (p.z>0 ? 2 : 0));
				auto& [a,b] = tires[joint];
				a = {std::min(p.x,a.x),std::min(p.y,a.y),std::min(p.z,a.z)};
				b = {std::max(p.x,b.x),std::max(p.y,b.y),std::max(p.z,b.z)};
				gear.skin.push_back({{joint},{1}});
			}
			for (unsigned i=0;i<hub.size();++i)
				hub[i] = (tires[i].min+tires[i].max)*.5f;
			wheelRadius = (tires[0].max.y-tires[0].min.y)*.5f;
			wheels = CreateTeamMesh(renderer,gear);
			if (kind==VehicleKind::Halftrack)
			{
				auto belts = simplegl::load_gltf(path,{.load_normals=true,.load_textures=true,.root_node="tracks"});
				tracks = CreateTeamMesh(renderer,belts);
			}
			if (kind==VehicleKind::Truck)
				load = renderer.create_mesh(simplegl::load_gltf(path,{.load_normals=true,.load_textures=true,.root_node="cargo"}));
		}
		auto& [a,b] = bounds[0];
		const auto [p,q] = gear.bounds;
		a = {std::min(p.x,a.x),std::min(p.y,a.y),std::min(p.z,a.z)};
		b = {std::max(q.x,b.x),std::max(q.y,b.y),std::max(q.z,b.z)};
	}
	// A rotating gun may overhang a wall. Include fixed equipment such as
	// the bulldozer blade and the truck bed in the driving footprint.
	chassis = bounds[0];
	if (kind==VehicleKind::Bulldozer || kind==VehicleKind::Truck || kind==VehicleKind::Medic)
		for (const auto& part : bounds)
		{
			chassis.min.x = std::min(chassis.min.x,part.min.x);
			chassis.max.x = std::max(chassis.max.x,part.max.x);
			chassis.min.z = std::min(chassis.min.z,part.min.z);
			chassis.max.z = std::max(chassis.max.z,part.max.z);
		}
	half_extent = (bounds[0].max - bounds[0].min) * (scale * 0.5f);
	hull_center = (bounds[0].min + bounds[0].max) * (scale * 0.5f);
	// The rendered hull turns 180 degrees to face patrol forward.
	hull_center.x = -hull_center.x;
	hull_center.z = -hull_center.z;

	// All sections now share the hull's bind space.
	const auto& ring = bounds[1];
	turret_pivot = {std::midpoint(ring.min.x, ring.max.x), ring.min.y, std::midpoint(ring.min.z, ring.max.z)};
	turret_half_extent = (ring.max - ring.min) * (scale * 0.5f);
	turret_center = {-turret_pivot.x * scale, turret_pivot.y * scale + turret_half_extent.y, -turret_pivot.z * scale};
	const auto& barrel = bounds[2];
	cannon_pivot = {std::midpoint(barrel.min.x, barrel.max.x), std::midpoint(barrel.min.y, barrel.max.y),
		barrel.max.z};
	muzzle = {cannon_pivot.x, cannon_pivot.y, barrel.min.z};
}

float TankModel::TurnRadius() const
{
	// The pivot can be off-center. Use the farthest corner at any heading.
	return sim::hypot(std::max(-chassis.min.x,chassis.max.x),std::max(-chassis.min.z,chassis.max.z));
}

Tank::Tank(simplegl::PhysicsWorld& world, const simplegl::HeightField& field, const TankModel& model, simplegl::Vec3 position, VehicleKind type) :
	Vehicle(position, fleet[unsigned(type)].speed * (type==VehicleKind::Bulldozer || type==VehicleKind::Dumdum ? .8f : .52f),
		type==VehicleKind::Bulldozer || type==VehicleKind::Truck || type==VehicleKind::Dumdum ? 3.5f : 1.5f),
	physics(world), terrain(field), kind(type), spec(fleet[unsigned(type)]), armor(spec.armor), shells(spec.capacity),
	parts(model)
{
	FollowTerrain();
}

// Sample the axle and track contacts, so an uphill vehicle follows the ramp
// without turning the steering controller or the route into a 3D simulation.
void Tank::FollowTerrain()
{
	previousSlope = slope;
	if (Airborne() || !armor) return;
	if (drive.flying)
	{
		// Ease the nose through the top of the arc. Do not lean into the
		// terrain below until the tires touch it again.
		const float speed = std::max(10.f,std::abs(drive.speed));
		const float tilt = std::clamp(drive.vertical/speed,-.32f,.44f);
		const simplegl::Vec3 target{drive.speed<0 ? -tilt : tilt,0,0};
		slope = slope+(target-slope)*.13f;
		return;
	}
	const float c = sim::cos(patrol.heading), s = sim::sin(patrol.heading);
	const auto along = [&](simplegl::Vec3 axis, float span) {
		const auto a = patrol.position + axis*span, b = patrol.position-axis*span;
		const float high = terrain.height(a.x,a.z), low = terrain.height(b.x,b.z);
		const float rise = std::clamp((high-low)/(2*span),-.48f,.48f);
		return std::pair{sim::atan(rise),.5f*(high+low)-patrol.position.y};
	};
	const auto [pitchAngle,lift] = along({s,0,c},parts.half_extent.z*.78f);
	const auto [bank,edge] = along({-c,0,s},parts.half_extent.x*.82f);
	const float lean = std::clamp(drive.turn*drive.speed*.003f,-.075f,.075f);
	const simplegl::Vec3 target{pitchAngle,std::clamp(std::max(lift,edge),0.f,.7f),bank+lean};
	slope = slope+(target-slope)*.32f;
	if (simplegl::dot(target-slope,target-slope)<.000001f) slope = target;
}

simplegl::Mat4 Tank::Tilt(float interpolation) const
{
	const auto tilt = previousSlope+(slope-previousSlope)*interpolation;
	if (tilt==simplegl::Vec3{}) return {};
	const float s = sim::sin(tilt.z), c = sim::cos(tilt.z);
	const simplegl::Mat4 bank{{c,s,0,0,-s,c,0,0,0,0,1,0,0,0,0,1}};
	auto pose = simplegl::rotation_x(tilt.x)*bank;
	pose.values[13] = tilt.y;
	return pose;
}

void Tank::MountSuspension()
{
	const bool heavy = kind==VehicleKind::Tank;
	const float mass = heavy ? 1800.f : kind==VehicleKind::Jeep ? 650.f : 1100.f;
	mount = std::make_unique<Suspension>(physics,parts.half_extent,mass,heavy ? 2.7f : 3.6f);
}

void Tank::Impulse(simplegl::Vec3 impulse, simplegl::Vec3 contact)
{
	if (!armor || kind==VehicleKind::Plane) return;
	if (!mount) MountSuspension();
	// Convert a world-space push and moment arm into the moving hull frame.
	// A broadside rotates around the tracks, a straight shot pitches the nose.
	const float c = -sim::cos(patrol.heading), s = -sim::sin(patrol.heading);
	const auto local = [c,s](simplegl::Vec3 v) -> simplegl::Vec3 {
		return {c*v.x-s*v.z,v.y,s*v.x+c*v.z};
	};
	const auto& h = parts.hull_center;
	mount->spring.apply_impulse(local(impulse),local(contact-patrol.position)-simplegl::Vec3{-h.x,h.y,-h.z});
}

simplegl::Mat4 Tank::Hull(float interpolation) const
{
	auto frame = patrol.Transform(interpolation)*simplegl::rotation_y(std::numbers::pi_v<float>);
	if (slope!=simplegl::Vec3{} || previousSlope!=simplegl::Vec3{}) frame = frame*Tilt(interpolation);
	if (!mount) return frame;
	auto pose = mount->current;
	if (interpolation!=1)
		for (unsigned i=0;i<16;++i)
			pose.values[i] = std::lerp(mount->previous.values[i],pose.values[i],interpolation);
	const auto& h = parts.hull_center;
	const simplegl::Vec3 pivot{-h.x,h.y,-h.z};
	return frame*simplegl::translation(pivot)*pose*simplegl::translation(pivot*-1);
}

// The mission can steer the turret or raise a truck bed before Update.
// Keep the old pose for intermediate frames. Physics always uses the new one.
void Tank::RememberPose()
{
	drive.boosting = false;
	previous_yaw = turret_yaw;
	previousPitch = pitch;
	previousTipping = tipping;
}

void Tank::Update(float seconds)
{
	glue.Step();
	if (patrol.position!=patrol.previous || patrol.previous_heading!=patrol.heading || previousSlope!=slope)
		FollowTerrain();
	if (mount)
	{
		// Sample the completed Jolt tick once. Collision, sights and projectiles
		// all use that exact transform until the next fixed simulation tick.
		if (!armor || !mount->spring.active()) mount.reset();
		else
		{
			mount->previous = mount->current;
			mount->current = mount->spring.transform();
		}
	}
	if (reload > 0 && (reload -= seconds) <= 0) { shells = spec.capacity; reload = 0; }
	previousCooldown = cooldown;
	cooldown = std::max(0.f, cooldown-seconds*rates.fire);
	if (!armor) return;
	if (drive.boosting || drive.charge<GroundDrive::full) drive.UpdateCharge();
	previousPhase = phase;
	if (Airborne())
	{
		if (crew[0])
		{
			if (kind==VehicleKind::Huey) phase = std::remainder(phase+seconds,parts.motion.duration);
			else phase = std::remainder(phase+seconds*20,full_turn);
		}
		return;
	}
	previousRoll = roll;
	previousSteering = steering;
	previousMoving = moving;
	if (crew[0] || Remote())
	{
		const auto delta = patrol.position-patrol.previous;
		const float turn = std::remainder(patrol.heading-patrol.previous_heading,full_turn);
		const float travel = delta.x*sim::sin(patrol.heading)+delta.z*sim::cos(patrol.heading);
		// Actual signed distance handles reverse, coasting and blocked wheels.
		roll = std::remainder(roll+travel/(parts.wheels ? parts.wheelRadius : 1.f),full_turn);
		if (kind!=VehicleKind::Tank && kind!=VehicleKind::Halftrack)
		{
			const float cycle = parts.motion.duration;
			const float dt = std::clamp(travel/patrol.speed,-seconds,seconds);
			phase = std::remainder(phase+dt,cycle);
			const float weight = std::abs(dt)>.001f ? 1.f : 0.f;
			moving += std::clamp(weight-moving,-seconds*7,seconds*7);
		}
		const auto target = std::clamp(turn*11.f,-.44f,.44f);
		steering += (target-steering)*std::min(1.f,seconds*12);
	}
	else moving = std::max(0.f,moving-seconds*7);
}

std::array<simplegl::Mat4,4> Tank::WheelPose(float interpolation) const
{
	std::array<simplegl::Mat4,4> pose;
	const float angle = previousRoll+std::remainder(roll-previousRoll,full_turn)*interpolation;
	const auto spin = simplegl::rotation_x(-angle);
	const auto steer = simplegl::rotation_y(std::lerp(previousSteering,steering,interpolation))*spin;
	for (unsigned i=0;i<pose.size();++i)
		pose[i] = simplegl::translation(parts.hub[i])*(i<2 ? steer : spin)*simplegl::translation(parts.hub[i]*-1);
	return pose;
}

float Tank::MinPitch() const
{
	float depression = Airborne() ? -1.45f : -.32f;
	if (kind==VehicleKind::Huey)
	{
		// Keep the muzzle above the desk during takeoff and landing.
		const float clearance = patrol.position.y+parts.turret_pivot.y-.08f;
		depression = std::max(depression,-sim::asin(std::min(1.f,clearance/-parts.muzzle.z)));
	}
	return depression;
}

void Tank::Reload()
{
	if (shells>=spec.capacity || !magazines || reload>0) return;
	shells = 0;
	--magazines;
	reload = 4.f;
}

std::optional<Shot> Tank::AimCannon(float yaw, float elevation, bool fire, bool reload_requested)
{
	if (!crew[0] || !armor || !Armed()) return {};
	turret_yaw = std::remainder(yaw-patrol.heading,full_turn);
	if (slope!=simplegl::Vec3{})
	{
		// Stabilize the sight against terrain grade. Recoil still reaches the
		// optic, barrel and reticle together through the common hull transform.
		const auto& m = Tilt(1).values;
		const simplegl::Vec3 d{-sim::sin(turret_yaw)*sim::cos(elevation),sim::sin(elevation),-sim::cos(turret_yaw)*sim::cos(elevation)};
		const auto axis = [&](unsigned j){ return d.x*m[j]+d.y*m[j+1]+d.z*m[j+2]; };
		turret_yaw = sim::atan2(-axis(0),-axis(8));
		elevation = sim::asin(std::clamp(axis(4),-1.f,1.f));
	}
	pitch = std::clamp(elevation,MinPitch(),MaxPitch());
	if (!shells || reload_requested) Reload();
	if (!fire || glue.Stuck() || cooldown > 0 || !shells) return {};
	--shells;
	const auto shot = Shell();
	// The half-track clip contains two distinct kicks. Alternate halves
	// per accepted shot, even if the crew reloads while the gun is cycling.
	if (kind==VehicleKind::Halftrack) phase = shells%2 ? 0.f : .5f;
	previousCooldown = cooldown = spec.interval;
	const float kick = kind==VehicleKind::Tank ? 9400.f : kind==VehicleKind::Jeep ? 510.f : 620.f;
	Impulse(shot.direction*-kick,shot.origin);
	return shot;
}

void Tank::Damage(int amount)
{
	if (!armor) return;
	armor = std::max(0, armor-amount);
}

static simplegl::Mat4 TurretSweep(const simplegl::Mat4& hull, simplegl::Vec3 pivot, float yaw)
{
	return hull*simplegl::translation(pivot)*simplegl::rotation_y(yaw)*simplegl::translation(pivot*-1.f);
}

simplegl::Mat4 Tank::BarrelPose(const simplegl::Mat4& sweep, float interpolation) const
{
	const float elevation = std::lerp(previousPitch,pitch,interpolation);
	return sweep * parts.cannon_rest * simplegl::translation(parts.cannon_pivot)
		* simplegl::rotation_x(elevation) * simplegl::translation(parts.cannon_pivot * -1.0f);
}

void Tank::Fly(float seconds, float climb, float floor)
{
	patrol.position.y = std::clamp(patrol.position.y+climb*seconds*10,floor,floor+26.f);
	patrol.position.x = std::clamp(patrol.position.x,-flightLimit,flightLimit);
	patrol.position.z = std::clamp(patrol.position.z,-flightLimit,flightLimit);
}

// A helicopter hovers at its order. A fighter keeps flying a circuit over it.
void Tank::Approach(simplegl::Vec3 goal, float seconds, float floor, bool rearming, bool landing)
{
	if (!crew[0] || !armor) return;
	auto& path = patrol;
	goal.y = path.position.y;
	const auto delta = goal-path.position;
	const float distance = sim::hypot(delta.x,delta.z);
	if (path.position.y<=floor && distance < 1) return;
	path.previous = path.position;
	path.previous_heading = path.heading;
	if (landing && distance<1)
	{
		Fly(seconds,-1,floor);
		return;
	}
	if (path.position.y-floor >= 8)
	{
		if (kind == VehicleKind::Plane && !landing)
		{
			const float bearing = sim::atan2(delta.x,delta.z);
			// The normal 14 m orbit stays outside the 11 m resupply ring.
			const float orbit = rearming ? 8.5f : 14.f;
			const float desired = bearing + std::clamp(2-distance/orbit,0.f,1.f)*full_turn*.25f;
			const float turn = std::remainder(desired-path.heading,full_turn);
			const float step = 2.6f*seconds*rates.move;
			path.heading = std::remainder(path.heading+std::clamp(turn,-step,step),full_turn);
			const simplegl::Vec3 axis{sim::sin(path.heading),0,sim::cos(path.heading)};
			path.position = path.position+axis*(path.speed*seconds*rates.move);
		}
		else
		{
			path.target = goal;
			path.Update(seconds*rates.move);
		}
	}
	// Cruise at the same clearance above a plateau and the valley floor.
	const float climb = std::clamp(floor+spec.altitude-path.position.y,-seconds*10,seconds*10);
	path.position.y += climb;
	Fly(seconds,0,floor);
}

Shot Tank::Shell() const
{
	if (kind==VehicleKind::Plane || !Armed())
	{
		const float yaw = patrol.heading+turret_yaw;
		const simplegl::Vec3 direction{sim::sin(yaw)*sim::cos(pitch),sim::sin(pitch),sim::cos(yaw)*sim::cos(pitch)};
		// Fixed pivot avoids a jump in sight height when crossing the horizon.
		const auto eye = patrol.position+simplegl::Vec3{0,kind==VehicleKind::Plane ? parts.turret_center.y : 1.45f,0};
		return {eye+direction*.2f,direction,team,false,kind==VehicleKind::Plane ? Weapon::Missile : Weapon::Auto,colliders};
	}
	const auto transform = PartTransforms(1)[BarrelIndex()];
	const auto tip = TransformPoint(transform, parts.muzzle);
	const auto axis = tip - TransformPoint(transform, parts.cannon_pivot);
	const auto direction = axis*(1.f/std::sqrt(simplegl::dot(axis,axis)));
	return {tip,direction,team,kind==VehicleKind::Tank,kind==VehicleKind::Tank ? Weapon::Rifle : Weapon::Auto,colliders};
}

TankModel::Palette Tank::PartTransforms(float interpolation) const
{
	using namespace simplegl;
	const auto hull = Hull(interpolation);
	if (kind==VehicleKind::Plane)
	{
		const float rotor = previousPhase+std::remainder(phase-previousPhase,full_turn)*interpolation;
		const float c = sim::cos(rotor), s = sim::sin(rotor);
		const Mat4 spin{{c,s,0,0, -s,c,0,0, 0,0,1,0, 0,0,0,1}};
		const Vec3 hub{0,parts.turret_center.y,0};
		return {hull,hull*translation(hub)*spin*translation(hub*-1.f),hull};
	}

	TankModel::Palette pose{};
	const auto& clip = parts.motion;
	auto joints = std::span(pose).first(clip.joint_count);
	const float yaw = interpolation==1 ? turret_yaw :
		previous_yaw+std::remainder(turret_yaw-previous_yaw,full_turn)*interpolation;
	if (kind==VehicleKind::Tank || kind==VehicleKind::Halftrack)
	{
		const auto sweep = TurretSweep(hull,parts.turret_pivot,yaw);
		const auto barrel = BarrelPose(sweep,interpolation);
		const float elapsed = spec.interval-std::lerp(previousCooldown,cooldown,interpolation);
		const float duration = std::min(clip.duration,spec.interval);
		// Keep the exact firing transform on the first tick and between
		// shots. Resting vehicles skip sampling and all three products.
		if (elapsed<=0 || elapsed>=duration) return {hull,sweep,barrel};
		float t = elapsed/duration;
		if (kind==VehicleKind::Halftrack) t = phase+.5f*t;
		clip.sample_clamped(clip.duration*t,joints);
		// Turn the authored kick with the turret, leaving the chassis
		// facing along the road even as a broadside rocks it sideways.
		pose[0] = TurretSweep(sweep*pose[0],parts.turret_pivot,-yaw);
		pose[1] = sweep*pose[1];
		pose[2] = barrel*pose[2];
		return pose;
	}

	const bool flying = kind==VehicleKind::Huey;
	const float weight = flying ? 1.f : std::lerp(previousMoving,moving,interpolation);
	if (weight>0)
	{
		const float step = std::remainder(phase-previousPhase,clip.duration);
		clip.sample(clip.duration+previousPhase+step*interpolation,joints);
		for (auto& joint : joints)
		{
			if (weight<1)
				for (unsigned i=0;i<16;++i)
					joint.values[i] = std::lerp(Mat4{}.values[i],joint.values[i],weight);
			joint = hull*joint;
		}
	}
	else std::ranges::fill(joints,hull);
	if (Builder() && bladeCycle>0)
	{
		// The arm pivots at the rear of the chassis. Lift the blade, tip
		// its lip forward and press it down before the pool spreads.
		const auto ease = [](float t) {
			t = std::clamp(t,0.f,1.f);
			return t*t*(3-2*t);
		};
		const float lift = ease(bladeCycle/.36f)-ease((bladeCycle-.4f)/.24f);
		const float tip = ease((bladeCycle-.24f)/.29f)-ease((bladeCycle-.62f)/.32f);
		const Vec3 pivot{0,.42f,1.34f}, edge{0,1.14f,-1.87f};
		const auto arm = translation(pivot)*rotation_x(.34f*lift)*translation(pivot*-1);
		pose[1] = pose[1]*arm;
		pose[2] = pose[2]*arm*translation(edge)*rotation_x(-.29f*tip)*translation(edge*-1);
	}
	if (Collector() && (tipping>0 || previousTipping>0))
	{
		const Vec3 hinge{0,2.15f,2.25f};
		const float lift = std::lerp(previousTipping,tipping,interpolation);
		pose[1] = pose[1]*translation(hinge)*rotation_x(lift)*translation(hinge*-1);
	}
	if (flying || kind==VehicleKind::Jeep)
	{
		// The chin gun and jeep mount are stabilized against idle rocking.
		// Both the optic and the physical shot use this same barrel matrix.
		const auto sweep = TurretSweep(hull,parts.turret_pivot,yaw);
		if (!flying) pose[1] = sweep;
		pose[BarrelIndex()] = BarrelPose(sweep,interpolation);
	}
	return pose;
}

float Tank::CargoScale() const
{
	const float remaining = haul.returning ? std::clamp(float(Passage::suctionEnd-haul.progress)/
		(Passage::suctionEnd-Passage::suctionStart),0.f,1.f) : 1.f;
	return float(cargo)/capacity*remaining;
}

simplegl::Vec3 Tank::CargoPoint(float interpolation) const
{
	const auto tray = PartTransforms(interpolation)[1];
	return TransformPoint(tray,{0,2.3f+1.9f*CargoScale(),Passage::bedOffset});
}

void Tank::Draw(const DrawContext& context) const
{
	if (!armor) return;
	const auto center = patrol.previous+(patrol.position-patrol.previous)*context.interpolation;
	// Leave room for the entire rotor sweep, tilted chassis and recoil.
	if (!context.Seen(center) || !context.bounds.Visible(center,Airborne() ? 20.f : 12.f)) return;
	const auto matrices = PartTransforms(context.interpolation);
	const auto tint = TeamColor(team);
	if (parts.motion.joint_count)
		context.DrawMesh(parts.base,{},tint,kind==VehicleKind::Tank,std::span(matrices).first(parts.motion.joint_count));
	else
	{
		context.DrawMesh(parts.base,matrices[0],tint,false);
		context.DrawMesh(parts.turret,matrices[1],tint,false);
		context.DrawMesh(parts.cannon,matrices[2],tint,false);
	}
	if (parts.wheels)
	{
		auto pose = WheelPose(context.interpolation);
		// The wheels stay on the ground under the sprung cab.
		context.DrawMesh(parts.wheels,Hull(context.interpolation),tint,false,pose);
		if (cargo && parts.load)
		{
			const float scale = CargoScale();
			if (scale<=0) return;
			context.DrawMesh(parts.load,matrices[1]*simplegl::translation({0,2.3f*(1-scale),0})
				*simplegl::scaling({1,scale,1}),cargoKind==ResourceKind::Energy ? energyColor : simplegl::Color{255,235,118},false);
		}
	}
	if (parts.tracks)
	{
		const float movement = previousRoll+std::remainder(roll-previousRoll,full_turn)*context.interpolation;
		context.DrawMesh(parts.tracks,matrices[0],tint,false,{},{0,movement*(3.f/full_turn)});
	}
	if (parts.chinGun) context.DrawMesh(parts.chinGun,matrices[BarrelIndex()],tint,false);
	if ((kind==VehicleKind::Jeep || Medic()) && crew[0])
	{
		// The occupant follows the hull, independently of the gun traverse.
		const auto* driver = crew[0]->soldier;
		const auto& uniform = driver->model.uniforms[unsigned(driver->rank)];
		const float height = driver->rank==Rank::Sarge ? .68f : .79f;
		const auto seat = Medic() ? simplegl::Vec3{-.405f,height,.27f} : simplegl::Vec3{-.378f,height,.435f};
		const auto body = matrices[0]*simplegl::translation(seat);
		context.DrawMesh(uniform.driver,body,Uniform::Tint(TeamColor(driver->team)),false);
	}
}
