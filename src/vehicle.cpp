#include "vehicle.hpp"

#include <cmath>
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
}

Tank::Tank(const TankModel& model, simplegl::Vec3 position, simplegl::Vec3 destination) :
	Vehicle(model.base, position, destination, 5.0f, 1.9f),
	parts(model),
	previous_sweep_phase(std::remainder(position.z * 0.33f, full_turn)),
	sweep_phase(previous_sweep_phase)
{
}

void Tank::Update(float seconds, std::minstd_rand& random)
{
	if (!driver) return;
	Vehicle::Update(seconds, random);
	previous_sweep_phase = sweep_phase;
	sweep_phase = std::remainder(sweep_phase + 1.25f * seconds, full_turn);
}

ActorPose Tank::NetworkPose() const
{
	auto pose = patrol.NetworkPose();
	pose.phase = sweep_phase;
	return pose;
}

void Tank::SetNetworkPose(const ActorPose& pose)
{
	patrol.SetNetworkPose(pose);
	previous_sweep_phase = sweep_phase = pose.phase;
}

float Tank::TurretYaw(float phase)
{
	return 0.68f * std::sin(phase);
}

void Tank::Draw(const DrawContext& context) const
{
	// The model faces -Z, and Patrol uses +Z as its forward axis.
	constexpr float scale = TankModel::scale;
	const auto hull = patrol.Transform(context.interpolation, {scale, scale, scale})
		* simplegl::rotation_y(std::numbers::pi_v<float>);
	const float phase = previous_sweep_phase
		+ std::remainder(sweep_phase - previous_sweep_phase, full_turn) * context.interpolation;
	const float turret_yaw = TurretYaw(phase);
	const float cannon_pitch = 0.06f + 0.12f * std::sin(2.0f * phase + 0.7f);

	// Transform down the hierarchy so the cannon follows the turret as it sweeps.
	const auto sweep = hull * simplegl::translation(parts.turret_pivot) * simplegl::rotation_y(turret_yaw)
		* simplegl::translation(parts.turret_pivot * -1.0f);
	const auto cannon = sweep * parts.cannon_rest * simplegl::translation(parts.cannon_pivot)
		* simplegl::rotation_x(cannon_pitch) * simplegl::translation(parts.cannon_pivot * -1.0f);
	context.DrawMesh(mesh, hull, TeamColor(team));
	context.DrawMesh(parts.turret, sweep * parts.turret_rest, TeamColor(team));
	context.DrawMesh(parts.cannon, cannon, TeamColor(team));
}
