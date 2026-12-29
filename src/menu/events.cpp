#include "layout.hpp"

#include <SDL3/SDL.h>

// Mouse and keyboard change the same lobby settings. Clients only observe.
bool GameSession::MenuEvent(const SDL_Event& event)
{
	if (event.type==SDL_EVENT_QUIT || event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED) return false;
	if (browser.Visible() && !(event.type==SDL_EVENT_KEY_DOWN && event.key.scancode==SDL_SCANCODE_F11))
	{
		browser.Event(*this,event);
		return true;
	}
	const bool solo = !multiplayer.Online() && (page==Page::Main || page==Page::Briefing);
	const auto changePort = [&](int step) {
		port = std::clamp(port+step,1024,65535);
		error.clear();
	};
	const auto back = [&] {
		if (page==Page::Main || launch) return false;
		const bool network = page==Page::Join || multiplayer.Online();
		if (page==Page::Briefing) ResetLobby();
		Show(network ? Page::Network : Page::Main);
		return true;
	};
	if (platform::mobile && page==Page::Join && event.type==SDL_EVENT_KEY_DOWN)
	{
		const auto key = event.key.scancode;
		if (key>=SDL_SCANCODE_1 && key<=SDL_SCANCODE_0 && address.size()<15)
			address += char('0'+(1+key-SDL_SCANCODE_1)%10);
		else if (key==SDL_SCANCODE_PERIOD && address.size()<15) address += '.';
	}
	if (page==Page::Join && event.type==SDL_EVENT_TEXT_INPUT)
	{
		for (char c : std::string_view(event.text.text))
			if (address.size()<15 && ((c>='0' && c<='9') || c=='.')) address += c;
		error.clear();
	}
	if (event.type==SDL_EVENT_KEY_DOWN && !event.key.repeat)
	{
		const auto code = event.key.scancode==SDL_SCANCODE_AC_BACK ? SDL_SCANCODE_ESCAPE : event.key.scancode;
		if (mapPicker>=0 && code!=SDL_SCANCODE_F11)
		{
			constexpr int count = int(std::size(battlefields));
			if (code==SDL_SCANCODE_ESCAPE) mapPicker = -1;
			else if (code==SDL_SCANCODE_RETURN || code==SDL_SCANCODE_KP_ENTER) SelectMap(Battlefield(mapPicker));
			else if (code==SDL_SCANCODE_LEFT) mapPicker = (mapPicker+count-1)%count;
			else if (code==SDL_SCANCODE_RIGHT) mapPicker = (mapPicker+1)%count;
			else if (code==SDL_SCANCODE_DOWN) mapPicker = mapPicker+4<count ? mapPicker+4 : mapPicker%4;
			else if (code==SDL_SCANCODE_UP)
				mapPicker = mapPicker>=4 ? mapPicker-4 : mapPicker+4*((count-mapPicker-1)/4);
			return true;
		}
		if (code==SDL_SCANCODE_ESCAPE && colorPicker>=0) { colorPicker = -1; return true; }
		if (code==SDL_SCANCODE_ESCAPE) return back();
		if (solo && code==SDL_SCANCODE_F10) { LoadCheckpoint(); return true; }
		if (code==SDL_SCANCODE_L && page!=Page::Join && !multiplayer.Client() && !launch && colorPicker<0)
		{
			error.clear();
			browser.Open(save,solo ? Files::Load : Files::Host);
			return true;
		}
		if (code==SDL_SCANCODE_F11)
			SDL_SetWindowFullscreen(window,!(SDL_GetWindowFlags(window)&SDL_WINDOW_FULLSCREEN));
		if (page!=Page::Briefing)
		{
			if (page==Page::Network && code==SDL_SCANCODE_LEFT) changePort(-1);
			if (page==Page::Network && code==SDL_SCANCODE_RIGHT) changePort(1);
			const int count = int(Buttons(page).size());
			if (code==SDL_SCANCODE_UP) choice = (choice+count-1)%count;
			if (code==SDL_SCANCODE_DOWN) choice = (choice+1)%count;
			if (code==SDL_SCANCODE_BACKSPACE && page==Page::Join && !address.empty()) address.pop_back();
			if (code==SDL_SCANCODE_RETURN || code==SDL_SCANCODE_KP_ENTER) return Choose();
			return true;
		}
		if (multiplayer.Client() || launch || colorPicker>=0) return true;
		error.clear();
		if (solo && code==SDL_SCANCODE_F12) training = !training;
		if (code==SDL_SCANCODE_M && !Rehosting()) mapPicker = int(level);
		if (solo && code>=SDL_SCANCODE_1 && unsigned(code-SDL_SCANCODE_1)<battlefields[unsigned(level)].Teams())
			startingTeam = Team(code-SDL_SCANCODE_1);
		if (code==SDL_SCANCODE_UP || code==SDL_SCANCODE_DOWN)
		{
			const auto n = unsigned(std::size(battlefields));
			SelectMap(Battlefield((unsigned(level)+(code==SDL_SCANCODE_DOWN ? 1 : n-1))%n));
		}
		if (code==SDL_SCANCODE_LEFT || code==SDL_SCANCODE_RIGHT)
		{
			const auto n = unsigned(std::size(difficulties));
			difficulty = Difficulty((unsigned(difficulty)+(code==SDL_SCANCODE_RIGHT ? 1 : n-1))%n);
			for (auto& bot : setup.bots) if (bot!=MatchSetup::closed) bot = MatchSetup::preset;
		}
		if (code==SDL_SCANCODE_RETURN || code==SDL_SCANCODE_KP_ENTER) StartMatch();
	}
	const bool hover = event.type==SDL_EVENT_MOUSE_MOTION && (page!=Page::Briefing || mapPicker>=0);
	const bool click = event.type==SDL_EVENT_MOUSE_BUTTON_DOWN &&
		(event.button.button==SDL_BUTTON_LEFT || (page==Page::Briefing && event.button.button==SDL_BUTTON_RIGHT));
	if (!launch && (hover || click))
	{
		int w,h;
		if (!SDL_GetWindowSize(window,&w,&h) || w<=0 || h<=0) return true;
		const float scale = MenuScale(float(w),float(h));
		const FrontPage front(float(w)/scale);
		const float x = ((hover ? event.motion.x : event.button.x)-float(w)/2)/scale;
		const float y = ((hover ? event.motion.y : event.button.y)-float(h)/2)/scale+320;
		if (hover)
		{
			if (mapPicker>=0 && !platform::mobile)
			{
				for (unsigned i=0;i<std::size(battlefields);++i)
					if (int(i)!=mapPicker && front.Hit(MapCard(i),x,y))
					{
						mapPicker = int(i);
						redraw = true;
					}
			}
			else if (page!=Page::Briefing)
			{
				if (const int row = front.Choice(page,x,y); row>=0) choice = row;
			}
			return true;
		}
		if (page==Page::Main && !save.description.empty() && front.Hit(front.Extra(),x,y))
		{
			LoadCheckpoint();
			return true;
		}
		if (page!=Page::Briefing)
		{
			if (page==Page::Network && front.Hit(front.Extra(),x,y))
				changePort(x<front.left+front.width/2 ? -1 : 1);
			if (platform::mobile && page==Page::Join)
			{
				for (unsigned i=0;i<addressKeys.size();++i)
				{
					const auto box = AddressKey(i);
					if (x<box.x || x>=box.x+box.width || y<box.y || y>=box.y+box.height) continue;
					const char c = addressKeys[i];
					if (c=='<') { if (!address.empty()) address.pop_back(); }
					else if (address.size()<15) address += c;
					error.clear();
					return true;
				}
			}
			const int row = front.Choice(page,x,y);
			if (row<0) return true;
			choice = row;
			return Choose();
		}
		if (mapPicker<0 && colorPicker<0 && y>=567 && y<619 && x>=-446 && x< -275) return back();
		SetupClick(x,y,event.button.button==SDL_BUTTON_LEFT ? 1 : -1);
	}
	return true;
}
