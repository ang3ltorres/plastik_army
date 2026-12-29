#pragma once

#include "yard.hpp"

// North stays up when the player orbits. All hit tests use the same
// logical pixels as the HUD, independent of display DPI and window size.
struct Minimap
{
	static constexpr float top = 476, size = 152;
	float scale;
	const simplegl::Renderer& display;
	simplegl::RenderTexture terrain;
	bool enabled = true, dragging{};

	Minimap(simplegl::Renderer& renderer, simplegl::Renderer3D& scene, const Yard& yard);
	float Left() const
	{
		const auto frame = display.framebuffer_size();
		return 640.f*float(frame.width)/float(frame.height)-size-12;
	}
	bool Contains(simplegl::Vec2 p) const
	{
		return p.x>=Left() && p.x<Left()+size && p.y>=top && p.y<top+size;
	}
	simplegl::Vec2 Plot(simplegl::Vec3 p) const
	{
		return {Left()+size/2+p.x*scale,top+size/2+p.z*scale};
	}
	simplegl::Vec3 World(simplegl::Vec2 p) const
	{
		return {(p.x-Left()-size/2)/scale,0,(p.y-top-size/2)/scale};
	}
};
