#pragma once

#include "yard.hpp"

// North stays up when the player orbits. All hit tests use the same
// logical pixels as the HUD, independent of display DPI and window size.
struct Minimap
{
	static constexpr float left = 12, top = 372, size = 152;
	static constexpr float scale = size/(2*Yard::extent);
	simplegl::RenderTexture terrain;
	bool enabled = true, dragging{};

	Minimap(simplegl::Renderer& renderer, simplegl::Renderer3D& scene, const Yard& yard);
	static bool Contains(simplegl::Vec2 p)
	{
		return p.x>=left && p.x<left+size && p.y>=top && p.y<top+size;
	}
	static simplegl::Vec2 Plot(simplegl::Vec3 p)
	{
		return {left+size/2+p.x*scale,top+size/2+p.z*scale};
	}
	static simplegl::Vec3 World(simplegl::Vec2 p)
	{
		return {(p.x-left-size/2)/scale,0,(p.y-top-size/2)/scale};
	}
};
