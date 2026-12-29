#include "game.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <string_view>

using simplegl::Vec2;
using simplegl::Vec3;
using Phase = Mission::Phase;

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

void Game::FocusSelection()
{
	// Keep the center of a squad visible when a second tap finds it
	// spread along a road. Fit the points between the two HUD strips.
	const auto visit = [&](auto each) {
		if (selectedProject) each(mission.projects.at(selectedProject).point);
		else if (!factories.empty())
		{
			for (const auto* site : factories) each(site->point);
		}
		else if (selectedBuilding) each(mission.buildings[*selectedBuilding].point);
		else
			for (const auto& unit : std::span(mission.roster).subspan(unsigned(First()),Mission::teamSize))
				if (unit.selected && unit.Alive()) each(unit.Position());
	};
	Vec3 sum{};
	unsigned count = 0;
	visit([&](Vec3 point){ sum = sum+point; ++count; });
	if (!count) return;
	strategy.Stop();
	strategy.center = sum*(1.f/float(count));
	strategy.Clamp();
	float zoom = std::min(65.f,strategy.zoom);
	const float halfWidth = Width()*.45f;
	visit([&](Vec3 point) {
		const auto offset = point-strategy.center;
		const float horizontal = std::abs(dot(offset,strategy.right))/halfWidth;
		const float vertical = std::abs(dot(offset,strategy.up))/190;
		const float depth = StrategyCamera::focal*std::max(horizontal,vertical)-dot(offset,strategy.direction);
		zoom = std::max(zoom,2*depth/StrategyCamera::lens);
	});
	strategy.targetZoom = std::min(zoom,strategy.Overview());
	strategy.anchor = {};
}

void Game::UpdateCamera(float dt)
{
	if (dragging || minimap.dragging || strategy.drag==StrategyCamera::Drag::Pan) return;
	const bool* keys = SDL_GetKeyboardState(nullptr);
	auto axis = [&](int a,int b) { return float(keys[a]-keys[b]); };
	strategy.Orbit(axis(SDL_SCANCODE_RIGHT,SDL_SCANCODE_LEFT)*dt*2,
		axis(SDL_SCANCODE_UP,SDL_SCANCODE_DOWN)*dt);
	strategy.Update(dt,{axis(SDL_SCANCODE_D,SDL_SCANCODE_A),axis(SDL_SCANCODE_W,SDL_SCANCODE_S)});
}

int Game::Pick(Vec2 p, int side) const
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
		const float d = std::hypot(p.x-pos.x,p.y-pos.y+4)/std::max(12.f,(member.tank ? member.tank->spec.clearance : 1.2f)*scale);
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

void Game::OrderAt(Vec3 point, int focus, int structure, bool fromMap)
{
	// A tactical click fixes a destination, even on a moving enemy. Never
	// turn an attack-move into a pursuit or a patrol into an escort.
	const bool append = SDL_GetModState() & SDL_KMOD_SHIFT;
	const auto move = append ? Action::QueueMove : Action::Move;
	if (groundOrder!=Action::Move)
	{
		const auto action = append && groundOrder==Action::AttackMove ? Action::QueueAttackMove : groundOrder;
		Submit({action,-1,-1,0,point.x,point.z});
		groundOrder = Action::Move;
		return;
	}
	if (focus<0 && structure<0)
	{
		const auto radius = fromMap ? 4/minimap.scale : FieldDrop::reach;
		if (const auto* drop = mission.DropAt(mission.Side(),point,radius))
		{
			Submit({move,-1,-1,0,drop->point.x,drop->point.z});
			return;
		}
	}
	if (focus<0 && structure<0 && std::ranges::any_of(mission.roster,[](const auto& u){
		return u.selected && u.Alive() && u.tank && u.tank->Collector();
	}))
	{
		const int source = fromMap ? 0 : PickStock(Project(point));
		int building = -1;
		bool headquarters = false;
		for (unsigned i=0;i<mission.buildings.size();++i)
		{
			const auto& b = mission.buildings[i];
			if (!b.Ready() || b.side!=int(mission.Side()) || (b.type!=Structure::Depot && b.type!=Structure::HQ)) continue;
			if (std::hypot(b.point.x-point.x,b.point.z-point.z)>=b.Radius()+3) continue;
			if (b.AcceptsCargo(mission.Side())) { building = int(i); break; }
			headquarters = true;
		}
		if (headquarters && building<0 && !source)
		{
			mission.Notify("Unload at a resource depot");
			return;
		}
		if (source || building>=0) { Submit({Action::Haul,source,building}); return; }
	}
	if (focus<0 && structure<0 && mission.Builder(mission.Side()))
	{
		if (const int id = PickProject(point))
		{
			Submit({append ? Action::QueueAssist : Action::Assist,id});
			return;
		}
	}
	Submit({focus<0 && structure<0 ? move : Action::Move,focus,structure,0,point.x,point.z});
}

int Game::SelectedOperator() const
{
	if (mission.Observing() || !mission.Strategic() || !factories.empty() || selectedBuilding || selectedProject) return -1;
	int id = -1;
	for (int i=First();i<First()+Mission::teamSize;++i)
	{
		const auto& u = mission.roster[unsigned(i)];
		if (!u.selected || !u.Alive()) continue;
		if (id>=0 || u.pilot || !mission.Operator(i)) return -1;
		id = i;
	}
	return id;
}

// Ctrl-click gathers visible peers between the HUD strips. Always include
// the original target, even if only part of its model is visible.
static bool OnField(const Game& game, Vec3 point, float width)
{
	const auto p = game.strategy.Project(point,width);
	return p.x>=0 && p.x<width && p.y>=57 && p.y<536 &&
		!(game.ChartVisible() && game.minimap.Contains(p)) && !game.GroupAt(p);
}

void Game::SelectProducers(Facility type, bool extend, const ProductionSite* clicked)
{
	const auto& sites = mission.armies[mission.Side()].sites;
	const auto matches = [type](const auto& site){ return site.type==type && site.built; };
	if (!std::ranges::any_of(sites,matches))
	{
		// Keep the current squad or blueprint when that line is unavailable.
		mission.Notify(std::string("No completed ")+siteNames[unsigned(type)]);
		return;
	}

	ClearBuildingSelection(extend);
	dragging = false;
	wallStart.reset();
	placement = Placement::None;
	for (auto& u : mission.roster) u.selected = false;
	mission.noticeTime = 0;

	// Keyboard shortcuts reach every base. Orders still use the ordinary
	// factory selection, including local upgrades and per-site queues.
	const float width = Width();
	for (const auto& site : sites)
	{
		if (!matches(site) || (clicked && &site!=clicked && !OnField(*this,site.point,width))) continue;
		if (!extend || !Selected(site)) factories.push_back(&site);
	}
	if (!clicked && !extend && type==Facility::HQ) FocusSelection();
}

