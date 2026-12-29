#include "common.hpp"

// Work in a fixed-height UI space for both SDL picking and HUD drawing.
float Game::Width() const
{
	const auto size = renderer.framebuffer_size();
	return 640.f*float(size.width)/float(size.height);
}

Vec2 Game::Project(Vec3 p) const
{
	return strategy.Project(p,Width());
}

Vec3 Game::Unproject(Vec2 p) const
{
	return strategy.Ground({p.x-Width()/2,p.y-320});
}

int Game::Pick(Vec2 p, int side, float minimum) const
{
	int picked = -1;
	float best = 1;
	for (int i=0;i<int(mission.roster.size());++i)
	{
		if ((unsigned(i/Mission::teamSize)!=mission.Side())!=bool(side)) continue;
		const auto& member = mission.roster[unsigned(i)];
		if (!member.Alive() || member.Passenger()) continue;
		const auto point = member.Position();
		if (side && !mission.InView(point)) continue;
		const auto pos = Project(point);
		const auto scale = strategy.Scale(point);
		const float d = std::hypot(p.x-pos.x,p.y-pos.y+4)/std::max(minimum,(member.tank ? member.tank->spec.clearance : 1.2f)*scale);
		if (d < best) { picked = i; best = d; }
	}
	return picked;
}

int Game::PickStock(Vec2 cursor) const
{
	// Pick the actual visible height of a toy, including the top of a battery.
	// Retain a minimum screen target for small objects and flat stains.
	std::optional<std::size_t> body;
	const auto ray = strategy.Ray({cursor.x-Width()/2,cursor.y-320});
	(void)map.physics.cast_ray(strategy.View().eye,ray*1.5f,&body);
	int found = 0;
	float best = 1e6f;
	const auto test = [&](int id,Vec3 center,float size) {
		const auto scale = strategy.Scale(center);
		if (scale==0) return;
		const auto p = Project(center);
		const float d = std::hypot(p.x-cursor.x,p.y-cursor.y);
		if (d<best && d<std::max(12.f,size*scale)) { found = id; best = d; }
	};
	for (unsigned i=0;i<map.yard.resources.size();++i)
	{
		const auto& site = map.yard.resources[i];
		if (!site.remaining || !mission.InView(site.shape.center)) continue;
		if (body==site.body) return int(i+1);
		test(int(i+1),site.shape.center,std::max(site.shape.half.x,site.shape.half.z));
	}
	for (const auto& scrap : map.deposits)
		if (mission.InView(scrap.origin)) test(scrap.scrapId,scrap.origin,scrap.Width()*.55f);
	return found;
}

int Game::PickProject(Vec3 point) const
{
	for (const auto& [id,job] : mission.projects)
	{
		if (job.side!=mission.Side()) continue;
		for (unsigned i=0;i<job.sections;++i)
		{
			const auto offset = point-job.Section(map,i);
			if (std::max(std::abs(offset.x),std::abs(offset.z))<=HalfFootprint(job.type)) return id;
		}
	}
	return 0;
}

// Project all eight corners so the highlight includes the roof at shallow angles.
simplegl::Rect Game::BuildingBox(const Building& b, const ProductionSite* site) const
{
	// The factory's label should clear the pump, press or radar dish.
	// Keep the compact damage volume for combat and placement queries.
	float height = b.Height();
	if (site)
	{
		const auto& model = map.Model(b.type,site->level);
		height = std::max(height,model.platform.max.y);
		if (site->Upgraded()) height = std::max(height,model.upgradeBounds.max.y);
	}
	const float r = b.Radius();
	const float width = Width();
	Vec2 low{1e6f,1e6f}, high{-1e6f,-1e6f};
	const auto axis = b.type==Structure::Door ? WallGrid::Direction(b.facing) : Vec3{1,0,0};
	const float depth = b.type==Structure::Door ? .85f : r;
	for (float x : {-r,r}) for (float z : {-depth,depth}) for (float y : {0.f,height})
	{
		const auto p = b.point+Vec3{x*axis.x-z*axis.z,y,x*axis.z+z*axis.x};
		if (!strategy.CanProject(p)) return {};
		const auto screen = strategy.Project(p,width);
		low = {std::min(low.x,screen.x),std::min(low.y,screen.y)};
		high = {std::max(high.x,screen.x),std::max(high.y,screen.y)};
	}
	return {low.x-2,low.y-2,high.x-low.x+4,high.y-low.y+4};
}

simplegl::Rect Game::HQBox(unsigned side, float width) const
{
	const float half = float(mission.armies.size()/2);
	const float step = std::min(width*.14f,width*.28f/half);
	const float offset = float(side)-half+.5f;
	const float x = width*(float(side)<half ? .43f : .57f)+offset*step;
	const float span = std::min(step-5,120.f);
	return {x-span/2,3,span,51};
}

Vec2 Game::SiteMarker(const Construction& job) const
{
	auto p = Project(job.point);
	p.y += 4+std::min(28.f,HalfFootprint(job.type)*strategy.Scale(job.point));
	return p;
}

int Game::PickProject(Vec2 cursor) const
{
	if (mission.projects.empty()) return 0;
	if (const auto id = PickProject(Unproject(cursor))) return id;
	// A tall roof can project beyond the ground footprint when orbiting.
	for (const auto& [id,job] : mission.projects)
	{
		if (job.side!=mission.Side() || !strategy.CanProject(job.point)) continue;
		const auto p = SiteMarker(job);
		const auto box = BuildingBox({job.point,int(job.side),job.type,job.turns});
		if (Contains({p.x-24,p.y-2,48,11},cursor) || Contains(box,cursor) ||
			(id==selectedProject && Contains(BuildingLabel(box,StructureName(job.type)),cursor))) return id;
	}
	return 0;
}

