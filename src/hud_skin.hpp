#pragma once

#include <simplegl/simplegl.hpp>
#include <string>

// Shared by the shell, pause menu and command HUD. All destinations use
// logical pixels, so click targets don't depend on texture resolution.
struct HudSkin
{
	simplegl::Renderer& renderer;
	simplegl::Texture metal, backing, badges, portraits, commands;

	HudSkin(simplegl::Renderer& renderer, const std::string& folder);
	void Plate(float scale, simplegl::Rect box, bool lit = false) const;
	void Panel(float scale, simplegl::Rect box) const;
	void Icon(float scale, simplegl::Rect source, simplegl::Rect box) const;
	void Portrait(float scale, int index, simplegl::Rect box, bool lit = false, bool disabled = false,
		const simplegl::Texture* custom = nullptr) const;
};
