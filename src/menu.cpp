#include "game.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <string>

using simplegl::Color;

// Keep the briefing usable in narrow windows as well as on high-DPI screens.
static float MenuScale(float width, float height)
{
	return std::min(width/660.f,height/640.f);
}

static constexpr float mapTop = 163, difficultyTop = 379, startTop = 429;
static constexpr float rowWidth = 580, rowHeight = 39, startWidth = 390;

// Mouse and keyboard change the same lobby settings. Clients only observe.
bool GameSession::MenuEvent(const SDL_Event& event)
{
	if (event.type==SDL_EVENT_QUIT || event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED) return false;
	if (event.type==SDL_EVENT_KEY_DOWN && !event.key.repeat)
	{
		const auto code = event.key.scancode;
		if (code==SDL_SCANCODE_ESCAPE) return false;
		if (code==SDL_SCANCODE_F11)
			SDL_SetWindowFullscreen(window,!(SDL_GetWindowFlags(window)&SDL_WINDOW_FULLSCREEN));
		if (multiplayer.Client() || launch) return true;
		if (code==SDL_SCANCODE_UP || code==SDL_SCANCODE_DOWN)
		{
			const auto n = unsigned(std::size(battlefields));
			level = Battlefield((unsigned(level)+(code==SDL_SCANCODE_DOWN ? 1 : n-1))%n);
		}
		if (code==SDL_SCANCODE_LEFT || code==SDL_SCANCODE_RIGHT)
		{
			const auto n = unsigned(std::size(difficulties));
			difficulty = Difficulty((unsigned(difficulty)+(code==SDL_SCANCODE_RIGHT ? 1 : n-1))%n);
		}
		if (code==SDL_SCANCODE_RETURN || code==SDL_SCANCODE_KP_ENTER) launch = true;
	}
	if (!multiplayer.Client() && !launch && event.type==SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button==SDL_BUTTON_LEFT)
	{
		int w,h;
		if (!SDL_GetWindowSize(window,&w,&h) || w<=0 || h<=0) return true;
		const float scale = MenuScale(float(w),float(h));
		const float x = (event.button.x-float(w)/2)/scale;
		const float y = (event.button.y-float(h)/2)/scale+320;
		if (x>=-rowWidth/2 && x<rowWidth/2)
		{
			const float fraction = (x+rowWidth/2)/rowWidth;
			if (y>=mapTop && y<mapTop+rowHeight) level = Battlefield(unsigned(fraction*std::size(battlefields)));
			if (y>=difficultyTop && y<difficultyTop+rowHeight) difficulty = Difficulty(unsigned(fraction*std::size(difficulties)));
		}
		if (y>=startTop && y<startTop+44 && std::abs(x)<startWidth/2) launch = true;
	}
	return true;
}

void GameSession::DrawMenu()
{
	constexpr Color ink{17,30,38}, paper{248,242,211}, lime{143,240,126}, gold{255,197,80};
	constexpr Color tile{35,56,65}, muted{161,187,187};
	// begin refreshes the drawable size after fullscreen and DPI changes.
	renderer.begin({11,23,30});
	const auto size = renderer.framebuffer_size();
	const float s = MenuScale(float(size.width),float(size.height));
	const float mid = float(size.width)/2, top = float(size.height)/2-320*s;
	label.Resize(renderer,s);
	heading.Resize(renderer,s);
	auto box = [&](float x,float y,float w,float h,Color color) {
		renderer.fill_rect({mid+x*s,top+y*s,w*s,h*s},color);
	};
	auto text = [&](const HudFont& font,float x,float y,std::string_view str,Color color) {
		font.draw(renderer,str,{mid/s+x-font.Width(str)/2,top/s+y},color);
	};

	// The entire background is a few flat grid lines. No world render pass.
	for (float x=0;x<=mid;x+=40*s)
	{
		renderer.fill_rect({mid+x,0,1,float(size.height)},{21,40,46});
		renderer.fill_rect({mid-x,0,1,float(size.height)},{21,40,46});
	}
	for (float y=top;y<float(size.height);y+=40*s)
		renderer.fill_rect({0,y,float(size.width),1},{21,40,46});
	box(-312,66,624,440,tile);
	box(-310,68,620,436,ink);
	box(-310,68,620,4,gold);
	text(heading,0,89,"PLASTIK ARMY",gold);
	text(label,0,131,"CONQUEST   /   SELECT MAP",paper);

	const auto row = [&](float y, unsigned count, unsigned selected, Color highlight, auto name) {
		const float width = rowWidth/float(count);
		for (unsigned i=0;i<count;++i)
		{
			const float x = -rowWidth/2+float(i)*width;
			box(x+1,y,width-2,rowHeight,i==selected ? highlight : tile);
			text(label,x+width/2,y+8,name(i),i==selected ? ink : paper);
		}
	};
	row(mapTop,std::size(battlefields),unsigned(level),lime,[](unsigned i){return battlefields[i].title;});
	text(label,0,217,level==Battlefield::Hill ? "Four ramps lead to the garden gnomes" :
		"Infantry can wade   /   Vehicles use the two fords",muted);
	text(label,0,263,"Destroy every enemy HQ. Keep yours standing.",gold);
	text(label,0,292,"Train a bulldozer at HQ to build your first barracks.",paper);
	text(label,0,344,"AI DIFFICULTY",muted);
	row(difficultyTop,std::size(difficulties),unsigned(difficulty),gold,[](unsigned i){return difficulties[i];});

	const bool waiting = multiplayer.Client() && !launch;
	box(-startWidth/2,startTop,startWidth,44,waiting ? tile : lime);
	const std::string action = launch ? std::string("Loading   /   ")+battlefields[unsigned(level)].title :
		waiting ? (multiplayer.welcomed ? "Waiting for host" : "Connecting to host") : "Enter   /   Start mission";
	text(label,0,startTop+10,action,waiting ? paper : ink);
	if (multiplayer.Online() && (!multiplayer.Client() || multiplayer.welcomed))
	{
		constexpr const char* teams[]{"Green","Tan","Blue","Gray"};
		const auto info = std::string(teams[coop ? slot/4 : slot%4])+"   /   "+
			std::to_string(std::popcount(multiplayer.connected))+" of 8 players";
		text(label,0,523,info,paper);
	}
	text(label,0,555,multiplayer.Client() ? "Host selects the map and difficulty   /   Esc disconnect" :
		"Up Down   /   Map      Left Right   /   Difficulty      Esc   /   Quit",muted);
	renderer.end();
}

bool GameSession::Menu()
{
	bool redraw = true;
	while (!launch)
	{
		const auto previous = level;
		const auto setting = difficulty;
		const auto players = multiplayer.connected;
		const bool welcomed = multiplayer.welcomed;
		multiplayer.Poll(*this);
		SDL_Event event;
		while (!launch && renderer.poll_event(event))
		{
			if (!MenuEvent(event)) return false;
			if (event.type>=SDL_EVENT_WINDOW_FIRST && event.type<=SDL_EVENT_WINDOW_LAST) redraw = true;
		}
		// Notify peers before disk I/O so they can load concurrently.
		if (redraw || launch || level!=previous || difficulty!=setting ||
			players!=multiplayer.connected || welcomed!=multiplayer.welcomed)
		{
			multiplayer.Publish(*this);
			DrawMenu();
			redraw = false;
		}
		if (!launch) SDL_Delay(12);
	}
	return true;
}
