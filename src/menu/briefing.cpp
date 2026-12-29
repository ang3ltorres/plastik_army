#include "view.hpp"
#include "../lobby_layout.hpp"

#include <bit>
#include <cstdio>

// One consistent snapshot for the map, army rows and player seats. Saved
// armies keep their resources even when a different human takes control.
struct BriefingView : MenuView
{
	const bool host = !session.multiplayer.Client();
	const bool lan = session.multiplayer.Online();
	const SaveInfo* saved = session.Rehosting() ? &session.save.pending->info : nullptr;
	const unsigned players = session.multiplayer.connected;
	const MapInfo& map = battlefields[unsigned(session.level)];
	const LobbyRows rows{map.Teams(),lan};
	const MatchSetup settings = session.LobbySettings();

	const UniformColor& Paint(unsigned side) const { return armyPaints[settings.colors[side]]; }

	void Draw() const;
	void Lamp(float x, float y, float d, Color color) const;
	void Preview() const;
	void Armies() const;
	void Resources() const;
	void Seats() const;
	void Solo() const;
	void Footer() const;
	void Colors() const;
};

void MenuView::Briefing() const
{
	BriefingView{*this}.Draw();
}

void BriefingView::Draw() const
{
	Text(heading,-310,18,saved ? "Resume LAN" : lan ? "LAN Conquest" : "Singleplayer",gold);
	if (!session.error.empty()) Text(label,145,24,session.error,gold);
	else if (!lan) Text(label,145,24,"Conquest    /    Destroy every enemy HQ",muted);
	else if (host) Text(label,145,24,"Host   /   "+platform::Host(session.port),muted);
	else
	{
		const auto endpoint = session.address.empty() ? platform::Endpoint(session.port) : session.address;
		Text(label,145,24,"Joined   /   "+endpoint+"   /   Seat "+std::to_string(session.slot+1),muted);
	}
	Preview();
	Armies();
	Resources();
	if (lan) Seats();
	else Solo();
	Footer();
	if (session.colorPicker>=0) Colors();
}

void BriefingView::Lamp(float x, float y, float d, Color color) const
{
	const simplegl::Rect dst{mid+(x-d/2)*scale,top+(y-d/2)*scale,d*scale,d*scale};
	if (!session.sockets) session.sockets = renderer.load_texture((session.assets.menu+"if_interface_shell.tga").c_str());
	if (!session.lamps) session.lamps = renderer.load_texture((session.assets.menu+"if_interfacealpha_shell.tga").c_str(),simplegl::Filter::linear);
	renderer.draw_region(session.sockets,{1,1,31,31},dst);
	renderer.draw_region(session.lamps,{39,1,17,17},
		{mid+(x-d*.29f)*scale,top+(y-d*.29f)*scale,d*.58f*scale,d*.58f*scale},{.tint=color});
}

void BriefingView::Preview() const
{
	Plate(-447,60,272,257);
	renderer.draw(session.previews[unsigned(session.level)],{mid-418*scale,top+64*scale,215*scale,215*scale});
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
				const bool human = lan ? (settings.Slots(side)&players)!=0 : side==unsigned(session.startingTeam);
				padColor = human || settings.bots[side]!=MatchSetup::closed ? Paint(side).label : tile;
			}
		Box(x-8,y-8,16,16,ink);
		Box(x-6,y-6,12,12,padColor);
	}
	Text(label,-311,286,host && !saved ? "<   "+std::string(map.title)+"   >" : map.title,gold);
}

