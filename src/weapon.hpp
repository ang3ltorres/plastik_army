#pragma once

#include <simplegl/mesh3d.hpp>

enum class Weapon { None, Rifle };

struct WeaponView
{
	WeaponView(simplegl::Renderer3D& scene, const char* rifle_path);
	void Draw(simplegl::Renderer& renderer, simplegl::Renderer3D& scene, Weapon equipped, float aspect) const;

	simplegl::Mesh3D rifle;
};
