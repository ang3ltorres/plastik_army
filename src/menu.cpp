#include "game.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <bit>
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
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
	return std::min(width/940.f,height/640.f);
}

static constexpr float saveRow = 473, saveHeight = 40;

static constexpr float continueRow = 418;

using Page = GameSession::Page;

static std::span<const char* const> Buttons(Page page)
{
	static constexpr const char* main[]{"Singleplayer","Multiplayer","Exit"};
	static constexpr const char* network[]{"Create LAN game","Join LAN game","Back"};
	static constexpr const char* join[]{"Connect","Back"};
	if (page==Page::Network) return network;
	if (page==Page::Join) return join;
	return main;
}

static simplegl::Rect MenuButton(Page page, int index)
{
	if (page==Page::Join) return {-buttonWidth/2,firstRow+spacing*float(index+2),buttonWidth,buttonHeight};
	return {-buttonWidth/2,166+81*float(index),buttonWidth,72};
}

static int MenuChoice(Page page, float x, float y)
{
	for (int i=0;i<int(Buttons(page).size());++i)
	{
		const auto box = MenuButton(page,i);
		if (x>=box.x && x<box.x+box.width && y>=box.y && y<box.y+box.height) return i;
	}
	return -1;
}

void GameSession::Show(Page next)
{
	if (page==Page::Join) SDL_StopTextInput(window);
	if (next!=Page::Briefing) previews = {};
	page = next;
	choice = 0;
	colorPicker = -1;
	error.clear();
	if (page==Page::Join) SDL_StartTextInput(window);
}

void GameSession::ResetLobby(bool rematch)
{
	volume.music = VolumeSettings{}.music;
	const bool network = multiplayer.Online();
	SDL_SetWindowRelativeMouseMode(window,false);
	multiplayer = Multiplayer({});
	launch = false;
	if (network) setup = {};
	slot = 0;
	joinDeadline = 0;
	Show(network ? Page::Network : Page::Briefing);
	if (rematch && !network)
	{
		// Keep the solo settings, and reshuffle any unassigned starts.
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
	if (page==Page::Network && (choice==1 || choice==2))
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
	}
	try
	{
		multiplayer = Multiplayer(options);
		setup = {};
		if (multiplayer.Client()) joinDeadline = SDL_GetTicks()+8000;
		Show(Page::Briefing);
	}
	catch (const std::exception&)
	{
		error = page==Page::Join ? "Connection failed" : "Cannot open port "+std::to_string(port);
	}
	return true;
}

static_assert(std::size(armyPaints)==MatchSetup::paletteSize);
// Reading order of the original nine lamps. Black is the empty socket.
static constexpr unsigned lampsOrder[]{4,5,6,0,7,2,8,1,3};

void GameSession::StartMatch()
{
	if (multiplayer.Client()) return;
	if (!multiplayer.Online()) setup.teams[0] = unsigned(startingTeam);
	if (std::popcount(setup.Active(multiplayer.connected))<2)
	{
		error = "Enable an opponent first";
		return;
	}
	launch = true;
}

static unsigned Cycle(unsigned value, int step, unsigned count)
{
	return (value+(step>0 ? 1 : count-1))%count;
}

static void Assign(std::array<unsigned,4>& list, unsigned side, unsigned value, bool shared = false)
{
	if (!shared)
		for (auto& entry : list)
			if (entry==value) { entry = list[side]; break; }
	list[side] = value;
}

