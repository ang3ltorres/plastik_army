#include "command.hpp"

void CommandHud::DrawMelt()
{
	char buf[128];
	if (const auto refund = game.SelectedMelt(); refund && !touch.squads)
	{
		const auto [x,y,w,h] = game.MeltButton();
		const bool over = mouse.x>=x && mouse.x<=x+w && mouse.y>=y && mouse.y<=y+h;
		skin.Plate(scale,{x,y,w,h});
		if (over) Rect(x+6,y+2,w-12,2,gold);
		if (refund->energy) std::snprintf(buf,sizeof buf,"Melt   +%d P   +%d E",refund->plastik,refund->energy);
		else std::snprintf(buf,sizeof buf,"Melt   +%d PLASTIK",refund->plastik);
		Text(x+w*.5f,y+4,buf,gold);
		const auto hint = platform::mobile ? "Double tap" : "Double click    /    Shift Del";
		small.draw(renderer,hint,{x+(w-small.Width(hint))*.5f,y+28},paper);
	}
}

void CommandHud::DrawTray()
{
	if (game.FieldBottom()==640) return;
	char buf[128];
	skin.Panel(scale,{0,536,debug.open ? width : tray,104});
	if (debug.open)
	{
		const auto* name = debug.Name(debug.index);
		std::snprintf(buf,sizeof buf,"%s   /   %s   /   %d PLASTIK   %d energy",teamNames[debug.side],name,
			mission.armies[debug.side].plastik,mission.armies[debug.side].energy);
		Title(mid,545,buf,hudTeams[debug.side]);
		if (platform::mobile) return; // Touch actions fill the second row.
		if (reason) Text(mid,579,reason,amber);
		else if (debug.Building())
			Text(mid,579,debug.Card().type==Structure::Wall ? "Drag in any direction   /   Start on a wall to extend" :
				debug.Card().type==Structure::WirePost ? "Drag a fence   /   Links to friendly posts and guard towers" :
				debug.Card().type==Structure::Door ? "Fit a door on three straight friendly walls" :
				"Left click to place   /   R rotate   /   Shift R reverse",gold);
		else Text(mid,579,"Left click on clear ground to spawn",gold);
		Text(mid,606,game.wallStart ? "Release to place   /   Right click to cancel" :
			"F1 - F4 teams   /   F5 all AI   /   F6 close",paper);
	}
	else if (localRole==Role::Soldier)
	{
		const bool target = selected || game.selectedBuilding;
		Text(tray/2,546,mission.Local().redeployFrom ? "Waiting for reinforcements" :
			"Select a friendly unit or defense",paper);
		skin.Plate(scale,{8,576,tray-16,56});
		Title(tray/2,584,target ? "Possess" : "Double click a unit",target ? lime : gold);
	}
	else if (!game.factories.empty()) DrawProduction(ProductionMenu(game.factories));
	else if (const int id = game.SelectedOperator(); id>=0)
		DrawSupport(id);
	else
	{
		DrawHint();
		if (tools) DrawConstruction();
		else DrawTactics();
	}
}

void CommandHud::DrawSupport(int id)
{
	char buf[128];
	const auto* call = army.PendingCall(id);
	const bool ready = call && call->ready<=mission.ticks;
	Tip(platform::mobile ? (game.targetingCall>=0 ? "Tap visible ground" : ready ? "Tap the ready card to aim" :
		call ? "Hold the card for a refund" : "Request support") :
		game.targetingCall>=0 ? "Left click visible ground   /   Right click to stop aiming" :
		ready ? "Click the ready card to aim   /   Right click to refund" :
		call ? "Preparing support   /   Right click card to refund" :
		"Radio operator   /   Choose support   /   Z next operator",ready ? lime : gold);
	for (int i=0;i<4;++i)
	{
		const auto [x,y,w,h] = ActionBox(4,i,width);
		const bool current = call && i==int(call->power);
		const bool hover = PickAction(4,mouse,width)==i;
		skin.Plate(scale,{x+1,y+1,w-2,h-3});
		if (hover || (current && ready)) Rect(x+8,y+2,w-16,3,hover ? gold : lime);
		if (i==3)
		{
			Text(x+w/2,y+11,platform::mobile ? "Possess" : "Tab    Possess");
			Text(x+w/2,y+39,"Aim on foot",lime);
			continue;
		}
		const auto& spec = radioPowers[i];
		const bool blocked = call || army.plastik<spec.plastik || army.energy<spec.energy || (!i && army.FreeSlots()<5);
		const Color color = current ? lime : blocked ? Color{170,176,177} : paper;
		constexpr int support[]{11,7,10};
		const float inset = w>180 ? 48.f : 0.f;
		if (inset!=0) skin.Portrait(scale,support[i],{x+6,y+11,46,46},hover,blocked && !current);
		Fitted(x+(w+inset)/2,y+11,w-inset-8,spec.name,color);
		if (current && ready) std::snprintf(buf,sizeof buf,"Ready   /   Aim");
		else if (current) std::snprintf(buf,sizeof buf,"Ready in %ds",(call->ready-mission.ticks+59)/60);
		else std::snprintf(buf,sizeof buf,"%dP  %dE  %ds",spec.plastik,spec.energy,spec.seconds);
		Fitted(x+(w+inset)/2,y+39,w-inset-8,buf,current ? lime : blocked ? color : gold);
	}
}

void CommandHud::DrawTactics()
{
	using Tactic = Game::Tactic;
	const auto cards = game.Tactics();
	const int count = int(cards.size());
	const int highlighted = platform::mobile ? -1 : PickAction(count,mouse,width);
	const auto saved = mission.savedGroups[mission.Side()];
	constexpr int badges[]{2,1,13,6,10,3,8};
	struct CardLayout { simplegl::Rect box; bool lit; float pad; };
	std::array<CardLayout,std::size(badges)> layout;
	for (unsigned i=0;i<cards.size();++i)
	{
		const auto& card = cards[i];
		const bool armed = (card.tactic==Tactic::Advance && game.groundOrder==Action::AttackMove) ||
			(card.tactic==Tactic::Patrol && game.groundOrder==Action::Patrol);
		const auto box = ActionBox(count,int(i),width);
		const auto [x,y,w,h] = box;
		const bool lit = highlighted==int(i) || armed;
		layout[i] = {box,lit,w>=small.Width(card.title)+58 ? 35.f : 0};
		skin.Plate(scale,{x+3,y+4,w-6,h-8},lit);
	}
	for (unsigned i=0;i<cards.size();++i)
	{
		if (layout[i].pad==0) continue;
		const auto& box = layout[i].box;
		const int n = badges[unsigned(cards[i].tactic)];
		renderer.draw_region(skin.commands,{32*float(n%4),32*float(n/4),32,32},
			{(box.x+11)*scale,(box.y+19)*scale,32*scale,32*scale});
	}
	for (unsigned i=0;i<cards.size();++i)
	{
		const auto& card = cards[i];
		const auto& [box,lit,pad] = layout[i];
		const bool shortcut = !platform::mobile && !(card.tactic==Tactic::Builders && (saved & GroupBit(7))) &&
			!(card.tactic==Tactic::Trucks && (saved & GroupBit(8)));
		const float middle = box.x+(box.width+pad)/2;
		Fitted(middle,shortcut ? box.y+10 : box.y+22,box.width-pad-16,card.title,lit ? ink : paper);
		if (shortcut)
			small.draw(renderer,card.key,{middle-small.Width(card.key)/2,box.y+37},lit ? ink : HudSkin::muted);
	}
}
