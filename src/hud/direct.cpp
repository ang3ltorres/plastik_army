#include "frame.hpp"
#include "portraits.hpp"

void HudFrame::DrawDirectStatus()
{
	const auto* vehicle = game.vehicle;
	const auto* defense = mission.LocalDefense();
	const auto seat = vehicle ? mission.roster[unsigned(player.controlled)].Seat() : 0u;
	const bool split = vehicle && vehicle->crew[1] && vehicle->crew[1]->pilot;
	const int hp = defense ? defense->health : vehicle ? vehicle->armor : player.health;
	const int maximum = defense ? defense->MaxHealth() : vehicle ? vehicle->spec.armor : player.MaxHealth();
	const auto name = defense ? Defense(defense->type)->name : vehicle ? vehicle->spec.name : Spec(player.rank).name;
	const int face = defense ? Portrait(defense->type) : vehicle ? Portrait(vehicle->kind) : Portrait(player.rank);
	const float left = std::max(202.f,label.Width(name)+98.f);
	skin.Panel(scale,{12,560,left,68});
	skin.Portrait(scale,face,{20,568,52,52});
	label.draw(renderer,name,{83,565},hudTeams[mission.Side()]);
	char text[96];
	std::snprintf(text,sizeof text,"%d / %d HP",hp,maximum);
	small.draw(renderer,text,{83,589},paper);
	const float health = std::clamp(float(hp)/float(maximum),0.f,1.f);
	Rect(83,615,left-85,3,HudSkin::tile);
	Rect(83,615,(left-85)*health,3,health<.3f ? amber : lime);

	const char* title = nullptr;
	const char* hint = nullptr;
	const bool riding = seat>=2;
	const bool personal = !vehicle || riding;
	bool warning = false;
	if (defense)
	{
		title = "Emplacement";
		std::snprintf(text,sizeof text,"%s",mission.ticks<defense->nextShot ? "Cycling" : "Ready");
	}
	else if (vehicle && vehicle->Collector())
	{
		const auto& haul = vehicle->haul;
		title = vehicle->cargo ? "Resource or depot" : "Stop by a resource";
		if (vehicle->crew[0]->soldier->facility>=0)
			title = !vehicle->cargo ? "Leaving platform" : haul.progress ? "Unloading" : "Docking";
		else if (haul.progress) title = "Loading";
		else if (vehicle->cargo && !army.depotsBuilt) title = "Build a depot";
		else if (vehicle->cargo==Tank::capacity) title = "Return to depot";
		std::snprintf(text,sizeof text,"%d / %d   %s",vehicle->cargo,Tank::capacity,
			vehicle->cargo ? ResourceName(vehicle->cargoKind) : "Cargo");
	}
	else if (vehicle && vehicle->Medic())
	{
		title = "Repair units";
		std::snprintf(text,sizeof text,"%s",vehicle->aidUntil>mission.ticks ? "Repairing" : "Range   15 m");
	}
	else if (vehicle && vehicle->Robot())
	{
		title = "Detonator";
		warning = vehicle->fuse;
		std::snprintf(text,sizeof text,"%s",warning ? "Fuse lit" : platform::mobile ? "Tap Fire" : "Click to detonate");
	}
	else if (vehicle && vehicle->Builder())
	{
		title = "Construction";
		std::snprintf(text,sizeof text,"%s",localRole==Role::Soldier ? "Commander assigns work" :
			platform::mobile ? "RTS to build" : "Tab to build");
	}
	else if (!vehicle && player.rank==Rank::Radio)
	{
		const auto* call = army.PendingCall(player.controlled);
		title = call ? Spec(call->power).name : "Support";
		if (!call) std::snprintf(text,sizeof text,"%s",platform::mobile ? "Tap a request" : "1 Paras   2 Glass   3 Bombs");
		else if (call->ready<=mission.ticks) std::snprintf(text,sizeof text,"Ready    /    Fire to target");
		else std::snprintf(text,sizeof text,"Ready in %ds",(call->ready-mission.ticks+59)/60);
	}
	else if (!vehicle && player.rank==Rank::Sweeper)
	{
		title = "Detector";
		std::snprintf(text,sizeof text,"Detect 21 m    Disarm 7 m");
	}
	else
	{
		const auto& gun = Spec(player.equipped_weapon);
		title = personal ? gun.name : vehicle->kind==VehicleKind::Tank ? "Cannon" :
			vehicle->kind==VehicleKind::Plane ? planeMissile.name : "Machine gun";
		const int rounds = personal ? player.rounds : vehicle->shells;
		const int capacity = personal ? gun.capacity : vehicle->spec.capacity;
		const int magazines = personal ? player.magazines : vehicle->magazines;
		const bool reloading = (personal ? player.reload : vehicle->reload)>0;
		warning = reloading || !rounds;
		if (capacity<=0) std::snprintf(text,sizeof text,"Melee");
		else std::snprintf(text,sizeof text,"%d / %d    %d mags%s",rounds,capacity,magazines,reloading ? "    Reloading" : "");
	}
	const float titleWidth = label.Width(title), textWidth = small.Width(text);
	const float right = std::max({206.f,32+titleWidth,32+textWidth});
	skin.Panel(scale,{width-12-right,560,right,68});
	label.draw(renderer,title,{width-28-titleWidth,566},paper);
	small.draw(renderer,text,{width-28-textWidth,594},warning ? amber : gold);
	if (vehicle && !vehicle->Airborne() && seat==0)
	{
		const auto& drive = vehicle->drive;
		const auto tint = drive.depleted ? amber : energyColor;
		const float span = platform::mobile ? 98.f : 266.f;
		if (span+48<width-2*std::max(left,right))
		{
			const float x = mid-span/2;
			skin.Panel(scale,{x,560,span,32});
			std::snprintf(text,sizeof text,"%d m/s",int(std::abs(drive.speed)+.5f));
			small.draw(renderer,text,{x+(90-small.Width(text))/2,565},drive.boosting ? tint : paper);
			if (!platform::mobile)
			{
				small.draw(renderer,drive.depleted ? "Refilling" : "Shift  Nitro",{x+83,565},tint);
				Rect(x+174,573,78,6,HudSkin::tile);
				Rect(x+174,573,78.f*float(drive.charge)/GroundDrive::full,6,tint);
			}
		}
	}
	if (vehicle && vehicle->Armed())
	{
		const auto* role = !split && !riding ? "Drive + gun" : seat==0 ? "Driver" : seat==1 ? "Gunner" :
			seat==2 ? "Left door" : "Right door";
		const float n = small.Width(role);
		skin.Panel(scale,{width-44-n,530,n+32,27});
		small.draw(renderer,role,{width-28-n,533},paper);
	}
	if (!platform::mobile)
	{
		hint = defense ? "Right click sight    Tab command" :
			vehicle && vehicle->kind==VehicleKind::Jeep ? "X mine    Shift X glue    Ctrl X tacks    E exit" :
			vehicle && vehicle->Airborne() && seat==0 ? "Space climb    Ctrl land    E exit" :
			vehicle ? "E exit    Tab command" :
			player.rank==Rank::Sarge ? "1-9 weapons    R reload    V melee    E board    Tab RTS" :
			player.rank==Rank::Radio ? "0 cancel    V melee    Tab RTS" : "R reload    V melee    E board    Tab RTS";
		const float n = small.Width(hint);
		if (n+64<width-2*std::max(left,right))
		{
			skin.Panel(scale,{(width-n)/2-14,596,n+28,32});
			small.draw(renderer,hint,{(width-n)/2,601},paper);
		}
	}
	const auto& glue = vehicle ? vehicle->glue : player.glue;
	if (!defense && glue.ticks)
	{
		std::snprintf(text,sizeof text,"Glue   %ds",(glue.ticks+59)/60);
		skin.Panel(scale,{width/2-72,458,144,31});
		label.draw(renderer,text,{(width-label.Width(text))/2,461},amber);
	}
}

