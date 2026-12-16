#pragma once

#include <simplegl/mesh3d.hpp>

struct DrawContext;

enum class Weapon { None = 0, Rifle = 1 };

struct WeaponView
{
	WeaponView(simplegl::Renderer3D& scene, const char* rifle_path);
	void Draw(simplegl::Renderer& renderer, simplegl::Renderer3D& scene, Weapon equipped, float aspect) const;
	void DrawHeld(const DrawContext& context, Weapon equipped, const simplegl::Mat4& body, float width) const;

	simplegl::Mesh3D rifle;
};
