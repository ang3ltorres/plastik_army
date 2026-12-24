#include "vehicle.hpp"
#include "mission.hpp"

#include <cmath>
#include <algorithm>
#include <numeric>
#include <numbers>

static constexpr float full_turn = 2.0f * std::numbers::pi_v<float>;

static simplegl::Vec3 transform_point(const simplegl::Mat4& transform, simplegl::Vec3 point)
{
	const auto& m = transform.values;
	return {
		m[0] * point.x + m[4] * point.y + m[8] * point.z + m[12],
		m[1] * point.x + m[5] * point.y + m[9] * point.z + m[13],
		m[2] * point.x + m[6] * point.y + m[10] * point.z + m[14]
	};
}

Vehicle::Vehicle(simplegl::Vec3 position, float speed, float turn_speed) :
	patrol(position, speed, turn_speed)
{
}

TankModel::TankModel(simplegl::Renderer3D& renderer, const char* path, DriveType drive, Paint paint)
{
	auto data = simplegl::load_gltf(path, {.load_normals = true, .load_textures = true, .root_node = "base"});
	base = CreateTeamMesh(renderer,data,paint);
	if (drive!=DriveType::Fixed)
	{
		const bool belt = drive==DriveType::Tracks;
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
			if (drive==DriveType::HalfTrack)
			{
				auto belts = simplegl::load_gltf(path,{.load_normals=true,.load_textures=true,.root_node="tracks"});
				tracks = CreateTeamMesh(renderer,belts);
			}
			if (drive==DriveType::Hauler)
				load = renderer.create_mesh(simplegl::load_gltf(path,{.load_normals=true,.load_textures=true,.root_node="cargo"}));
		}
		auto& [a,b] = data.bounds;
		const auto [p,q] = gear.bounds;
		a = {std::min(p.x,a.x),std::min(p.y,a.y),std::min(p.z,a.z)};
		b = {std::max(q.x,b.x),std::max(q.y,b.y),std::max(q.z,b.z)};
	}
	half_extent = (data.bounds.max - data.bounds.min) * (scale * 0.5f);
	hull_center = (data.bounds.min + data.bounds.max) * (scale * 0.5f);
	// The rendered hull turns 180 degrees to face patrol forward.
	hull_center.x = -hull_center.x;
	hull_center.z = -hull_center.z;

	auto turret_data = simplegl::load_gltf_root(path, {.load_normals = true, .load_textures = true,
		.root_node = "turret"});
	auto cannon_data = simplegl::load_gltf_root(path, {.load_normals = true, .load_textures = true,
		.root_node = "cannon"});
	bounds = {data.bounds,turret_data.mesh.bounds,cannon_data.mesh.bounds};
	turret = CreateTeamMesh(renderer,turret_data.mesh,paint);
	cannon = CreateTeamMesh(renderer,cannon_data.mesh,paint);
	turret_rest = turret_data.transform;
	cannon_rest = cannon_data.transform;

	// Locate both pivots before applying the exported rotations and scale.
	// The turret yaws in hull space and the cannon pitches in its own space.
	const auto& ring = turret_data.mesh.bounds;
	turret_pivot = transform_point(turret_rest,
		{std::midpoint(ring.min.x, ring.max.x), ring.min.y, std::midpoint(ring.min.z, ring.max.z)});
	// The exported pivot is directly under the center of the turret box.
	turret_half_extent = (transform_point(turret_rest, ring.max) - transform_point(turret_rest, ring.min))
		* (scale * 0.5f);
	turret_center = {-turret_pivot.x * scale, turret_pivot.y * scale + turret_half_extent.y, -turret_pivot.z * scale};
	const auto& barrel = cannon_data.mesh.bounds;
	cannon_pivot = {std::midpoint(barrel.min.x, barrel.max.x), std::midpoint(barrel.min.y, barrel.max.y),
		barrel.max.z};
	muzzle = {cannon_pivot.x, cannon_pivot.y, barrel.min.z};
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
	const float c = std::cos(patrol.heading), s = std::sin(patrol.heading);
	const auto along = [&](simplegl::Vec3 axis, float span) {
		const auto a = patrol.position + axis*span, b = patrol.position-axis*span;
		const float high = terrain.height(a.x,a.z), low = terrain.height(b.x,b.z);
		const float rise = std::clamp((high-low)/(2*span),-.48f,.48f);
		return std::pair{std::atan(rise),.5f*(high+low)-patrol.position.y};
	};
	const auto [pitchAngle,lift] = along({s,0,c},parts.half_extent.z*.78f);
	const auto [bank,edge] = along({-c,0,s},parts.half_extent.x*.82f);
	const simplegl::Vec3 target{pitchAngle,std::clamp(std::max(lift,edge),0.f,.7f),bank};
	slope = slope+(target-slope)*.32f;
	if (simplegl::dot(target-slope,target-slope)<.000001f) slope = target;
}