void HudFrame::DrawDirect()
{
	if (game.damageFlash > 0)
	{
		const Color hit{245,55,30,static_cast<std::uint8_t>(game.damageFlash*600)};
		Rect(0,57,width,10,hit); Rect(0,560,width,10,hit);
		Rect(0,57,10,513,hit); Rect(width-10,57,10,513,hit);
	}
	const bool optic = game.UsingOptic();
	DrawBearings(optic);
	if (!game.vehicle && !player.defense && !player.swing.Busy() && Spec(player.equipped_weapon).FiresInArc() && (player.buttons&Player::Aim))
		DrawArc();
	DrawReticle(optic);
	if (!mission.LocalDefense() && localRole!=Role::Soldier) game.DrawFieldOrders(context);
	DrawDirectStatus();
}

// Bearings, the predicted arc and the chase-camera reticle all use
// the same projection as the rendered world, including during a camera move.
std::optional<Vec2> HudFrame::ProjectAim(Vec3 point, float nearPlane) const
{
	const auto& matrix = context.view_projection.values;
	const auto clip = [&](unsigned row) {
		return matrix[row]*point.x+matrix[row+4]*point.y+matrix[row+8]*point.z+matrix[row+12];
	};
	const float w = clip(3);
	if (w<=0 || w<nearPlane) return std::nullopt;
	return Vec2{mid*(1+clip(0)/w),320*(1-clip(1)/w)};
}

