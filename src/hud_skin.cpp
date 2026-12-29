#include "hud_skin.hpp"

using simplegl::Color;
using simplegl::Rect;

HudSkin::HudSkin(simplegl::Renderer& device, const std::string& folder) :
	renderer(device),
	badges(device.load_texture((folder+"if_interfacealpha_game.tga").c_str(),simplegl::Filter::linear)),
	portraits(device.load_texture((folder+"if_game_portraits.tga").c_str(),simplegl::Filter::linear)),
	commands(device.load_texture((folder+"if_cursors.tga").c_str(),simplegl::Filter::linear))
{}

static Rect Pixels(float s, Rect r)
{
	return {r.x*s,r.y*s,r.width*s,r.height*s};
}

void HudSkin::Plate(float scale, Rect box, bool lit) const
{
	renderer.fill_rect(Pixels(scale,box),lit ? gold : tile);
}

void HudSkin::Panel(float scale, Rect box) const
{
	renderer.fill_rect(Pixels(scale,box),panel);
}

void HudSkin::Icon(float scale, Rect source, Rect box) const
{
	renderer.draw_region(badges,source,Pixels(scale,box));
}

void HudSkin::Portraits(float scale, std::span<const Picture> cards) const
{
	for (const auto& card : cards) Icon(scale,{0,52,47,47},card.box);
	const auto face = [scale](Rect box) {
		const float pad = box.width*.065f;
		return Pixels(scale,{box.x+pad,box.y+pad,box.width-2*pad,box.height-2*pad});
	};
	const auto tint = [](const Picture& card) { return card.disabled ? Color{160,85,73} : Color{}; };
	for (const auto& card : cards)
	{
		if (card.custom) continue;
		// Stay half a texel inside the portrait to avoid bleeding from adjacent cards.
		const Rect source{42*float(card.index%6)+.5f,42*float(card.index/6)+.5f,41,41};
		renderer.draw_region(portraits,source,face(card.box),{.tint=tint(card)});
	}
	for (const auto& card : cards)
		if (card.custom) renderer.draw(*card.custom,face(card.box),{.tint=tint(card)});
	for (const auto& card : cards)
		if (card.lit) Icon(scale,{47,52,47,47},card.box);
}