simplegl::Mat4 Tank::Tilt(float interpolation) const
{
	const auto tilt = previousSlope+(slope-previousSlope)*interpolation;
	if (tilt==simplegl::Vec3{}) return {};
	const float s = std::sin(tilt.z), c = std::cos(tilt.z);
	const simplegl::Mat4 bank{{c,s,0,0,-s,c,0,0,0,0,1,0,0,0,0,1}};
	auto pose = simplegl::rotation_x(tilt.x)*bank;
	pose.values[13] = tilt.y;
	return pose;
}

void Tank::Impulse(simplegl::Vec3 impulse, simplegl::Vec3 contact)
{
	if (!armor || kind==VehicleKind::Plane) return;
	const bool heavy = kind==VehicleKind::Tank;
	if (!mount)
	{
		const float mass = heavy ? 1800.f : kind==VehicleKind::Jeep ? 650.f : 1100.f;
		mount = std::make_unique<Suspension>(physics,parts.half_extent,mass,heavy ? 2.7f : 3.6f);
	}
	// Convert a world-space push and moment arm into the moving hull frame.
	// A broadside rotates around the tracks, a straight shot pitches the nose.
	const float c = -std::cos(patrol.heading), s = -std::sin(patrol.heading);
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

void Tank::Update(float seconds)
{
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
	cooldown = std::max(0.f, cooldown-seconds);
	if (armor && Airborne() && crew[0]) rotor = std::remainder(rotor+seconds*20,full_turn);
	if (!armor || Airborne()) return;
	previousRoll = roll;
	if (crew[0] || Remote())
	{
		const auto delta = patrol.position-patrol.previous;
		const float turn = std::remainder(patrol.heading-patrol.previous_heading,full_turn);
		const float travel = delta.x*std::sin(patrol.heading)+delta.z*std::cos(patrol.heading);
		// Actual signed distance handles reverse, coasting and blocked wheels.
		roll = std::remainder(roll+travel/(parts.wheels ? parts.wheelRadius : 1.f),full_turn);
		const auto target = std::clamp(turn*11.f,-.44f,.44f);
		steering += (target-steering)*std::min(1.f,seconds*12);
	}
}

std::array<simplegl::Mat4,4> Tank::WheelPose(float interpolation) const
{
	std::array<simplegl::Mat4,4> pose;
	const float angle = previousRoll+std::remainder(roll-previousRoll,full_turn)*interpolation;
	const auto spin = simplegl::rotation_x(-angle);
	const auto steer = simplegl::rotation_y(steering)*spin;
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
		depression = std::max(depression,-std::asin(std::min(1.f,clearance/-parts.muzzle.z)));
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
	previous_yaw = turret_yaw;
	turret_yaw = std::remainder(yaw-patrol.heading,full_turn);
	if (slope!=simplegl::Vec3{})
	{
		// Stabilize the sight against terrain grade. Recoil still reaches the
		// optic, barrel and reticle together through the common hull transform.
		const auto& m = Tilt(1).values;
		const simplegl::Vec3 d{-std::sin(turret_yaw)*std::cos(elevation),std::sin(elevation),-std::cos(turret_yaw)*std::cos(elevation)};
		const auto axis = [&](unsigned j){ return d.x*m[j]+d.y*m[j+1]+d.z*m[j+2]; };
		turret_yaw = std::atan2(-axis(0),-axis(8));
		elevation = std::asin(std::clamp(axis(4),-1.f,1.f));
	}
	pitch = std::clamp(elevation,MinPitch(),MaxPitch());
	if (!shells || reload_requested) Reload();
	if (!fire || cooldown > 0 || !shells) return {};
	--shells;
	const auto shot = Shell();
	cooldown = spec.interval;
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

simplegl::Mat4 Tank::CannonTransform(const simplegl::Mat4& hull, float yaw) const
{
	return BarrelPose(TurretSweep(hull,parts.turret_pivot,yaw));
}

simplegl::Mat4 Tank::BarrelPose(const simplegl::Mat4& sweep) const
{
	auto barrel = sweep * parts.cannon_rest * simplegl::translation(parts.cannon_pivot)
		* simplegl::rotation_x(pitch) * simplegl::translation(parts.cannon_pivot * -1.0f);
	if (kind==VehicleKind::Tank && cooldown>spec.interval-.48f)
	{
		// The barrel slides in its cradle. Rapid compression, slower return.
		const float t = spec.interval-cooldown;
		const float stroke = std::clamp(std::min(t/.055f,(.48f-t)/.425f),0.f,1.f);
		barrel = barrel*simplegl::translation({0,0,.56f*stroke*stroke});
	}
	return barrel;
}

void Tank::Fly(float seconds, float climb, float floor)
{
	patrol.position.y = std::clamp(patrol.position.y+climb*seconds*10,floor,26.f);
	patrol.position.x = std::clamp(patrol.position.x,-192.f,192.f);
	patrol.position.z = std::clamp(patrol.position.z,-192.f,192.f);
}

// A helicopter hovers at its order. A fighter keeps flying a circuit over it.
void Tank::Approach(simplegl::Vec3 goal, float seconds, float floor, bool rearming, bool landing)
{
	if (!crew[0] || !armor) return;
	auto& path = patrol;
	goal.y = path.position.y;
	const auto delta = goal-path.position;
	const float distance = std::hypot(delta.x,delta.z);
	if (path.position.y<=floor && distance < 1) return;
	path.previous = path.position;
	path.previous_heading = path.heading;
	if (landing && distance<1)
	{
		Fly(seconds,-1,floor);
		return;
	}
	if (path.position.y >= 8)
	{
		if (kind == VehicleKind::Plane && !landing)
		{
			const float bearing = std::atan2(delta.x,delta.z);
			// The normal 14 m orbit stays outside the 11 m resupply ring.
			const float orbit = rearming ? 8.5f : 14.f;
			const float desired = bearing + std::clamp(2-distance/orbit,0.f,1.f)*full_turn*.25f;
			const float turn = std::remainder(desired-path.heading,full_turn);
			const float step = 2.6f*seconds;
			path.heading = std::remainder(path.heading+std::clamp(turn,-step,step),full_turn);
			const simplegl::Vec3 axis{std::sin(path.heading),0,std::cos(path.heading)};
			path.position = path.position+axis*(path.speed*seconds);
		}
		else
		{
			path.target = goal;
			path.Update(seconds);
		}
	}
	Fly(seconds,path.position.y < spec.altitude ? 1.f : 0.f,floor);
}

Shot Tank::Shell() const
{
	if (kind==VehicleKind::Plane || !Armed())
	{
		const float yaw = patrol.heading+turret_yaw;
		const simplegl::Vec3 direction{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
		// Fixed pivot avoids a jump in sight height when crossing the horizon.
		const auto eye = patrol.position+simplegl::Vec3{0,kind==VehicleKind::Plane ? parts.turret_center.y : 1.45f,0};
		return {eye+direction*.2f,direction,team,false,kind==VehicleKind::Plane ? Weapon::Missile : Weapon::Auto,colliders};
	}
	const auto hull = Hull(1);
	const auto transform = CannonTransform(hull, turret_yaw);
	const auto tip = transform_point(transform, parts.muzzle);
	const auto axis = tip - transform_point(transform, parts.cannon_pivot);
	const auto direction = axis*(1.f/std::sqrt(simplegl::dot(axis,axis)));
	return {tip,direction,team,kind==VehicleKind::Tank,kind==VehicleKind::Tank ? Weapon::Rifle : Weapon::Auto,colliders};
}

std::array<simplegl::Mat4,3> Tank::PartTransforms(float interpolation) const
{
	const auto hull = Hull(interpolation);
	if (Robot())
	{
		// Drive the toy's opposing steps from actual travel. Reversing the
		// motor also reverses the gait, even during a steering correction.
		const float phase = previousRoll+std::remainder(roll-previousRoll,full_turn)*interpolation;
		const float swing = .64f*std::sin(phase*3);
		const auto boot = [&](unsigned i,float angle) {
			const auto& box = parts.bounds[i];
			const simplegl::Vec3 hip{0,box.max.y,(box.min.z+box.max.z)*.5f};
			return hull*simplegl::translation(hip)*simplegl::rotation_x(angle)*simplegl::translation(hip*-1);
		};
		return {hull,boot(1,swing),boot(2,-swing)};
	}
	if (Collector())
	{
		const simplegl::Vec3 hinge{0,2.15f,2.25f};
		const auto bed = hull*simplegl::translation(hinge)*simplegl::rotation_x(tipping)*simplegl::translation(hinge*-1);
		return {hull,bed,hull};
	}
	if (kind == VehicleKind::Huey)
	{
		const auto hub = (parts.bounds[2].min+parts.bounds[2].max)*.5f;
		const auto tail = simplegl::translation(hub)*simplegl::rotation_x(2*rotor)*simplegl::translation(hub*-1.f);
		return {hull,hull*simplegl::rotation_y(rotor),hull*tail};
	}
	if (kind == VehicleKind::Plane)
	{
		const float c = std::cos(rotor), s = std::sin(rotor);
		const simplegl::Mat4 spin{{c,s,0,0,-s,c,0,0,0,0,1,0,0,0,0,1}};
		const simplegl::Vec3 hub{0,parts.turret_center.y,0};
		return {hull,hull*simplegl::translation(hub)*spin*simplegl::translation(hub*-1.f),hull};
	}
	const float yaw = previous_yaw + std::remainder(turret_yaw-previous_yaw,full_turn)*interpolation;
	const auto sweep = TurretSweep(hull,parts.turret_pivot,yaw);
	return {hull,sweep * parts.turret_rest,BarrelPose(sweep)};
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
	return transform_point(tray,{0,2.3f+1.9f*CargoScale(),Passage::bedOffset});
}

void Tank::Draw(const DrawContext& context) const
{
	if (!armor) return;
	const auto center = patrol.previous+(patrol.position-patrol.previous)*context.interpolation;
	// Leave room for the entire rotor sweep, tilted chassis and recoil.
	if (!context.bounds.Visible(center,Airborne() ? 20.f : 12.f)) return;
	const auto matrices = PartTransforms(context.interpolation);
	const auto tint = TeamColor(team);
	context.DrawMesh(parts.base,matrices[0],tint,kind == VehicleKind::Tank);
	context.DrawMesh(parts.turret,matrices[1],tint,kind == VehicleKind::Tank);
	context.DrawMesh(parts.cannon,matrices[2],tint,kind == VehicleKind::Tank);
	if (parts.wheels)
	{
		auto pose = WheelPose(context.interpolation);
		context.DrawMesh(parts.wheels,matrices[0],tint,false,pose);
		if (cargo && parts.load)
		{
			const float scale = CargoScale();
			if (scale<=0) return;
			context.DrawMesh(parts.load,matrices[1]*simplegl::translation({0,2.3f*(1-scale),0})
				*simplegl::scaling({1,scale,1}),{},false);
		}
	}
	if (parts.tracks)
	{
		const float movement = previousRoll+std::remainder(roll-previousRoll,full_turn)*context.interpolation;
		context.DrawMesh(parts.tracks,matrices[0],tint,false,{},{0,movement*(3.f/full_turn)});
	}
	if (parts.chinGun)
	{
		const float yaw = previous_yaw + std::remainder(turret_yaw-previous_yaw,full_turn)*context.interpolation;
		context.DrawMesh(parts.chinGun,CannonTransform(matrices[0],yaw),tint,false);
	}
	if (kind==VehicleKind::Jeep && crew[0])
	{
		// The occupant follows the hull, independently of the gun traverse.
		const auto* driver = crew[0]->soldier;
		const auto& uniform = driver->model.uniforms[unsigned(driver->rank)];
		const auto body = matrices[0]*simplegl::translation({-.378f,.79f,.435f});
		context.DrawMesh(uniform.unarmed,body,Uniform::Tint(TeamColor(driver->team)),false,uniform.driverPose);
	}
}