void BriefingView::Armies() const
{
	Text(label,-62,61,"Color",gold);
	Text(label,111,61,saved ? "Plastik / Energy" : "Start",gold);
	Text(label,320,61,"Controller",gold);
	if (map.Teams()==2)
	{
		Text(label,148,204,"Two opposing armies",gold);
		Text(label,148,236,lan ? "All eight players can share these two teams" : map.hint,paper);
	}
	for (unsigned side=0;side<map.Teams();++side)
	{
		const float y = rows.ArmyY(side);
		const float rowHeight = rows.army-4;
		const float labelY = y+(rowHeight-label.line_height())/2;
		const auto& color = Paint(side);
		const unsigned humans = lan ? unsigned(std::popcount(players&settings.Slots(side))) : unsigned(side==unsigned(session.startingTeam));
		// Keep each army on one uninterrupted row. The accent identifies the
		// local side, with a separate control for disabling an opponent.
		const bool mine = lan ? settings.teams[session.slot]==side : side==unsigned(session.startingTeam);
		Box(-150,y,598,rowHeight,mine ? Color{45,65,54} : Color{30,45,40});
		if (mine) Box(-150,y,4,rowHeight,color.label);
		Lamp(-122,y+rowHeight/2,std::min(rowHeight-6,29.f),color.model);
		Text(label,-49,labelY,color.name,color.label);
		Box(25,y+7,1,rowHeight-14,{68,83,74});
		if (saved)
		{
			if (saved->Alive(side))
				Text(label,110,labelY,std::to_string(saved->plastik[side])+" / "+std::to_string(saved->energy[side]),paper);
			else Text(label,110,labelY,"-",muted);
		}
		else Text(label,110,labelY,settings.starts[side]==MatchSetup::random ? "Random" : map.pads[settings.starts[side]].name,paper);
		const unsigned bot = settings.bots[side]==MatchSetup::preset ? unsigned(session.difficulty) : settings.bots[side];
		const bool closed = bot==MatchSetup::closed;
		Box(191,y+7,1,rowHeight-14,{68,83,74});
		if (humans)
			Text(label,321,labelY,lan ? std::to_string(humans)+(humans==1 ? " player" : " players") : "You",lime);
		else if (saved) Text(label,321,labelY,closed ? "Out" : std::string("AI   ")+difficulties[bot],closed ? muted : paper);
		else
		{
			Text(label,285,labelY,closed ? "No army" : std::string("AI   ")+difficulties[bot],closed ? muted : paper);
			Box(377,y,71,rowHeight,closed ? Color{51,51,45} : Color{42,64,49});
			Text(label,414,labelY,closed ? "Off" : "On",closed ? muted : lime);
		}
	}
}

void BriefingView::Resources() const
{
	auto setting = [&](float y, std::string value) {
		Plate(-446,y,270,43);
		if (y<430) skin.Icon(scale,{y==332 ? 47.f : 21.f,26,26,26},{mid/scale-411,top/scale+y+9,24,24});
		Text(label,-311,y+10,value,paper);
		if (host)
		{
			Text(label,-429,y+9,"-",gold);
			Text(label,-192,y+9,"+",gold);
		}
	};
	if (saved)
	{
		char stamp[64];
		std::snprintf(stamp,sizeof stamp,"Saved at   %u:%02u",saved->tick/3600,saved->tick/60%60);
		Plate(-446,332,270,91);
		Text(label,-311,346,stamp,gold);
		Text(label,-311,381,std::to_string(std::popcount(saved->alive))+" armies still fighting",paper);
	}
	else
	{
		setting(332,"Plastik   "+std::to_string(settings.plastik<0 ? map.plastik : settings.plastik));
		setting(381,"Energy   "+std::to_string(settings.energy<0 ? map.energy : settings.energy));
	}
	if (lan) setting(430,"Players   "+std::to_string(std::popcount(players))+" / "+std::to_string(settings.limit));
	else
	{
		Plate(-446,430,270,43);
		Text(label,-311,440,session.training ? "Field coach   /   On" : "Field coach   /   Off",session.training ? lime : muted);
	}
	if (host && !saved) Text(label,-311,488,"Reset resources",gold);
}

