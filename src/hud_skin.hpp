#pragma once

#include <simplegl/simplegl.hpp>
#include <span>
#include <string>

// Shared by the shell, pause menu and command HUD. All destinations use
// logical pixels, so click targets don't depend on texture resolution.
struct HudSkin
{
	simplegl::Renderer& renderer;
	simplegl::Texture badges, portraits, commands, thumbPad;

	// Dark green surfaces leave team paint and yellow commands easy to distinguish.
	static constexpr simplegl::Color ink{13,23,20}, panel{16,29,26,245}, tile{38,55,49},
		paper{248,246,228}, muted{174,191,178}, gold{255,202,80}, lime{165,231,127};


	HudSkin(simplegl::Renderer& renderer, const std::string& folder);
	void Plate(float scale, simplegl::Rect box, bool lit = false) const;
	void Panel(float scale, simplegl::Rect box) const;
	void Icon(float scale, simplegl::Rect source, simplegl::Rect box) const;
	struct Picture
	{
		int index;
		simplegl::Rect box;
		bool lit{}, disabled{};
		const simplegl::Texture* custom{};
	};
	// For non-overlapping cards. Draw each layer from its atlas as a single batch.
	void Portraits(float scale, std::span<const Picture> cards) const;
	void Portrait(float scale, int index, simplegl::Rect box, bool lit = false, bool disabled = false) const
	{
		const Picture picture{index,box,lit,disabled};
		Portraits(scale,{&picture,1});
	}
};
