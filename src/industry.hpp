#pragma once

#include <simplegl/mesh3d.hpp>

struct DrawContext;
struct Mission;

// Render-only factory and worker effects. No particles live in a save or LAN tick.
struct Industry
{
	explicit Industry(simplegl::Renderer3D& renderer);
	void Draw(const DrawContext& context, Mission& mission) const;

	simplegl::Mesh3D bubble, ribbon, nozzle;
};
