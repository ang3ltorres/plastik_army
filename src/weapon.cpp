#include "weapon.hpp"

#include "world.hpp"

WeaponView::WeaponView(simplegl::Renderer3D& scene, const char* rifle_path) :
	rifle(scene.create_mesh(simplegl::load_gltf(rifle_path, {.load_normals = true, .load_textures = true})))
{
}

void WeaponView::Draw(simplegl::Renderer& renderer, simplegl::Renderer3D& scene, Weapon equipped, float aspect) const
{
	if (equipped == Weapon::None) return;

	// Use camera space and a fresh depth buffer so walls cannot hide the held model.
	renderer.clear_depth();
	const auto projection = simplegl::perspective(1.06f, aspect, 0.03f, 4.0f);
	const auto model = simplegl::translation({0.25f, -0.255f, -0.62f}) * simplegl::rotation_y(0.22f);
	constexpr simplegl::PhongLighting light{
		.toward_light = {-0.5f, 0.8f, 0.6f},
		.ambient = 0.62f,
		.diffuse = 0.68f,
		.specular = 0.32f,
		.shininess = 14.0f
	};
	scene.draw_lit(rifle, model, projection, {}, light, {}, true);
}

void WeaponView::DrawHeld(const DrawContext& context, Weapon equipped, const simplegl::Mat4& body, float width) const
{
	if (equipped != Weapon::Rifle) return;

	// Mount the rifle alongside the right shoulder with its muzzle facing forward (-Z).
	const auto mount = simplegl::translation({width * 0.5f + 0.12f, 1.17f, -0.25f});
	context.DrawMesh(rifle, body * mount * simplegl::scaling({0.85f, 0.85f, 0.85f}));
}
