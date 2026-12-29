#include "command.hpp"

void CommandHud::DrawSites()
{
	const auto drawSelection = [&](simplegl::Rect box, const char* name) {
		if (box.width==0) return;
		Outline(box.x,box.y,box.width,box.height,lime);
		const auto tag = game.BuildingLabel(box,name);
		if (tag.width==0) return;
		Rect(tag.x,tag.y,tag.width,tag.height,ink);
		Text(tag.x+tag.width*.5f,tag.y+1,name,gold);
	};
	char buf[128];
	for (const auto& [id,job] : mission.projects)
	{
		if (mission.Observing() || job.side!=mission.Side() || !game.strategy.CanProject(job.point)) continue;
		const auto p = game.SiteMarker(job);
		Rect(p.x-24,p.y,48,7,ink);
		if (job.setup) Rect(p.x-23,p.y+1,46*job.SetupFraction(),5,gold);
		else Rect(p.x-23,p.y+1,46*job.Fraction(),5,hudTeams[job.side]);
		if (game.selectedProject==id)
			drawSelection(game.BuildingBox({job.point,int(job.side),job.type,job.turns}),StructureName(job.type));
		if ((!job.Started() && !job.setup) || job.blocker==Construction::Blocker::Funds)
			for (float x : {-4.f,1.f}) Rect(p.x+x,p.y+1,3,5,gold);
	}
	// Several selected builders can share the same queue. Label one route
	// once, in the same order as the active dozer shown in the command bar.
	if (worker && !worker->buildQueue.empty())
	{
		const auto number = [&](int id, unsigned position) {
			const auto& job = mission.projects.at(id);
			if (!game.strategy.CanProject(job.point)) return;
			const auto p = game.SiteMarker(job);
			std::snprintf(buf,sizeof buf,"%u",position);
			const auto w = label.Width(buf)+8;
			Rect(p.x-24-w,p.y-6,w,19,ink);
			Text(p.x-24-w*.5f,p.y-9,buf,position==1 ? lime : gold);
		};
		number(worker->work,1);
		for (unsigned i=0;i<worker->buildQueue.size();++i) number(worker->buildQueue[i],i+2);
	}
	for (const auto& b : mission.buildings)
	{
		if (!b.Ready() || mission.Observing() || b.side!=int(mission.Side()) || b.health>=b.MaxHealth()) continue;
		const auto box = game.BuildingBox(b);
		if (box.width==0) continue;
		const float w = std::max(24.f,box.width);
		const float x = box.x+(box.width-w)*.5f;
		Rect(x,box.y-8,w,4,ink);
		Rect(x,box.y-8,w*float(b.health)/float(b.MaxHealth()),4,hudTeams[unsigned(b.side)]);
	}
	if (game.selectedBuilding && !game.placement)
	{
		const auto& building = mission.buildings[*game.selectedBuilding];
		drawSelection(game.BuildingBox(building),StructureName(building.type));
		if (building.fireTarget>=0)
		{
			const auto& target = mission.buildings[unsigned(building.fireTarget)];
			const auto hit = game.BuildingBox(target);
			if (target.health && hit.width!=0 && context.Seen(target.point)) Outline(hit.x,hit.y,hit.width,hit.height,{255,90,58});
		}
	}
	game.DrawRallies(false);
	if (mission.Observing()) return;
	for (const auto& site : army.sites)
	{
		// Idle factories need no HUD work. Queues still show their progress
		// when attention moves elsewhere.
		if (!site.built) continue;
		const bool active = game.Selected(site);
		if (!active && site.queue.empty()) continue;
		const auto box = game.BuildingBox(mission.buildings[site.building],&site);
		if (box.width==0) continue;
		if (!site.queue.empty())
		{
			const float total = float(site.queue.front().Seconds());
			Rect(box.x,box.y-5,box.width,4,ink);
			Rect(box.x,box.y-5,box.width*(1-site.production/total),4,lime);
		}
		if (active) drawSelection(box,site.Name());
	}
}

