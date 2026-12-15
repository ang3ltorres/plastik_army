#pragma once

#include <simplegl/mesh3d.hpp>

#include <random>

struct DrawContext
{
	simplegl::Renderer3D& renderer;
	const simplegl::Mat4& view_projection;
	simplegl::Vec3 eye;
	const simplegl::PhongLighting& light;
	float interpolation;

	void DrawMesh(const simplegl::Mesh3D& mesh, const simplegl::Mat4& transform,
		simplegl::Color tint = {}, bool cull_back_faces = true) const;
};

class WorldEntity
{
public:
	virtual ~WorldEntity() = default;
	virtual void Update(float seconds, std::minstd_rand& random) = 0;
	virtual void Draw(const DrawContext& context) const = 0;
};

struct PatrolArea
{
	float min_x, max_x;
	float min_z, max_z;
};

// Shared by actors that roam between random points in an authored area.
class Patrol
{
public:
	Patrol(simplegl::Vec3 start, PatrolArea bounds, float move_speed);
	void Update(float seconds, std::minstd_rand& random);
	[[nodiscard]] simplegl::Mat4 Transform(float interpolation, simplegl::Vec3 size) const;

	simplegl::Vec3 previous;
	simplegl::Vec3 position;
	simplegl::Vec3 target;
	PatrolArea area;
	float speed;
	float heading{};
};

class Object : public WorldEntity
{
public:
	void Update(float seconds, std::minstd_rand& random) override;

	explicit Object(simplegl::Vec3 start) : position(start) {}

	simplegl::Vec3 position;
};

class PetrolBarrel final : public Object
{
public:
	PetrolBarrel(simplegl::Vec3 start, const simplegl::Mesh3D& intact_model,
		const simplegl::Mesh3D& destroyed_model);

	void Destroy() noexcept;
	void Draw(const DrawContext& context) const override;

	enum class State { Intact, Destroyed };

	const simplegl::Mesh3D& intact_mesh;
	const simplegl::Mesh3D& destroyed_mesh;
	State state = State::Intact;
};