void BriefingView::Seats() const
{
	Text(label,150,rows.heading,host ? "Players    /    Select a team or role to change it" : "Players    /    Host assigns seats",gold);
	int vacancies = int(settings.limit)-std::popcount(players);
	for (unsigned i=0;i<8;++i)
	{
		const float x = i<4 ? -150.f : 150.f, y = rows.SeatY(i);
		const bool taken = players&(1u<<i);
		const auto side = settings.teams[i];
		const auto& color = Paint(side);
		const float seatHeight = rows.player-4;
		Box(x,y,294,seatHeight,taken ? tile : Color{26,40,35});
		if (i==session.slot) Box(x,y,3,seatHeight,lime);
		const float textY = y+(seatHeight-label.line_height())/2;
		Text(label,x+26,textY,i==session.slot ? "You" : std::to_string(i+1),i==session.slot ? lime : muted);
		if (!taken)
		{
			Text(label,x+151,textY,vacancies-- > 0 ? "Open" : "Closed",muted);
			continue;
		}
		Text(label,x+96,textY,color.name,color.label);
		Box(x+143,y+6,1,seatHeight-12,ink);
		const bool alone = std::has_single_bit(players&settings.Slots(side));
		const bool lead = settings.Leader(side,players)==i;
		Text(label,x+220,textY,alone ? "Both" : lead ? "Commander" : "Soldier",lead ? gold : paper);
	}
}

void BriefingView::Solo() const
{
	Text(label,148,rows.heading,"Your army",gold);
	const auto width = 600.f/float(map.Teams());
	for (unsigned i=0;i<map.Teams();++i)
	{
		const float x = -150+width*float(i);
		const bool current = i==unsigned(session.startingTeam);
		Box(x,rows.seats,width-5,46,current ? Paint(i).label : tile);
		Text(label,x+width/2-2,rows.seats+11,Paint(i).name,current ? ink : Paint(i).label);
	}
	const float y = rows.DifficultyY();
	Text(label,148,y-30,"All opponents",gold);
	for (unsigned i=0;i<5;++i)
	{
		const float x = -150+120*float(i);
		bool matches = false;
		for (unsigned j=0;j<map.Teams();++j)
		{
			if (j==unsigned(session.startingTeam) || settings.bots[j]==MatchSetup::closed) continue;
			matches = (settings.bots[j]==MatchSetup::preset ? unsigned(session.difficulty) : settings.bots[j])==i;
			if (!matches) break;
		}
		Plate(x,y,115,45);
		if (matches) Box(x,y+42,115,3,lime);
		Text(label,x+57,y+10,difficulties[i],matches ? lime : paper);
	}
}

void BriefingView::Footer() const
{
	if (!host) Text(label,148,580,"Waiting for the host to start",muted);
	else if (!lan && map.Teams()<=4 && !platform::mobile)
		Text(label,148,496,"Click to cycle    /    Right click to go back",muted);
	Plate(-446,567,171,51);
	Text(label,-360,581,lan ? "Leave" : "Back",paper);
	if (host)
	{
		Plate(-265,567,180,51);
		Text(label,-175,581,saved ? "New game" : platform::mobile ? "Choose map" : "M    Map",paper);
		Plate(-80,567,180,51);
		Text(label,10,581,saved ? "Change save" : platform::mobile ? "Load game" : "L    Load game",paper);
		Plate(112,567,336,51,true);
		Text(heading,280,575,saved ? "Resume game" : "Start game",ink);
	}
}

void BriefingView::Colors() const
{
	constexpr Color active{69,92,66};
	Box(-460,9,920,620,{0,0,0,167});
	skin.Panel(scale,{mid/scale-219,top/scale+144,438,349});
	Text(heading,0,154,"Choose color",gold);
	for (unsigned i=0;i<9;++i)
	{
		const float x = -130+130*float(i%3), y = 200+84*float(i/3);
		const auto& color = armyPaints[lampsOrder[i]];
		Box(x-63,y,126,80,lampsOrder[i]==settings.colors[unsigned(session.colorPicker)] ? active : tile);
		Lamp(x,y+26,46,color.model);
		Text(label,x,y+51,color.name,color.label);
	}
	Text(label,0,457,"Choosing an occupied color swaps the two",muted);
}
