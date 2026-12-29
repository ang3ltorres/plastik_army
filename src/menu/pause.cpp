#include "../game.hpp"
#include "../platform.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>

using Files = SaveBrowser::Mode;
using simplegl::Color;

static constexpr float firstRow = 178, spacing = 58, buttonWidth = 390, buttonHeight = 48;
static constexpr float trackLeft = -75, trackWidth = 188;
static constexpr float saveRow = 473, saveHeight = 40;

static int ButtonAt(float x,float y,int count)
{
	if (std::abs(x)>buttonWidth/2 || y<firstRow) return -1;
	const int index = int((y-firstRow)/spacing);
	return index<count && y-firstRow-spacing*float(index)<buttonHeight ? index : -1;
}

void Game::OpenPause()
{
	touch = {};
	saveNotice.clear();
	pauseOpen = true;
	pauseRow = slider = 0;
	if (!multiplayer.Online()) mission.phase = Mission::Phase::Paused;
	shotRequested = dragging = minimap.dragging = false;
	strategy.Stop();
	SDL_SetWindowRelativeMouseMode(window,false);
}

void Game::PauseEvent(const SDL_Event& event)
{
	auto& volume = session.volume;
	const auto adjust = [&](int value) {
		(slider==1 ? volume.sfx : volume.music) = std::clamp(value,0,100);
		ApplyVolume();
	};
	bool activate = false;
	if (event.type==SDL_EVENT_KEY_DOWN)
	{
		const auto key = event.key.scancode;
		if (key==SDL_SCANCODE_LEFT || key==SDL_SCANCODE_RIGHT)
		{
			if (pauseRow==1 || pauseRow==2)
			{
				slider = pauseRow;
				adjust((slider==1 ? volume.sfx : volume.music)+(key==SDL_SCANCODE_RIGHT ? 5 : -5));
				slider = 0;
			}
			return;
		}
		if (event.key.repeat) return;
		if (key==SDL_SCANCODE_S && !multiplayer.Client()) session.browser.Open(session.save,Files::Save);
		if (key==SDL_SCANCODE_L && !multiplayer.Online()) session.browser.Open(session.save,Files::Load);
		if (key==SDL_SCANCODE_UP) pauseRow = (pauseRow+4)%5;
		if (key==SDL_SCANCODE_DOWN) pauseRow = (pauseRow+1)%5;
		if (key==SDL_SCANCODE_ESCAPE) pauseRow = 0;
		if (key==SDL_SCANCODE_F5 && !multiplayer.Online() && !DebugAllowed()) restart = true;
		activate = key==SDL_SCANCODE_ESCAPE || key==SDL_SCANCODE_RETURN || key==SDL_SCANCODE_KP_ENTER;
	}
	if (event.type==SDL_EVENT_MOUSE_BUTTON_UP || event.type==SDL_EVENT_WINDOW_FOCUS_LOST) slider = 0;
	const bool click = event.type==SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button==SDL_BUTTON_LEFT;
	if (click || event.type==SDL_EVENT_MOUSE_MOTION)
	{
		int w,h;
		if (!SDL_GetWindowSize(window,&w,&h) || w<=0 || h<=0) return;
		const float x = ((click ? event.button.x : event.motion.x)/float(w)-.5f)*Width();
		const float y = (click ? event.button.y : event.motion.y)*640/float(h);
		if (click && !multiplayer.Client() && std::abs(x)<buttonWidth/2 && y>=saveRow && y<saveRow+saveHeight)
		{
			session.browser.Open(session.save,multiplayer.Online() || x<0 ? Files::Save : Files::Load);
			return;
		}
		const int row = ButtonAt(x,y,5);
		if (!slider && row>=0) pauseRow = row;
		if (click && (row==1 || row==2) && x>=trackLeft-10 && x<=trackLeft+trackWidth+10) slider = row;
		if (slider) adjust(int(std::round((x-trackLeft)*100/trackWidth)));
		activate = click && row>=0 && !slider;
	}
	if (!activate) return;
	if (pauseRow==0)
	{
		blockFire = click;
		pauseOpen = false;
		slider = 0;
		if (mission.phase==Mission::Phase::Paused) mission.phase = Mission::Phase::Live;
	}
	if (pauseRow==3) disconnect = true;
	if (pauseRow==4) exitRequested = true;
}

void Game::DrawPause()
{
	constexpr Color ink = HudSkin::ink, paper = HudSkin::paper, lime = HudSkin::lime, gold = HudSkin::gold;
	const float s = label.scale, mid = Width()/2;
	auto box = [&](float x,float y,float w,float h,Color c) {
		renderer.fill_rect({(mid+x)*s,y*s,w*s,h*s},c);
	};
	auto text = [&](const HudFont& font,float x,float y,std::string_view str,Color c) {
		font.draw(renderer,str,{mid+x-font.Width(str)/2,y},c);
	};
	box(-mid,0,2*mid,640,{9,15,24,175});
	if (session.browser.Visible())
	{
		session.browser.Draw(session);
		return;
	}
	session.skin.Panel(s,{mid-220,105,440,multiplayer.Client() ? 378.f : platform::mobile && saveNotice.empty() ? 431.f : 456.f});
	text(hud_font,0,125,multiplayer.Online() ? "LAN   /   MATCH LIVE" : "PAUSED",gold);
	constexpr const char* names[]{"Resume","SFX","Music","Disconnect","Exit"};
	for (int i=0;i<5;++i)
	{
		const float y = firstRow+spacing*float(i);
		const bool primary = i==0 && pauseRow==0;
		session.skin.Plate(s,{mid-buttonWidth/2,y,buttonWidth,buttonHeight},primary);
		if (i==pauseRow && !primary) box(-buttonWidth/2,y,4,buttonHeight,gold);
		if (i!=1 && i!=2)
		{
			text(label,0,y+13,names[i],primary ? ink : i==4 ? Color{255,160,113} : paper);
			continue;
		}
		const int value = i==1 ? session.volume.sfx : session.volume.music;
		text(label,-137,y+13,names[i],paper);
		const float filled = trackWidth*float(value)/100;
		box(trackLeft,y+20,trackWidth,8,ink);
		if (filled>0) box(trackLeft,y+20,filled,8,lime);
		box(trackLeft+filled-3,y+13,6,22,paper);
		text(label,154,y+13,std::to_string(value)+"%",gold);
	}
	if (!multiplayer.Client())
	{
		if (multiplayer.Online())
		{
			session.skin.Plate(s,{mid-195,saveRow,390,saveHeight});
			text(label,0,saveRow+8,platform::mobile ? "Save game" : "S    Save game",paper);
		}
		else for (float sign : {-1.f,1.f})
		{
			session.skin.Plate(s,{mid+sign*99-96,saveRow,192,saveHeight});
			const auto* caption = sign<0 ? (platform::mobile ? "Save game" : "S    Save game") :
				(platform::mobile ? "Load game" : "L    Load game");
			text(label,sign*99,saveRow+7,caption,paper);
		}
		const auto* hint = multiplayer.Online() ? "F9   /   Quick save" : "F9   Quick save     /     F10   Quick load";
		if (!platform::mobile || !saveNotice.empty()) text(label,0,saveRow+52,saveNotice.empty() ? hint : saveNotice,HudSkin::muted);
	}
}
