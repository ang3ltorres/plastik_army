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

void HudSkin::Portrait(float scale, int index, Rect box, bool lit, bool disabled, const simplegl::Texture* custom) const
{
	Icon(scale,{0,52,47,47},box);
	const float pad = box.width*.065f;
	const auto face = Pixels(scale,{box.x+pad,box.y+pad,box.width-2*pad,box.height-2*pad});
	// Sample inside the portrait to avoid bleeding from adjacent cards.
	const Color tint = disabled ? Color{160,85,73} : Color{};
	if (custom) renderer.draw(*custom,face,{.tint=tint});
	else renderer.draw_region(portraits,{42*float(index%6)+.5f,42*float(index/6)+.5f,41,41},face,{.tint=tint});
	if (lit) Icon(scale,{47,52,47,47},box);
}
