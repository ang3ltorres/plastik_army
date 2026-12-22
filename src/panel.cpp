#include "game.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>


using simplegl::Color;
using simplegl::Vec3;
using simplegl::Vec2;
using Phase = Mission::Phase;
constexpr Color ink{17,30,38}, paper{248,242,211}, lime{143,240,126}, gold{255,197,80}, amber{255,155,83};

void Game::DrawMission(const DrawContext& context)
{
	auto& m = *mission;
	const auto block = [&](Vec3 p, Vec3 size, Color color, float angle = 0) {
		context.DrawMesh(map.cube,simplegl::translation(p)*simplegl::rotation_y(angle)*simplegl::scaling(size),color);
	};
	for (auto* flag : map.flags)
	{
		const auto color = TeamColor(flag->team);
		context.DrawMesh(map.ring,simplegl::translation(flag->home)*simplegl::scaling({.64f,1,.64f}),color);
		block(flag->home,{4,.2f,4},color);
		if (!flag->carrier)
		{
			block(flag->home,{.24f,8,.24f},ink);
			block(flag->home+Vec3{2,5,0},{4,3,.22f},color);
		}
	}
	for (auto team : default_teams)
	{
		const auto base = Map::Barracks(team);
		const float yaw = base.x < 0 ? -1.57079633f : 1.57079633f;
		context.DrawMesh(map.barracks,simplegl::translation(base)*simplegl::rotation_y(yaw),TeamColor(team));
	}
	for (const auto& plant : m.buildings)
	{
		block(plant.point,{4,2,4},TeamColor(Team(plant.side)));
		if (plant.type == Structure::Depot)
		{
			context.DrawMesh(map.ring,simplegl::translation(plant.point),TeamColor(Team(plant.side)));
			block(plant.point+Vec3{0,2,0},{3,.3f,1},paper);
			block(plant.point+Vec3{0,2,0},{1,.3f,3},paper);
			continue;
		}
		for (float h : {2.f,3.f,4.f}) block(plant.point+Vec3{0,h,0},{2,.66f,2},gold);
		block(plant.point+Vec3{0,5,0},{4,.35f,.7f},ink,float(m.ticks)*.05f);
	}
}

