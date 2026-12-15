#include "object.hpp"

void Object::Update(float, std::minstd_rand&)
{
	// Static props change state through interactions and have no per-tick movement.
}

PetrolBarrel::PetrolBarrel(simplegl::Vec3 start, const simplegl::Mesh3D& intact_model,
	const simplegl::Mesh3D& destroyed_model) :
	Object(start), intact_mesh(intact_model), destroyed_mesh(destroyed_model)
{
}

void PetrolBarrel::Destroy() noexcept
{
	state = State::Destroyed;
}

void PetrolBarrel::Draw(const DrawContext& context) const
{
	const auto& mesh = state == State::Destroyed ? destroyed_mesh : intact_mesh;
	// The damaged barrel includes cutout, two-sided geometry.
	context.DrawMesh(mesh, simplegl::translation(position), {}, false);
}
