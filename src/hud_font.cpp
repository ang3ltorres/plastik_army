#include "hud_font.hpp"

#include <algorithm>
#include <cmath>

void HudFont::Resize(simplegl::Renderer& renderer, float density)
{
	scale = density;
	const auto pixels = unsigned(std::clamp(std::round(designSize*scale),10.f,256.f));
	if (face && face->pixel_size()==pixels) return;
	const int width = pixels <= 48 ? 512 : pixels <= 100 ? 1024 : 2048;
	face.emplace(renderer,(folder+"army_rust.ttf").c_str(),simplegl::FontOptions{
		.pixel_size=pixels,.atlas_width=width,.max_atlas_height=4096});
	symbols.emplace(renderer,(folder+"comic.ttf").c_str(),simplegl::FontOptions{
		.pixel_size=pixels*4/5,.characters=U".:/-+<>%()'",.atlas_width=width});
}

// Army Rust has letters and digits but lacks the clock and ammo separators.
static std::string_view Run(std::string_view& text, bool& symbol)
{
	constexpr std::string_view punctuation = ".:/-+<>%()'";
	symbol = punctuation.find(text.front()) != text.npos;
	const auto end = symbol ? text.find_first_not_of(punctuation) : text.find_first_of(punctuation);
	const auto run = text.substr(0,end);
	text.remove_prefix(run.size());
	return run;
}

float HudFont::Width(std::string_view text) const
{
	float width = 0;
	while (!text.empty())
	{
		bool symbol;
		const auto run = Run(text,symbol);
		width += (symbol ? symbols : face)->measure(run).size.x;
	}
	return width/scale;
}

void HudFont::draw(simplegl::Renderer& renderer, std::string_view text, simplegl::Vec2 at, simplegl::Color color) const
{
	const float left = std::round(at.x*scale);
	float x = left, y = std::round(at.y*scale);
	while (!text.empty())
	{
		const auto end = text.find('\n');
		auto line = text.substr(0,end);
		while (!line.empty())
		{
			bool symbol;
			const auto run = Run(line,symbol);
			const auto& font = symbol ? *symbols : *face;
			font.draw(renderer,run,{x,y+face->ascender()-font.ascender()},color);
			if (!line.empty()) x += font.measure(run).size.x;
		}
		if (end == text.npos) break;
		text.remove_prefix(end+1);
		x = left;
		y += face->line_height();
	}
}
