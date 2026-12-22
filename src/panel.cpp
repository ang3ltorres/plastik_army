#include "game.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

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
	for (auto& press : m.presses)
	{
		const Color color = press.owner == 0 ? Color{32,189,60} : press.owner == 1 ? Color{245,125,43} : paper;
		const auto p = press.point;
		for (int i = 0; i < 24; ++i)
		{
			const float a = float(i)*std::numbers::pi_v<float>/12;
			block(p+Vec3{11*std::sin(a),0.02f,11*std::cos(a)},{2.1f,0.05f,0.45f},color,a);
		}
		// Winding key and spool. The painted perimeter is the capture radius.
		block(p,{3,0.3f,3},ink);
		block(p,{0.6f,5,0.6f},color);
		block(p+Vec3{0,4,0},{3,1,0.8f},color,float(m.ticks)*0.025f);
		if (press.generator)
			for (float h : {1.f,2.f,3.f}) block(p+Vec3{0,h,0},{2,0.65f,2},gold);
	}
}

void Game::DrawPanel(const simplegl::Mat4& projection)
{
	auto& m = *mission;
	const auto& green = m.armies[0];
	const auto& enemy = m.armies[1];
	const float width = Width(), mid = width/2;
	renderer.set_view({0,0,width,640});
	renderer.set_blend(simplegl::Blend::alpha);
	const auto rect = [&](float x,float y,float w,float h,Color c) {
		if (w > 0 && h > 0) renderer.fill_rect({x,y,w,h},c);
	};
	const auto outline = [&](float x,float y,float w,float h,Color c) {
		rect(x,y,w,2,c); rect(x,y+h-2,w,2,c); rect(x,y,2,h,c); rect(x+w-2,y,2,h,c);
	};
	const auto text = [&](float x,float y,std::string_view line,Color c = paper) {
		label.draw(renderer,line,{x-label.measure(line).size.x/2,y},c);
	};
	const auto title = [&](float x,float y,std::string_view line,Color c) {
		hud_font.draw(renderer,line,{x-hud_font.measure(line).size.x/2,y},c);
	};
	char buf[128];
	if (m.Strategic())
	{
		int selected = 0;
		for (auto& u : m.roster)
		{
			if (!u.Alive()) continue;
			const bool friendly = u.soldier->team == Team::Green;
			const Color color = friendly ? lime : amber;
			const auto p = Project(u.Position());
			const float r = u.tank ? std::max(15.f,3000/zoom) : std::max(6.f,480/zoom);
			// At table scale the infantry meshes are only a few pixels tall.
			if (!u.tank && zoom > 60)
			{
				rect(p.x-5,p.y-8,10,10,ink);
				rect(p.x-3,p.y-6,6,6,color);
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
					renderer.fill_rect({p.x,p.y,length,1.5f},{205,255,203,140},{.rotation=angle});
					outline(goal.x-4,goal.y-4,8,8,lime);
				}
			}
			const float hp = u.tank ? float(u.tank->armor)/20 : float(u.soldier->health)/ArmyMen::full_health;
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
		for (unsigned i = 0; i < 3; ++i)
		{
			const auto& press = m.presses[i];
			const auto p = Project(press.point);
			const float y = p.y - std::max(40.f,6100/zoom);
			const auto color = press.control > 0 ? lime : amber;
			rect(p.x-42,y-13,84,30,ink);
			std::snprintf(buf,sizeof buf,"%c  %s",int('A'+i),press.contested ? "Fight" : press.generator ? "Gen" :
				press.owner==0 ? "Green" : press.owner==1 ? "Tan" : "Open");
			text(p.x,y-12,buf,press.contested ? gold : paper);
			rect(p.x-38,y+10,76,4,{67,83,87});
			rect(p.x-38,y+10,76*std::abs(press.control),4,color);
		}
		rect(0,536,width,104,ink);
		std::snprintf(buf,sizeof buf,"%d selected    /    Q all    /    1-3 squads    /    Drag select    /    Right click %s    /    Esc help",
			selected,patrolOrder ? "patrol" : "order");
		text(mid,539,buf,patrolOrder ? gold : paper);
		const char* names[]{"R   Rifleman","G   Generator","F   Resupply","P   Patrol","Tab   Possess"};
		const char* tips[]{"40 plastik","60  /  faster respawn","30  /  heal all","Then right click","Double click unit"};
		for (int i = 0; i < 5; ++i)
		{
			const float x = width*float(i)/5, w = width/5;
			const bool hover = mouse.y >= 565 && mouse.x>=x && mouse.x<x+w;
			rect(x+3,566,w-6,69,hover ? Color{63,89,99} : Color{34,54,63});
			rect(x+3,566,w-6,3,i<3 ? gold : lime);
			text(x+w/2,576,names[i]);
			if (!i && green.production>0) std::snprintf(buf,sizeof buf,"Casting %.1fs",double(green.production));
			else if (i==2 && green.boost>0) std::snprintf(buf,sizeof buf,"Ready in %.0fs",double(green.boost));
			else std::snprintf(buf,sizeof buf,"%s",tips[i]);
			text(x+w/2,603,buf,i<3 ? gold : lime);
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
		for (unsigned i = 0; i < 3; ++i)
		{
			const auto& press = m.presses[i];
			const auto point = press.point+Vec3{0,6,0};
			const auto project = [&](unsigned row) {
				return matrix[row]*point.x+matrix[row+4]*point.y+matrix[row+8]*point.z+matrix[row+12];
			};
			const float depth = project(3);
			if (depth <= 0) continue;
			const float x = mid*(1+project(0)/depth);
			const float y = std::clamp(320*(1-project(1)/depth),98.f,502.f);
			if (x < 20 || x > width-20) continue;
			rect(x-19,y-13,38,31,ink);
			buf[0] = char('A'+i); buf[1] = 0;
			text(x,y-12,buf,press.contested ? gold : paper);
			rect(x-16,y+10,32,4,{67,83,87});
			rect(x-16,y+10,32*std::abs(press.control),4,press.control>0 ? lime : amber);
		}
		rect(mid-4,318,9,5,ink); rect(mid-2,316,5,9,ink);
		rect(mid-3,319,7,2,paper); rect(mid,317,2,7,paper);
		rect(0,570,width,70,ink);
		if (vehicle) std::snprintf(buf,sizeof buf,"TANK   %d HP    /    CANNON   %d/12    %s",vehicle->armor*5,vehicle->shells,vehicle->reload>0?"RELOAD":"");
		else std::snprintf(buf,sizeof buf,"HP %d    /    %s   %d/30    MAGS %d   %s",player.health*25,
			player.equipped_weapon == Weapon::None ? "UNARMED" : "RIFLE",player.rounds,player.magazines,player.reload>0?"RELOAD":"");
		title(mid,570,buf,lime);
		text(mid,607,vehicle ? "W/S drive    A/D turn    Mouse aim    E dismount    Tab command" :
			"Shift run    R reload    Right aim    E board    Tab command");
	}
	rect(0,0,width,57,ink);
	const int remaining = Mission::limit-m.ticks/60;
	std::snprintf(buf,sizeof buf,"%02d:%02d",remaining/60,remaining%60);
	title(mid,1,buf,paper);
	for (int i = 0; i < 3; ++i)
	{
		const auto& press = m.presses[unsigned(i)];
		const float x = mid+float(i-1)*38;
		rect(x-16,32,32,22,press.contested ? gold : press.owner == 0 ? lime : press.owner == 1 ? amber : paper);
		buf[0] = char('A'+i); buf[1] = 0;
		text(x,31,buf,ink);
	}
	std::snprintf(buf,sizeof buf,"GREEN   %04d",green.score);
	title(mid-193,10,buf,lime);
	std::snprintf(buf,sizeof buf,"TAN   %04d",enemy.score);
	title(mid+193,10,buf,amber);
	std::snprintf(buf,sizeof buf,"%d plastik",green.plastik);
	text(76,6,buf,gold);
	std::snprintf(buf,sizeof buf,"%d / 12 units",green.strength);
	text(76,29,buf);
	text(width-79,6,m.Strategic() ? "Command" : "Direct",gold);
	std::snprintf(buf,sizeof buf,"%d KOs",green.kills);
	text(width-79,29,buf);
	if (m.noticeTime > 0)
	{
		const float w = label.measure(m.notice).size.x+28;
		rect(mid-w/2,62,w,28,ink);
		text(mid,64,m.notice,gold);
	}
	if (m.phase != Phase::Live)
	{
		rect(0,0,width,640,{9,15,24,147});
		rect(mid-310,143,620,354,ink);
		rect(mid-310,143,620,5,gold);
		title(mid,166,m.Finished() ? m.phase == Phase::Victory ? "GREEN VICTORY" :
			m.phase == Phase::Defeat ? "TAN VICTORY" : "STALEMATE" : "OPERATION PENCIL BOX",gold);
		if (m.Finished())
		{
			std::snprintf(buf,sizeof buf,"GREEN   %d      /      TAN   %d",green.score,enemy.score);
			title(mid,257,buf,paper);
			std::snprintf(buf,sizeof buf,"%d knockouts    /    %d soldiers molded",green.kills,green.strength-7);
			text(mid,314,buf,lime);
		}
		else
		{
			text(mid,218,"Take the three presses. Each uncontested press scores 1 per second.",paper);
			text(mid,249,"Lead after 12 minutes or reach 1740 first. You command Green.",lime);
			text(mid,293,"WASD pan   /   Wheel zoom   /   Home reset   /   Shift add to selection");
			text(mid,322,"Right click to move or attack   /   H hold   /   Ctrl + 1-5 save squads");
			text(mid,351,"Double click to take over a unit. Tab returns to command.");
			text(mid,380,"Spend plastik from presses and knockouts to keep your army fighting.",gold);
		}
		rect(mid-195,429,390,44,lime);
		text(mid,439,m.Finished() ? "Enter   /   Play again" : m.phase == Phase::Paused ? "Enter resume   /   F5 reset   /   Esc quit" : "Enter   /   Start mission",ink);
	}
	renderer.reset_view();
}
