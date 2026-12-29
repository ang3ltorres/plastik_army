#include "command.hpp"

void Game::DrawPanel(const DrawContext& context)
{
	renderer.set_blend(simplegl::Blend::alpha);
	HudFrame hud{*this,context};
	if (mission.Strategic()) CommandHud(hud).Draw();
	else hud.DrawDirect();
	hud.DrawHeader();
	hud.DrawNotices();
	if (DebugAllowed() && debug.open && mission.phase==Phase::Live) hud.DrawDebug();
	if (pauseOpen) DrawPause();
	renderer.reset_view();
}

void HudFrame::DrawHeader()
{
	char buf[128];
	const int elapsed = mission.ticks/60;
	std::snprintf(buf,sizeof buf,"%02d:%02d",elapsed/60,elapsed%60);
	if (!mission.Strategic())
	{
		// The full team strip is interactive only in the strategy view.
		Rect(mid-43,10,86,35,{9,19,15,170});
		Text(mid,15,buf,paper);
		Rect(mid-43,43,86,2,hudTeams[mission.Side()]);
	}
	else
	{
		const float cap = DebugMenu::HeaderWidth(width);
		skin.Panel(scale,{0,0,width,57});
		Title(mid,9,buf,paper);
		for (unsigned i=0;i<mission.armies.size();++i)
		{
			const auto box = game.HQBox(i,width);
			const float x = box.x+box.width/2;
			const auto& hq = mission.armies[i].Headquarters();
			const bool hover = !platform::mobile && mouse.y<57 && std::abs(mouse.x-x)<box.width/2;
			const bool own = !mission.Observing() && i==mission.Side();
			if (hover || own) Rect(box.x,box.y+1,box.width,box.height-2,HudSkin::tile);
			if (hover) Rect(box.x,box.y+box.height-3,box.width,3,gold);
			if (!hq.built)
			{
				Fitted(x,5,box.width-6,teamNames[i],HudSkin::muted);
				Text(x,26,"Out",HudSkin::muted);
				continue;
			}
			if (!own)
			{
				Fitted(x,16,box.width-6,teamNames[i],hudTeams[i]);
				continue;
			}
			Fitted(x,3,box.width-6,teamNames[i],hudTeams[i]);
			const auto& base = mission.buildings[hq.building];
			if (base.health>=base.MaxHealth()) std::snprintf(buf,sizeof buf,"HQ %d",hq.level);
			else
			{
				const float hp = float(base.health)/float(base.MaxHealth());
				std::snprintf(buf,sizeof buf,"%d%%",int(std::ceil(100*hp)));
				Rect(box.x+6,49,box.width-12,3,ink);
				Rect(box.x+6,49,(box.width-12)*hp,3,hp<.3f ? amber : hudTeams[i]);
			}
			Fitted(x,24,box.width-6,buf,paper);
		}
		if (mission.Observing())
		{
			Text(cap/2,4,"All AI",gold);
			Text(cap/2,27,"Spectator");
		}
		else
		{
			skin.Icon(scale,{47,26,26,26},{10,4,24,24});
			skin.Icon(scale,{21,26,26,26},{10,29,24,24});
			std::snprintf(buf,sizeof buf,"%d",army.plastik);
			label.draw(renderer,buf,{41,3},paper);
			std::snprintf(buf,sizeof buf,"%d",army.energy);
			label.draw(renderer,buf,{41,27},energyColor);
		}
		if (game.DebugAllowed()) skin.Plate(scale,{width-cap+2,2,cap-4,53},debug.open);
		const auto* mode = debug.open ? "Close debug" : platform::mobile ? "Debug" : "F6 Debug";
		const auto* seat = localRole==Role::Commander ? "Commander" : localRole==Role::Soldier ? "Soldier" : teamNames[mission.Side()];
		Fitted(width-cap/2,3,cap-10,game.multiplayer.Online() ? seat : mode,debug.open ? HudSkin::ink : mission.Observing() ? paper : hudTeams[mission.Side()]);
		const auto* knockout = army.kills==1 ? "KO" : "KOs";
		if (mission.Observing()) std::snprintf(buf,sizeof buf,"%s",DebugMenu::rates[debug.speed].label);
		else if (game.DebugAllowed()) std::snprintf(buf,sizeof buf,"%d/%d   /   %s",army.strength,Mission::teamSize,DebugMenu::rates[debug.speed].label);
		else std::snprintf(buf,sizeof buf,"%d/%d    %d %s",army.strength,Mission::teamSize,army.kills,knockout);
		Fitted(width-cap/2,27,cap-10,buf,debug.open ? HudSkin::ink : paper);
	}
}

