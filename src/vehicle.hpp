#pragma once

#include "object.hpp"

class Vehicle : public WorldEntity
{
public:
	void Update(float seconds, std::minstd_rand& random) override;

	Vehicle(const simplegl::Mesh3D& model, simplegl::Vec3 position, PatrolArea area, float speed);

	const simplegl::Mesh3D& mesh;
	Patrol patrol;
};

class Tank final : public Vehicle
{
public:
	Tank(const simplegl::Mesh3D& model, simplegl::Vec3 position, PatrolArea area);
	void Draw(const DrawContext& context) const override;
};
