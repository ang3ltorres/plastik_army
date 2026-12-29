#pragma once

#include "weapon.hpp"
#include "team.hpp"
#include "vision.hpp"

#include <simplegl/mesh3d.hpp>

#include <array>
#include <optional>
#include <random>
#include <vector>

enum class Paint { Materials, GreenCanvas };
simplegl::Mesh3D CreateTeamMesh(simplegl::Renderer3D& renderer, simplegl::MeshData& data,
	Paint paint = Paint::Materials);

inline simplegl::Vec3 TransformPoint(const simplegl::Mat4& transform, simplegl::Vec3 point)
{
	const auto& m = transform.values;
	return {
		m[0] * point.x + m[4] * point.y + m[8] * point.z + m[12],
		m[1] * point.x + m[5] * point.y + m[9] * point.z + m[13],
		m[2] * point.x + m[6] * point.y + m[10] * point.z + m[14]
	};
}

// Express a transform in a rigid parent's local coordinates.
simplegl::Mat4 RelativePose(const simplegl::Mat4& parent, const simplegl::Mat4& child);

// A pass can group copies of the same opaque model. Meshes belong to Map,
// while these buffers retain capacity across frames, including bone poses.
struct MeshGroup
{
	const simplegl::Mesh3D* mesh{};
	bool cull{};
	std::vector<simplegl::LitInstance> copies;
	std::vector<simplegl::Mat4> poses;
};

// Reject whole actors before sampling animations and composing their parts.
// The renderer still tests the precise mesh bounds of every surviving copy.
struct ViewBounds
{
	struct Plane { simplegl::Vec3 normal; float offset; };
	std::array<Plane,6> planes;

	explicit ViewBounds(const simplegl::Mat4& projection);
	bool Visible(simplegl::Vec3 center, float radius) const;
};

struct DrawContext
{
	simplegl::Renderer3D& renderer;
	const simplegl::Mat4& view_projection;
	simplegl::Vec3 eye;
	const simplegl::PhongLighting& light;
	float interpolation;
	std::optional<simplegl::DistanceFog> fog;
	double seconds{};
	std::vector<MeshGroup>* groups{};
	ViewBounds bounds{view_projection};
	const Vision* sight{};
	const simplegl::PlanarOverlay* overlay{};
	bool Seen(simplegl::Vec3 p) const { return !sight || sight->Visible(p); }

	void DrawMesh(const simplegl::Mesh3D& mesh, const simplegl::Mat4& transform,
		simplegl::Color tint = {}, bool cull_back_faces = true,
		std::span<const simplegl::Mat4> pose = {}, simplegl::Vec2 offset = {}, float dissolve = 0) const;
	void Flush() const;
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
	void Update(float seconds, float cruise = 1, bool reverse = false);
	[[nodiscard]] simplegl::Mat4 Transform(float interpolation) const;
	simplegl::Vec3 previous;
	simplegl::Vec3 position;
	simplegl::Vec3 target;
	simplegl::Vec3 start, routeGoal{};
	float speed;
	float turn_speed;
	float previous_heading{};
	float heading{};
};
