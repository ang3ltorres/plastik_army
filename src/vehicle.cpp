#include "vehicle.hpp"

Vehicle::Vehicle(const simplegl::Mesh3D& model, simplegl::Vec3 position, PatrolArea area, float speed) :
	mesh(model), patrol(position, area, speed)
{
}

void Vehicle::Update(float seconds, std::minstd_rand& random)
{
	patrol.Update(seconds, random);
}

Tank::Tank(const simplegl::Mesh3D& model, simplegl::Vec3 position, PatrolArea area) :
	Vehicle(model, position, area, 1.5f)
{
}

void Tank::Draw(const DrawContext& context) const
{
	context.DrawMesh(mesh, patrol.Transform(context.interpolation, {2.8f, 1.9f, 3.5f}), {81, 126, 184});
}
