#include "game.hpp"
#include "lobby_layout.hpp"
#include "platform.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <bit>
#include <span>
#include <cmath>
#include <cstdio>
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

using Page = GameSession::Page;
using Files = SaveBrowser::Mode;

static std::span<const char* const> Buttons(Page page)
{
	static constexpr const char* main[]{"Singleplayer","Multiplayer","Load game","Exit"};
	static constexpr const char* network[]{"Create LAN game","Join LAN game","Host saved game","Back"};
	static constexpr const char* join[]{"Connect","Back"};
	if (page==Page::Network) return network;
	if (page==Page::Join) return join;
	return main;
}

static constexpr std::string_view addressKeys = "123456789.0<";
static simplegl::Rect AddressKey(unsigned i)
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

void GameSession::Show(Page next)
{
	browser.Close();
	if (page==Page::Join) SDL_StopTextInput(window);
	if (next!=Page::Briefing) previews = {};
	mapPicker = -1;
	page = next;
	redraw = true;
	// The debug profile never supplies or overwrites a network save.
	if (next==Page::Network) platform::RequestLanAccess();
	if (next==Page::Network && save.debug) save = SaveSlot(false);
	if (next==Page::Main && debugProfile!=save.debug) save = SaveSlot(debugProfile);
	choice = 0;
	colorPicker = -1;
	error.clear();
	if (page==Page::Join && !platform::mobile) SDL_StartTextInput(window);
}

void GameSession::ResetLobby(bool rematch)
{
	volume.music = VolumeSettings{}.music;
	const bool network = multiplayer.Online();
	SDL_SetWindowRelativeMouseMode(window,false);
	multiplayer = Multiplayer({});
	launch = false;
	if (network)
	{
		setup = {};
		save.pending.reset();
		fresh.reset();
		if (unsigned(startingTeam)>=battlefields[unsigned(level)].Teams()) startingTeam = Team::Green;
	}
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
	if (page==Page::Network && choice!=3 && !platform::LanAllowed())
	{
		error = "Allow local network access to play on LAN";
		return true;
	}
	if (choice==2 && (page==Page::Main || page==Page::Network))
	{
		error.clear();
		browser.Open(save,page==Page::Main ? Files::Load : Files::Host);
		return true;
	}
	if (page==Page::Main)
	{
		if (choice==3) return false;
		Show(choice==0 ? Page::Briefing : Page::Network);
		return true;
	}
	const bool join = page==Page::Network && choice==1;
	if ((page==Page::Network && choice==3) || (page==Page::Join && choice==1))
	{
		Show(page==Page::Network ? Page::Main : Page::Network);
		return true;
	}
	if (join && platform::needsAddress)
	{
		Show(Page::Join);
		return true;
	}

	MultiplayerOptions options;
	options.port = std::uint16_t(port);
	if (join || page==Page::Join)
	{
		if (!platform::ValidAddress(address))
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
		error = options.mode==Multiplayer::Mode::Join ? "Connection failed" : "Cannot open "+platform::Endpoint(port);
	}
	return true;
}

static_assert(std::size(armyPaints)==MatchSetup::paletteSize);
// Reading order of the original nine lamps. Black is the empty socket.
static constexpr unsigned lampsOrder[]{4,5,6,0,7,2,8,1,3};

void GameSession::SelectMap(Battlefield field)
{
	if (Rehosting()) return;
	level = field;
	if (unsigned(startingTeam)>=battlefields[unsigned(level)].Teams()) startingTeam = Team::Green;
	mapPicker = -1;
	error.clear();
}

static simplegl::Rect MapCard(unsigned i)
{
	return {-446+224.f*float(i%4),58+166.f*float(i/4),218,159};
}

