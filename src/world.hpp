#pragma once

#include "weapon.hpp"
#include "team.hpp"

#include <simplegl/mesh3d.hpp>

#include <optional>
#include <random>

enum class Paint { Materials, GreenCanvas, Salvage };
simplegl::Mesh3D CreateTeamMesh(simplegl::Renderer3D& renderer, simplegl::MeshData& data,
	Paint paint = Paint::Materials);

struct DrawContext
{
	simplegl::Renderer3D& renderer;
	const simplegl::Mat4& view_projection;
	simplegl::Vec3 eye;
	const simplegl::PhongLighting& light;
	float interpolation;
	std::optional<simplegl::DistanceFog> fog;
	double seconds{};

	void DrawMesh(const simplegl::Mesh3D& mesh, const simplegl::Mat4& transform,
		simplegl::Color tint = {}, bool cull_back_faces = true) const;
};

enum class Motion { Standing, Walking, Running, Crouch, Prone };

class WorldEntity
{
public:
	virtual ~WorldEntity() = default;
	bool retired{};
	virtual void Update(float seconds) = 0;
	virtual void Draw(const DrawContext& context) const = 0;
};

// Scripted vehicle movement between waypoints.
class Patrol
{
public:
	Patrol(simplegl::Vec3 start, float move_speed, float turn_speed = 0.0f);
	void Update(float seconds);
	[[nodiscard]] simplegl::Mat4 Transform(float interpolation, simplegl::Vec3 size) const;
	simplegl::Vec3 previous;
	simplegl::Vec3 position;
	simplegl::Vec3 target;
	simplegl::Vec3 start, routeGoal{};
	float speed;
	float turn_speed;
	float previous_heading{};
	float heading{};
};