void GameSession::SetupClick(float x, float y, int step)
{
	if (multiplayer.Client()) return;
	error.clear();
	const auto online = multiplayer.Online();
	const auto players = multiplayer.connected;
	if (colorPicker>=0)
	{
		if (x>=-195 && x<195 && y>=200 && y<452)
		{
			const unsigned lamp = unsigned((x+195)/130)+3*unsigned((y-200)/84);
			Assign(setup.colors,unsigned(colorPicker),lampsOrder[lamp]);
		}
		colorPicker = -1;
		return;
	}
	if (x>=-446 && x< -176)
	{
		if (y>=63 && y<316)
			level = Battlefield(Cycle(unsigned(level),x< -311 ? -1 : 1,std::size(battlefields)));
		if (y>=332 && y<477)
		{
			const unsigned row = unsigned((y-332)/49);
			const int direction = x< -311 ? -1 : 1;
			if (row<2)
			{
				const auto& map = battlefields[unsigned(level)];
				auto& amount = row ? setup.energy : setup.plastik;
				const int base = row ? map.energy : map.plastik;
				const int current = amount<0 ? base : amount;
				const int delta = row ? 100 : 250;
				amount = std::clamp(current+direction*delta,0,20000);
			}
			else if (online)
				setup.limit = unsigned(std::clamp(int(setup.limit)+direction,std::max(2,std::popcount(players)),8));
			else training = !training;
		}
		if (y>=480 && y<517) setup.energy = setup.plastik = -1;
	}
	if (x>=-150 && x<448 && y>=90 && y<282)
	{
		const auto side = unsigned((y-90)/48);
		if (x<29) colorPicker = int(side);
		else if (x<194)
		{
			const auto pad = Cycle(setup.starts[side],step,5);
			Assign(setup.starts,side,pad,pad==MatchSetup::random);
		}
		else if (online ? !(players&setup.Slots(side)) : side!=unsigned(startingTeam))
		{
			auto& bot = setup.bots[side];
			if (x>=377 || bot==MatchSetup::closed)
				bot = bot==MatchSetup::closed ? MatchSetup::preset : MatchSetup::closed;
			else bot = Cycle(bot==MatchSetup::preset ? unsigned(difficulty) : bot,step,5);
		}
	}
	if (x>=-150 && x<448 && y>=342 && y<510)
	{
		if (!online)
		{
			if (y<391) startingTeam = Team(unsigned((x+150)/150));
			else if (y>=412 && y<461)
			{
				difficulty = Difficulty(unsigned((x+150)/120));
				for (auto& bot : setup.bots) if (bot!=MatchSetup::closed) bot = MatchSetup::preset;
			}
			return;
		}
		const unsigned seat = unsigned((y-342)/42)+(x>=150 ? 4 : 0);
		if (!(players&(1u<<seat))) return;
		auto& team = setup.teams[seat];
		if (x-(seat>=4 ? 300 : 0)< -7)
		{
			const auto next = Cycle(team,step,4);
			const auto current = setup.Leader(next,players);
			setup.commanders[next] = current<8 ? current : seat;
			team = next;
		}
		else
		{
			// A role click promotes one soldier and demotes the old leader
			// in the same snapshot. A lone player always gets both controls.
			const auto others = (setup.Slots(team)&players)&~(1u<<seat);
			if (others) setup.commanders[team] = setup.Leader(team,players)==seat ?
				unsigned(std::countr_zero(others)) : seat;
		}
	}
	if (x>=112 && x<448 && y>=567 && y<619) StartMatch();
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
		if (code==SDL_SCANCODE_ESCAPE && colorPicker>=0) { colorPicker = -1; return true; }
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
		if (multiplayer.Client() || launch || colorPicker>=0) return true;
		error.clear();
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
			for (auto& bot : setup.bots) if (bot!=MatchSetup::closed) bot = MatchSetup::preset;
		}
		if (code==SDL_SCANCODE_RETURN || code==SDL_SCANCODE_KP_ENTER) StartMatch();
	}
	const bool hover = event.type==SDL_EVENT_MOUSE_MOTION && page!=Page::Briefing;
	const bool click = event.type==SDL_EVENT_MOUSE_BUTTON_DOWN &&
		(event.button.button==SDL_BUTTON_LEFT || (page==Page::Briefing && event.button.button==SDL_BUTTON_RIGHT));
	if (!launch && (hover || click))
	{
		int w,h;
		if (!SDL_GetWindowSize(window,&w,&h) || w<=0 || h<=0) return true;
		const float scale = MenuScale(float(w),float(h));
		const float x = ((hover ? event.motion.x : event.button.x)-float(w)/2)/scale;
		const float y = ((hover ? event.motion.y : event.button.y)-float(h)/2)/scale+320;
		if (hover)
		{
			if (const int row = MenuChoice(page,x,y); row>=0) choice = row;
			return true;
		}
		if (page==Page::Main && !save.description.empty() && std::abs(x)<265 && y>=continueRow && y<continueRow+40)
		{
			LoadCheckpoint();
			return true;
		}
		if (page!=Page::Briefing)
		{
			if (page==Page::Network && y>=410 && y<452 && std::abs(x)<135)
				changePort(x<0 ? -1 : 1);
			const int row = MenuChoice(page,x,y);
			if (row<0) return true;
			choice = row;
			return Choose();
		}
		if (colorPicker<0 && y>=567 && y<619 && x>=-446 && x< -275) return back();
		SetupClick(x,y,event.button.button==SDL_BUTTON_LEFT ? 1 : -1);
	}
	return true;
}