void HudFrame::DrawBearings(bool optic)
{
	char buf[128];
	for (unsigned i = 0; i < mission.armies.size(); ++i)
	{
		if (mission.armies[i].eliminated || optic || (player.buttons&Player::Aim)) continue;
		const auto point = map.Headquarters(Team(i))+Vec3{0,8,0};
		if (!mission.KnowsHQ(i)) continue;
		const auto screen = ProjectAim(point);
		if (!screen) continue;
		const float x = screen->x;
		const float y = std::clamp(screen->y,98.f,502.f);
		if (x < 32 || x > width-32) continue;
		Rect(x-31,y-13,62,31,ink);
		Text(x,y-12,i == mission.Side() ? "HOME" : teamNames[i],hudTeams[unsigned(i)]);
	}
	if (game.vehicle && game.vehicle->Airborne())
	{
		const auto p = game.vehicle->patrol.position;
		const bool clear = !mission.tracks.blocked[unsigned(mission.tracks.Index(p))];
		const double altitude = p.y-map.yard.Surface(p).y;
		if (game.vehicle->kind==VehicleKind::Plane)
		{
			const auto& plane = game.vehicle->fighter;
			std::snprintf(buf,sizeof buf,"%.0f m/s   /   ALT %.0f m   /   %s",double(plane.speed),altitude,
				plane.recovery ? "Turning" : clear ? "Clear below" : "Blocked");
		}
		else std::snprintf(buf,sizeof buf,"ALT %.0f m    /    %s",altitude,clear ? "Clear below" : "Landing blocked");
		Rect(mid-152,514,304,36,ink);
		Text(mid,521,buf,clear ? lime : amber);
	}
	if (player.controlled>=0 && !optic && !(game.vehicle && game.vehicle->Airborne()))
	{
		const auto here = mission.Position(player.controlled);
		float distance = 1e6f;
		int nearest = -1;
		for (unsigned i=0;i<mission.armies.size();++i)
		{
			if (i==mission.Side() || mission.armies[i].eliminated) continue;
			if (!mission.KnowsHQ(i)) continue;
			const auto delta = map.Headquarters(Team(i))-here;
			const float d = std::hypot(delta.x,delta.z);
			if (d<distance) { nearest = int(i); distance = d; }
		}
		if (nearest>=0)
		{
			const auto delta = map.Headquarters(Team(nearest))-here;
			const float angle = std::remainder(std::atan2(delta.x,-delta.z)-player.yaw,6.2831853f);
			std::snprintf(buf,sizeof buf,"%s  %s HQ  %.0f m  %s",angle<-.3f ? "<<<" : "",
				teamNames[unsigned(nearest)],double(distance),angle>.3f ? ">>>" : "");
			Rect(mid-105,523,210,30,ink);
			Text(mid,525,buf,hudTeams[unsigned(nearest)]);
		}
	}
}

