#pragma once

#include "common.hpp"

// A stack view of one frame. No persistent selection, input or simulation state
// lives here. HUD coordinates are logical pixels on a 640-high canvas.
struct HudFrame
{
	Game& game;
	const DrawContext& context;
	Mission& mission = game.mission;
	const Player& player = mission.Local();
	const Role localRole = mission.PlayerRole(mission.localSlot);
	const Force& army = mission.armies[mission.Side()];
	const Map& map = game.map;
	const DebugMenu& debug = game.debug;
	const TouchControls& touch = game.touch;
	const Vec2 mouse = game.mouse;
	simplegl::Renderer& renderer = game.renderer;
	const HudSkin& skin = game.session.skin;
	const HudFont& label = game.label;
	const HudFont& small = game.small;
	const float width = game.Width(), mid = width/2;
	const float tray = width-chartSpace, scale = label.scale;

	void Rect(float x, float y, float w, float h, Color color) const
	{
		if (w>0 && h>0) renderer.fill_rect({x*scale,y*scale,w*scale,h*scale},color);
	}
	void Outline(float x, float y, float w, float h, Color color) const
	{
		Rect(x,y,w,2,color);
		Rect(x,y+h-2,w,2,color);
		Rect(x,y,2,h,color);
		Rect(x+w-2,y,2,h,color);
	}
	void Text(float x, float y, std::string_view line, Color color = paper) const
	{
		label.draw(renderer,line,{x-label.Width(line)/2,y},color);
	}
	void Fitted(float x, float y, float space, std::string_view line, Color color) const
	{
		const float normal = label.Width(line);
		if (normal<=space) label.draw(renderer,line,{x-normal/2,y},color);
		else small.draw(renderer,line,{x-small.Width(line)/2,y+2},color);
	}
	void Tip(std::string_view line, Color color) const { Fitted(tray/2,541,tray-12,line,color); }
	void Title(float x, float y, std::string_view line, Color color) const
	{
		const auto& font = game.hud_font;
		font.draw(renderer,line,{x-font.Width(line)/2,y},color);
	}

	void DrawHeader();
	void DrawNotices();
	void DrawDebug();
	void DrawDirect();
	void DrawDirectStatus();
	void DrawBearings(bool optic);
	void DrawArc();
	void DrawReticle(bool optic);
	std::optional<Vec2> ProjectAim(Vec3 point, float nearPlane = 0) const;
};
