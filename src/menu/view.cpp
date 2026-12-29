#include "layout.hpp"
#include "../lobby_layout.hpp"

#include <bit>
#include <cstdio>

using simplegl::Color;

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
