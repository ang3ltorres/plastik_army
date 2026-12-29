#pragma once

#include <simplegl/mesh3d.hpp>

struct DrawContext;
struct Mission;

// Both the opaque pool and its translucent bubbles follow the same pour.
struct Pour
{
	static constexpr float contact = .54f; // Blade stroke when PLASTIK first touches the ground.
	Pour(float halfFootprint, float progress, float setup = 1);
	float radius, rise;
};

// Render-only factory and worker effects. No particles live in a save or LAN tick.
struct Industry
{
	explicit Industry(simplegl::Renderer3D& renderer);
	void Draw(const DrawContext& context, Mission& mission) const;

	simplegl::Mesh3D bubble, ribbon, nozzle;
};
