#pragma once

#include "../game.hpp"
#include "../platform.hpp"

#include <algorithm>
#include <span>
#include <string_view>

using Page = GameSession::Page;
using Files = SaveBrowser::Mode;

// Keep the briefing usable in narrow windows as well as on high-DPI screens.
inline float MenuScale(float width, float height)
{
	return std::min(width/940.f,height/640.f);
}

// Keyboard focus and pointer hit testing use row indices. Each label carries
// its own action, so changing the order cannot change what another row does.
enum class MenuAction { Singleplayer, Multiplayer, Load, Exit, Host, Join, HostSave, Connect, Back };

struct MenuButton
{
	const char* label;
	MenuAction action;
};

inline std::span<const MenuButton> Buttons(Page page)
{
	using enum MenuAction;
	static constexpr MenuButton main[]{
		{"Singleplayer",Singleplayer}, {"Multiplayer",Multiplayer}, {"Load game",Load}, {"Exit",Exit}
	};
	static constexpr MenuButton network[]{
		{"Create LAN game",Host}, {"Join LAN game",Join}, {"Host saved game",HostSave}, {"Back",Back}
	};
	static constexpr MenuButton join[]{{"Connect",Connect}, {"Back",Back}};
	if (page==Page::Main) return main;
	if (page==Page::Network) return network;
	if (page==Page::Join) return join;
	return {};
}

inline constexpr std::string_view addressKeys = "123456789.0<";
inline simplegl::Rect AddressKey(unsigned i)
{
	return {-195+132.f*float(i%3),234+53.f*float(i/3),126,47};
}

// Anchor the title and navigation to the same left margin on wide phones
// and desktop windows. Hit testing uses the same logical boxes as drawing.
struct FrontPage
{
	explicit FrontPage(float viewport) : left(-std::min(viewport*.405f,575.f)) {}
	float left;
	static constexpr float width = 348;

	simplegl::Rect Button(Page page, int index) const
	{
		if (page==Page::Join)
			return {-195+198.f*float(index),platform::mobile ? 452.f : 360.f,192,54};
		return {left,257+66.f*float(index),width,56};
	}

	simplegl::Rect Extra() const { return {left,528,width,52}; }

	static bool Hit(simplegl::Rect box,float x,float y)
	{
		return x>=box.x && x<box.x+box.width && y>=box.y && y<box.y+box.height;
	}

	int Choice(Page page,float x,float y) const
	{
		for (int i=0;i<int(Buttons(page).size());++i)
			if (Hit(Button(page,i),x,y)) return i;
		return -1;
	}
};

static_assert(std::size(armyPaints)==MatchSetup::paletteSize);
// Reading order of the original nine lamps. Black is the empty socket.
inline constexpr unsigned lampsOrder[]{4,5,6,0,7,2,8,1,3};

inline simplegl::Rect MapCard(unsigned i)
{
	return {-446+224.f*float(i%4),58+166.f*float(i/4),218,159};
}
