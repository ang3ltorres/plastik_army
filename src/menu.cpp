#include "game.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <bit>
#include <arpa/inet.h>
#include <span>
#include <cmath>
#include <string>

using simplegl::Color;
static constexpr float firstRow = 178, spacing = 58, buttonWidth = 390, buttonHeight = 48;
static constexpr float trackLeft = -75, trackWidth = 188;
static int ButtonAt(float x,float y,int count);

// Keep the briefing usable in narrow windows as well as on high-DPI screens.
static float MenuScale(float width, float height)
{
	return std::min(width/660.f,height/640.f);
}

static constexpr float mapTop = 44, mapSize = 138, mapBottom = 213;
static constexpr float teamTop = 291, difficultyTop = 379, startTop = 429;
static constexpr float rowWidth = 580, rowHeight = 39, startWidth = 390;
static constexpr float trainingRow = 477;
static constexpr float saveRow = 473, saveHeight = 40;

static float ContinueRow(GameSession::Page page)
{
	return page==GameSession::Page::Main ? 380.f : 510.f;
}

using Page = GameSession::Page;

static std::span<const char* const> Buttons(Page page)
{
	static constexpr const char* main[]{"Singleplayer","Multiplayer","Exit"};
	static constexpr const char* network[]{"Create LAN game","Join LAN game","Create co-op game","Back"};
	static constexpr const char* join[]{"Connect","Back"};
	if (page==Page::Network) return network;
	if (page==Page::Join) return join;
	return main;
}

void GameSession::Show(Page next)
{
	if (page==Page::Join) SDL_StopTextInput(window);
	if (next!=Page::Briefing) previews = {};
	page = next;
	choice = 0;
	error.clear();
	if (page==Page::Join) SDL_StartTextInput(window);
}

void GameSession::ResetLobby(bool rematch)
{
	volume.music = VolumeSettings{}.music;
	const bool network = multiplayer.Online();
	SDL_SetWindowRelativeMouseMode(window,false);
	multiplayer = Multiplayer({});
	coop = launch = false;
	slot = 0;
	joinDeadline = 0;
	Show(rematch && network ? Page::Network : Page::Briefing);
	if (rematch && !network)
	{
		// Keep the solo settings, with a new seed and four shuffled starts.
		launch = true;
		DrawMenu();
	}
}

bool GameSession::Choose()
{
	if (page==Page::Main)
	{
		if (choice==2) return false;
		Show(choice==0 ? Page::Briefing : Page::Network);
		return true;
	}
	if (page==Page::Network && (choice==1 || choice==3))
	{
		Show(choice==1 ? Page::Join : Page::Main);
		return true;
	}
	MultiplayerOptions options;
	options.port = std::uint16_t(port);
	if (page==Page::Join)
	{
		if (choice==1)
		{
			Show(Page::Network);
			return true;
		}
		in_addr ip{};
		if (inet_pton(AF_INET,address.c_str(),&ip)!=1)
		{
			error = "Enter a valid IPv4 address";
			return true;
		}
		options.mode = Multiplayer::Mode::Join;
		options.address = address;
	}
	else
	{
		options.mode = Multiplayer::Mode::Host;
		options.coop = choice==2;
	}
	try
	{
		multiplayer = Multiplayer(options);
		coop = options.coop;
		if (multiplayer.Client()) joinDeadline = SDL_GetTicks()+8000;
		Show(Page::Briefing);
	}
	catch (const std::exception&)
	{
		error = page==Page::Join ? "Connection failed" : "Cannot open port "+std::to_string(port);
	}
	return true;
}