void Game::DrawPanel(const simplegl::Mat4& projection)
{
	auto& m = *mission;
	const auto& green = m.armies[0];
	constexpr Color colors[]{lime,amber,{114,190,255},{212,209,217}};
	const char* teams[]{"GREEN","TAN","BLUE","GRAY"};
	const float width = Width(), mid = width/2;
	const float s = label.scale;
	renderer.set_blend(simplegl::Blend::alpha);
	const auto rect = [&](float x,float y,float w,float h,Color c) {
		if (w > 0 && h > 0) renderer.fill_rect({x*s,y*s,w*s,h*s},c);
	};
	const auto outline = [&](float x,float y,float w,float h,Color c) {
		rect(x,y,w,2,c); rect(x,y+h-2,w,2,c); rect(x,y,2,h,c); rect(x+w-2,y,2,h,c);
	};
	const auto text = [&](float x,float y,std::string_view line,Color c = paper) {
		label.draw(renderer,line,{x-label.Width(line)/2,y},c);
	};
	const auto title = [&](float x,float y,std::string_view line,Color c) {
		hud_font.draw(renderer,line,{x-hud_font.Width(line)/2,y},c);
	};
	char buf[128];
	if (m.Strategic())
	{
		for (int i=0; i<int(m.owners.size()); ++i)
		{
			const int owner = m.owners[unsigned(i)];
			if (owner < 0 && placement == Placement::None) continue;
			const auto p = Project(m.Center(i)-Vec3{10,0,10});
			const float w = 12800/zoom, h = w*.8660254f;
			auto shade = owner < 0 ? paper : colors[owner];
			if (owner >= 0)
			{
				shade.a = placement == Placement::None ? 36 : 80;
				rect(p.x,p.y,w,h,shade);
			}
			shade.a = owner < 0 ? 60 : 133;
			outline(p.x,p.y,w,h,shade);

		}
		if (placement != Placement::None)
		{
			const auto at = Unproject(mouse);
			const int tile = m.Tile(at);
			const bool land = placement == Placement::Land;
			const auto type = placement == Placement::Depot ? Structure::Depot : Structure::Generator;
			const bool buying = placement == Placement::Vehicle;
			const bool valid = buying ? m.Purchase(0,purchaseKind,at,true) : land ? m.Buy(0,at,true) : m.Build(0,at,type,true);
			const auto p = buying ? Project(m.tracks.Position(m.tracks.Index(at))) :
				land && tile>=0 ? Project(m.Center(tile)) : mouse;
			const float r = (buying ? fleet[unsigned(purchaseKind)].clearance : land ? 10.f : 2.f)*640/zoom;
			outline(p.x-r,p.y-.866f*r,2*r,1.732f*r,valid ? lime : Color{245,44,30});
		}
		const auto base = Project(Map::Barracks(Team::Green));
		if (green.production>0 || zoom<120)
		{
			std::snprintf(buf,sizeof buf,"Barracks   %.0fs",double(green.production));
			const char* caption = green.production>0 ? buf : "Barracks";
			const float w = label.Width(caption)+14;
			rect(base.x-w/2,base.y-48,w,23,ink);
			text(base.x,base.y-47,caption,gold);
		}
		int selected = 0;
		for (auto& u : m.roster)
		{
			if (!u.Alive()) continue;
			const Color color = colors[unsigned(u.soldier->team)];
			const auto p = Project(u.Position());
			const float r = u.tank ? std::max(9.f,3000/zoom) : std::max(6.f,480/zoom);
			// At table scale the infantry meshes are only a few pixels tall.
			if (!u.tank && u.soldier->sarge)
			{
				rect(p.x-8,p.y-11,16,18,ink);
				text(p.x,p.y-14,"S",u.soldier->team==Team::Green ? gold : color);
			}
			else if (!u.tank && zoom > 60)
			{
				rect(p.x-5,p.y-8,10,10,ink);
				rect(p.x-3,p.y-6,6,6,color);
			}
			if (u.tank && zoom > 95)
			{
				rect(p.x-8,p.y-10,16,19,ink);
				text(p.x,p.y-13,std::string_view("TJHP"+unsigned(u.tank->kind),1),color);
			}
			if (u.selected)
			{
				++selected;
				outline(p.x-r-2,p.y-r-6,2*r+4,2*r+4,{15,68,55});
				outline(p.x-r,p.y-r-4,2*r,2*r,{255,255,255});
				const auto goal = Project(u.order.goal);
				const float length = std::hypot(goal.x-p.x,goal.y-p.y);
				if (length > 12)
				{
					const float angle = std::atan2(goal.y-p.y,goal.x-p.x);
					renderer.fill_rect({p.x*s,p.y*s,length*s,1.5f*s},{205,255,203,140},{.rotation=angle});
					outline(goal.x-4,goal.y-4,8,8,lime);
				}
			}
			const float hp = u.tank ? float(u.tank->armor)/float(u.tank->spec.armor) : float(u.soldier->health)/float(u.soldier->MaxHealth());
			rect(p.x-r-1,p.y-r-11,2*r+2,5,ink);
			rect(p.x-r,p.y-r-10,2*r*hp,3,color);
		}
		for (const auto& shot : shot_effects.projectiles)
		{
			if (shot.remaining <= 0 && shot.impact_time <= 0) continue;
			const auto p = Project(shot.position);
			const float r = shot.shell ? 4.f : 2.f;
			rect(p.x-r-1,p.y-r-1,2*r+2,2*r+2,{129,53,22});
			rect(p.x-r,p.y-r,2*r,2*r,shot.remaining > 0 ? gold : paper);
		}
		if (dragging)
		{
			const float x = std::min(mouse.x,dragStart.x), y = std::min(mouse.y,dragStart.y);
			const float w = std::abs(mouse.x-dragStart.x), h = std::abs(mouse.y-dragStart.y);
			rect(x,y,w,h,{100,240,165,42});
			outline(x,y,w,h,lime);
		}
		for (auto* flag : map.flags)
		{
			const auto p = Project(flag->position);
			const auto color = colors[unsigned(flag->team)];
			const float y = p.y + (flag->carrier || flag->position.z < 0 ? -24.f : 0.f);
			rect(p.x-3,y,3,20,ink);
			rect(p.x,y,22,16,ink);
			rect(p.x+2,y+2,18,12,color);
			if (flag->carrier) outline(p.x-5,y-2,29,24,gold);
		}
		rect(0,536,width,104,ink);
		std::snprintf(buf,sizeof buf,"%d selected   /   Q all   /   1-2 squads   /   3-6 vehicles   /   C Sarge   /   Right click %s",
			selected,patrolOrder ? "patrol" : "order");
		if (garage)
		{
			if (placement == Placement::Vehicle)
				std::snprintf(buf,sizeof buf,"%s   /   Click a rally point for barracks delivery   /   Right click cancel",fleet[unsigned(purchaseKind)].name);
			else
				std::snprintf(buf,sizeof buf,"Barracks   /   Crew included   /   %d of %d vehicles",green.purchases,Force::vehicleSlots);
			text(mid,539,buf,gold);
		}
		else if (placement != Placement::None) text(mid,539,placement == Placement::Land ?
			"Buy a neighboring plot  /  Left click confirm  /  Right click cancel" :
			"Build on your land  /  Left click confirm  /  Right click cancel",gold);
		else text(mid,539,buf,patrolOrder ? gold : paper);
		const char* names[]{"R   Rifleman","G   Generator","F   Resupply","P   Patrol","Tab   Possess","B   Buy land","T   Depot","V   Vehicles"};
		const char* tips[]{"40 PLASTIK","60 PLASTIK","30 PLASTIK","Right click","Double click","25 PLASTIK","45 PLASTIK","Motor pool"};
		for (int i = 0; i < ActionCount(); ++i)
		{
			const float w = width/float(ActionCount()), x = w*float(i);
			const bool hover = mouse.y >= 565 && mouse.x>=x && mouse.x<x+w;
			if (garage)
			{
				const bool back = i == int(std::size(fleet));
				const bool active = !back && placement==Placement::Vehicle && unsigned(purchaseKind)==unsigned(i);
				const bool available = back || (!green.production && green.plastik >= fleet[i].price && green.purchases < Force::vehicleSlots);
				const Color accent = back ? paper : active ? lime : available ? gold : Color{170,176,177};
				rect(x+3,566,w-6,69,hover || active ? Color{63,89,99} : Color{34,54,63});
				rect(x+3,566,w-6,3,accent);
				text(x+w/2,576,back ? "V   Back" : fleet[i].name);
				if (!back) std::snprintf(buf,sizeof buf,"%d PLASTIK",fleet[i].price);
				text(x+w/2,603,back ? "Command" : buf,accent);
				continue;
			}
			rect(x+3,566,w-6,69,hover ? Color{63,89,99} : Color{34,54,63});
			rect(x+3,566,w-6,3,(i<3 || i>=5) ? gold : lime);
			text(x+w/2,576,names[i]);
			if (!i && green.production>0 && !green.vehicle) std::snprintf(buf,sizeof buf,"Casting %.1fs",double(green.production));
			else if (i==7 && green.vehicle) std::snprintf(buf,sizeof buf,"Ready %.1fs",double(green.production));
			else if (i==2 && green.boost>0) std::snprintf(buf,sizeof buf,"Ready in %.0fs",double(green.boost));
			else std::snprintf(buf,sizeof buf,"%s",tips[i]);
			text(x+w/2,603,buf,(i<3 || i>=5) ? gold : lime);
		}
	}
	else
	{
		if (damageFlash > 0)
		{
			const Color hit{245,55,30,static_cast<std::uint8_t>(damageFlash*600)};
			rect(0,57,width,10,hit); rect(0,560,width,10,hit);
			rect(0,57,10,513,hit); rect(width-10,57,10,513,hit);
		}
		const auto& matrix = projection.values;
		for (unsigned i = 0; i < 4; ++i)
		{
			const auto point = map.flags[i]->position+Vec3{0,8,0};
			const auto project = [&](unsigned row) {
				return matrix[row]*point.x+matrix[row+4]*point.y+matrix[row+8]*point.z+matrix[row+12];
			};
			const float depth = project(3);
			if (depth <= 0) continue;
			const float x = mid*(1+project(0)/depth);
			const float y = std::clamp(320*(1-project(1)/depth),98.f,502.f);
			if (x < 32 || x > width-32) continue;
			rect(x-31,y-13,62,31,ink);
			text(x,y-12,i == 0 && !map.flags[i]->carrier ? "HQ" : teams[i],colors[i]);
		}
		if (vehicle && vehicle->Airborne())
		{
			const auto p = vehicle->patrol.position;
			const bool clear = !m.tracks.blocked[unsigned(m.tracks.Index(p))];
			std::snprintf(buf,sizeof buf,"ALT %.0f m    /    %s",double(p.y),clear ? "Clear below" : "Landing blocked");
			rect(mid-130,514,260,36,ink);
			text(mid,521,buf,clear ? lime : amber);
		}
		if (m.Carrying(m.controlled))
		{
			const auto delta = map.flags[0]->home-m.Position(m.controlled);
			const float angle = std::remainder(std::atan2(delta.x,-delta.z)-player.yaw,6.2831853f);
			std::snprintf(buf,sizeof buf,"%s  GREEN HQ  %.0f m  %s",angle < -.3f ? "<<<" : "",
				double(std::hypot(delta.x,delta.z)),angle > .3f ? ">>>" : "");
			rect(mid-125,514,250,36,ink);
			text(mid,521,buf,gold);
		}
		rect(mid-4,318,9,5,ink); rect(mid-2,316,5,9,ink);
		rect(mid-3,319,7,2,paper); rect(mid,317,2,7,paper);
		rect(0,570,width,70,ink);
		if (vehicle) std::snprintf(buf,sizeof buf,"%s   %d HP    /    %s   %d/%d    %s",vehicle->spec.name,
			100*vehicle->armor/vehicle->spec.armor,vehicle->kind==VehicleKind::Tank?"CANNON":"MG",
			vehicle->shells,vehicle->spec.capacity,vehicle->reload>0?"RELOAD":"");
		else std::snprintf(buf,sizeof buf,"HP %d    /    %s   %d/%d    MAGS %d   %s",100*player.health/player.MaxHealth(),
			Spec(player.equipped_weapon).name,player.rounds,Spec(player.equipped_weapon).capacity,player.magazines,player.reload>0?"RELOAD":"");
		title(mid,570,buf,lime);
		text(mid,607,vehicle ? (vehicle->Airborne() ? "WASD fly   Space climb   Ctrl land   E exit   Tab command" :
			"W/S drive    A/D turn    Mouse aim    E dismount    Tab command") :
			"1-7 weapons   Shift run   R reload   Right aim   E board   Tab command");
	}
	rect(0,0,width,57,ink);
	const int remaining = Mission::limit-m.ticks/60;
	std::snprintf(buf,sizeof buf,"%02d:%02d",remaining/60,remaining%60);
	title(mid,1,buf,paper);
	std::snprintf(buf,sizeof buf,"First to %d",Mission::target);
	text(mid,30,buf,gold);
	for (int i=0; i<4; ++i)
	{
		const float x = mid+width*(i<2 ? -.28f+.14f*float(i) : .14f+.14f*float(i-2));
		text(x,5,teams[i],colors[i]);
		std::snprintf(buf,sizeof buf,"%d%s",m.armies[unsigned(i)].score,map.flags[unsigned(i)]->carrier ? "  LOST" : "");
		title(x,24,buf,colors[i]);
	}
	std::snprintf(buf,sizeof buf,"%d PLASTIK",green.plastik);
	text(76,6,buf,gold);
	std::snprintf(buf,sizeof buf,"%d / %d units",green.strength,Mission::squad);
	text(76,29,buf);
	text(width-79,6,m.Strategic() ? "Command" : "Direct",gold);
	std::snprintf(buf,sizeof buf,"%d KOs",green.kills);
	text(width-79,29,buf);
	if (m.noticeTime > 0)
	{
		const float w = label.Width(m.notice)+28;
		rect(mid-w/2,62,w,28,ink);
		text(mid,64,m.notice,gold);
	}
	if (m.phase != Phase::Live)
	{
		rect(0,0,width,640,{9,15,24,147});
		rect(mid-310,143,620,354,ink);
		rect(mid-310,143,620,5,gold);
		title(mid,166,m.Finished() ? m.phase == Phase::Victory ? "GREEN VICTORY" :
			m.phase == Phase::Defeat ? "DEFEAT" : "STALEMATE" : "FOUR FLAGS",gold);
		if (m.Finished())
		{
			std::snprintf(buf,sizeof buf,"Green %d    Tan %d    Blue %d    Gray %d",green.score,m.armies[1].score,m.armies[2].score,m.armies[3].score);
			title(mid,257,buf,paper);
			std::snprintf(buf,sizeof buf,"%d knockouts    /    %d soldiers molded",green.kills,green.strength-3);
			text(mid,314,buf,lime);
		}
		else
		{
			text(mid,218,"Steal enemy flags on foot. Bring each back to Green HQ for 1 point.",paper);
			text(mid,249,"First to 8 flags or lead after 12 minutes. Defend your corner!",lime);
			text(mid,293,"WASD pan   /   Wheel zoom   /   Home reset   /   Shift add to selection");
			text(mid,322,"Right click to move or attack   /   H hold   /   Ctrl + 1-6 save squads");
			text(mid,351,"C to play as Sarge   /   Double click any unit   /   Tab returns");
			text(mid,380,"R trains riflemen. V orders vehicles. Both leave the barracks.",gold);
		}
		rect(mid-195,429,390,44,lime);
		text(mid,439,m.Finished() ? "Enter   /   Play again" : m.phase == Phase::Paused ? "Enter resume   /   F5 reset   /   Esc quit" : "Enter   /   Start mission",ink);
	}
	renderer.reset_view();
}
