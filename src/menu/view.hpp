#pragma once

#include "layout.hpp"

// One frame of the menu. Coordinates use the same 640-high canvas as
// pointer input. Measure the drawable afresh after renderer.begin().
struct MenuView
{
	using Color = simplegl::Color;
	static constexpr auto ink = HudSkin::ink, paper = HudSkin::paper, gold = HudSkin::gold;
	static constexpr auto tile = HudSkin::tile, muted = HudSkin::muted, lime = HudSkin::lime;

	GameSession& session;
	simplegl::Renderer& renderer = session.renderer;
	const HudSkin& skin = session.skin;
	const HudFont& label = session.label;
	const HudFont& heading = session.heading;
	const simplegl::Size size = renderer.framebuffer_size();
	const float scale = MenuScale(float(size.width),float(size.height));
	const float mid = float(size.width)/2, top = float(size.height)/2-320*scale;

	void Box(float x, float y, float w, float h, Color color) const
	{
		renderer.fill_rect({mid+x*scale,top+y*scale,w*scale,h*scale},color);
	}
	void Text(const HudFont& font, float x, float y, std::string_view line, Color color) const
	{
		font.draw(renderer,line,{mid/scale+x-font.Width(line)/2,top/scale+y},color);
	}
	void Plate(float x, float y, float w, float h, bool lit = false) const
	{
		skin.Plate(scale,{mid/scale+x,top/scale+y,w,h},lit);
	}

	void Background(bool front) const;
	void Deploy(std::optional<unsigned> loaded) const;
	void Address() const;
	void Navigation() const;
	void Maps() const;
	void Briefing() const;
};