void Game::SelectType(int exemplar, bool extend)
{
	ClearBuildingSelection();
	auto team = std::span(mission.roster).subspan(unsigned(First()),Mission::teamSize);
	auto& source = mission.roster[unsigned(exemplar)];
	int count = 0;
	for (auto& u : team)
	{
		u.selected = extend && u.selected && u.Alive() && !u.Passenger();
		count += u.selected;
	}
	const float width = Width();
	bool full = false;
	const auto include = [&](SquadMember& unit) {
		if (unit.selected) return;
		if (count==Mission::squadLimit) { full = true; return; }
		unit.selected = true;
		++count;
	};
	include(source);
	for (auto& unit : team)
	{
		if (!unit.Alive() || unit.Passenger() || unit.selected || bool(source.tank)!=bool(unit.tank)) continue;
		if (source.tank ? source.tank->kind!=unit.tank->kind : source.Actor().rank!=unit.Actor().rank) continue;
		if (OnField(*this,unit.Position(),width)) include(unit);
	}
	if (full) mission.Notify("Squad full   /   64 units");
	else
	{
		const auto name = source.tank ? source.tank->spec.name : Spec(source.Actor().rank).name;
		mission.Notify(std::string(name)+"   /   "+std::to_string(count)+" selected");
	}
	if (source.selected && !source.pilot && !source.tank) source.soldier->Respond(double(mission.ticks)/60);
}

void Game::DebugSpawn(Vec3 point)
{
	auto& m = mission;
	if (!DebugAllowed() || !debug.open || !m.Strategic() || m.phase!=Phase::Live) return;
	if (debug.Building())
	{
		const auto plan = PlacementPlan(point);
		if (const auto* reason = m.InstantBuildError(plan)) { m.Notify(reason); return; }
		for (unsigned i=0;i<plan.sections;++i)
			m.Construct(plan.side,plan.type,plan.Section(map,i),plan.turns);
		if (debug.Card().upgraded)
			m.armies[plan.side].FindSite(m.buildings.size()-1)->level = 2;
		m.RefreshRoutes();
		if (plan.type!=Structure::HQ) m.Notify(std::string(debug.Card().name)+" placed");
		return;
	}
	const auto order = debug.Order(debug.index);
	if (m.armies[debug.side].eliminated) { m.Notify("Team eliminated"); return; }
	if (!m.armies[debug.side].HasSlot()) { m.Notify("Unit slots full"); return; }
	const auto& grid = order.vehicle ? m.tracks : map.navigation;
	const int cell = grid.Index(point);
	const auto at = grid.Position(cell);
	const auto pass = order.vehicle ? VehicleAccess(Team(debug.side),*order.vehicle) : Access(Team(debug.side));
	if (!map.yard.Contains(point) || grid.Blocked(unsigned(cell),pass) ||
		!m.YardClear(at,order.vehicle ? fleet[unsigned(*order.vehicle)].clearance : 1.f))
	{
		m.Notify("Choose clear ground");
		return;
	}
	m.Deploy(debug.side,order,at,at);
}

void Game::ToggleControl(int index)
{
	auto& m = mission;
	damageFlash = 0;
	if (m.Strategic())
	{
		if (index<0 && selectedBuilding && Defense(m.buildings[*selectedBuilding].type))
		{
			Submit({Action::TakeDefense,int(*selectedBuilding)});
			return;
		}
		if (index < 0)
			for (int i = First(); i < First()+Mission::teamSize; ++i)
				if (m.roster[unsigned(i)].selected && m.roster[unsigned(i)].Alive()) { index = i; break; }
		// An empty selection used to submit an invalid index. Default to Sarge
		// or the first available unit, without displacing another human.
		if (index<0)
		{
			for (int i=First();i<First()+Mission::teamSize;++i)
			{
				const auto& unit = m.roster[unsigned(i)];
				if (unit.Alive() && !unit.pilot && unit.soldier->facility<0) { index = i; break; }
			}
			if (index<0) { m.Notify("No unit available"); return; }
		}
		Submit({Action::Take,index});
	}
	else Submit({Action::Release});
}

void Game::SyncControl()
{
	touch = {};
	auto& m = mission;
	auto& player = m.Local();
	if (m.PlayerRole(m.localSlot)==Role::Soldier)
	{
		for (auto& unit : m.roster) unit.selected = false;
		blockFire = true;
	}
	vehicle = player.controlled<0 ? nullptr : m.roster[unsigned(player.controlled)].tank;
	lookYaw = player.yaw;
	lookPitch = player.pitch;
	lastInput = {Action::Input,-1};
	advanceUntil = 0;
	placement = Placement::None;
	ClearBuildingSelection();
	minimap.dragging = dragging = shotRequested = false;
	strategy.Stop();
}

std::optional<MeltOffer> Game::SelectedMelt()
{
	if (dragging || debug.open || placement!=Placement::None || mission.Observing()) return {};
	if (factories.size()==1) return mission.MeltValue(mission.Side(),factories.front()->building);
	if (selectedBuilding) return mission.MeltValue(mission.Side(),*selectedBuilding);
	return {};
}

void Game::RequestMelt()
{
	if (const auto offer = SelectedMelt())
	{
		Submit({Action::Melt,int(offer->building)});
		ClearBuildingSelection();
	}
	else mission.Notify("Melt needs one unoccupied building other than HQ");
}

