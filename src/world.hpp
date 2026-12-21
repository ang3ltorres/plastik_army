#pragma once

#include "weapon.hpp"

#include <simplegl/mesh3d.hpp>

#include <optional>
#include <random>

struct DrawContext
{
	simplegl::Renderer3D& renderer;
	const simplegl::Mat4& view_projection;
	simplegl::Vec3 eye;
	const simplegl::PhongLighting& light;
	float interpolation;
	std::optional<simplegl::DistanceFog> fog;
	const WeaponView& weapon_view;
	double seconds{};

	void DrawMesh(const simplegl::Mesh3D& mesh, const simplegl::Mat4& transform,
		simplegl::Color tint = {}, bool cull_back_faces = true) const;
};

enum class Motion { Standing, Walking, Running, Crouch, Prone };

struct ActorPose
{
	simplegl::Vec3 position{};
	float heading{};
	float phase{};
	Weapon equipped = Weapon::None;
	Motion motion = Motion::Standing;
	friend bool operator==(const ActorPose&, const ActorPose&) = default;
};

class WorldEntity
{
public:
	virtual ~WorldEntity() = default;
	[[nodiscard]] virtual std::optional<float> ShotIntersection(simplegl::Vec3, simplegl::Vec3) const { return {}; }
	virtual void Hit() {}
	virtual void Update(float seconds, std::minstd_rand& random) = 0;
	virtual void Draw(const DrawContext& context) const = 0;
	[[nodiscard]] virtual ActorPose NetworkPose() const { return {}; }
	virtual void SetNetworkPose(const ActorPose&) {}
};

struct PatrolArea
{
	float min_x, max_x;
	float min_z, max_z;

	[[nodiscard]] simplegl::Vec3 RandomPoint(float y, std::minstd_rand& random) const;
};

// Scripted vehicle movement between waypoints.
class Patrol
{
public:
	Patrol(simplegl::Vec3 start, PatrolArea bounds, float move_speed, float turn_speed = 0.0f);
	void Update(float seconds, std::minstd_rand& random);
	[[nodiscard]] simplegl::Mat4 Transform(float interpolation, simplegl::Vec3 size) const;
	[[nodiscard]] ActorPose NetworkPose() const { return {position, heading}; }
	void SetNetworkPose(const ActorPose& pose)
	{
		previous = position = pose.position;
		previous_heading = heading = pose.heading;
	}

	simplegl::Vec3 previous;
	simplegl::Vec3 position;
	simplegl::Vec3 target;
	PatrolArea area;
	float speed;
	float turn_speed;
	float previous_heading{};
	float heading{};
};