void CommandHud::DrawResources()
{
	char buf[128];
	const float zoom = game.strategy.zoom;
	const float bottom = game.FieldBottom()-6;
	const int stock = game.PickStock(mouse);
	const auto marker = [&](int id,Vec3 center,int amount,ResourceKind kind) {
		if (!context.Seen(center)) return;
		const auto p = game.Project(center);
		if (p.x<0 || p.x>width || p.y<65 || p.y>bottom) return;
		const bool hover = stock==id;
		if (!collector && !hover && (zoom>180 || id<0)) return;
		const auto tint = kind==ResourceKind::Energy ? energyColor : id>0 ? gold : lime;
		if (hover || (collector && zoom<120))
		{
			std::snprintf(buf,sizeof buf,"%d %s",amount,hover ? ResourceName(kind) : kind==ResourceKind::Energy ? "E" : "P");
			const float w = label.Width(buf)+14;
			Rect(p.x-w/2,p.y-12,w,22,ink);
			Text(p.x,p.y-12,buf,tint);
		}
		else { Rect(p.x-4,p.y-4,8,8,ink); Rect(p.x-2,p.y-2,4,4,tint); }
	};
	for (unsigned i=0;i<map.yard.resources.size();++i)
	{
		const auto& site = map.yard.resources[i];
		if (site.remaining) marker(int(i)+1,site.shape.center,site.remaining,site.kind);
	}
	for (const auto& scrap : map.deposits)
		marker(scrap.scrapId,scrap.origin,scrap.worth,scrap.kind);
}

void CommandHud::DrawUnits()
{
	for (const auto& u : units)
	{
		if (!u.Alive() || u.Passenger()) continue;
		const int current = u.tank ? u.tank->armor : u.Actor().health;
		const int maximum = u.tank ? u.tank->spec.armor : u.Actor().MaxHealth();
		const bool damaged = current<maximum;
		const bool refill = u.refillUntil>mission.ticks;
		const bool truck = u.tank && u.tank->Collector();
		if (!u.selected && !damaged && !refill && !truck && !u.pilot) continue;
		const Color color = hudTeams[unsigned(u.soldier->team)];
		const auto position = u.Position();
		const auto p = game.strategy.Project(position,width);
		const float pixelsPerMeter = game.strategy.Scale(position);
		if (pixelsPerMeter==0) continue;
		const float r = u.tank ? std::max(9.f,u.tank->spec.clearance*pixelsPerMeter) : std::max(6.f,.75f*pixelsPerMeter);
		if (u.pilot) Text(p.x,p.y-34,"FPS",color);
		if (truck)
		{
			const float fill = float(u.tank->cargo)/Tank::capacity;
			Rect(p.x-r,p.y-r-14,2*r,3,ink);
			Rect(p.x-r,p.y-r-14,2*r*fill,3,u.tank->cargoKind==ResourceKind::Energy ? energyColor : gold);
		}
		if (u.selected)
		{
			// Tiny projected infantry need only the lower corners. Four thick
			// brackets per soldier merge into a solid block from far away.
			const float size = pixelsPerMeter*(u.tank ? u.tank->spec.clearance : .75f);
			const bool smallMark = compact && size<6;
			const float radius = smallMark ? std::clamp(size,3.f,6.f) : r;
			const float cap = std::min(10.f,radius*.66f);
			for (float sx : {-1.f,1.f}) for (float sy : {-1.f,1.f})
			{
				if (smallMark && sy<0) continue;
				const float x = p.x+sx*radius, y = p.y-(smallMark ? 1.f : 4.f)+sy*radius;
				const float a = x-(sx>0 ? cap : 0), b = y-(sy>0 ? cap : 0);
				if (smallMark)
				{
					Rect(a-.5f,y-1,cap+1,2.5f,ink);
					Rect(x-1,b-.5f,2.5f,cap+1,ink);
					Rect(a,y-.5f,cap,1.5f,paper);
					Rect(x-.5f,b,1.5f,cap,paper);
					continue;
				}
				Rect(a-1,y-2,cap+2,4,ink);
				Rect(x-2,b-1,4,cap+2,ink);
				Rect(a,y-1,cap,2,paper);
				Rect(x-1,b,2,cap,paper);
			}
		}
		if (!damaged && !refill) continue;
		// At low orbit angles a bar tied to the feet would cover the face.
		const float top = u.tank ? p.y-r : std::min(p.y-r,game.strategy.Project(position+Vec3{0,2.04f,0},width).y);
		if (damaged)
		{
			const float bar = std::min(32.f,r);
			Rect(p.x-bar-1,top-11,2*bar+2,5,ink);
			Rect(p.x-bar,top-10,2*bar*float(current)/float(maximum),3,color);
		}
		if (refill)
		{
			const float y = top-27+float(u.refillUntil-mission.ticks)*.25f;
			Rect(p.x-8,y-2,16,11,ink);
			for (int k=-1;k<=1;++k) Rect(p.x-1+5*float(k),y,2,7,gold);
		}
	}
}
