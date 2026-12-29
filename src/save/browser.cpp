#include "../game.hpp"
#include "../platform.hpp"

#include <SDL3/SDL.h>
#include <sys/stat.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <ctime>

static constexpr float firstRow = 106, step = 66, rowHeight = 60, actionY = 544;

void SaveBrowser::Open(const SaveSlot& profile, Mode action)
{
	mode = action;
	message.clear();
	confirm = false;
	selected = -1;
	for (unsigned i=0;i<rows.size();++i)
	{
		auto& row = rows[i];
		row = {};
		struct stat stamp{};
		row.present = stat(profile.FileName(i).c_str(),&stamp)==0;
		row.title = row.present ? "Unreadable save" : "Empty slot";
		if (row.present)
		{
			std::tm local{};
			char date[40]{};
			if (localtime_r(&stamp.st_mtime,&local)) std::strftime(date,sizeof date,"%d %b %Y    %H:%M",&local);
			row.date = date;
			if (const auto save = profile.Get(i,true))
			{
				const auto& info = save->info;
				row.compatible = !save->legacy || action!=Mode::Host;
				row.title = battlefields[info.level].title;
				row.detail = std::string(info.lan ? "LAN" : "Solo")+"   /   "+armyPaints[info.setup.colors[info.startingTeam]].name;
				if (save->legacy) row.detail += "   /   Legacy";
				else row.detail += "   /   "+std::to_string(std::popcount(info.alive))+" armies";
				char elapsed[32]{};
				std::snprintf(elapsed,sizeof elapsed,"%u:%02u",info.tick/3600,info.tick/60%60);
				row.time = elapsed;
			}
		}
		// Prefer the first free numbered slot when saving. Reserve quick
		// save for F9 unless explicitly selected.
		if (selected<0 && (action==Mode::Save ? i && !row.present : row.compatible)) selected = int(i);
	}
	if (selected<0) selected = mode==Mode::Save ? 1 : 0;
}

void SaveBrowser::Event(GameSession& session, const SDL_Event& event, Game* game)
{
	const auto select = [&](int index) {
		selected = index;
		confirm = false;
		message.clear();
	};
	bool accept = false;
	if (event.type==SDL_EVENT_KEY_DOWN && !event.key.repeat)
	{
		const auto key = event.key.scancode;
		constexpr int count = int(SaveSlot::count);
		if (key==SDL_SCANCODE_UP) select((selected+count-1)%count);
		if (key==SDL_SCANCODE_DOWN) select((selected+1)%count);
		if (key>=SDL_SCANCODE_1 && key<SDL_SCANCODE_1+count-1) select(key-SDL_SCANCODE_1+1);
		if (key==SDL_SCANCODE_Q) select(0);
		if (key==SDL_SCANCODE_ESCAPE)
		{
			if (confirm) select(selected);
			else Close();
			return;
		}
		accept = key==SDL_SCANCODE_RETURN || key==SDL_SCANCODE_KP_ENTER;
	}
	if (event.type==SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button==SDL_BUTTON_LEFT)
	{
		int w,h;
		if (!SDL_GetWindowSize(session.window,&w,&h) || w<=0 || h<=0) return;
		const float scale = game ? float(h)/640 : std::min(float(w)/940,float(h)/640);
		const float x = (event.button.x-float(w)/2)/scale;
		const float y = (event.button.y-float(h)/2)/scale+320;
		if (y>=firstRow && y<firstRow+step*float(rows.size()) && std::abs(x)<306)
		{
			const int i = int((y-firstRow)/step);
			if (y-firstRow-float(i)*step<rowHeight)
			{
				select(i);
				accept = event.button.clicks==2;
			}
		}
		if (y>=actionY && y<actionY+46)
		{
			if (x>=-306 && x< -86) { Close(); return; }
			accept = x>=-76 && x<306;
		}
	}
	if (!accept) return;
	const auto index = unsigned(selected);
	const auto& row = rows[index];
	if (mode==Mode::Save && row.present && !confirm)
	{
		confirm = true;
		return;
	}
	if (mode!=Mode::Save && !row.compatible) return;
	if (mode==Mode::Host && session.HostCheckpoint(index)) { Close(); return; }
	if (mode==Mode::Save && game && game->Save(index)) { Close(); return; }
	if (mode==Mode::Load && (game ? game->Load(index) : session.LoadCheckpoint(index))) { Close(); return; }
	confirm = false;
	message = mode==Mode::Save ? "Unable to save" : session.error;
}

void SaveBrowser::Draw(GameSession& session) const
{
	using simplegl::Color;
	constexpr Color gold = HudSkin::gold, paper = HudSkin::paper, muted = HudSkin::muted;
	constexpr Color ink = HudSkin::ink, lime = HudSkin::lime;
	auto& renderer = session.renderer;
	const auto& label = session.label;
	const auto& heading = session.heading;
	const auto frame = renderer.framebuffer_size();
	const float s = label.scale, mid = float(frame.width)/(2*s), top = float(frame.height)/(2*s)-320;
	const auto text = [&](const HudFont& font,float x,float y,std::string_view str,Color color) {
		font.draw(renderer,str,{mid+x-font.Width(str)/2,top+y},color);
	};
	const auto plate = [&](float x,float y,float w,float h,bool lit=false) {
		session.skin.Plate(s,{mid+x,top+y,w,h},lit);
	};
	renderer.fill_rect({0,0,float(frame.width),float(frame.height)},{8,12,5,160});
	session.skin.Panel(s,{mid-324,top+25,648,584});
	const auto title = mode==Mode::Save ? "Save game" : mode==Mode::Host ? "Host saved game" : "Load game";
	text(heading,0,37,title,gold);
	text(label,0,75,session.save.debug ? "Debug missions" : "Conquest   /   Mission files",muted);
	for (unsigned i=0;i<rows.size();++i)
	{
		const float y = firstRow+step*float(i);
		const auto& row = rows[i];
		const bool focus = selected==int(i);
		const auto fg = focus ? ink : (row.compatible ? paper : muted);
		plate(-306,y,612,rowHeight,focus);
		text(label,-258,y+18,i ? "Slot "+std::to_string(i) : "Quick",focus ? ink : gold);
		renderer.fill_rect({(mid-211)*s,(top+y+8)*s,2*s,(rowHeight-16)*s},focus ? ink : muted);
		text(label,-68,y+(row.detail.empty() ? 18 : 6),row.title,fg);
		if (!row.detail.empty()) text(label,-68,y+31,row.detail,focus ? ink : muted);
		if (!row.time.empty()) text(label,188,y+6,row.time,focus ? ink : lime);
		text(label,188,y+31,row.date,focus ? ink : muted);
	}
	const auto& row = rows[unsigned(selected)];
	const bool ready = mode==Mode::Save || row.compatible;
	std::string hint = platform::mobile ? "Tap a slot to select it" : "Select a slot    /    Enter to confirm";
	if (!message.empty()) hint = message;
	else if (confirm) hint = "Replace the existing save in this slot?";
	else if (!ready && row.present && !row.detail.empty()) hint = "Load this file in solo and save again first";
	else if (!ready) hint = "Choose a compatible saved mission";
	text(label,0,508,hint,confirm || !message.empty() ? gold : muted);
	plate(-306,actionY,220,46);
	text(label,-196,actionY+11,platform::mobile ? "Back" : "Esc    Back",paper);
	plate(-76,actionY,382,46,ready);
	text(label,115,actionY+11,confirm ? "Confirm overwrite" : title,ready ? ink : muted);
}
