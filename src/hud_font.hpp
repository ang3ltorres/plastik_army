#pragma once

#include <simplegl/font.hpp>
#include <optional>
#include <string>

// Layout stays in 640-high UI coordinates. Glyphs are baked and drawn in
// framebuffer pixels so fullscreen and high-density displays keep sharp edges.
struct HudFont
{
	HudFont(const std::string& folder, float size, const char* file = "BarlowCondensed-SemiBold.ttf")
		: path(folder+file), designSize(size) {}

	std::string path;
	float designSize, scale = 1;
	std::optional<simplegl::Font> face;

	void Resize(simplegl::Renderer& renderer, float density);
	float Width(std::string_view text) const;
	float line_height() const { return face->line_height()/scale; }
	void draw(simplegl::Renderer& renderer, std::string_view text, simplegl::Vec2 at,
		simplegl::Color color = {}) const;
};