static std::string HostAddress()
{
	ifaddrs* list = nullptr;
	if (getifaddrs(&list)!=0) return "LAN";
	std::string result = "LAN";
	for (auto* it=list;it;it=it->ifa_next)
	{
		if (!it->ifa_addr || it->ifa_addr->sa_family!=AF_INET || (it->ifa_flags&IFF_LOOPBACK) ||
			!(it->ifa_flags&IFF_UP)) continue;
		result = inet_ntoa(reinterpret_cast<sockaddr_in*>(it->ifa_addr)->sin_addr);
		break;
	}
	freeifaddrs(list);
	return result;
}

void GameSession::DrawMenu(std::optional<unsigned> loaded)
{
	constexpr Color ink{26,30,20}, paper{255,247,215}, lime{193,227,104}, gold{255,206,92};
	constexpr Color tile{61,65,47}, active{76,90,46}, muted{201,202,174};
	if (!backdrop) backdrop = renderer.load_texture((assets.menu+"if_background1.tga").c_str(),simplegl::Filter::linear);
	if (!sockets) sockets = renderer.load_texture((assets.menu+"if_interface_shell.tga").c_str());
	if (!lamps) lamps = renderer.load_texture((assets.menu+"if_interfacealpha_shell.tga").c_str(),simplegl::Filter::linear);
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

	// Frame the yard below the original title art. Only menu textures and
	// flat preview cards are needed while the host is choosing a map.
	const float w = float(size.width), h = float(size.height);
	const float scale = std::max(w/510,h/358);
	renderer.draw_region(backdrop,{1,144,510,358},{mid-255*scale,(h-358*scale)/2,510*scale,358*scale});
	renderer.fill_rect({0,0,w,h},{14,19,6,100});
	const float panel = briefing ? 5.f : 66.f;
	const float half = briefing ? 460.f : 312.f;
	const float bottom = briefing ? 631.f : 506.f;
	const auto plate = [&](float x,float y,float width,float height,bool lit=false) {
		skin.Plate(s,{mid/s+x,top/s+y,width,height},lit);
	};
	skin.Panel(s,{mid/s-half,top/s+panel,half*2,bottom-panel});
	if (!briefing)
		for (float x : {-255.f,175.f})
			renderer.draw_region(skin.metal,{1,137,56,17},{mid+x*s,top+94*s,80*s,24*s});
	if (!briefing) text(heading,0,89,"PLASTIK ARMY",gold);
	if (launch && !loaded)
	{
		text(heading,0,235,"Deploying armies",paper);
		text(label,0,291,battlefields[unsigned(level)].title,gold);
		renderer.end();
		return;
	}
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

	if (page==Page::Main)
	{
		const float y = continueRow;
		if (!save.description.empty())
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
			plate(-buttonWidth/2,firstRow,buttonWidth,buttonHeight);
			text(label,0,firstRow+13,address.empty() ? "Type IP here" : address,address.empty() ? muted : gold);
		}
		if (page==Page::Main) text(label,0,126,"Conquest   /   1 - 8 players",muted);
		static constexpr const char* art[]{"if_shell_bootcamp.tga","if_shell_multiplayer.tga","if_shell_quit.tga"};
		const auto names = Buttons(page);
		for (int i=0;i<int(names.size());++i)
		{
			const auto [x,y,bw,bh] = MenuButton(page,i);
			plate(x,y,bw,bh,i==choice);
			if (page!=Page::Join)
			{
				auto& badge = medals[unsigned(i)];
				if (!badge) badge = renderer.load_texture((assets.menu+art[i]).c_str(),simplegl::Filter::linear);
				renderer.draw_region(badge,{24,24,80,80},{mid+(x+12)*s,top+(y+6)*s,60*s,60*s});
				text(heading,21,y+18,names[unsigned(i)],i==choice ? ink : paper);
			}
			else text(label,0,y+13,names[unsigned(i)],i==choice ? ink : paper);
		}
		if (page==Page::Network)
		{
			plate(-135,410,270,42);
			text(label,0,419,"<   UDP port "+std::to_string(port)+"   >",gold);
		}
		if (!error.empty()) text(label,0,469,error,gold);
		else if (page==Page::Main && save.description.empty())
			text(label,0,442,"Select an operation",muted);
		renderer.end();
		return;
	}
	const bool host = !multiplayer.Client();
	const bool lan = multiplayer.Online();
	const auto players = multiplayer.connected;
	const auto& map = battlefields[unsigned(level)];
	const auto paint = [&](unsigned side) -> const UniformColor& { return armyPaints[setup.colors[side]]; };
	const auto lamp = [&](float x, float y, float d, Color color) {
		const simplegl::Rect dst{mid+(x-d/2)*s,top+(y-d/2)*s,d*s,d*s};
		renderer.draw_region(sockets,{1,1,31,31},dst);
		renderer.draw_region(lamps,{39,1,17,17},
			{mid+(x-d*.29f)*s,top+(y-d*.29f)*s,d*.58f*s,d*.58f*s},{.tint=color});
	};
	if (multiplayer.Client() && !multiplayer.welcomed)
	{
		text(heading,0,258,"Connecting to "+address,gold);
		text(label,0,310,"Esc to cancel",paper);
		renderer.end();
		return;
	}
	text(heading,-310,18,lan ? "LAN Conquest" : "Singleplayer",gold);
	text(label,145,24,lan ? host ? "Host   /   "+HostAddress()+"   /   UDP "+std::to_string(port) :
		"Joined   /   "+address+"   /   Seat "+std::to_string(slot+1) : "Conquest   /   Destroy every enemy HQ",paper);
	plate(-447,60,272,257);
	renderer.draw(previews[unsigned(level)],{mid-418*s,top+64*s,215*s,215*s});
	// Preview coordinates only. The mission reads the authoritative pads
	// from the yard at launch, without revealing the shuffled locations.
	static constexpr simplegl::Vec2 markers[][4]{
		{{0,70},{0,-70},{-70,0},{70,0}},
		{{-65,61},{77,-59},{-66,-60},{78,60}},
		{{-87,88},{87,-88},{-88,-87},{88,87}}
	};
	for (unsigned pad=0;pad<4;++pad)
	{
		const auto [dx,dy] = markers[unsigned(level)][pad];
		const auto x = -311+dx, y = 172+dy;
		Color shade{255,247,215};
		for (unsigned side=0;side<4;++side)
			if (setup.starts[side]==pad)
			{
				const bool human = lan ? (setup.Slots(side)&players)!=0 : side==unsigned(startingTeam);
				shade = human || setup.bots[side]!=MatchSetup::closed ? paint(side).label : tile;
			}
		box(x-8,y-8,16,16,ink);
		box(x-6,y-6,12,12,shade);
	}
	text(label,-311,286,host ? "<   "+std::string(map.title)+"   >" : map.title,gold);
	text(label,-62,61,"Color",gold);
	text(label,111,61,"Start",gold);
	text(label,320,61,"Controller",gold);
	constexpr const char* cardinal[]{"South","North","West","East","Random"};
	constexpr const char* corner[]{"SW","NE","NW","SE","Random"};
	for (unsigned side=0;side<4;++side)
	{
		const float y = 90+float(side)*48;
		const auto& color = paint(side);
		const unsigned humans = lan ? unsigned(std::popcount(players&setup.Slots(side))) : unsigned(side==unsigned(startingTeam));
		plate(-150,y,175,43);
		lamp(-127,y+21,37,color.model);
		text(label,-49,y+10,color.name,color.label);
		plate(30,y,159,43);
		text(label,110,y+10,(level==Battlefield::Hill ? cardinal : corner)[setup.starts[side]],paper);
		const unsigned bot = setup.bots[side]==MatchSetup::preset ? unsigned(difficulty) : setup.bots[side];
		const bool closed = bot==MatchSetup::closed;
		plate(194,y,254,43);
		if (humans)
			text(label,321,y+10,lan ? std::to_string(humans)+(humans==1 ? " player" : " players") : "You",lime);
		else
		{
			text(label,285,y+10,closed ? "No army" : std::string("AI   /   ")+difficulties[bot],closed ? muted : paper);
			box(377,y,4,43,ink);
			text(label,414,y+10,closed ? "Off" : "On",closed ? muted : lime);
		}
	}
	auto setting = [&](float y, std::string value) {
		plate(-446,y,270,43);
		if (y<430) skin.Icon(s,{y==332 ? 47.f : 21.f,26,26,26},{mid/s-411,top/s+y+9,24,24});
		text(label,-311,y+10,value,paper);
		if (host)
		{
			text(label,-429,y+9,"-",gold);
			text(label,-192,y+9,"+",gold);
		}
	};
	setting(332,"Plastik   "+std::to_string(setup.plastik<0 ? map.plastik : setup.plastik));
	setting(381,"Energy   "+std::to_string(setup.energy<0 ? map.energy : setup.energy));
	if (lan) setting(430,"Players   "+std::to_string(std::popcount(players))+" / "+std::to_string(setup.limit));
	else
	{
		plate(-446,430,270,43);
		text(label,-311,440,training ? "Field coach   /   On" : "Field coach   /   Off",training ? lime : muted);
	}
	if (host) text(label,-311,488,"Reset resources",gold);
	if (lan)
	{
		text(label,150,303,host ? "Click team or role to reassign" : "Roster   /   Host assigns seats",gold);
		int vacancies = int(setup.limit)-std::popcount(players);
		for (unsigned i=0;i<8;++i)
		{
			const float x = i<4 ? -150.f : 150.f, y = 342+42*float(i%4);
			const bool taken = players&(1u<<i);
			const auto side = setup.teams[i];
			const auto& color = paint(side);
			plate(x,y,294,38);
			if (i==slot) box(x+3,y+5,3,28,lime);
			text(label,x+26,y+8,i==slot ? "You" : std::to_string(i+1),i==slot ? lime : muted);
			if (!taken)
			{
				text(label,x+151,y+8,vacancies-- > 0 ? "Open" : "Closed",muted);
				continue;
			}
			text(label,x+96,y+8,color.name,color.label);
			box(x+143,y+4,2,30,ink);
			const bool alone = std::has_single_bit(players&setup.Slots(side));
			const bool lead = setup.Leader(side,players)==i;
			text(label,x+220,y+8,alone ? "Both" : lead ? "Commander" : "Soldier",lead ? gold : paper);
		}
	}
	else
	{
		text(label,148,304,"Your army",gold);
		for (unsigned i=0;i<4;++i)
		{
			const float x = -150+150*float(i);
			const bool current = i==unsigned(startingTeam);
			box(x,342,146,44,current ? paint(i).label : tile);
			text(label,x+73,352,paint(i).name,current ? ink : paint(i).label);
		}
		for (unsigned i=0;i<5;++i)
		{
			const float x = -150+120*float(i);
			plate(x,412,116,43);
			text(label,x+58,422,difficulties[i],paper);
		}
		text(label,148,472,"Set all active bots",muted);
	}
	text(label,0,528,!error.empty() ? error : !host ? "Waiting for the host to start" : lan ?
		"Everyone can possess   /   Only commanders issue orders" :
		"Click a value to change it   /   Right click to cycle back   /   F10 continue",error.empty() ? muted : gold);
	plate(-446,567,171,51);
	text(label,-360,581,lan ? "Leave" : "Back",paper);
	if (host)
	{
		plate(112,567,336,51,true);
		text(heading,280,575,"Start game",ink);
	}
	if (colorPicker>=0)
	{
		box(-460,9,920,620,{0,0,0,167});
		skin.Panel(s,{mid/s-219,top/s+144,438,349});
		text(heading,0,154,"Choose color",gold);
		for (unsigned i=0;i<9;++i)
		{
			const float x = -130+130*float(i%3), y = 200+84*float(i/3);
			const auto& color = armyPaints[lampsOrder[i]];
			box(x-63,y,126,80,lampsOrder[i]==setup.colors[unsigned(colorPicker)] ? active : tile);
			lamp(x,y+26,46,color.model);
			text(label,x,y+51,color.name,color.label);
		}
		text(label,0,457,"Occupied colors swap   /   Esc back",muted);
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
		const auto before = setup;
		const auto setting = difficulty;
		const auto players = multiplayer.connected;
		const bool welcomed = multiplayer.welcomed;
		multiplayer.Poll(*this);
		if (multiplayer.hostLeft || (joinDeadline && !multiplayer.welcomed && SDL_GetTicks()>=joinDeadline))
		{
			ResetLobby();
			Show(Page::Join);
			error = "Host unavailable, full or already playing";
			redraw = true;
		}
		SDL_Event event;
		while (!launch && renderer.poll_event(event))
		{
			const int previousChoice = choice;
			if (!MenuEvent(event)) return false;
			if (choice!=previousChoice) redraw = true;
			if ((event.type>=SDL_EVENT_WINDOW_FIRST && event.type<=SDL_EVENT_WINDOW_LAST) ||
				event.type==SDL_EVENT_MOUSE_BUTTON_DOWN || event.type==SDL_EVENT_KEY_DOWN ||
				event.type==SDL_EVENT_TEXT_INPUT) redraw = true;
		}
		if (save.pending) break;
		// Notify peers before disk I/O so they can load concurrently.
		if (redraw || launch || setup!=before || level!=previous || difficulty!=setting ||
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
		setup = info.setup;
		startingTeam = Team(info.startingTeam);
		level = Battlefield(info.level);
		difficulty = Difficulty(info.difficulty);
		loadingTicks = info.tick;
		DrawMenu(0);
	}
	previews = {};
	backdrop = {};
	sockets = {};
	lamps = {};
	medals = {};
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
	session.skin.Panel(s,{mid-220,105,440,multiplayer.Online() ? 378.f : 456.f});
	text(hud_font,0,125,multiplayer.Online() ? "LAN   /   MATCH LIVE" : "PAUSED",gold);
	constexpr const char* names[]{"Resume","SFX","Music","Disconnect","Exit"};
	for (int i=0;i<5;++i)
	{
		const float y = firstRow+spacing*float(i);
		session.skin.Plate(s,{mid-buttonWidth/2,y,buttonWidth,buttonHeight});
		if (i==pauseRow) box(-buttonWidth/2+4,y+5,4,buttonHeight-10,gold);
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
			session.skin.Plate(s,{mid+sign*98-97,saveRow,194,saveHeight});
			text(label,sign*98,saveRow+9,sign<0 ? "F9   /   Save" : "F10   /   Load",paper);
		}
		const auto& slot = session.save.description;
		text(label,0,saveRow+52,!saveNotice.empty() ? saveNotice : slot.empty() ? "No saved mission" : slot,gold);
	}
}
