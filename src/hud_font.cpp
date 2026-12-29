#include "hud_font.hpp"

#include <algorithm>
#include <cmath>

void HudFont::Resize(simplegl::Renderer& renderer, float density)
{
	scale = density;
	const auto pixels = unsigned(std::clamp(std::round(designSize*scale),10.f,256.f));
	if (face && face->pixel_size()==pixels) return;
	const int width = pixels <= 48 ? 512 : pixels <= 100 ? 1024 : 2048;
	face.emplace(renderer,path.c_str(),simplegl::FontOptions{
		.pixel_size=pixels,.atlas_width=width,.max_atlas_height=4096});
}

float HudFont::Width(std::string_view text) const
{
	return face->measure(text).size.x/scale;
}

void HudFont::draw(simplegl::Renderer& renderer, std::string_view text, simplegl::Vec2 at, simplegl::Color color) const
{
	face->draw(renderer,text,{std::round(at.x*scale),std::round(at.y*scale)},color);
}