void Game::ClearBuildingSelection(bool keepFactories)
{
	groundOrder = Action::Move;
	targetingCall = -1;
	selectedProject = 0;
	if (!keepFactories) factories.clear();
	selectedBuilding.reset();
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

static bool Contains(simplegl::Rect box, Vec2 p)
{
	return box.width>0 && p.x>=box.x && p.x<=box.x+box.width && p.y>=box.y && p.y<=box.y+box.height;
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
		if (Contains({p.x-24,p.y-2,48,11},cursor) ||
			Contains(BuildingBox({job.point,int(job.side),job.type,job.turns}),cursor)) return id;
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
	return picked;
}

bool Game::ShowSiteLabel(const ProductionSite& site) const
{
	if (site.type==Facility::HQ && !mission.armies[mission.Side()].HasBarracks()) return true;
	return strategy.zoom<100 && (strategy.pitch>.4f || Selected(site));
}

simplegl::Rect Game::SiteLabel(const ProductionSite& site, simplegl::Rect box) const
{
	if (box.width==0) return {};
	const float shift = strategy.zoom<100 ? 0.f : site.type==Facility::HQ ? -42.f : 50.f;
	// Picking is valid before the first frame has baked its font atlas.
	// Fixed label widths also keep the hit area stable as DPI changes.
	const float width = site.type==Facility::HQ && site.level==1 ? 72.f : site.Upgraded() ? 168.f : 108.f;
	const float y = box.y<86 && box.y+box.height<506 ? box.y+box.height+4 : box.y-29;
	return {box.x+box.width*.5f+shift-width*.5f,y,width,24};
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
			if (!closest && Contains(SiteLabel(site,box),cursor) && ShowSiteLabel(site)) tag = &site;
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
	const auto type = debug.Building() ? debug.Card().type : PlacementType();
	if (type==Structure::WirePost)
	{
		auto job = mission.PlanWire(side,wallStart.value_or(end),end);
		if (!wallStart || *wallStart==Snap(end,type)) job.turns = rotation;
		return job;
	}
	return mission.PlanWall(side,wallStart.value_or(end),end,rotation);
}

Construction Game::PlacementPlan(Vec3 point) const
{
	const auto type = debug.Building() ? debug.Card().type : PlacementType();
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

void Game::DebugClick(bool pressed, bool right)
{
	if (!DebugAllowed()) return;
	if (right)
	{
		if (!wallStart) debug.open = false;
		wallStart.reset();
		return;
	}
	const bool onGround = mouse.y>=57 && mouse.y<536 && !debug.Contains(mouse);
	if (!pressed)
	{
		if (wallStart && onGround) DebugSpawn(Unproject(mouse));
		wallStart.reset();
		return;
	}
	if (onGround)
	{
		const auto point = Unproject(mouse);
		if (debug.Building() && (debug.Card().type==Structure::Wall || debug.Card().type==Structure::WirePost))
			wallStart = Snap(point,debug.Card().type);
		else DebugSpawn(point);
		return;
	}
	if (!debug.Contains(mouse)) return;
	const float x = mouse.x-DebugMenu::left;
	if (mouse.y>=142 && mouse.y<173)
		debug.side = std::min(unsigned(x/DebugMenu::TeamWidth(mission.armies.size())),unsigned(mission.armies.size()-1));
	else if (mouse.y>=176 && mouse.y<207)
	{
		debug.tab = DebugMenu::Tab(unsigned(x/DebugMenu::tabWidth));
		debug.index = rotation = 0;
	}
	else if (mouse.y>=501)
	{
		for (unsigned i=0;i<std::size(DebugMenu::rates);++i)
			if (Contains(DebugMenu::SpeedBox(i),mouse)) { debug.speed = i; break; }
	}
	else if (mouse.y>=461 && mouse.y<498 && !mission.armies[debug.side].eliminated)
	{
		const bool power = x>=DebugMenu::width/2;
		Grant(debug.side,power);
	}
	else
	{
		for (unsigned i=0;i<debug.Count();++i)
			if (Contains(debug.Box(i),mouse)) { debug.index = i; break; }
	}
}

Game::RepairMode Game::SelectedRepairMode() const
{
	bool on = false, off = false;
	for (const auto& u : std::span(mission.roster).subspan(unsigned(First()),Mission::teamSize))
		if (u.selected && u.Alive() && !u.pilot && u.tank && u.tank->Builder())
		{
			if (u.autoRepair && !u.order.hold) on = true;
			else off = true;
		}
	return on && off ? RepairMode::Mixed : on ? RepairMode::On : RepairMode::Off;
}

std::span<const Game::TacticalCard> Game::Tactics() const
{
	// Drawing and picking share the cards. Static defenses and support
	// buildings have different orders from mobile squads.
	static constexpr TacticalCard squad[]{
		{Tactic::Advance,"Attack move","F"},
		{Tactic::Patrol,"Patrol","P"},
		{Tactic::Hold,"Hold","H"},
		{Tactic::Possess,"Possess","Tab"},
		{Tactic::Builders,"Builders","7"}
	};
	static constexpr TacticalCard gun[]{
		{Tactic::Hold,"Auto fire","H"}, squad[3], squad[4]
	};
	static constexpr TacticalCard support[]{
		{Tactic::Army,"Army","Q"},
		{Tactic::Trucks,"Trucks","8"}, squad[4]
	};
	if (!selectedBuilding) return squad;
	if (Defense(mission.buildings[*selectedBuilding].type)) return gun;
	return support;
}

void Game::ChooseTactic(Tactic tactic)
{
	const auto previous = groundOrder;
	groundOrder = Action::Move;
	switch (tactic)
	{
	case Tactic::Advance:
	case Tactic::Patrol:
	{
		if (selectedBuilding || selectedProject) return;
		if (!factories.empty() && (tactic==Tactic::Patrol ||
			std::ranges::all_of(factories,[](const auto* site) { return site->type==Facility::HQ; }))) return;
		const auto next = tactic==Tactic::Advance ? Action::AttackMove : Action::Patrol;
		placement = Placement::None;
		wallStart.reset();
		targetingCall = -1;
		if (previous!=next) groundOrder = next;
		break;
	}
	case Tactic::Hold:
		if (selectedBuilding && Defense(mission.buildings[*selectedBuilding].type))
			Submit({Action::FocusDefense,int(*selectedBuilding)});
		else Submit({Action::Hold});
		break;
	case Tactic::Possess: ToggleControl(); break;
	case Tactic::Builders: CommandAction(10); break;
	case Tactic::Army: SelectGroup(0); break;
	case Tactic::Trucks: SelectGroup(8,GroupAction::Automatic); break;
	}
}

void Game::CommandAction(int button)
{
	// Possession needs the current building selection, including on LAN.
	if (button==5) { ToggleControl(); return; }
	if (button==repairButton)
	{
		if (mission.Builder(mission.Side()))
			Submit({Action::AutoRepair,int(SelectedRepairMode()!=RepairMode::On)});
		return;
	}
	rotation = 0;
	wallStart.reset();
	ClearBuildingSelection();
	placement = Placement::None;
	switch (button)
	{
	case 0: placement = Placement::Depot; break;
	case 1: placement = Placement::Clinic; break;
	case 15: placement = Placement::AmmoTent; break;
	case 6: placement = Placement::Garage; break;
	case 7: placement = Placement::Airfield; break;
	case 8: placement = Placement::Barracks; break;
	case 9: placement = Placement::Turret; break;
	case 11: placement = Placement::Tower; break;
	case 12: placement = Placement::Pillbox; break;
	case 13: placement = Placement::Wall; break;
	case 17: placement = Placement::Door; break;
	case 18: placement = Placement::Radar; break;
	case 19: placement = Placement::WirePost; break;
	case 10:
		SelectGroup(7,GroupAction::Automatic);
		if (!mission.armies[mission.Side()].builders) mission.Notify("Select HQ and train a bulldozer");
		break;
	}
	if (placement!=Placement::None && !mission.Builder(mission.Side()))
	{
		placement = Placement::None;
		mission.Notify("Train a bulldozer at HQ and select it to build");
	}
	else if (placement!=Placement::None)
	{
		if (const auto* lock = mission.armies[mission.Side()].Requirement(PlacementType()))
		{
			placement = Placement::None;
			mission.Notify(lock);
		}
	}
}

// Keep one local player. Only the commander mask and team affiliation
// change. No army, vehicle or production queue is recreated.
void Game::SwitchTeam(unsigned side)
{
	auto& m = mission;
	if (!DebugAllowed() || side>m.armies.size()) return;
	const bool observe = side==m.armies.size();
	if (!observe && m.armies[side].eliminated) { m.Notify("Team eliminated"); return; }
	auto& player = m.Local();
	m.Release(player);
	const auto previous = m.Side();
	for (auto& member : m.roster) member.selected = false;
	SyncControl();
	flight = {};
	damageFlash = 0;
	debug.open = false;
	wallStart.reset();
	productionTargets[m.localSlot].clear();
	m.alarm = {};
	SDL_SetWindowRelativeMouseMode(window,false);
	if (!observe)
	{
		player.team = Team(side);
		player.character.set_collision_groups(Access(player.team));
		debug.side = side;
		strategy.center = map.Home(side);
		strategy.targetZoom = 96;
		strategy.Clamp();
	}
	m.SetParticipants(observe ? 0u : 1u<<side);
	if (!m.Human(previous)) m.commanders[previous].nextThink = m.ticks;
	if (!observe) SelectGroup(1);
	m.Notify(observe ? "All teams under AI control" : std::string("Commanding ")+teamNames[side]);
}

bool Game::MissionEvent(const SDL_Event& event)
{
	auto& m = mission;
	const bool key = event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat;
	const bool click = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
	const auto code = key ? event.key.scancode : SDL_SCANCODE_UNKNOWN;
	if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED || code == SDL_SCANCODE_F11)
		return false;
	if (event.type==SDL_EVENT_WINDOW_MOVED || event.type==SDL_EVENT_WINDOW_RESIZED ||
		event.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
	{
		// A fullscreen change can move a stationary pointer across the HUD
		// without a motion event. SDL's cached X11 position can still be
		// relative to the old window until the pointer moves again.
		int w,h;
		if (!SDL_GetWindowRelativeMouseMode(window) && SDL_GetWindowSize(window,&w,&h) && h>0)
		{
			float x,y;
			int sx,sy;
			if (std::string_view(SDL_GetCurrentVideoDriver())=="x11" && SDL_GetWindowPosition(window,&sx,&sy))
			{
				SDL_GetGlobalMouseState(&x,&y);
				x -= float(sx);
				y -= float(sy);
			}
			else SDL_GetMouseState(&x,&y);
			mouse = {x*640/float(h),y*640/float(h)};
		}
		return true;
	}
	if (pauseOpen && session.browser.Visible())
	{
		session.browser.Event(session,event,this);
		return true;
	}
	if (DebugAllowed() && !m.Finished() && code>=SDL_SCANCODE_F1 && code<=SDL_SCANCODE_F5)
	{
		const bool all = code==SDL_SCANCODE_F5;
		const unsigned side = all ? unsigned(m.armies.size()) :
			unsigned(code-SDL_SCANCODE_F1)+(event.key.mod&SDL_KMOD_SHIFT ? 4u : 0u);
		if (!all && side>=m.armies.size()) return true;
		SwitchTeam(side);
		return true;
	}
	if (code==SDL_SCANCODE_F9 && !multiplayer.Client() && !m.Finished()) { Save(); return true; }
	if (code==SDL_SCANCODE_F10 && !multiplayer.Online()) { Load(); return true; }
	if (pauseOpen)
	{
		PauseEvent(event);
		return true;
	}
	if (event.type==SDL_EVENT_WINDOW_FOCUS_LOST)
	{
		wallStart.reset();
		strategy.Stop();
		minimap.dragging = dragging = false;
		if (!multiplayer.Online() && m.phase==Phase::Live) OpenPause();
		return true;
	}
	if (m.Finished())
	{
		debrief.Handle(*this,event);
		return true;
	}
	if (code==SDL_SCANCODE_F12 && !multiplayer.Online())
	{
		session.training = !session.training;
		return true;
	}
	if (key && DebugAllowed())
	{
		const bool slower = code==SDL_SCANCODE_MINUS || code==SDL_SCANCODE_KP_MINUS;
		const bool faster = code==SDL_SCANCODE_EQUALS || code==SDL_SCANCODE_KP_PLUS;
		if (slower || faster)
		{
			if (slower && debug.speed>0) --debug.speed;
			if (faster && debug.speed+1<std::size(DebugMenu::rates)) ++debug.speed;
			return true;
		}
	}
	if (code==SDL_SCANCODE_F6 && DebugAllowed() && !flight.Active())
	{
		if (!m.Strategic()) { m.Notify("Tab to command, then F6"); return true; }
		minimap.dragging = false;
		debug.open = !debug.open;
		wallStart.reset();
		rotation = 0;
		placement = Placement::None;
		dragging = false;
		strategy.Stop();
		return true;
	}
	if (debug.open && code==SDL_SCANCODE_ESCAPE) { debug.open=false; wallStart.reset(); return true; }
	if (code==SDL_SCANCODE_ESCAPE && groundOrder!=Action::Move) { groundOrder = Action::Move; return true; }
	if (code==SDL_SCANCODE_ESCAPE && targetingCall>=0) { targetingCall = -1; return true; }
	if (code == SDL_SCANCODE_ESCAPE)
	{
		OpenPause();
		return true;
	}
	const bool soldier = m.PlayerRole(m.localSlot)==Role::Soldier;
	const bool browsing = soldier && m.Strategic();
	const bool spectating = m.Observing() || m.armies[m.Side()].eliminated;
	if (code==(DebugAllowed() ? SDL_SCANCODE_F8 : SDL_SCANCODE_F4) && m.Strategic())
	{
		minimap.enabled = !minimap.enabled;
		minimap.dragging = false;
		return true;
	}
	if (spectating && key && code!=SDL_SCANCODE_HOME && code!=SDL_SCANCODE_M &&
		!(debug.open && debug.Building() && code==SDL_SCANCODE_R)) return true;
	if (browsing && key && code!=SDL_SCANCODE_TAB && code!=SDL_SCANCODE_C &&
		code!=SDL_SCANCODE_SPACE && code!=SDL_SCANCODE_HOME && code!=SDL_SCANCODE_M) return true;
	// G alone builds a depot in RTS. In the field keep Ctrl free for landing.
	const bool mark = code==SDL_SCANCODE_G && (!m.Strategic() || (event.key.mod & SDL_KMOD_CTRL));
	if ((mark || code==SDL_SCANCODE_BACKSPACE) && !debug.open && !flight.Active())
	{
		if (soldier) m.Notify("Only the commander can mark");
		else if (mark) PlaceMarker();
		else if (m.TeamMarker()) Submit({Action::Mark,0});
		return true;
	}
	if (code==SDL_SCANCODE_X && !debug.open && !flight.Active())
	{
		const auto kind = (event.key.mod & SDL_KMOD_CTRL) ? Trap::Tacks :
			(event.key.mod & SDL_KMOD_SHIFT) ? Trap::Glue : Trap::Mine;
		Submit({Action::Plant,int(kind)});
		return true;
	}
	if (code == SDL_SCANCODE_TAB) { debug.open=false; wallStart.reset(); ToggleControl(); return true; }
	if (!m.Strategic())
	{
		if (!soldier && !m.Local().defense && key && !flight.Active())
		{
			if ((event.key.mod & SDL_KMOD_ALT) && code>=SDL_SCANCODE_1 && code<=SDL_SCANCODE_9)
			{
				const auto keyNumber = 1+unsigned(code-SDL_SCANCODE_1);
				SelectGroup(keyNumber);
				m.Notify("Squad "+std::to_string(keyNumber)+"   /   "+std::to_string(FieldSquad().Count())+" ready");
				return true;
			}
			if (code==SDL_SCANCODE_Q) { Signal(FieldOrder::Follow); return true; }
			if (code==SDL_SCANCODE_F) { Signal(FieldOrder::Advance); return true; }
			if (code==SDL_SCANCODE_H) { Signal(FieldOrder::Hold); return true; }
		}
		if (code == SDL_SCANCODE_0 || (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_9))
		{
			if (!vehicle && m.Operator(m.Local().controlled))
			{
				const int id = m.Local().controlled;
				if (code==SDL_SCANCODE_0)
				{
					if (const auto* call = m.armies[m.Side()].PendingCall(id))
						Submit({Action::CancelCall,int(call->power),id});
				}
				else if (code<=SDL_SCANCODE_3) Submit({Action::PrepareCall,code-SDL_SCANCODE_1,id});
			}
			else if (m.Local().rank==Rank::Sarge && (!vehicle || m.roster[unsigned(m.Local().controlled)].Seat()>=2))
				Submit({Action::Equip,code==SDL_SCANCODE_0 ? 0 : 1+code-SDL_SCANCODE_1});
			return true;
		}
		if (code == SDL_SCANCODE_E)
		{
			Submit({Action::Board});
			return true;
		}
		return code == SDL_SCANCODE_F1 || code == SDL_SCANCODE_F2;
	}
	if (flight.Active()) return true;
	if (debug.open && key && code!=SDL_SCANCODE_HOME && code!=SDL_SCANCODE_SPACE &&
		!(debug.Building() && code==SDL_SCANCODE_R)) return true;
	const auto mods = key ? event.key.mod : SDL_GetModState();
	if (code>=SDL_SCANCODE_1 && code<=SDL_SCANCODE_9)
	{
		GroupShortcut(1+unsigned(code-SDL_SCANCODE_1),mods);
		return true;
	}
	if (key) recalledGroup = 0;
	if (key && (mods & SDL_KMOD_CTRL))
	{
		const bool extend = mods & SDL_KMOD_SHIFT;
		switch (code)
		{
		case SDL_SCANCODE_H: SelectProducers(Facility::HQ,extend); return true;
		case SDL_SCANCODE_N: SelectProducers(Facility::Barracks,extend); return true;
		case SDL_SCANCODE_V: SelectProducers(Facility::Garage,extend); return true;
		case SDL_SCANCODE_Y: SelectProducers(Facility::Airfield,extend); return true;
		default: break;
		}
	}
	switch (code)
	{
	case SDL_SCANCODE_DELETE:
		if (placement!=Placement::None || dragging) break;
		if (mods & SDL_KMOD_SHIFT) { RequestMelt(); break; }
		if (selectedProject)
		{
			Submit({Action::CancelSite,selectedProject});
			ClearBuildingSelection();
		}
		else if (factories.size()>1) m.Notify("Select one building to demolish");
		else if (!factories.empty() || selectedBuilding)
		{
			const auto index = !factories.empty() ? factories.front()->building : *selectedBuilding;
			Submit({Action::Demolish,int(index)});
			ClearBuildingSelection();
		}
		else Submit({Action::Delete});
		break;
	case SDL_SCANCODE_F2:
	case SDL_SCANCODE_F7:
		if (code==SDL_SCANCODE_F7 && !DebugAllowed()) break;
		LocateAttack();
		break;
	case SDL_SCANCODE_L: CommandAction(mods & SDL_KMOD_CTRL ? 19 : 13); break;
	case SDL_SCANCODE_B: CommandAction(17); break;
	case SDL_SCANCODE_M:
		strategy.Stop();
		strategy.center = map.yard.Surface({});
		strategy.targetZoom = 110;
		strategy.Clamp();
		break;
	case SDL_SCANCODE_N: CommandAction(8); break;
	case SDL_SCANCODE_V: CommandAction(6); break;
	case SDL_SCANCODE_Y: CommandAction(7); break;
	case SDL_SCANCODE_C:
		if (m.roster[unsigned(First())].Alive()) ToggleControl(First());
		else m.Notify("Sarge returns at HQ");
		break;
	case SDL_SCANCODE_F:
		if (m.Builder(m.Side())) CommandAction(repairButton);
		else ChooseTactic(Tactic::Advance);
		break;
	case SDL_SCANCODE_J: Submit({Action::Haul,0}); break;
	case SDL_SCANCODE_Z:
	{
		const int previous = SelectedOperator();
		for (int n=0;n<Mission::teamSize;++n)
		{
			const int next = First()+((previous<0 ? 0 : previous-First()+1)+n)%Mission::teamSize;
			if (!m.Operator(next) || m.roster[unsigned(next)].pilot) continue;
			ClearBuildingSelection();
			placement = Placement::None;
			for (int i=First();i<First()+Mission::teamSize;++i) m.roster[unsigned(i)].selected = i==next;
			FocusSelection();
			return true;
		}
		m.Notify("Train a radio operator at HQ 3");
		break;
	}
	case SDL_SCANCODE_Q: SelectGroup(0); break;
	case SDL_SCANCODE_HOME: strategy = {}; strategy.field = &map.yard.field; strategy.Clamp(); dragging = false; break;
	case SDL_SCANCODE_SPACE: FocusSelection(); break;
	case SDL_SCANCODE_R:
		if (placement!=Placement::None || debug.Building()) rotation = (rotation+((mods & SDL_KMOD_SHIFT) ? 3u : 1u))%4;
		else Train({});
		break;
	case SDL_SCANCODE_T: CommandAction(1); break;
	case SDL_SCANCODE_E: CommandAction(15); break;
	case SDL_SCANCODE_U: CommandAction(9); break;
	case SDL_SCANCODE_I: CommandAction(11); break;
	case SDL_SCANCODE_K: CommandAction(18); break;
	case SDL_SCANCODE_O: CommandAction(12); break;
	case SDL_SCANCODE_G: CommandAction(0); break;
	case SDL_SCANCODE_P: ChooseTactic(Tactic::Patrol); break;
	case SDL_SCANCODE_H: ChooseTactic(Tactic::Hold); break;
	default: break;
	}
	int w,h;
	SDL_GetWindowSize(window,&w,&h);
	if (h <= 0 || w <= 0) return true;
	using Drag = StrategyCamera::Drag;
	if (event.type == SDL_EVENT_MOUSE_MOTION)
	{
		if (strategy.drag==Drag::Orbit)
		{
			// Two-button steering splits the axes between yaw and travel.
			strategy.Orbit(event.motion.xrel*4.f/float(h),strategy.rightDown ? 0 : -event.motion.yrel*2.f/float(h));
			if (strategy.rightDown)
			{
				strategy.center = strategy.center-strategy.forward*(strategy.zoom*event.motion.yrel/float(h));
				strategy.Clamp();
			}
			return true;
		}
		auto prior = mouse;
		mouse = {event.motion.x*Width()/float(w),event.motion.y*640/float(h)};
		if (minimap.dragging) { ChartPan(mouse); return true; }
		if (strategy.rightDown && !strategy.rightDragged)
		{
			prior = strategy.rightStart;
			strategy.rightDragged = std::hypot(mouse.x-prior.x,mouse.y-prior.y)>5;
		}
		if (strategy.drag==Drag::Pan || strategy.rightDragged)
			strategy.Grab({prior.x-Width()/2,prior.y-320},{mouse.x-Width()/2,mouse.y-320});
		return true;
	}
	if (event.type == SDL_EVENT_MOUSE_WHEEL && !dragging && strategy.drag==Drag::None)
	{
		mouse = {event.wheel.mouse_x*Width()/float(w),event.wheel.mouse_y*640/float(h)};
		const float steps = event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y;
		if (GroupAt(mouse)) return true;
		if (ChartVisible() && minimap.Contains(mouse))
		{
			ChartPan(mouse);
			strategy.Wheel(steps,{});
			return true;
		}
		strategy.Wheel(steps,mouse.y>=57 && mouse.y<536 ? Vec2{mouse.x-Width()/2,mouse.y-320} : Vec2{});
		return true;
	}
	if (!click && event.type != SDL_EVENT_MOUSE_BUTTON_UP) return true;
	const Vec2 cursor{event.button.x*Width()/float(w),event.button.y*640/float(h)};
	if (minimap.dragging)
	{
		if (!click && event.button.button==SDL_BUTTON_LEFT) minimap.dragging = false;
		return true;
	}
	const bool press = click && !dragging && strategy.drag==Drag::None && !strategy.rightDown;
	if (press && !soldier && !spectating && !debug.open && !flight.Active() &&
		event.button.button==SDL_BUTTON_LEFT && (mods & SDL_KMOD_ALT))
	{
		mouse = cursor;
		PlaceMarker();
		return true;
	}
	if (press && (event.button.button==SDL_BUTTON_LEFT || event.button.button==SDL_BUTTON_RIGHT))
	{
		if (const auto number = GroupAt(cursor))
		{
			mouse = cursor;
			GroupShortcut(number,mods,event.button.button==SDL_BUTTON_RIGHT);
			return true;
		}
	}
	if (click) recalledGroup = 0;
	if (press && event.button.button==SDL_BUTTON_LEFT)
		if (auto slot = AlertAt(cursor))
		{
			mouse = cursor;
			LocateAttack(*slot);
			return true;
		}
	if (press && ChartVisible() && minimap.Contains(cursor))
	{
		mouse = cursor;
		if (event.button.button==SDL_BUTTON_LEFT)
		{
			minimap.dragging = true;
			ChartPan(mouse);
		}
		else if (event.button.button==SDL_BUTTON_RIGHT && !spectating && !browsing)
		{
			if (placement!=Placement::None) placement = Placement::None;
			else ChartOrder(mouse);
		}
		return true;
	}
	if (event.button.button==SDL_BUTTON_MIDDLE)
	{
		if (dragging) return true;
		strategy.velocity = {};
		strategy.targetZoom = strategy.zoom;
		strategy.rightDragged = strategy.rightDown;
		mouse = cursor;
		strategy.drag = !click ? Drag::None : (mods & SDL_KMOD_SHIFT) ? Drag::Pan : Drag::Orbit;
		return true;
	}
	// Defer the order until release so dragging never sends a command.
	const bool right = event.button.button==SDL_BUTTON_RIGHT;
	if (right)
	{
		if (click)
		{
			if (dragging) return true;
			strategy.rightDown = true;
			strategy.rightDragged = strategy.drag!=Drag::None;
			strategy.rightStart = mouse = cursor;
			return true;
		}
		if (!strategy.rightDown) return true;
		strategy.rightDown = false;
		if (strategy.rightDragged)
		{
			strategy.rightDragged = false;
			return true;
		}
	}
	if (strategy.drag!=Drag::None || strategy.rightDown) return true;
	mouse = right ? strategy.rightStart : cursor;
	const bool activate = click || right;
	if ((placement==Placement::Wall || placement==Placement::WirePost) && wallStart)
	{
		if (right)
		{
			wallStart.reset();
			placement = Placement::None;
			return true;
		}
		if (!click && event.button.button==SDL_BUTTON_LEFT)
		{
			if (mouse.y>=57 && mouse.y<536 && PickBuild(mouse,Width())<0 && !(ChartVisible() && minimap.Contains(mouse)))
			{
				const auto start = *wallStart;
				const auto end = Snap(Unproject(mouse),PlacementType());
				const auto delta = end-start;
				const auto plan = WallPlan(end);
				if (!m.Build(plan,true))
				{
					m.Notify(plan.sections ? "Check cells, sight, bulldozer and PLASTIK" :
						"Drag to extend the line");
					wallStart.reset();
					return true;
				}
				const bool append = touch.queue || (mods & SDL_KMOD_SHIFT);
				// Reconstruct the route on the authoritative tick. Another
				// player may already have paid for an endpoint by then.
				if (delta==Vec3{})
					Submit({append ? Action::QueueBuild : Action::Build,int(PlacementType()),int(rotation),0,start.x,start.z});
				else if (placement==Placement::WirePost)
					Submit({append ? Action::QueueWire : Action::Wire,int(delta.x)/cellSize,int(delta.z)/cellSize,0,start.x,start.z});
				else
					Submit({append ? Action::QueueWall : Action::Wall,int(delta.x)/cellSize,int(delta.z)/cellSize,0,start.x,start.z});
				if (!append) placement = Placement::None;
			}
			wallStart.reset();
			return true;
		}
	}
	if (debug.open)
	{
		if (right || event.button.button==SDL_BUTTON_LEFT) DebugClick(click,right);
		return true;
	}
	if (browsing && right) return true;
	if (spectating && (!click || event.button.button!=SDL_BUTTON_LEFT || mouse.y>=57)) return true;
	if (activate && mouse.y<57)
	{
		// The team strip doubles as a shortcut to each base. A ruined base
		// remains worth visiting for the PLASTIK left behind.
		for (unsigned side=0;side<m.armies.size();++side)
		{
			if (!Contains(HQBox(side,Width()),mouse)) continue;
			const auto& hq = m.armies[side].Headquarters();
			if (!m.KnowsHQ(side))
			{
				m.Notify("Scout this HQ first");
				return true;
			}
			if (event.button.button==SDL_BUTTON_LEFT)
			{
				strategy.Stop();
				strategy.center = map.Headquarters(Team(side));
				strategy.targetZoom = 88;
				strategy.Clamp();
			}
			else if (right && side!=m.Side() && hq.built && placement==Placement::None &&
				factories.empty() && !selectedBuilding && !selectedProject)
			{
				OrderAt(hq.point,-1,m.InView(hq.point) ? int(hq.building) : -1);
			}
			break;
		}
		return true;
	}
	if (browsing)
	{
		// Soldiers share camera controls but have a single possession target,
		// never a production selection, placement tool or order cursor.
		if (!click || event.button.button!=SDL_BUTTON_LEFT) return true;
		if (mouse.y>=536)
		{
			if (mouse.y>=576 && (Selection() || selectedBuilding)) ToggleControl();
			return true;
		}
		ClearBuildingSelection();
		const int id = Pick(mouse,0);
		for (auto& unit : m.roster) unit.selected = false;
		if (id>=0) m.roster[unsigned(id)].selected = true;
		else if (const auto b = PickBuilding(mouse); b && Defense(m.buildings[*b].type)) selectedBuilding = b;
		if (event.button.clicks>=2 && (id>=0 || selectedBuilding)) ToggleControl(id);
		return true;
	}
	if (click && event.button.button==SDL_BUTTON_LEFT && Contains(MeltButton(),mouse) && SelectedMelt())
	{
		if (event.button.clicks>=2) RequestMelt();
		else m.Notify("Select again to melt");
		return true;
	}
	if (activate && mouse.y>=536 && mouse.y<565) return true;
	const bool tools = activate && factories.empty() && m.Builder(m.Side());
	const int tool = tools ? PickBuild(mouse,Width()) : -1;
	if (activate && (mouse.y>=565 || tool>=0))
	{
		if (!factories.empty())
		{
			const ProductionMenu menu(factories);
			const int choice = menu.Pick(mouse,Width());
			if (choice<0) return true;
			const auto order = menu.cards[unsigned(choice)].order;
			if (right) FactoryOrder(Action::Cancel,order.Code());
			else if (event.button.button==SDL_BUTTON_LEFT) Train(order,mods & SDL_KMOD_SHIFT);
			return true;
		}
		if (const int id = SelectedOperator(); id>=0)
		{
			const int choice = PickAction(4,mouse,Width());
			if (choice<0) return true;
			if (choice==3) { if (!right) ToggleControl(id); return true; }
			const auto* call = m.armies[m.Side()].PendingCall(id);
			if (right)
			{
				if (call && int(call->power)==choice) Submit({Action::CancelCall,choice,id});
				targetingCall = -1;
			}
			else if (!call) Submit({Action::PrepareCall,choice,id});
			else if (int(call->power)!=choice) m.Notify("Right click your request to cancel it");
			else if (m.ticks<call->ready) m.Notify("Support is still preparing");
			else targetingCall = id;
			return true;
		}
		if (right) { ClearBuildingSelection(); placement = Placement::None; return true; }
		const int count = ActionCount();
		const int button = tools ? tool : PickAction(count,mouse,Width());
		if (button<0 || button>=count) return true;
		if (event.button.button!=SDL_BUTTON_LEFT) return true;
		if (m.Builder(m.Side()))
		{
			CommandAction(buildMenu[button].action);
		}
		else ChooseTactic(Tactics()[unsigned(button)].tactic);
		return true;
	}
	if (activate && targetingCall>=0)
	{
		const auto* call = m.armies[m.Side()].PendingCall(targetingCall);
		if (!right && call && SelectedOperator()==targetingCall)
		{
			const auto at = Unproject(mouse);
			if (!map.yard.Contains(at,1) || !m.vision[m.Side()].Visible(at))
			{
				m.Notify("Target visible ground");
				return true;
			}
			Submit({Action::LaunchCall,int(call->power),targetingCall,{},at.x,at.z});
		}
		targetingCall = -1;
		return true;
	}
	if (activate && placement != Placement::None)
	{
		if (event.button.button == SDL_BUTTON_LEFT)
		{
			const auto point = placement==Placement::Door ? PlacementPlan(Unproject(mouse)).point : Unproject(mouse);
			if (placement==Placement::Wall || placement==Placement::WirePost)
			{
				wallStart = Snap(point,PlacementType());
				return true;
			}
			const auto type = PlacementType();
			if (!m.Build(int(m.Side()),point,type,true,{},rotation))
			{
				const auto* reason = m.FootprintError(int(m.Side()),point,type);
				m.Notify(reason ? reason : "No open position for a bulldozer");
				return true;
			}
			const bool append = touch.queue || (mods & SDL_KMOD_SHIFT);
			Submit({append ? Action::QueueBuild : Action::Build,int(type),int(rotation),0,point.x,point.z});
			if (append) return true;
		}
		placement = Placement::None;
		return true;
	}
	if (right)
	{
		// At a low tilt a click may be over sky. Only a visible target or
		// a point inside the battlefield can receive a command.
		const auto point = Unproject(mouse);
		const bool onMap = std::max(std::abs(point.x),std::abs(point.z))<=strategy.extent;
		if (!factories.empty())
		{
			const int leader = Pick(mouse,0);
			if (onMap || leader>=0) RallyAt(point,leader);
		}
		else if (selectedBuilding && Defense(m.buildings[*selectedBuilding].type))
		{
			if (const auto target = PickBuilding(mouse,true))
				Submit({Action::FocusDefense,int(*selectedBuilding),int(*target)});
			else ClearBuildingSelection();
		}
		else if (selectedBuilding || selectedProject) ClearBuildingSelection();
		else if (const int id=PickProject(mouse); id && groundOrder==Action::Move && m.Builder(m.Side()))
			Submit({mods & SDL_KMOD_SHIFT ? Action::QueueAssist : Action::Assist,id});
		else if (const auto target = PickBuilding(mouse,true))
			OrderAt(m.buildings[*target].point,-1,int(*target));
		else if (const int ally = Pick(mouse,0); groundOrder==Action::Move && ally>=0 && !m.roster[unsigned(ally)].selected)
			Submit({Action::Escort,ally});
		else if (const int enemy = Pick(mouse,1); enemy>=0)
			OrderAt(m.roster[unsigned(enemy)].Position(),enemy);
		else if (const auto* drop = PickKit(mouse); drop && groundOrder==Action::Move) OrderAt(drop->point,-1);
		else if (onMap) OrderAt(point,-1);
		return true;
	}
	if (event.button.button != SDL_BUTTON_LEFT) return true;
	if (click)
	{
		const int id = Pick(mouse,0);
		const bool possess = event.button.clicks>=2 && !(mods & SDL_KMOD_CTRL);
		const auto building = possess ? PickBuilding(mouse) : std::nullopt;
		if (building && Defense(m.buildings[*building].type))
			Submit({Action::TakeDefense,int(*building)});
		else if (possess && id>=0 && !PickSite(mouse) && !building) ToggleControl(id);
		else { strategy.Stop(); dragStart = mouse; dragging = true; }
	}
	else if (dragging)
	{
		dragging = false;
		const bool box = std::hypot(mouse.x-dragStart.x,mouse.y-dragStart.y)>5;
		const auto inside = [&](Vec2 p) {
			return (p.x-mouse.x)*(p.x-dragStart.x)<=0 && (p.y-mouse.y)*(p.y-dragStart.y)<=0;
		};
		const int id = box ? -1 : Pick(mouse,0);
		if (!box && (mods & SDL_KMOD_CTRL))
		{
			if (id>=0) { SelectType(id,mods & SDL_KMOD_SHIFT); return true; }
			if (const auto* site = PickSite(mouse))
			{
				SelectProducers(site->type,mods & SDL_KMOD_SHIFT,site);
				return true;
			}
		}
		const bool forceFactories = box && (mods & SDL_KMOD_CTRL);
		bool troops = false;
		if (box && !forceFactories && !((mods & SDL_KMOD_SHIFT) && !factories.empty()))
			for (int i=First();i<First()+Mission::teamSize;++i)
			{
				const auto& u = m.roster[unsigned(i)];
				if (u.Alive() && inside(Project(u.Position()))) { troops = true; break; }
			}
		selectedProject = box ? 0 : PickProject(mouse);
		bool pickedFactory = false;
		if (selectedProject || troops) factories.clear();
		else pickedFactory = SelectFactories(box,mods);
		selectedBuilding = box || pickedFactory || selectedProject ? std::nullopt : PickBuilding(mouse);
		groundOrder = Action::Move;
		if (selectedProject || pickedFactory || selectedBuilding || forceFactories)
		{
			for (auto& u : m.roster) u.selected = false;
			m.noticeTime = 0;
			return true;
		}
		auto team = std::span(m.roster).subspan(unsigned(First()),Mission::teamSize);
		const bool shift = mods & SDL_KMOD_SHIFT;
		// Resolve Shift removals before adding newcomers. A full squad
		// keeps its members even when a lower roster slot gets clicked.
		UnitMask add;
		int count = 0;
		for (unsigned i=0;i<team.size();++i)
		{
			auto& member = team[i];
			const bool canSelect = member.Alive() && !member.Passenger();
			const bool pick = canSelect && (box ? inside(Project(member.Position())) : First()+int(i)==id);
			if (pick && !(shift && member.selected)) add.Add(i);
			member.selected = canSelect && shift && member.selected && !pick;
			count += member.selected;
		}
		for (;add && count<Mission::squadLimit;add.DropFirst(),++count)
		{
			auto& member = team[add.First()];
			member.selected = true;
			if (!box && !member.tank && !member.pilot) member.soldier->Respond(double(m.ticks)/60);
		}
		if (add) m.Notify("Squad full   /   64 units");
	}
	return true;
}

void Game::MissionStep(float dt)
{
	auto& m = mission;
	auto& player = m.Local();
	const bool direct = !m.Strategic();
	const auto defense = player.defense;
	const auto health = [&] { return defense ? m.buildings[*defense].health : vehicle ? vehicle->armor : player.health; };
	const int hp = health();
	damageFlash = std::max(0.f,damageFlash-dt);
	for (auto& body : map.tanks) body.actor->RememberPose();
	shot_effects.Update(m,dt);
	if (selectedBuilding && !m.buildings[*selectedBuilding].health) ClearBuildingSelection();
	if (targetingCall>=0 && (SelectedOperator()!=targetingCall || !m.armies[m.Side()].PendingCall(targetingCall)))
		targetingCall = -1;
	for (auto& impact : shot_effects.impacts)
	{
		impact.variant = std::uniform_int_distribution<unsigned>(0,Impact::variants-1)(sound_random);
		PlayImpact(impact);
	}
	m.Tick(dt);
	debrief.Record(m);
	if (m.Finished()) pauseOpen = false;
	for (const auto& blow : m.blows)
	{
		const int side = blow.victim>=0 ? blow.victim/Mission::teamSize : m.buildings[unsigned(blow.barrier)].side;
		shot_effects.Strike(blow.point,blow.direction,Team(side));
	}
	if (direct && health()<hp) damageFlash = 0.3f;
	std::erase_if(factories,[](const auto* site){ return !site->built; });
	if (selectedProject && !m.projects.contains(selectedProject)) selectedProject = 0;
	if (DebugAllowed() && !m.Observing() && m.armies[m.Side()].eliminated && !m.Finished())
		SwitchTeam(unsigned(m.armies.size()));
	if (m.armies[m.Side()].eliminated && !m.Observing())
	{
		placement = Placement::None;
		debug.open = dragging = false;
		groundOrder = Action::Move;
	}
	// Resolve every casualty before binding the camera. A replacement on
	// this tick must fly straight from the old view without releasing the mouse.
	const bool released = m.Strategic() && (direct || vehicle);
	if (!m.Finished()) m.AssignSoldiers();
	if (released || (!direct && !m.Strategic())) SyncControl();
	if (released && m.Strategic())
	{
		if (!m.armies[m.Side()].eliminated && m.PlayerRole(m.localSlot)!=Role::Soldier)
			m.Notify(defense ? "Defense lost  /  returning to command" : "Unit lost  /  returning to command");
		SDL_SetWindowRelativeMouseMode(window,false);
	}
	for (auto& shot : map.shots) AddShot(shot);
	for (auto& ptr : m.pilots)
	{
		auto& pilot = *ptr;
		if (pilot.controlled<0) continue;
		auto& member = m.roster[unsigned(pilot.controlled)];
		if (member.Passenger() || member.soldier->facility>=0) continue;
		if (auto* tank = member.tank) DriveTank(pilot,*tank,dt);
		else
		{
			const auto keys = pilot.buttons;
			pilot.Move(float(bool(keys&Player::ForwardKey))-float(bool(keys&Player::Back)),
				float(bool(keys&Player::Right))-float(bool(keys&Player::Left)), keys&Player::Sprint);
			pilot.Update(dt);
			// A fresh dry click can bash. Holding an automatic weapon
			// through its final round must not start a surprise swing.
			if ((keys&Player::Melee) || (pilot.trigger && pilot.MeleePrimary()))
				m.BeginSwing(pilot.controlled);
			else if (pilot.trigger || ((keys&Player::Fire) && Spec(pilot.equipped_weapon).automatic))
				Fire(pilot,keys&Player::Aim);
		}
	}
	// Consume all inputs before clearing edge events, regardless of network slot order.
	for (auto& pilot : m.pilots) pilot->trigger = pilot->reloadRequested = false;
	for (const auto& entity : map.Entities()) entity->Update(dt);
	map.UpdateCollisions();
	for (const auto& blast : map.explosions)
	{
		auto effect = blast;
		if (effect.kind==Explosion::Building || effect.kind==Explosion::Demolition)
			effect.point = map.yard.Surface(blast.point)+Vec3{0,.045f,0};
		shot_effects.Explode(effect);
		using Event = Mission::SoundEvent;
		const auto sound = blast.kind==Explosion::Demolition ? Event::Demolition :
			blast.kind==Explosion::Building ? (blast.radius>=6 ? Event::LargeCollapse : Event::SmallCollapse) :
			Event::Explosion;
		m.sounds.push_back({sound,blast.point});
	}
	// Projectile contacts already emitted their own visuals and sounds.
	for (const auto& hit : shot_effects.impacts)
		if (hit.blast>0) map.explosions.push_back({hit.position,hit.blast});
	map.Step(m.pilots);
	PlayEvents();
	m.sounds.clear();
	if (m.Finished()) SDL_SetWindowRelativeMouseMode(window,false);
}