void GameSession::StartMatch()
{
	if (multiplayer.Client()) return;
	if (!multiplayer.Online()) setup.teams[0] = unsigned(startingTeam);
	if (Rehosting() && !save.pending->info.Allows(LobbySettings(),multiplayer.connected))
	{
		error = "Invalid saved army assignment";
		return;
	}
	if (std::popcount(LobbySettings().Active(multiplayer.connected))<2)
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

// Keep every army visible, including the eight sockets on Doubles.
static void Assign(PerArmy<unsigned>& list, unsigned side, unsigned value, bool shared = false)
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
	const auto& field = battlefields[unsigned(level)];
	const LobbyRows rows(field.Teams(),online);
	const auto settings = LobbySettings();
	if (mapPicker>=0)
	{
		if (step<0 || y>=559) mapPicker = -1;
		else for (unsigned i=0;i<std::size(battlefields);++i)
		{
			const auto card = MapCard(i);
			if (x>=card.x && x<card.x+card.width && y>=card.y && y<card.y+card.height)
				SelectMap(Battlefield(i));
		}
		return;
	}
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
	if (x>=-446 && x< -176 && y>=63 && y<517)
	{
		if (Rehosting() && (y<430 || y>=477)) return;
		if (y<316)
			SelectMap(Battlefield(Cycle(unsigned(level),x< -311 ? -1 : 1,std::size(battlefields))));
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
	if (x>=-150 && x<448 && y>=rows.top && y<rows.ArmyY(field.Teams()))
	{
		const auto side = unsigned((y-rows.top)/rows.army);
		if (side>=field.Teams() || (Rehosting() && !save.pending->info.Alive(side))) return;
		if (x<29) colorPicker = int(side);
		else if (x<194)
		{
			if (Rehosting()) return;
			const unsigned current = settings.starts[side]==MatchSetup::random ? field.padCount : settings.starts[side];
			const auto next = Cycle(current,step,field.padCount+1);
			const auto pad = next==field.padCount ? MatchSetup::random : next;
			setup.starts = settings.starts;
			Assign(setup.starts,side,pad,pad==MatchSetup::random);
		}
		else if (online ? !(players&settings.Slots(side)) : side!=unsigned(startingTeam))
		{
			auto& bot = setup.bots[side];
			if (!Rehosting() && (x>=377 || bot==MatchSetup::closed))
				bot = bot==MatchSetup::closed ? MatchSetup::preset : MatchSetup::closed;
			else bot = Cycle(bot==MatchSetup::preset ? unsigned(difficulty) : bot,step,5);
		}
	}
	if (x>=-150 && x<448 && y>=rows.seats && y<(online ? rows.seats+4*rows.player : rows.DifficultyY()+45))
	{
		if (!online)
		{
			if (y<rows.seats+46) startingTeam = Team(unsigned((x+150)*float(field.Teams())/600));
			else if (y>=rows.DifficultyY() && y<rows.DifficultyY()+45)
			{
				difficulty = Difficulty(unsigned((x+150)/120));
				for (auto& bot : setup.bots) if (bot!=MatchSetup::closed) bot = MatchSetup::preset;
			}
			return;
		}
		const unsigned seat = unsigned((y-rows.seats)/rows.player)+(x>=150 ? 4 : 0);
		if (!(players&(1u<<seat))) return;
		const auto team = settings.teams[seat];
		if (x-(seat>=4 ? 300 : 0)< -7)
		{
			auto next = Cycle(team,step,field.Teams());
			while (Rehosting() && !save.pending->info.Alive(next)) next = Cycle(next,step,field.Teams());
			const auto current = settings.Leader(next,players);
			setup.commanders[next] = current<8 ? current : seat;
			setup.teams[seat] = next;
		}
		else
		{
			// A role click promotes one soldier and demotes the old leader
			// in the same snapshot. A lone player always gets both controls.
			const auto others = (settings.Slots(team)&players)&~(1u<<seat);
			if (others) setup.commanders[team] = settings.Leader(team,players)==seat ?
				unsigned(std::countr_zero(others)) : seat;
		}
	}
	if (y>=567 && y<619)
	{
		if (x>=-265 && x< -85)
		{
			if (Rehosting()) FreshMatch();
			else mapPicker = int(level);
		}
		if (x>=-80 && x<100) browser.Open(save,online ? Files::Host : Files::Load);
		if (x>=112 && x<448) StartMatch();
	}
}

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

void GameSession::DrawMenu(std::optional<unsigned> loaded)
{
	constexpr auto ink = HudSkin::ink, paper = HudSkin::paper, gold = HudSkin::gold;
	constexpr auto tile = HudSkin::tile, muted = HudSkin::muted, lime = HudSkin::lime;
	constexpr Color active{69,92,66};
	if (!backdrop) backdrop = renderer.load_texture((assets.menu+"if_background1.tga").c_str(),simplegl::Filter::linear);
	const bool briefing = page==Page::Briefing && !loaded;
	if (briefing)
		for (unsigned i=0;i<previews.size();++i)
			if (!previews[i] && (mapPicker>=0 || i==unsigned(level)))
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
	const bool front = !briefing && !loaded && !launch && !multiplayer.receiving && page!=Page::Join;
	if (front)
	{
		// Fade only the navigation side. A tiny linear texture covers any aspect ratio.
		if (!shade)
		{
			std::array<Color,128> gradient;
			for (unsigned i=0;i<gradient.size();++i)
			{
				const float t = std::clamp((float(i)-23)/78,0.f,1.f);
				gradient[i] = {7,19,16,std::uint8_t(250-214*t*t*(3-2*t))};
			}
			shade = renderer.create_texture({128,1},gradient,simplegl::Filter::linear);
		}
		renderer.draw(shade,{0,0,w,h});
	}
	else renderer.fill_rect({0,0,w,h},{8,19,14,172});
	const auto plate = [&](float x,float y,float width,float height,bool lit=false) {
		skin.Plate(s,{mid/s+x,top/s+y,width,height},lit);
	};
	if (browser.Visible())
	{
		browser.Draw(*this);
		renderer.end();
		return;
	}
	if (launch || multiplayer.receiving || loaded)
	{
		const float progress = loaded && loadingTicks ? float(*loaded)/float(loadingTicks) : 0;
		const auto title = multiplayer.receiving ? "Receiving mission" :
			(loaded || Rehosting()) ? "Restoring mission" : "Deploying armies";
		skin.Panel(s,{mid/s-264,top/s+220,528,200});
		text(heading,0,251,title,paper);
		text(label,0,294,battlefields[unsigned(level)].title,gold);
		box(-211,340,422,4,tile);
		if (loaded)
		{
			if (progress>0) box(-211,340,422*progress,4,lime);
			text(label,0,362,std::to_string(int(progress*100))+"%",paper);
			if (!platform::mobile) text(label,155,362,"Esc to cancel",muted);
		}
		else box(-211,340,62,4,gold);
		renderer.end();
		return;
	}
	if (page!=Page::Briefing)
	{
		const FrontPage nav(w/s);
		const float left = nav.left;
		const auto names = Buttons(page);
		const auto align = [&](const HudFont& font,float dx,float y,std::string_view name,Color tone) {
			font.draw(renderer,name,{mid/s+left+dx,top/s+y},tone);
		};
		if (page==Page::Join)
		{
			const float offset = platform::mobile ? 0.f : 81.f;
			skin.Panel(s,{mid/s-226,top/s+84+offset,452,platform::mobile ? 474.f : 302.f});
			text(heading,0,106+offset,"Join LAN game",paper);
			text(label,0,146+offset,"Host IPv4 address",muted);
			plate(-195,178+offset,390,48);
			text(heading,0,182+offset,address.empty() ? "0.0.0.0" : address,address.empty() ? muted : gold);
			if (platform::mobile)
				for (unsigned i=0;i<addressKeys.size();++i)
				{
					const auto [x,y,bw,bh] = AddressKey(i);
					plate(x,y,bw,bh);
					text(label,x+bw/2,y+10,addressKeys[i]=='<' ? "Delete" : addressKeys.substr(i,1),paper);
				}
		}
		else
		{
			wordmark.Resize(renderer,s);
			align(wordmark,0,39,"PLASTIK",paper);
			align(wordmark,0,108,"ARMY",gold);
			// Three slanted bars pick up the vehicle markings in the yard.
			const float edge = mid+(left+wordmark.Width("ARMY")+19)*s;
			for (int i=0;i<3;++i)
			{
				const float x = edge+float(i)*23*s;
				const simplegl::Vec2 a{x,top+180*s}, b{x+14*s,top+180*s};
				const simplegl::Vec2 c{x+19*s,top+135*s}, d{x+33*s,top+135*s};
				renderer.fill_triangle(a,b,c,gold);
				renderer.fill_triangle(b,d,c,gold);
			}
			align(label,2,206,page==Page::Network ? "MULTIPLAYER" : "CONQUEST     /     1 - 8 PLAYERS",muted);
		}
		for (int i=0;i<int(names.size());++i)
		{
			const auto [x,y,bw,bh] = nav.Button(page,i);
			const bool chosen = i==choice;
			const auto tone = chosen ? ink : paper;
			if (page==Page::Join)
			{
				plate(x,y,bw,bh,chosen);
				text(label,x+bw/2,y+14,names[unsigned(i)],tone);
			}
			else
			{
				box(x,y,bw,bh,chosen ? gold : Color{29,46,40,235});
				align(heading,22,y+9,names[unsigned(i)],tone);
				if (chosen) text(heading,x+bw-27,y+9,">",tone);
			}
		}
		const auto [x,y,bw,bh] = nav.Extra();
		if (page==Page::Network)
		{
			box(x,y,bw,bh,HudSkin::ink);
			text(label,x+24,y+13,"-",gold);
			text(label,x+bw/2,y+13,platform::Endpoint(port),paper);
			text(label,x+bw-24,y+13,"+",gold);
		}
		else if (page==Page::Main && !save.description.empty())
		{
			box(x,y,bw,bh,HudSkin::ink);
			align(label,20,y+13,platform::mobile ? "Continue" : "Continue    F10",gold);
			if (label.Width(save.description)<bw-146)
				align(label,bw-18-label.Width(save.description),y+13,save.description,paper);
		}
		if (!error.empty())
		{
			const float yError = page==Page::Join ? (platform::mobile ? 519.f : 422.f) : 591.f;
			if (page==Page::Join) text(label,0,yError,error,gold);
			else
			{
				box(left,yError,std::max(bw,label.Width(error)+28),36,ink);
				align(label,14,yError+5,error,gold);
			}
		}
		renderer.end();
		return;
	}
	skin.Panel(s,{mid/s-460,top/s+5,920,626});
	const bool host = !multiplayer.Client();
	const bool lan = multiplayer.Online();
	const auto* saved = Rehosting() ? &save.pending->info : nullptr;
	const auto players = multiplayer.connected;
	const auto& map = battlefields[unsigned(level)];
	const LobbyRows rows(map.Teams(),lan);
	const auto settings = LobbySettings();
	const auto paint = [&](unsigned side) -> const UniformColor& { return armyPaints[settings.colors[side]]; };
	const auto lamp = [&](float x, float y, float d, Color color) {
		const simplegl::Rect dst{mid+(x-d/2)*s,top+(y-d/2)*s,d*s,d*s};
		if (!sockets) sockets = renderer.load_texture((assets.menu+"if_interface_shell.tga").c_str());
		if (!lamps) lamps = renderer.load_texture((assets.menu+"if_interfacealpha_shell.tga").c_str(),simplegl::Filter::linear);
		renderer.draw_region(sockets,{1,1,31,31},dst);
		renderer.draw_region(lamps,{39,1,17,17},
			{mid+(x-d*.29f)*s,top+(y-d*.29f)*s,d*.58f*s,d*.58f*s},{.tint=color});
	};
	if (multiplayer.Client() && !multiplayer.welcomed)
	{
		text(heading,0,258,"Connecting to "+address,gold);
		text(label,0,310,platform::mobile ? "Use Back to cancel" : "Esc to cancel",paper);
		renderer.end();
		return;
	}
	if (mapPicker>=0)
	{
		text(heading,0,14,"Select battlefield",gold);
		for (unsigned i=0;i<std::size(battlefields);++i)
		{
			const auto card = MapCard(i);
			const auto& f = battlefields[i];
			const bool focus = int(i)==mapPicker;
			plate(card.x,card.y,card.width,card.height,focus);
			const float x = card.x+card.width/2;
			renderer.draw(previews[i],{mid+(x-52)*s,top+(card.y+6)*s,104*s,104*s});
			text(label,x,card.y+110,f.title,focus ? ink : gold);
			text(label,x,card.y+132,std::to_string(f.Teams())+" armies",focus ? ink : paper);
		}
		plate(-446,567,171,51);
		text(label,-360,580,"Back",paper);
		text(label,88,580,platform::mobile ? "Tap a battlefield to select it" : battlefields[mapPicker].hint,muted);
		renderer.end();
		return;
	}
	text(heading,-310,18,saved ? "Resume LAN" : lan ? "LAN Conquest" : "Singleplayer",gold);
	if (!error.empty()) text(label,145,24,error,gold);
	else text(label,145,24,lan ? host ? "Host   /   "+platform::Host(port) :
		"Joined   /   "+(address.empty() ? platform::Endpoint(port) : address)+"   /   Seat "+std::to_string(slot+1) : "Conquest    /    Destroy every enemy HQ",muted);
	plate(-447,60,272,257);
	renderer.draw(previews[unsigned(level)],{mid-418*s,top+64*s,215*s,215*s});
	// All pads are shown. Random assignments stay hidden until deployment.
	const float units = 107.5f/float(map.extent);
	for (unsigned pad=0;pad<map.padCount;++pad)
	{
		const float x = -311+float(map.pads[pad].x)*units;
		const float y = 172+float(map.pads[pad].z)*units;
		Color padColor{255,247,215};
		for (unsigned side=0;side<map.Teams();++side)
			if (settings.starts[side]==pad)
			{
				const bool human = lan ? (settings.Slots(side)&players)!=0 : side==unsigned(startingTeam);
				padColor = human || settings.bots[side]!=MatchSetup::closed ? paint(side).label : tile;
			}
		box(x-8,y-8,16,16,ink);
		box(x-6,y-6,12,12,padColor);
	}
	text(label,-311,286,host && !saved ? "<   "+std::string(map.title)+"   >" : map.title,gold);
	text(label,-62,61,"Color",gold);
	text(label,111,61,saved ? "Plastik / Energy" : "Start",gold);
	text(label,320,61,"Controller",gold);
	if (map.Teams()==2)
	{
		text(label,148,204,"Two opposing armies",gold);
		text(label,148,236,lan ? "All eight players can share these two teams" : map.hint,paper);
	}
	for (unsigned side=0;side<map.Teams();++side)
	{
		const float y = rows.ArmyY(side);
		const float rowHeight = rows.army-4;
		const float labelY = y+(rowHeight-label.line_height())/2;
		const auto& color = paint(side);
		const unsigned humans = lan ? unsigned(std::popcount(players&settings.Slots(side))) : unsigned(side==unsigned(startingTeam));
		// Keep each army on one uninterrupted row. The accent identifies the
		// local side, with a separate control for disabling an opponent.
		const bool mine = lan ? settings.teams[slot]==side : side==unsigned(startingTeam);
		box(-150,y,598,rowHeight,mine ? Color{45,65,54} : Color{30,45,40});
		if (mine) box(-150,y,4,rowHeight,color.label);
		lamp(-122,y+rowHeight/2,std::min(rowHeight-6,29.f),color.model);
		text(label,-49,labelY,color.name,color.label);
		box(25,y+7,1,rowHeight-14,{68,83,74});
		if (saved)
		{
			if (saved->Alive(side))
				text(label,110,labelY,std::to_string(saved->plastik[side])+" / "+std::to_string(saved->energy[side]),paper);
			else text(label,110,labelY,"-",muted);
		}
		else text(label,110,labelY,settings.starts[side]==MatchSetup::random ? "Random" : map.pads[settings.starts[side]].name,paper);
		const unsigned bot = settings.bots[side]==MatchSetup::preset ? unsigned(difficulty) : settings.bots[side];
		const bool closed = bot==MatchSetup::closed;
		box(191,y+7,1,rowHeight-14,{68,83,74});
		if (humans)
			text(label,321,labelY,lan ? std::to_string(humans)+(humans==1 ? " player" : " players") : "You",lime);
		else if (saved) text(label,321,labelY,closed ? "Out" : std::string("AI   ")+difficulties[bot],closed ? muted : paper);
		else
		{
			text(label,285,labelY,closed ? "No army" : std::string("AI   ")+difficulties[bot],closed ? muted : paper);
			box(377,y,71,rowHeight,closed ? Color{51,51,45} : Color{42,64,49});
			text(label,414,labelY,closed ? "Off" : "On",closed ? muted : lime);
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
	if (saved)
	{
		char stamp[64];
		std::snprintf(stamp,sizeof stamp,"Saved at   %u:%02u",saved->tick/3600,saved->tick/60%60);
		plate(-446,332,270,91);
		text(label,-311,346,stamp,gold);
		text(label,-311,381,std::to_string(std::popcount(saved->alive))+" armies still fighting",paper);
	}
	else
	{
		setting(332,"Plastik   "+std::to_string(settings.plastik<0 ? map.plastik : settings.plastik));
		setting(381,"Energy   "+std::to_string(settings.energy<0 ? map.energy : settings.energy));
	}
	if (lan) setting(430,"Players   "+std::to_string(std::popcount(players))+" / "+std::to_string(settings.limit));
	else
	{
		plate(-446,430,270,43);
		text(label,-311,440,training ? "Field coach   /   On" : "Field coach   /   Off",training ? lime : muted);
	}
	if (host && !saved) text(label,-311,488,"Reset resources",gold);
	if (lan)
	{
		text(label,150,rows.heading,host ? "Players    /    Select a team or role to change it" : "Players    /    Host assigns seats",gold);
		int vacancies = int(settings.limit)-std::popcount(players);
		for (unsigned i=0;i<8;++i)
		{
			const float x = i<4 ? -150.f : 150.f, y = rows.SeatY(i);
			const bool taken = players&(1u<<i);
			const auto side = settings.teams[i];
			const auto& color = paint(side);
			const float seatHeight = rows.player-4;
			box(x,y,294,seatHeight,taken ? tile : Color{26,40,35});
			if (i==slot) box(x,y,3,seatHeight,lime);
			const float textY = y+(seatHeight-label.line_height())/2;
			text(label,x+26,textY,i==slot ? "You" : std::to_string(i+1),i==slot ? lime : muted);
			if (!taken)
			{
				text(label,x+151,textY,vacancies-- > 0 ? "Open" : "Closed",muted);
				continue;
			}
			text(label,x+96,textY,color.name,color.label);
			box(x+143,y+6,1,seatHeight-12,ink);
			const bool alone = std::has_single_bit(players&settings.Slots(side));
			const bool lead = settings.Leader(side,players)==i;
			text(label,x+220,textY,alone ? "Both" : lead ? "Commander" : "Soldier",lead ? gold : paper);
		}
	}
	else
	{
		text(label,148,rows.heading,"Your army",gold);
		const auto width = 600.f/float(map.Teams());
		for (unsigned i=0;i<map.Teams();++i)
		{
			const float x = -150+width*float(i);
			const bool current = i==unsigned(startingTeam);
			box(x,rows.seats,width-5,46,current ? paint(i).label : tile);
			text(label,x+width/2-2,rows.seats+11,paint(i).name,current ? ink : paint(i).label);
		}
		const float y = rows.DifficultyY();
		text(label,148,y-30,"All opponents",gold);
		for (unsigned i=0;i<5;++i)
		{
			const float x = -150+120*float(i);
			bool matches = false;
			for (unsigned j=0;j<map.Teams();++j)
			{
				if (j==unsigned(startingTeam) || settings.bots[j]==MatchSetup::closed) continue;
				matches = (settings.bots[j]==MatchSetup::preset ? unsigned(difficulty) : settings.bots[j])==i;
				if (!matches) break;
			}
			plate(x,y,115,45);
			if (matches) box(x,y+42,115,3,lime);
			text(label,x+57,y+10,difficulties[i],matches ? lime : paper);
		}
	}
	if (!host) text(label,148,580,"Waiting for the host to start",muted);
	else if (!lan && map.Teams()<=4 && !platform::mobile)
		text(label,148,496,"Click to cycle    /    Right click to go back",muted);
	plate(-446,567,171,51);
	text(label,-360,581,lan ? "Leave" : "Back",paper);
	if (host)
	{
		plate(-265,567,180,51);
		text(label,-175,581,saved ? "New game" : platform::mobile ? "Choose map" : "M    Map",paper);
		plate(-80,567,180,51);
		text(label,10,581,saved ? "Change save" : platform::mobile ? "Load game" : "L    Load game",paper);
		plate(112,567,336,51,true);
		text(heading,280,575,saved ? "Resume game" : "Start game",ink);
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
			box(x-63,y,126,80,lampsOrder[i]==settings.colors[unsigned(colorPicker)] ? active : tile);
			lamp(x,y+26,46,color.model);
			text(label,x,y+51,color.name,color.label);
		}
		text(label,0,457,"Choosing an occupied color swaps the two",muted);
	}
	renderer.end();
}


bool GameSession::MenuFrame()
{
	if (save.pending && !multiplayer.Online()) launch = true;
	if (!launch)
	{
		const auto previous = level;
		const auto before = setup;
		const auto setting = difficulty;
		const auto players = multiplayer.connected;
		const bool welcomed = multiplayer.welcomed;
		const auto file = Rehosting() ? save.pending->info.check : 0u;
		const auto transfer = multiplayer.receiving;
		try { multiplayer.Poll(*this); }
		catch (const std::exception& e)
		{
			ResetLobby();
			error = e.what();
			redraw = true;
		}
		if ((Rehosting() ? save.pending->info.check : 0u)!=file || transfer!=multiplayer.receiving) redraw = true;
		if (multiplayer.hostLeft || (joinDeadline && (!multiplayer.welcomed || multiplayer.receiving) && SDL_GetTicks()>=joinDeadline))
		{
			ResetLobby();
			Show(platform::needsAddress ? Page::Join : Page::Network);
			error = "Host unavailable, full or already playing";
			redraw = true;
		}
		SDL_Event event;
		while (!launch && PollEvent(event))
		{
			const int previousChoice = choice;
			if (!MenuEvent(event)) return false;
			if (choice!=previousChoice) redraw = true;
			if ((event.type>=SDL_EVENT_WINDOW_FIRST && event.type<=SDL_EVENT_WINDOW_LAST) ||
				event.type==SDL_EVENT_MOUSE_BUTTON_DOWN || event.type==SDL_EVENT_KEY_DOWN ||
				event.type==SDL_EVENT_TEXT_INPUT) redraw = true;
		}
		if (save.pending && !multiplayer.Online()) launch = true;
		// Notify peers before disk I/O so they can load concurrently.
		else if (redraw || launch || setup!=before || level!=previous || difficulty!=setting ||
			players!=multiplayer.connected || welcomed!=multiplayer.welcomed)
		{
			multiplayer.Publish(*this);
			DrawMenu();
			redraw = false;
		}
		if (!launch) return true;
	}
	if (save.pending && !multiplayer.Online())
	{
		const auto& info = save.pending->info;
		multiplayer.seed = info.seed;
		setup = info.setup;
		startingTeam = Team(info.lan && !info.Alive(info.startingTeam) ?
			unsigned(std::countr_zero(info.alive)) : info.startingTeam);
		level = Battlefield(info.level);
		difficulty = Difficulty(info.difficulty);
		loadingTicks = info.tick;
		DrawMenu(0);
	}
	previews = {};
	backdrop = {};
	sockets = {};
	lamps = {};
	wordmark.face.reset();
	shade = {};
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