// Mouse and keyboard change the same lobby settings. Clients only observe.
bool GameSession::MenuEvent(const SDL_Event& event)
{
	if (event.type==SDL_EVENT_QUIT || event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED) return false;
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
	if (page==Page::Join && event.type==SDL_EVENT_TEXT_INPUT)
	{
		for (char c : std::string_view(event.text.text))
			if (address.size()<15 && ((c>='0' && c<='9') || c=='.')) address += c;
		error.clear();
	}
	if (event.type==SDL_EVENT_KEY_DOWN && !event.key.repeat)
	{
		const auto code = event.key.scancode;
		if (code==SDL_SCANCODE_ESCAPE) return back();
		if (solo && code==SDL_SCANCODE_F10) { LoadCheckpoint(); return true; }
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
		if (multiplayer.Client() || launch) return true;
		if (solo && code==SDL_SCANCODE_F12) training = !training;
		if (solo && code>=SDL_SCANCODE_1 && code<=SDL_SCANCODE_4)
			startingTeam = Team(code-SDL_SCANCODE_1);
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
	if (!launch && event.type==SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.button==SDL_BUTTON_LEFT)
	{
		int w,h;
		if (!SDL_GetWindowSize(window,&w,&h) || w<=0 || h<=0) return true;
		const float scale = MenuScale(float(w),float(h));
		const float x = (event.button.x-float(w)/2)/scale;
		const float y = (event.button.y-float(h)/2)/scale+320;
		if (solo && !save.description.empty() && std::abs(x)<265 && y>=ContinueRow(page) && y<ContinueRow(page)+40)
		{
			LoadCheckpoint();
			return true;
		}
		if (page!=Page::Briefing)
		{
			if (page==Page::Network && y>=410 && y<452 && std::abs(x)<135)
				changePort(x<0 ? -1 : 1);
			const int row = ButtonAt(x,y-(page==Page::Join ? spacing*2 : 0),int(Buttons(page).size()));
			if (row<0) return true;
			choice = row;
			return Choose();
		}
		if (y>=584 && y<626 && std::abs(x)<100) return back();
		if (multiplayer.Client()) return true;
		if (x>=-rowWidth/2 && x<rowWidth/2)
		{
			const float fraction = (x+rowWidth/2)/rowWidth;
			if (y>=mapTop && y<mapBottom) level = Battlefield(unsigned(fraction*std::size(battlefields)));
			if (solo && y>=teamTop && y<teamTop+rowHeight)
				startingTeam = Team(unsigned(fraction*teamNames.size()));
			if (y>=difficultyTop && y<difficultyTop+rowHeight) difficulty = Difficulty(unsigned(fraction*std::size(difficulties)));
		}
		if (std::abs(x)<startWidth/2)
		{
			if (y>=startTop && y<startTop+44) launch = true;
			if (solo && y>=trainingRow && y<trainingRow+25) training = !training;
		}
	}
	return true;
}

void GameSession::DrawMenu(std::optional<unsigned> loaded)
{
	constexpr Color ink{17,30,38}, paper{248,242,211}, lime{143,240,126}, gold{255,197,80};
	constexpr Color tile{35,56,65}, muted{161,187,187};
	const bool briefing = page==Page::Briefing && !loaded;
	if (briefing)
		for (unsigned i=0;i<previews.size();++i)
			if (!previews[i])
				previews[i] = renderer.load_texture((assets.maps+battlefields[i].asset+".png").c_str(),
					simplegl::Filter::linear);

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
	const float panel = briefing ? 3.f : 66.f;
	box(-312,panel,624,506-panel,tile);
	box(-310,panel+2,620,502-panel,ink);
	box(-310,panel+2,620,4,gold);
	if (!briefing) text(heading,0,89,"PLASTIK ARMY",gold);
	if (loaded)
	{
		const float progress = loadingTicks ? float(*loaded)/float(loadingTicks) : 1.f;
		text(heading,0,192,"Restoring mission",paper);
		text(label,0,250,save.description,muted);
		box(-230,301,460,18,tile);
		if (progress>0) box(-230,301,460*progress,18,lime);
		text(label,0,336,std::to_string(int(progress*100))+"%",gold);
		text(label,0,412,"Esc   /   Cancel",paper);
		renderer.end();
		return;
	}

	if (!launch && !multiplayer.Online() && (page==Page::Main || page==Page::Briefing))
	{
		const float y = ContinueRow(page);
		if (!error.empty() && page==Page::Briefing) text(label,0,y+9,error,gold);
		else if (!save.description.empty())
		{
			box(-265,y,530,40,tile);
			text(label,0,y+9,"F10   /   Continue     "+save.description,gold);
		}
	}
	if (page!=Page::Briefing)
	{
		if (page==Page::Network) text(label,0,131,"MULTIPLAYER",paper);
		if (page==Page::Join)
		{
			text(label,0,145,"Host IPv4 address",paper);
			box(-buttonWidth/2,firstRow,buttonWidth,buttonHeight,tile);
			text(label,0,firstRow+13,address.empty() ? "Type IP here" : address,address.empty() ? muted : gold);
		}
		int index = 0;
		for (auto name : Buttons(page))
		{
			const float y = firstRow+spacing*float(index+(page==Page::Join ? 2 : 0));
			box(-buttonWidth/2,y,buttonWidth,buttonHeight,index==choice ? lime : tile);
			text(label,0,y+13,name,index==choice ? ink : paper);
			++index;
		}
		if (page==Page::Network)
		{
			box(-135,410,270,42,tile);
			text(label,0,419,"<   UDP port "+std::to_string(port)+"   >",gold);
		}
		if (!error.empty()) text(label,0,465,error,gold);
		renderer.end();
		return;
	}
	text(heading,-183,10,multiplayer.Online() ? "LAN Conquest" : "Conquest",gold);
	text(label,93,15,"Destroy every enemy HQ",paper);
	const float cardWidth = rowWidth/float(previews.size());
	for (unsigned i=0;i<previews.size();++i)
	{
		const float center = (float(i)+.5f)*cardWidth-rowWidth/2;
		const bool chosen = i==unsigned(level);
		box(center-cardWidth/2+2,mapTop,cardWidth-4,mapBottom-mapTop,chosen ? lime : tile);
		box(center-cardWidth/2+5,mapTop+3,cardWidth-10,mapSize,ink);
		renderer.draw(previews[i],{mid+(center-mapSize/2)*s,top+(mapTop+3)*s,mapSize*s,mapSize*s});
		text(label,center,mapTop+mapSize+6,battlefields[i].title,chosen ? ink : paper);
	}

	const auto row = [&](float y, unsigned count, unsigned selected, Color highlight, auto name) {
		const float width = rowWidth/float(count);
		for (unsigned i=0;i<count;++i)
		{
			const float x = -rowWidth/2+float(i)*width;
			box(x+1,y,width-2,rowHeight,i==selected ? highlight : tile);
			text(label,x+width/2,y+8,name(i),i==selected ? ink : paper);
		}
	};
	const auto& map = battlefields[unsigned(level)];
	text(label,0,217,map.hint,muted);
	const auto bank = std::to_string(map.plastik)+" PLASTIK   /   "+std::to_string(map.energy)+" energy";
	text(label,0,239,bank+"   /   Trucks haul both to depots",gold);
	if (multiplayer.Online())
	{
		text(label,0,276,coop ? "Co-op   /   Up to four per army" : "Four armies   /   Random starts",gold);
		text(label,0,304,"Train a bulldozer, build a barracks and upgrade your HQ.",paper);
	}
	else
	{
		text(label,0,265,"Your army   /   1 - 4",muted);
		const float width = rowWidth/float(teamNames.size());
		for (unsigned i=0;i<teamNames.size();++i)
		{
			const float x = -rowWidth/2+float(i)*width;
			const bool chosen = i==unsigned(startingTeam);
			box(x+1,teamTop,width-2,rowHeight,chosen ? hudTeams[i] : tile);
			text(label,x+width/2,teamTop+8,teamNames[i],chosen ? ink : hudTeams[i]);
		}
	}
	text(label,0,344,"AI DIFFICULTY",muted);
	row(difficultyTop,std::size(difficulties),unsigned(difficulty),gold,[](unsigned i){return difficulties[i];});

	const bool waiting = multiplayer.Client() && !launch;
	box(-startWidth/2,startTop,startWidth,44,waiting ? tile : lime);
	const std::string action = launch ? std::string("Loading   /   ")+battlefields[unsigned(level)].title :
		waiting ? (multiplayer.welcomed ? "Waiting for host" : "Connecting to host") : "Enter   /   Start mission";
	text(label,0,startTop+10,action,waiting ? paper : ink);
	if (!multiplayer.Online() && !launch)
	{
		box(-startWidth/2,trainingRow,startWidth,25,tile);
		text(label,0,trainingRow+1,training ? "F12   /   Boot camp tips   ON" :
			"F12   /   Boot camp tips   OFF",training ? lime : muted);
	}
	if (multiplayer.Online() && (!multiplayer.Client() || multiplayer.welcomed))
	{
		const auto info = std::string(teamNames[coop ? slot/4 : slot%4])+"   /   "+
			std::to_string(std::popcount(multiplayer.connected))+" of 8 players";
		text(label,0,523,info,paper);
	}
	text(label,0,555,multiplayer.Client() ? "Host selects the map and difficulty   /   Esc disconnect" :
		"Up Down   /   Map      Left Right   /   Difficulty      Esc   /   Back",muted);
	if (!launch)
	{
		box(-100,584,200,42,tile);
		text(label,0,594,"Back",paper);
	}
	renderer.end();
}

bool GameSession::Menu()
{
	if (save.pending) launch = true;
	bool redraw = true;
	while (!launch)
	{
		const auto previous = level;
		const auto setting = difficulty;
		const auto players = multiplayer.connected;
		const bool welcomed = multiplayer.welcomed;
		multiplayer.Poll(*this);
		if (multiplayer.hostLeft || (joinDeadline && !multiplayer.welcomed && SDL_GetTicks()>=joinDeadline))
		{
			ResetLobby();
			Show(Page::Join);
			error = "Connection lost   /   Check the host IP";
			redraw = true;
		}
		SDL_Event event;
		while (!launch && renderer.poll_event(event))
		{
			if (!MenuEvent(event)) return false;
			if ((event.type>=SDL_EVENT_WINDOW_FIRST && event.type<=SDL_EVENT_WINDOW_LAST) ||
				event.type==SDL_EVENT_MOUSE_BUTTON_DOWN || event.type==SDL_EVENT_KEY_DOWN ||
				event.type==SDL_EVENT_TEXT_INPUT) redraw = true;
		}
		if (save.pending) break;
		// Notify peers before disk I/O so they can load concurrently.
		if (redraw || launch || level!=previous || difficulty!=setting ||
			players!=multiplayer.connected || welcomed!=multiplayer.welcomed)
		{
			multiplayer.Publish(*this);
			DrawMenu();
			redraw = false;
		}
		if (!launch)
		{
			// LAN keeps servicing peers while a host chooses a map.
			if (multiplayer.Online() || !SDL_WaitEvent(nullptr)) SDL_Delay(12);
		}
	}
	if (save.pending)
	{
		const auto& info = save.pending->info;
		multiplayer.seed = info.seed;
		startingTeam = Team(info.startingTeam);
		level = Battlefield(info.level);
		difficulty = Difficulty(info.difficulty);
		loadingTicks = info.tick;
		DrawMenu(0);
	}
	previews = {};
	return true;
}


static int ButtonAt(float x,float y,int count)
{
	if (std::abs(x)>buttonWidth/2 || y<firstRow) return -1;
	const int index = int((y-firstRow)/spacing);
	return index<count && y-firstRow-spacing*float(index)<buttonHeight ? index : -1;
}

void Game::OpenPause()
{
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
		if (click && !multiplayer.Online() && std::abs(x)<buttonWidth/2 && y>=saveRow && y<saveRow+saveHeight)
		{
			if (x<0) Save();
			else Load();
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
	constexpr Color ink{17,30,38}, paper{248,242,211}, lime{143,240,126}, gold{255,197,80};
	const float s = label.scale, mid = Width()/2;
	auto box = [&](float x,float y,float w,float h,Color c) {
		renderer.fill_rect({(mid+x)*s,y*s,w*s,h*s},c);
	};
	auto text = [&](const HudFont& font,float x,float y,std::string_view str,Color c) {
		font.draw(renderer,str,{mid+x-font.Width(str)/2,y},c);
	};
	box(-mid,0,2*mid,640,{9,15,24,175});
	box(-220,105,440,multiplayer.Online() ? 378.f : 456.f,ink);
	box(-220,105,440,4,gold);
	text(hud_font,0,125,multiplayer.Online() ? "LAN   /   MATCH LIVE" : "PAUSED",gold);
	constexpr const char* names[]{"Resume","SFX","Music","Disconnect","Exit"};
	for (int i=0;i<5;++i)
	{
		const float y = firstRow+spacing*float(i);
		box(-buttonWidth/2,y,buttonWidth,buttonHeight,i==pauseRow ? Color{56,82,89} : Color{35,56,65});
		if (i==pauseRow) box(-buttonWidth/2,y,4,buttonHeight,gold);
		if (i!=1 && i!=2)
		{
			text(label,0,y+13,names[i],i==0 ? lime : i==4 ? Color{255,145,100} : paper);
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
	if (!multiplayer.Online())
	{
		for (float sign : {-1.f,1.f})
		{
			box(sign*98-97,saveRow,194,saveHeight,{35,56,65});
			text(label,sign*98,saveRow+9,sign<0 ? "F9   /   Save" : "F10   /   Load",paper);
		}
		const auto& slot = session.save.description;
		text(label,0,saveRow+52,!saveNotice.empty() ? saveNotice : slot.empty() ? "No saved mission" : slot,gold);
	}
}