void HudFrame::DrawNotices()
{
	char buf[128];
	game.DrawSupplies();
	if (!mission.Observing() && army.sargeWait>0 && mission.noticeTime<=0 && mission.phase==Phase::Live)
	{
		std::snprintf(buf,sizeof buf,"Sarge returns in %ds",int(std::ceil(army.sargeWait)));
		Text(mid,60,buf,gold);
	}
	if (mission.noticeTime > 0)
	{
		const float w = label.Width(mission.notice)+28;
		Rect(mid-w/2,62,w,28,ink);
		Text(mid,64,mission.notice,gold);
	}
	game.DrawAlerts();
	if (game.session.training && !game.multiplayer.Online() && !mission.Observing() && !army.eliminated &&
		!debug.open && !game.pauseOpen && mission.phase==Phase::Live && !game.IsAiming())
		game.lessons[mission.Side()].Draw(game);
	if ((mission.Observing() || army.eliminated) && !debug.open && mission.phase==Phase::Live)
	{
		skin.Panel(scale,{0,536,debug.open ? width : tray,104});
		Title(tray/2,548,mission.Observing() ? (platform::mobile ? "Debug   /   Pick a color and take command" : mission.armies.size()>4 ?
			"F1 - F4  first four   /   Shift + F1 - F4  next four" : "AI controls all teams   /   F keys to join") : "HQ destroyed   /   Spectating",gold);
		Text(tray/2,596,platform::mobile ? "Drag to pan    /    Pinch to zoom" : "Right drag to pan   /   Middle drag to orbit   /   Wheel to zoom");
	}
}

void HudFrame::DrawDebug()
{
	constexpr float left = DebugMenu::left, span = DebugMenu::width, center = left+span/2;
	constexpr Color idle{61,65,47}, active{90,102,49};
	skin.Panel(scale,{left,104,span,426});
	Title(center,108,teamNames[debug.side],hudTeams[debug.side]);
	const auto teamWidth = DebugMenu::TeamWidth(mission.armies.size());
	for (unsigned side=0;side<mission.armies.size();++side)
	{
		const float x = left+4+teamWidth*float(side);
		Rect(x,143,teamWidth-8,22,mission.armies[side].eliminated ? Color{55,56,56} : hudTeams[side]);
		if (side==debug.side) Rect(x,168,teamWidth-8,3,paper);
	}
	for (unsigned i=0;i<std::size(DebugMenu::tabs);++i)
	{
		const float x = left+DebugMenu::tabWidth*float(i);
		const bool current = unsigned(debug.tab)==i;
		Rect(x+3,176,DebugMenu::tabWidth-6,31,current ? active : idle);
		Text(x+DebugMenu::tabWidth/2,181,DebugMenu::tabs[i],current ? gold : paper);
	}
	for (unsigned i=0;i<debug.Count();++i)
	{
		const auto [x,y,w,h] = debug.Box(i);
		const bool hover = mouse.x>=x && mouse.x<x+w && mouse.y>=y && mouse.y<y+h;
		const auto* name = debug.Name(i);
		const bool current = i==debug.index;
		Rect(x,y,w,h,hover || current ? active : idle);
		Text(x+w/2,y+(h-18)/2,name,current ? hudTeams[debug.side] : paper);
		if (current) Rect(x,y,3,h,hudTeams[debug.side]);
	}
	Rect(left+3,461,span/2-6,37,idle);
	Rect(center+3,461,span/2-6,37,idle);
	Text(left+span*.25f,468,"+500 PLASTIK",gold);
	Text(left+span*.75f,468,"+500 energy",energyColor);
	for (unsigned i=0;i<std::size(DebugMenu::rates);++i)
	{
		const auto [x,y,w,h] = DebugMenu::SpeedBox(i);
		const bool current = i==debug.speed;
		const bool hover = mouse.x>=x && mouse.x<x+w && mouse.y>=y && mouse.y<y+h;
		Rect(x,y,w,h,current || hover ? active : idle);
		Text(x+w/2,y+3,DebugMenu::rates[i].label,current ? gold : paper);
		if (current) Rect(x,y+h-3,w,3,gold);
	}
}
