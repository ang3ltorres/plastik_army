#include "hud_skin.hpp"

using simplegl::Color;
using simplegl::Rect;

HudSkin::HudSkin(simplegl::Renderer& device, const std::string& folder) :
	renderer(device),
	metal(device.load_texture((folder+"if_interface_game.tga").c_str())),
	backing(device.load_texture((folder+"if_interface_bkgnd.tga").c_str(),simplegl::Filter::linear)),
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
	// Keep the bolts and bevels square even on a wide button.
	const float edge = 9;
	const float srcX[]{210,219,246,255};
	const float srcY[]{1,10,37,46};
	const float x[]{0,edge,box.width-edge,box.width};
	const float y[]{0,edge,box.height-edge,box.height};
	const Color tint = lit ? Color{255,227,155} : Color{138,150,120};
	for (int j=0;j<3;++j)
		for (int i=0;i<3;++i)
			renderer.draw_region(metal,{srcX[i],srcY[j]+(lit ? 48.f : 0.f),srcX[i+1]-srcX[i],srcY[j+1]-srcY[j]},
				Pixels(scale,{box.x+x[i],box.y+y[j],x[i+1]-x[i],y[j+1]-y[j]}),{.tint=tint});
}

void HudSkin::Panel(float scale, Rect box) const
{
	Plate(scale,box);
	renderer.draw(backing,Pixels(scale,{box.x+5,box.y+5,box.width-10,box.height-10}),{.tint={68,77,55}});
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
