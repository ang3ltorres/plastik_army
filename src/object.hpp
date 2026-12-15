#pragma once

#include "world.hpp"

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