void HudFrame::DrawArc()
{
	char buf[128];
	const auto target = player.ArcTarget(mission);
	const auto eye = player.View(1).eye;
	const auto arc = player.Launch(eye,target-eye,true,0,0,true);
	Color color = amber;
	if (arc)
	{
		const Trajectory path(mission,*arc);
		const auto impact = path.points[path.count-1];
		const auto offset = impact-target;
		const bool visible = context.Seen(impact);
		const bool blocked = !visible || simplegl::dot(offset,offset)>1.f;
		color = blocked ? amber : lime;
		for (std::size_t i=0;i<path.count;++i)
		{
			const auto v = path.points[i];
			if (!context.Seen(v)) break;
			const auto screen = ProjectAim(v,.1f);
			if (!screen) continue;
			const auto [px,py] = *screen;
			if (py<60 || py>=562) continue;
			if (i+1==path.count)
			{
				Outline(px-10,py-10,20,20,ink);
				Outline(px-9,py-9,18,18,color);
			}
			else
			{
				Rect(px-2,py-2,4,4,ink);
				Rect(px-1,py-1,2,2,color);
			}
		}
		if (!visible) std::snprintf(buf,sizeof buf,"Beyond sight");
		else std::snprintf(buf,sizeof buf,"%s  %.0f m   /   %.1f s",blocked ? "Cover" : "Land",
			double(std::hypot(impact.x-eye.x,impact.z-eye.z)),double(path.seconds));
	}
	else std::snprintf(buf,sizeof buf,"Out of range");
	const float half = label.Width(buf)*.5f+10;
	Rect(mid-half,353,2*half,27,ink);
	Text(mid,354,buf,color);
}

void HudFrame::DrawReticle(bool optic)
{
	// The chase camera sits above the bore. Tank rounds also fall below
	// the bore in the optic, so place the aiming dot at the predicted hit.
	const auto* defense = mission.LocalDefense();
	float x=mid, y=320;
	if (game.vehicle && game.HasGunControl() && (!optic || game.vehicle->kind==VehicleKind::Tank))
	{
		const auto target = game.VehicleRay().AimPoint(mission);
		// Never pin the dot to a different point when the shot leaves the view.
		const auto aim = ProjectAim(target);
		if (!aim) return;
		x = aim->x;
		y = aim->y;
	}
	if (optic)
	{
		// A fixed optical center, independent of aspect ratio and HUD scale.
		constexpr Color glass{8,28,22,24}, sight{184,255,167}, shadow{9,23,21,198};
		Rect(0,57,width,513,glass);
		for (float side : {-1.f,1.f})
		{
			const float edge = mid+side*(mid-42);
			for (float end : {-1.f,1.f})
			{
				const float corner = 314+end*218;
				Rect(edge-(side>0 ? 58 : 0),corner,60,2,sight);
				Rect(edge,corner-(end>0 ? 38 : 0),2,40,sight);
			}
			for (int i=-4;i<=4;++i)
			{
				const float tick = i==0 ? 24.f : i%2 ? 7.f : 13.f;
				Rect(edge-(side>0 ? tick : 0),320+float(i)*24,tick,2,sight);
			}
		}
		Rect(55,108,136,28,shadow);
		Text(123,110,game.HasGunControl() ? "GUN   /   2X" : "OBS   /   2X",sight);
		if (game.HasGunControl())
		{
			for (float sign : {-1.f,1.f})
			{
				Rect(x+sign*42-25,y-1,50,2,shadow);
				Rect(x+sign*42-24,y-.5f,48,1,sight);
				Rect(x-1,y+sign*29-12,2,24,shadow);
				Rect(x-.5f,y+sign*29-11,1,22,sight);
			}
			Rect(x-3,y-3,6,6,ink);
			Rect(x-1.5f,y-1.5f,3,3,gold);
		}
	}
	else if (!game.vehicle || (game.HasGunControl() && x>=4 && x<=width-4 && y>=62 && y<=565))
	{
		if (!game.vehicle && !defense && player.swing.hit && player.swing.age<Swing::contact+8)
		{
			const float gap = 6+.8f*float(player.swing.age-Swing::contact);
			for (float dx : {-1.f,1.f}) for (float dy : {-1.f,1.f})
				for (float step=0;step<5;step+=1)
					Rect(x+dx*(gap+step)-1,y+dy*(gap+step)-1,2,2,gold);
		}
		Rect(x-4,y-2,9,5,ink); Rect(x-2,y-4,5,9,ink);
		Rect(x-3,y-1,7,2,paper); Rect(x,y-3,2,7,paper);
	}
}
