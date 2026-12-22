#include "vehicle.hpp"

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

Vehicle::Vehicle(const simplegl::Mesh3D& model, simplegl::Vec3 position, simplegl::Vec3 destination, float speed, float turn_speed) :
	mesh(model), patrol(position, destination, speed, turn_speed)
{
}

void Vehicle::Update(float seconds, std::minstd_rand&)
{
	if (driver) patrol.Update(seconds);
}

TankModel::TankModel(simplegl::Renderer3D& renderer, const char* path)
{
	const auto data = simplegl::load_gltf(path, {.load_normals = true, .load_textures = true, .root_node = "base"});
	base = renderer.create_mesh(data);
	half_extent = (data.bounds.max - data.bounds.min) * (scale * 0.5f);
	hull_center = (data.bounds.min + data.bounds.max) * (scale * 0.5f);
	// The rendered hull turns 180 degrees to face patrol forward.
	hull_center.x = -hull_center.x;
	hull_center.z = -hull_center.z;

	const auto turret_data = simplegl::load_gltf_root(path, {.load_normals = true, .load_textures = true,
		.root_node = "turret"});
	const auto cannon_data = simplegl::load_gltf_root(path, {.load_normals = true, .load_textures = true,
		.root_node = "cannon"});
	bounds = {data.bounds,turret_data.mesh.bounds,cannon_data.mesh.bounds};
	turret = renderer.create_mesh(turret_data.mesh);
	cannon = renderer.create_mesh(cannon_data.mesh);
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

Tank::Tank(const TankModel& model, simplegl::Vec3 position, simplegl::Vec3 destination, VehicleKind type) :
	Vehicle(model.base, position, destination, fleet[unsigned(type)].speed, steering_speed),
	kind(type), spec(fleet[unsigned(type)]), armor(spec.armor), shells(spec.capacity),
	parts(model),
	sweep_phase(std::remainder(position.z * 0.33f, full_turn))
{
}

void Tank::Restore()
{
	armor = spec.armor;
	shells = spec.capacity;
	magazines = 3;
	reload = repair = 0;
	if (manual) patrol.previous = patrol.target = patrol.position = patrol.start;
}

void Tank::Update(float seconds, std::minstd_rand& random)
{
	if (reload > 0 && (reload -= seconds) <= 0) { shells = spec.capacity; reload = 0; }
	cooldown = std::max(0.f, cooldown-seconds);
	if (armor == 0)
	{
		// Four Flags owns the shared exit and serializes mission repairs.
		if (!manual && (repair -= seconds) <= 0) Restore();
		return;
	}
	if (Airborne() && driver) rotor = std::remainder(rotor+seconds*20,full_turn);
	if (manual) return;
	if (driver && !human_driver) Vehicle::Update(seconds, random);
	if (driver && !gunner)
	{
		previous_yaw = turret_yaw;
		sweep_phase = std::remainder(sweep_phase + 1.25f * seconds, full_turn);
		turret_yaw = 0.68f * std::sin(sweep_phase);
		pitch = 0.06f + 0.12f * std::sin(2.f * sweep_phase);
	}
}

std::optional<Shot> Tank::AimCannon(float yaw, float elevation, bool fire, bool reload_requested)
{
	if (!armor || Builder()) return {};
	previous_yaw = turret_yaw;
	turret_yaw = std::remainder(yaw-patrol.heading,full_turn);
	pitch = std::clamp(elevation,Airborne() ? -1.45f : -.32f,.95f);
	if ((!shells || reload_requested) && shells < spec.capacity && magazines && reload <= 0)
	{
		shells = 0;
		--magazines;
		reload = 4.f;
	}
	if (!fire || cooldown > 0 || !shells) return {};
	--shells;
	cooldown = spec.interval;
	return Shell();
}

void Tank::Damage(int amount)
{
	if (!armor) return;
	armor = std::max(0, armor-amount);
	if (!armor) repair = manual ? 45.f : 12.f;
}

ActorPose Tank::NetworkPose() const
{
	auto pose = patrol.NetworkPose();
	pose.phase = turret_yaw;
	// Two seat IDs, armor, rounds and elevation fit in the spare 28 pose bits.
	const auto elevation = static_cast<unsigned>(std::round((pitch+0.2f)*80.f));
	pose.state = human_driver | (gunner<<4) | (unsigned(armor)<<8) | (unsigned(shells)<<13) | (elevation<<17) |
		(unsigned(magazines)<<24) | (unsigned(reload > 0)<<26);
	return pose;
}

void Tank::SetNetworkPose(const ActorPose& pose)
{
	patrol.SetNetworkPose(pose);
	previous_yaw = turret_yaw = pose.phase;
	human_driver = pose.state & 15;
	gunner = (pose.state>>4) & 15;
	armor = int((pose.state>>8) & 31);
	shells = int((pose.state>>13) & 15);
	pitch = float((pose.state>>17)&127)/80.f - 0.2f;
	magazines = int((pose.state>>24)&3);
	reload = (pose.state & (1u<<26)) ? 1.f : 0.f;
}

simplegl::Mat4 Tank::CannonTransform(const simplegl::Mat4& hull, float yaw) const
{
	const auto sweep = hull * simplegl::translation(parts.turret_pivot) * simplegl::rotation_y(yaw)
		* simplegl::translation(parts.turret_pivot * -1.0f);
	return sweep * parts.cannon_rest * simplegl::translation(parts.cannon_pivot)
		* simplegl::rotation_x(pitch) * simplegl::translation(parts.cannon_pivot * -1.0f);
}

void Tank::Fly(float seconds, float climb)
{
	patrol.position.y = std::clamp(patrol.position.y+climb*seconds*10,0.f,26.f);
	patrol.position.x = std::clamp(patrol.position.x,-152.f,152.f);
	patrol.position.z = std::clamp(patrol.position.z,-102.f,102.f);
}

// A helicopter hovers at its order. A fighter keeps flying a circuit over it.
void Tank::Approach(simplegl::Vec3 goal, float seconds)
{
	auto& path = patrol;
	goal.y = path.position.y;
	const auto delta = goal-path.position;
	const float distance = std::hypot(delta.x,delta.z);
	if (!path.position.y && distance < 1) return;
	path.previous = path.position;
	path.previous_heading = path.heading;
	if (path.position.y >= 8)
	{
		if (kind == VehicleKind::Plane)
		{
			const float bearing = std::atan2(delta.x,delta.z);
			const float desired = bearing + std::clamp((28-distance)/14,0.f,1.f)*full_turn*.25f;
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
	Fly(seconds,path.position.y < spec.altitude ? 1.f : 0.f);
}

Shot Tank::Shell() const
{
	if (kind != VehicleKind::Tank)
	{
		const float yaw = patrol.heading+turret_yaw;
		const simplegl::Vec3 direction{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
		// Aircraft fire from a ventral mount below the hull on strafing runs.
		const float height = Airborne() && patrol.position.y > 2 ? (pitch <= 0 ? -.25f : 3.4f) : 2.55f;
		const auto eye = patrol.position+simplegl::Vec3{0,height,0};
		return {eye+direction*(Airborne() ? .2f : 1.9f),direction,team,false,Weapon::Auto};
	}
	const auto hull = patrol.Transform(1, {1,1,1}) * simplegl::rotation_y(std::numbers::pi_v<float>);
	const auto transform = CannonTransform(hull, turret_yaw);
	const auto tip = transform_point(transform, parts.muzzle);
	const auto axis = tip - transform_point(transform, parts.cannon_pivot);
	return {tip, axis*(1.f/std::sqrt(simplegl::dot(axis,axis))), team, true};
}

std::array<simplegl::Mat4,3> Tank::PartTransforms(float interpolation) const
{
	constexpr float scale = TankModel::scale;
	const auto hull = patrol.Transform(interpolation, {scale,scale,scale})
		* simplegl::rotation_y(std::numbers::pi_v<float>);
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
		constexpr simplegl::Vec3 hub{0,1.52f,0};
		return {hull,hull*simplegl::translation(hub)*spin*simplegl::translation(hub*-1.f),hull};
	}
	const float yaw = previous_yaw + std::remainder(turret_yaw-previous_yaw,full_turn)*interpolation;
	const auto sweep = hull * simplegl::translation(parts.turret_pivot) * simplegl::rotation_y(yaw)
		* simplegl::translation(parts.turret_pivot * -1.0f);
	return {hull,sweep * parts.turret_rest,CannonTransform(hull,yaw)};
}

void Tank::Draw(const DrawContext& context) const
{
	if (!armor) return;
	const auto matrices = PartTransforms(context.interpolation);
	auto tint = TeamColor(team);
	// RTS textures carry baked shading. Keep team paint readable in shadow.
	tint.r = std::uint8_t(std::min(255,40+int(tint.r)));
	tint.g = std::uint8_t(std::min(255,40+int(tint.g)));
	tint.b = std::uint8_t(std::min(255,40+int(tint.b)));
	context.DrawMesh(mesh,matrices[0],tint,kind == VehicleKind::Tank);
	context.DrawMesh(parts.turret,matrices[1],tint,kind == VehicleKind::Tank);
	context.DrawMesh(parts.cannon,matrices[2],tint,kind == VehicleKind::Tank);
}