std::optional<std::size_t> Game::PickBuilding(Vec2 cursor, bool enemy) const
{
	std::optional<std::size_t> picked;
	float best = 1e6f;
	const Vec2 offset{cursor.x-Width()*.5f,320-cursor.y};
	for (std::size_t i=0; i<mission.buildings.size(); ++i)
	{
		const auto& b = mission.buildings[i];
		if (!b.health || (enemy ? b.side==int(mission.Side()) : b.side!=int(mission.Side()) || b.project || b.Production())) continue;
		if (enemy && !mission.InView(b.point)) continue;
		// Reject a miss against the two camera planes through the cursor
		// before projecting eight corners. Enclose the footprint and roof,
		// including the two UI pixels of padding around BuildingBox.
		const float half = b.Height()*.5f;
		const auto center = b.point+Vec3{0,half,0};
		const auto delta = center-strategy.center;
		const float radius = b.Radius()*1.42f+half;
		const float depth = strategy.Depth(center);
		const auto misses = [&](Vec3 axis, float cursorOffset) {
			const float distance = std::abs(dot(axis,delta)*strategy.focal-cursorOffset*depth);
			return distance>radius*(strategy.focal+std::abs(cursorOffset))+2*(depth+radius)+1;
		};
		if (misses(strategy.right,offset.x) || misses(strategy.up,offset.y)) continue;
		const auto box = BuildingBox(b);
		if (!Contains(box,cursor)) continue;
		const auto p = Project(b.point);
		const float d = std::hypot(cursor.x-p.x,cursor.y-p.y);
		if (d<best) { picked = i; best = d; }
	}
	if (!picked && !enemy && selectedBuilding)
	{
		const auto& b = mission.buildings[*selectedBuilding];
		if (Contains(BuildingLabel(BuildingBox(b),StructureName(b.type)),cursor)) return selectedBuilding;
	}
	return picked;
}

simplegl::Rect Game::BuildingLabel(simplegl::Rect box, std::string_view name) const
{
	const float right = Width();
	if (box.width==0 || box.x+box.width<=0 || box.x>=right || box.y+box.height<=57) return {};
	const float bottom = FieldBottom();
	if (box.y>=bottom) return {};
	// Picking may run before the first frame bakes the font atlas.
	const float textWidth = label.face ? label.Width(name) : 10*float(name.size());
	const float width = std::max(64.f,textWidth+22);
	// Keep the name on the field even when the roof is behind the top
	// strip or the camera cuts through one side of the selection.
	const float x = std::clamp(box.x+(box.width-width)*.5f,4.f,std::max(4.f,right-width-4));
	const float y = box.y<97 && box.y+box.height<=bottom-32 ? box.y+box.height+4 : box.y-36;
	return {x,std::clamp(y,61.f,bottom-28),width,24};
}

const ProductionSite* Game::PickSite(Vec2 cursor) const
{
	const auto& army = mission.armies[mission.Side()];
	const ProductionSite* closest = nullptr;
	const ProductionSite* tag = nullptr;
	float best = 1e6f;
	for (const auto& site : army.sites)
	{
		if (!site.built) continue;
		const auto box = BuildingBox(mission.buildings[site.building],&site);
		if (!Contains(box,cursor))
		{
			if (!closest && Selected(site) && Contains(BuildingLabel(box,site.Name()),cursor)) tag = &site;
			continue;
		}
		const auto p = Project(site.point);
		const float d = std::hypot(cursor.x-p.x,cursor.y-p.y);
		if (d<best) { closest = &site; best = d; }
	}
	return closest ? closest : tag;
}

Construction Game::WallPlan(Vec3 end) const
{
	const unsigned side = debug.Building() ? debug.side : mission.Side();
	const bool wire = debug.Building() ? debug.Card().type==Structure::WirePost : placement==Structure::WirePost;
	if (wire)
	{
		auto job = mission.PlanWire(side,wallStart.value_or(end),end);
		if (!wallStart || *wallStart==Snap(end,Structure::WirePost)) job.turns = rotation;
		return job;
	}
	return mission.PlanWall(side,wallStart.value_or(end),end,rotation);
}

Construction Game::PlacementPlan(Vec3 point) const
{
	const auto type = debug.Building() ? debug.Card().type : placement.value();
	if (type==Structure::Wall || type==Structure::WirePost) return WallPlan(point);
	if (type==Structure::Door)
	{
		const unsigned side = debug.Building() ? debug.side : mission.Side();
		// At a low camera angle a click on a bag lands behind the wall
		// on the ground plane. Pick the projected wall in that case.
		if (!mission.walls.Friendly(Snap(point,type),side))
		{
			const auto cursor = Project(map.yard.Surface(point));
			float nearest = 1e6f;
			for (const auto& b : mission.buildings)
			{
				if (!b.Ready() || unsigned(b.side)!=side || b.type!=Structure::Wall ||
					!Contains(BuildingBox(b),cursor)) continue;
				const auto q = Project(b.point+Vec3{0,b.Height()*.5f,0});
				const float d = std::hypot(cursor.x-q.x,cursor.y-q.y);
				if (d<nearest) { nearest = d; point = b.point; }
			}
		}
		return mission.PlanDoor(side,point);
	}
	return {type,map.yard.Surface(Snap(point,type)),rotation,0,1,debug.Building() ? debug.side : mission.Side()};
}
