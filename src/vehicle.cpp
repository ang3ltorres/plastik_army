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

TankModel::TankModel(simplegl::Renderer3D& renderer, const char* path)
{
	auto data = simplegl::load_gltf(path, {.load_normals = true, .load_textures = true, .root_node = "base"});
	base = CreateTeamMesh(renderer,data);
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
	turret = CreateTeamMesh(renderer,turret_data.mesh);
	cannon = CreateTeamMesh(renderer,cannon_data.mesh);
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

Tank::Tank(const TankModel& model, simplegl::Vec3 position, VehicleKind type) :
	Vehicle(position, fleet[unsigned(type)].speed * (type==VehicleKind::Bulldozer ? .8f : .52f),
		type==VehicleKind::Bulldozer ? 3.5f : 1.5f),
	kind(type), spec(fleet[unsigned(type)]), armor(spec.armor), shells(spec.capacity),
	parts(model)
{
}

void Tank::Update(float seconds)
{
	if (reload > 0 && (reload -= seconds) <= 0) { shells = spec.capacity; reload = 0; }
	cooldown = std::max(0.f, cooldown-seconds);
	if (armor && Airborne() && crew[0]) rotor = std::remainder(rotor+seconds*20,full_turn);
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

std::optional<Shot> Tank::AimCannon(float yaw, float elevation, bool fire, bool reload_requested)
{
	if (!crew[0] || !armor || Builder()) return {};
	previous_yaw = turret_yaw;
	turret_yaw = std::remainder(yaw-patrol.heading,full_turn);
	pitch = std::clamp(elevation,MinPitch(),.95f);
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
}

simplegl::Mat4 Tank::CannonTransform(const simplegl::Mat4& hull, float yaw) const
{
	const auto sweep = hull * simplegl::translation(parts.turret_pivot) * simplegl::rotation_y(yaw)
		* simplegl::translation(parts.turret_pivot * -1.0f);
	return sweep * parts.cannon_rest * simplegl::translation(parts.cannon_pivot)
		* simplegl::rotation_x(pitch) * simplegl::translation(parts.cannon_pivot * -1.0f);
}

void Tank::Fly(float seconds, float climb, float floor)
{
	patrol.position.y = std::clamp(patrol.position.y+climb*seconds*10,floor,26.f);
	patrol.position.x = std::clamp(patrol.position.x,-192.f,192.f);
	patrol.position.z = std::clamp(patrol.position.z,-192.f,192.f);
}

// A helicopter hovers at its order. A fighter keeps flying a circuit over it.
void Tank::Approach(simplegl::Vec3 goal, float seconds, float floor)
{
	if (!crew[0] || !armor) return;
	auto& path = patrol;
	goal.y = path.position.y;
	const auto delta = goal-path.position;
	const float distance = std::hypot(delta.x,delta.z);
	if (path.position.y<=floor && distance < 1) return;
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
	Fly(seconds,path.position.y < spec.altitude ? 1.f : 0.f,floor);
}

Shot Tank::Shell() const
{
	if (kind==VehicleKind::Plane || Builder())
	{
		const float yaw = patrol.heading+turret_yaw;
		const simplegl::Vec3 direction{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
		// Fixed pivot avoids a jump in sight height when crossing the horizon.
		const auto eye = patrol.position+simplegl::Vec3{0,1.45f,0};
		return {eye+direction*.2f,direction,team,false,Weapon::Auto,this};
	}
	const auto hull = patrol.Transform(1, {1,1,1}) * simplegl::rotation_y(std::numbers::pi_v<float>);
	const auto transform = CannonTransform(hull, turret_yaw);
	const auto tip = transform_point(transform, parts.muzzle);
	const auto axis = tip - transform_point(transform, parts.cannon_pivot);
	const auto direction = axis*(1.f/std::sqrt(simplegl::dot(axis,axis)));
	return {tip,direction,team,kind==VehicleKind::Tank,kind==VehicleKind::Tank ? Weapon::Rifle : Weapon::Auto,this};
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
	const auto tint = TeamColor(team);
	context.DrawMesh(parts.base,matrices[0],tint,kind == VehicleKind::Tank);
	context.DrawMesh(parts.turret,matrices[1],tint,kind == VehicleKind::Tank);
	context.DrawMesh(parts.cannon,matrices[2],tint,kind == VehicleKind::Tank);
	if (parts.chinGun)
	{
		const float yaw = previous_yaw + std::remainder(turret_yaw-previous_yaw,full_turn)*context.interpolation;
		context.DrawMesh(parts.chinGun,CannonTransform(matrices[0],yaw),tint,false);
	}
	if (kind==VehicleKind::Jeep && crew[0])
	{
		// The occupant follows the hull, independently of the gun traverse.
		const auto* driver = crew[0]->soldier;
		const auto& model = driver->model;
		const auto body = matrices[0]*simplegl::translation({-.378f,.79f,.435f});
		context.renderer.draw_lit(model.asset.mesh,body,context.view_projection,context.eye,
			context.light,TeamColor(driver->team),true,context.fog,model.seated);
	}
}
