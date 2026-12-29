#include "game.hpp"
#include "platform.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <span>


using simplegl::Color;
using simplegl::Vec3;
using simplegl::Vec2;
using Phase = Mission::Phase;
constexpr Color ink = HudSkin::ink, paper = HudSkin::paper, lime = HudSkin::lime, gold = HudSkin::gold, amber{255,155,83};

// Indices in the six-column PC portrait sheet, in gameplay enum order.
static int Portrait(VehicleKind kind)
{
	constexpr int icons[]{29,26,30,10,24,25,27,28,14};
	static_assert(std::size(icons)==std::size(fleet));
	return icons[unsigned(kind)];
}

static int Portrait(Rank rank)
{
	constexpr int icons[]{12,13,15,17,16,18,19,16,12,20,11};
	static_assert(std::size(icons)==unsigned(Rank::Paratrooper)+1);
	return icons[unsigned(rank)];
}

static int Portrait(Structure kind)
{
	constexpr int icons[]{1,27,22,8,8,5,4,6,20,8,3,10,2,0};
	static_assert(std::size(icons)==unsigned(Structure::HQ)+1);
	return icons[unsigned(kind)];
}

static int Portrait(const Recruitment& order)
{
	if (order.hqLevel) return order.hqLevel==2 ? 31 : 32;
	if (order.upgrade) return order.Site()==Facility::Garage ? 34 : 33;
	return order.vehicle ? Portrait(*order.vehicle) : Portrait(order.rank);
}

static const char* SiteStatus(const Construction& job)
{
	switch (job.blocker)
	{
		case Construction::Blocker::Funds: return "Need PLASTIK";
		case Construction::Blocker::Enemy: return "Enemy on site";
		case Construction::Blocker::Manual: return "Move unit off site";
		case Construction::Blocker::Ally: return "Clearing site";
		case Construction::Blocker::None: break;
	}
	if (!job.assigned) return "Paused";
	return job.builders ? "Building" : "Driving";
}

// Built structures and their cursor previews share the same geometry and pose.
static void DrawBuilding(const DrawContext& context, const Map& map, Structure type, Vec3 p,
	Color tint, unsigned facing, bool ghost = false, GunPose gun = {}, MachineTime time = {})
{
	map.Model(type,time.hqLevel).Draw(context,p,tint,facing,ghost,gun,1,time);
	if (type==Structure::Clinic || type==Structure::AmmoTent)
		context.renderer.draw_lit(map.ring,simplegl::translation(p),context.view_projection,context.eye,
			context.light,type==Structure::AmmoTent && !ghost ? gold : tint,true,context.fog,{},ghost ? .375f : 0.f);
}

// A thin central ray, two winding strands and bright droplets moving
// toward the receiver. Geometry is shared with the unit markers.
static void Flow(const DrawContext& context, const simplegl::Mesh3D& cube,
	Vec3 start, Vec3 end, Color color, float time)
{
	using namespace simplegl;
	if (!context.Seen(start) || !context.Seen(end)) return;
	const auto axis = end-start;
	const float length = std::sqrt(dot(axis,axis));
	if (length<.05f) return;
	auto r = cross(axis,{0,1,0});
	r = dot(r,r)<.001f ? Vec3{1,0,0} : r*(1/std::sqrt(dot(r,r)));
	const auto up = cross(r,axis)*(1/length);
	const auto ray = [&](Vec3 a, Vec3 b, float width, Color tint) {
		const auto x = r*width, y = b-a, z = up*width;
		const Mat4 model{{x.x,x.y,x.z,0,y.x,y.y,y.z,0,z.x,z.y,z.z,0,a.x,a.y,a.z,1}};
		context.renderer.draw(cube,context.view_projection*model,tint);
	};
	ray(start,end,.11f,{255,250,197});
	for (float sign : {-1.f,1.f})
	{
		auto at = start;
		for (int i=1;i<=7;++i)
		{
			const float t = float(i)/7;
			const float spin = 8*t-time*9;
			const float spread = .45f*std::sin(t*3.1415926f)*sign;
			const auto next = start+axis*t+(r*std::cos(spin)+up*std::sin(spin))*spread;
			ray(at,next,.07f,color);
			at = next;
		}
	}
	for (float offset : {0.f,.33f,.67f})
	{
		const float t = std::fmod(time*1.5f+offset,1.f);
		const auto p = start+axis*t;
		ray(p-axis*(.18f/length),p+axis*(.18f/length),.35f,{255,212,65});
	}
}

// Pour the same puddle in reverse on a sale. The short visual tail has
// no collision or resource value. The refund and spill happen on one tick.
static float Pour(const DrawContext& context, const Map& map, Vec3 at, Structure type, Color tint, float t)
{
	const float edge = std::min({1.f,t*5,(1-t)*6});
	const float radius = 1.35f*HalfFootprint(type)*(.15f+.85f*edge);
	context.DrawMesh(map.puddle,simplegl::translation(at+Vec3{0,.07f,0})*
		simplegl::scaling({radius,1,radius}),tint,false);
	const float u = std::clamp((t-.12f)/.88f,0.f,1.f);
	return u*u*(3-2*u);
}

void Game::DrawMission(const DrawContext& context)
{
	auto& m = mission;
	DrawCalls(context);
	map.DrawKits(context,m.drops,m.ticks);
	// All wall sections share a mesh for a given number of joins. Keep the
	// queued previews together and flush them before the active buildings.
	auto plannedWalls = context;
	plannedWalls.groups = &wallGroups;
	std::optional<WallGrid> planned;
	for (const auto& [id,job] : m.projects)
	{
		// Queued footprints are private orders. Once work starts the site is a target.
		const bool ownPlan = !m.Observing() && job.side==m.Side();
		if (!ownPlan && (!job.progress || !context.Seen(job.point))) continue;
		const auto facing = map.Facing(job.side,job.turns);
		const auto color = TeamColor(Team(job.side));
		if (job.type==Structure::Wall && !planned) planned = m.PlannedWalls();
		const auto draw = [&](Vec3 at,bool ghost,float rise = 1.f) {
			if (job.type==Structure::Wall)
			{
				const auto shape = ghost ? planned->Shape(at,facing) : m.buildings[unsigned(job.building)].wall;
				map.DrawWall(plannedWalls,at,color,shape,ghost,rise);
			}
			else if (job.type==Structure::Door) map.DrawDoor(context,at,color,job.turns,0,false,ghost,rise);
			else if (ghost) DrawBuilding(context,map,job.type,at,color,facing,true);
			else map.structures[unsigned(job.type)].Draw(context,at,color,facing,ghost,{},rise);
		};
		for (unsigned i=1;ownPlan && i<job.sections;++i)
			draw(map.yard.Surface(job.Section(map,i)),true);
		const float t = job.Fraction();
		if (!job.progress || (!job.builders && t<.35f))
			draw(job.point,true);
		else
		{
			const float rise = Pour(context,map,job.point,job.type,color,t);
			if (rise>.001f) draw(job.point,false,rise);
		}
	}
	plannedWalls.Flush();
	for (const auto& member : m.roster)
	{
		if (member.enlisted && !member.Passenger())
		{
			const auto& glue = member.tank ? member.tank->glue : member.Actor().glue;
			if (glue.ticks && member.Alive() && context.Seen(member.Position()))
			{
				const float radius = (member.tank ? 3.f : 1.35f)*(1-glue.Speed());
				const auto floor = map.yard.Surface(member.Position());
				context.DrawMesh(map.puddle,simplegl::translation(floor+Vec3{0,.08f,0})*
					simplegl::scaling({radius,1,radius}),{222,234,251},false);
			}
		}
		if (member.clinicGoal) continue;
		if (member.order.repair>=0 && member.Alive() && !member.order.Yielding())
		{
			const auto& b = m.buildings[unsigned(member.order.repair)];
			const auto d = member.Position()-member.order.goal;
			if (b.Ready() && b.health<b.MaxHealth() && std::hypot(d.x,d.z)<=1.1f &&
				m.RepairBudget(b)>=b.RepairCost())
				Flow(context,map.cube,member.Position()+Vec3{0,2.2f,0},b.point+Vec3{0,b.Height()*.5f,0},
					{126,255,212},float(m.ticks)/60);
		}
		if (!member.work || !member.Alive()) continue;
		const auto& job = m.projects.at(member.work);
		const auto d = member.Position()-member.order.goal;
		if (job.builders && std::hypot(d.x,d.z)<=1.1f)
			Flow(context,map.cube,member.Position()+Vec3{0,2.2f,0},job.point+Vec3{0,.3f,0},
				TeamColor(Team(job.side)),float(m.ticks)/60);
	}
	// Queue repeated wall meshes without reordering translucent effects.
	auto repeated = context;
	repeated.groups = &wallGroups;
	for (const auto& body : map.tanks)
	{
		auto& v = *body.actor;
		if (!v.armor || !context.Seen(v.patrol.position)) continue;
		if (v.fuse>0)
		{
			// Pulse at the fuse tip even on the last frame before detonation.
			const float size = .58f+.26f*std::cos(float(v.fuse)*1.8f);
			const auto pose = v.PartTransforms(context.interpolation)[3]*simplegl::translation({0,2.84f,0});
			context.renderer.draw(map.ordnance.flare,context.view_projection*pose*
				simplegl::rotation_x(1.2f)*simplegl::scaling({size,size,1}),{255,215,65},false,simplegl::Blend::additive);
		}
		if (v.Medic() && v.aidUntil>m.ticks)
		{
			// The native canopy already has a painted insignia.
			const auto roof = (v.PartTransforms(context.interpolation)[1]*simplegl::translation({0,2.94f,.6f})).values;
			Flow(context,map.cube,{roof[12],roof[13],roof[14]},v.aidPoint,{147,250,255},float(m.ticks)/60);
		}
		if (!v.Collector() || !v.haul.progress) continue;
		const bool dump = v.haul.returning;
		if (dump && v.haul.progress>Passage::suctionEnd) continue;
		const auto bed = v.CargoPoint(context.interpolation);
		Flow(context,map.cube,dump ? bed : v.haul.beam,dump ? v.haul.beam : bed,
			v.cargoKind==ResourceKind::Energy ? energyColor : dump ? gold : lime,float(v.haul.progress)/60);
	}
	for (const auto& mine : m.mines)
	{
		if (context.sight && (!mine.Visible(m.Side()) || !context.Seen(mine.point))) continue;
		const auto model = simplegl::translation(mine.point+Vec3{0,.05f,0});
		context.DrawMesh(map.mineModels[unsigned(mine.kind)],model,TeamColor(Team(mine.side)),false);
		if (m.Strategic() || mine.side!=m.Side())
		{
			const float radius = .17f+.02f*std::sin(float(m.ticks)*.1f);
			const auto color = mine.side!=m.Side() ? Color{255,78,45} : mine.armed>m.ticks ? gold : lime;
			context.DrawMesh(map.ring,model*simplegl::scaling({radius,1,radius}),color,false);
		}
	}
	// Hide the local roof and shield only for the last part of the camera flight.
	const auto hidden = flight.Active() ? (flight.progress>.86f ? flight.defense : std::nullopt) : m.Local().defense;
	for (std::size_t i=0;i<m.buildings.size();++i)
	{
		const auto& plant = m.buildings[i];
		if (plant.meltUntil>m.ticks && context.Seen(plant.point))
		{
			const auto tint = TeamColor(Team(plant.side));
			const float t = (float(plant.meltUntil-m.ticks)-context.interpolation)/Building::meltDuration;
			const float rise = Pour(context,map,plant.point,plant.type,tint,t);
			if (rise<=.001f) continue;
			if (plant.type==Structure::Wall)
				map.DrawWall(repeated,plant.point,tint,plant.wall,false,rise);
			else if (plant.type==Structure::Door)
				map.DrawDoor(context,plant.point,tint,plant.facing,0,false,false,rise);
			else
			{
				const auto& model = map.structures[unsigned(plant.type)];
				model.Draw(context,plant.point,tint,plant.facing,false,plant.gun,rise);
				if (plant.meltUpgrade) model.DrawUpgrade(context,plant.point,tint,plant.facing,rise);
			}
			continue;
		}
		if (!plant.Ready() || hidden==i || !context.Seen(plant.point)) continue;
		if (plant.door)
		{
			const auto& door = *plant.door;
			const float tick = std::lerp(float(door.previous),float(door.tick),context.interpolation);
			map.DrawDoor(context,plant.point,TeamColor(Team(plant.side)),plant.facing,tick,!door.Open());
		}
		else if (plant.type==Structure::Wall)
		{
			const float rise = plant.retrofit ? std::max(.01f,1-m.projects.at(plant.retrofit).Fraction()) : 1.f;
			map.DrawWall(repeated,plant.point,TeamColor(Team(plant.side)),plant.wall,false,rise);
		}
		else if (plant.type==Structure::Clinic || plant.type==Structure::AmmoTent ||
			context.bounds.Visible(plant.point+Vec3{0,5,0},14.f))
			DrawBuilding(context,map,plant.type,plant.point,TeamColor(Team(plant.side)),plant.facing,false,plant.gun,
				m.AnimationTime(i,context.interpolation));
	}
	for (const auto& link : m.wires)
		map.DrawWire(repeated,link.from,link.to,{228,232,218});
	repeated.Flush();
	// Show the addition growing only while its paid order is at the
	// front. The base mold and its active passenger retain their own pose.
	for (const auto& army : m.armies)
		for (const auto& site : army.sites)
		{
			if (!site.built || site.type==Facility::HQ || (!site.Upgraded() && (site.queue.empty() || !site.queue.front().upgrade))) continue;
			const auto& plant = m.buildings[site.building];
			if (!context.Seen(plant.point)) continue;
			const float progress = site.Upgraded() ? 1.f : 1-site.production/float(site.queue.front().Seconds());
			map.structures[unsigned(plant.type)].DrawUpgrade(context,plant.point,TeamColor(Team(plant.side)),plant.facing,progress);
		}
}

// A selected formation may have dozens of offsets. Draw its longest
// remaining route once, so the path stays legible when zoomed out.
void Game::DrawRoute(const Order& order, bool chart)
{
	const auto s = label.scale;
	const auto width = Width();
	const auto box = [&](Vec2 p,float radius,Color color) {
		renderer.fill_rect({(p.x-radius)*s,(p.y-radius)*s,2*radius*s,2*radius*s},color);
	};
	static_assert(Order::maxWaypoints<=8); // One digit including the active leg.
	struct Pin { Vec2 at; Color color; };
	std::array<std::optional<Pin>,Order::maxWaypoints+1> pins{};
	const unsigned count = unsigned(order.waypoints.size())+1;
	for (unsigned i=0;i<count;++i)
	{
		const auto goal = i ? order.waypoints[i-1].goal : order.goal;
		if (!chart && !strategy.CanProject(goal)) continue;
		const auto point = chart ? minimap.Plot(goal) : strategy.Project(goal,width);
		const bool attack = i ? order.waypoints[i-1].attackMove : order.attackMove;
		const auto color = attack ? amber : lime;
		pins[i] = Pin{point,color};
		if (!i || !pins[i-1]) continue;
		const auto start = pins[i-1]->at;
		const float dx = point.x-start.x, dy = point.y-start.y;
		const float length = std::hypot(dx,dy);
		const float thickness = chart ? 1.f : 2.f;
		if (length>1) renderer.fill_rect({start.x*s,start.y*s,length*s,thickness*s},color,{.rotation=std::atan2(dy,dx)});
	}
	// Draw the current stop on top when the player doubles back.
	for (unsigned n=count;n>0;--n)
	{
		if (!pins[n-1]) continue;
		const auto [point,color] = *pins[n-1];
		if (chart)
		{
			box(point,3,ink);
			box(point,2,color);
			continue;
		}
		box(point,11,color);
		box(point,9,ink);
		const char digit = char('0'+n);
		const std::string_view name(&digit,1);
		small.draw(renderer,name,{point.x-small.Width(name)/2,point.y-8},color);
	}
}

// Workers drive to a clear spot beside the object. The order line should
// stay anchored to the object, even when the vehicle stops to work.
Vec3 Game::OrderTarget(const SquadMember& unit) const
{
	if (auto goal = unit.ServiceGoal()) return *goal;
	if (unit.breach.barrier>=0)
	{
		const auto& obstacle = mission.buildings[unsigned(unit.breach.barrier)];
		if (mission.Spotted(mission.Side(),obstacle)) return obstacle.point;
	}
	if (unit.boardGoal && !unit.tank && !unit.order.hold) return *unit.boardGoal;
	if (unit.order.repair>=0) return mission.buildings[unsigned(unit.order.repair)].point;
	if (unit.work) return mission.projects.at(unit.work).point;
	if (unit.tank && unit.tank->Collector() && unit.tank->haul.automatic)
	{
		const auto& haul = unit.tank->haul;
		if (haul.returning)
		{
			if (haul.stop>=0 && mission.buildings[unsigned(haul.stop)].AcceptsCargo(mission.Side()))
				return mission.buildings[unsigned(haul.stop)].point;
			return unit.Position();
		}
		// The explicit order is visible before the next simulation tick.
		if (haul.source || haul.assigned)
		{
			const auto stock = mission.KnownStock(mission.Side(),haul.source ? haul.source : haul.assigned);
			return stock.amount ? stock.point : unit.Position();
		}
	}
	const auto& order = unit.order;
	if (order.focus>=0 && mission.InView(mission.Position(order.focus))) return mission.Position(order.focus);
	if (order.structure>=0) return mission.buildings[unsigned(order.structure)].point;
	return order.goal;
}

// A large formation can otherwise obscure both the ground and its own
// ranks. Reuse its shared approaches, leaving independent orders visible.
static const Order* DrawOrders(Game& game, std::span<const SquadMember> units, float width, bool compact)
{
	const auto& camera = game.strategy;
	auto& renderer = game.renderer;
	const float s = game.label.scale;
	const auto line = [&](Vec2 origin, float length, float thickness, float angle, Color tint) {
		renderer.fill_rect({origin.x*s,origin.y*s,length*s,thickness*s},tint,{.rotation=angle});
	};
	const auto box = [&](Vec2 p,float radius,Color color) {
		renderer.fill_rect({(p.x-radius)*s,(p.y-radius)*s,2*radius*s,2*radius*s},color);
	};
	const Order* route = nullptr;
	struct Column
	{
		int cell;
		bool attack;
		Vec2 start{}, goal{};
		int count{};
	};
	std::array<Column,Mission::squadLimit> columns;
	unsigned count = 0;
	for (const auto& unit : units)
	{
		if (!unit.selected || !unit.Alive() || unit.Passenger()) continue;
		const auto& order = unit.order;
		if (!order.waypoints.empty() && (!route || route->waypoints.size()<order.waypoints.size()))
			route = &order;
		const auto start = unit.Position(), destination = game.OrderTarget(unit);
		if (!camera.CanProject(start) || !camera.CanProject(destination)) continue;
		const auto p = camera.Project(start,width), goal = camera.Project(destination,width);
		const float dx = goal.x-p.x, dy = goal.y-p.y;
		if (dx*dx+dy*dy<=144) continue;
		const bool attack = order.attackMove || order.focus>=0 || order.structure>=0 || unit.breach.barrier>=0;
		constexpr Color medical{118,250,255};
		const auto tint = unit.clinicGoal ? medical : unit.ammoGoal ? gold : attack ? amber : lime;
		if (compact && order.approach>=0 && !unit.ServiceGoal() && !unit.boardGoal &&
			unit.breach.barrier<0 && !unit.work && order.repair<0)
		{
			unsigned i = 0;
			while (i<count && (columns[i].cell!=order.approach || columns[i].attack!=attack)) ++i;
			if (i==count) columns[count++] = {order.approach,attack};
			auto& c = columns[i];
			c.start.x += p.x;
			c.start.y += p.y;
			c.goal.x += goal.x;
			c.goal.y += goal.y;
			++c.count;
			box(goal,1.5f,tint);
			continue;
		}
		const Color path = unit.clinicGoal ? medical : unit.ammoGoal ? gold : attack ? Color{255,109,56,145} : Color{205,255,203,140};
		line(p,std::hypot(dx,dy),1.5f,std::atan2(dy,dx),path);
		box(goal,4,tint);
		box(goal,2,ink);
	}
	for (const auto& column : std::span(columns).first(count))
	{
		const float scale = 1.f/float(column.count);
		const Vec2 start{column.start.x*scale,column.start.y*scale}, goal{column.goal.x*scale,column.goal.y*scale};
		const float dx = goal.x-start.x, dy = goal.y-start.y;
		const float length = std::hypot(dx,dy);
		if (length<=12) continue;
		const float angle = std::atan2(dy,dx);
		const auto color = column.attack ? amber : lime;
		line(start,length,2,angle,color);
		line(goal,10,2,angle+2.55f,color);
		line(goal,10,2,angle-2.55f,color);
	}
	return route;
}

// Keep health and ammunition at the edges so the lower center stays clear
// for first-person weapons and vehicle sights.
void Game::DrawDirectStatus()
{
	const auto& m = mission;
	const auto& player = m.Local();
	const auto* defense = m.LocalDefense();
	const auto& army = m.armies[m.Side()];
	const auto& skin = session.skin;
	const auto s = label.scale;
	const float width = Width();
	const auto seat = vehicle ? m.roster[unsigned(player.controlled)].Seat() : 0u;
	const bool split = vehicle && vehicle->crew[1] && vehicle->crew[1]->pilot;
	const int hp = defense ? defense->health : vehicle ? vehicle->armor : player.health;
	const int maximum = defense ? defense->MaxHealth() : vehicle ? vehicle->spec.armor : player.MaxHealth();
	const auto name = defense ? Defense(defense->type)->name : vehicle ? vehicle->spec.name : Spec(player.rank).name;
	const int face = defense ? Portrait(defense->type) : vehicle ? Portrait(vehicle->kind) : Portrait(player.rank);
	const auto bar = [&](float x,float y,float length,Color color) {
		if (length>0) renderer.fill_rect({x*s,y*s,length*s,3*s},color);
	};
	const float left = std::max(202.f,label.Width(name)+98.f);
	skin.Panel(s,{12,560,left,68});
	skin.Portrait(s,face,{20,568,52,52});
	label.draw(renderer,name,{83,565},hudTeams[m.Side()]);
	char text[96];
	std::snprintf(text,sizeof text,"%d / %d HP",hp,maximum);
	small.draw(renderer,text,{83,589},paper);
	const float health = std::clamp(float(hp)/float(maximum),0.f,1.f);
	bar(83,615,left-85,HudSkin::tile);
	bar(83,615,(left-85)*health,health<.3f ? amber : lime);

	const char* title = nullptr;
	const char* hint = nullptr;
	const bool riding = seat>=2;
	const bool personal = !vehicle || riding;
	bool warning = false;
	if (defense)
	{
		title = "Emplacement";
		std::snprintf(text,sizeof text,"%s",m.ticks<defense->nextShot ? "Cycling" : "Ready");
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
		std::snprintf(text,sizeof text,"%s",vehicle->aidUntil>m.ticks ? "Repairing" : "Range   15 m");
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
		std::snprintf(text,sizeof text,"%s",m.PlayerRole(m.localSlot)==Role::Soldier ? "Commander assigns work" :
			platform::mobile ? "RTS to build" : "Tab to build");
	}
	else if (!vehicle && player.rank==Rank::Radio)
	{
		const auto* call = army.PendingCall(player.controlled);
		title = call ? Spec(call->power).name : "Support";
		if (!call) std::snprintf(text,sizeof text,"%s",platform::mobile ? "Tap a request" : "1 Paras   2 Glass   3 Bombs");
		else if (call->ready<=m.ticks) std::snprintf(text,sizeof text,"Ready    /    Fire to target");
		else std::snprintf(text,sizeof text,"Ready in %ds",(call->ready-m.ticks+59)/60);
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
	const float right = std::max({206.f,32+label.Width(title),32+small.Width(text)});
	skin.Panel(s,{width-12-right,560,right,68});
	label.draw(renderer,title,{width-28-label.Width(title),566},paper);
	small.draw(renderer,text,{width-28-small.Width(text),594},warning ? amber : gold);
	if (vehicle && vehicle->Armed())
	{
		const auto* role = !split && !riding ? "Drive + gun" : seat==0 ? "Driver" : seat==1 ? "Gunner" :
			seat==2 ? "Left door" : "Right door";
		const float n = small.Width(role);
		skin.Panel(s,{width-44-n,530,n+32,27});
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
			skin.Panel(s,{(width-n)/2-14,596,n+28,32});
			small.draw(renderer,hint,{(width-n)/2,601},paper);
		}
	}
	const auto& glue = vehicle ? vehicle->glue : player.glue;
	if (!defense && glue.ticks)
	{
		std::snprintf(text,sizeof text,"Glue   %ds",(glue.ticks+59)/60);
		skin.Panel(s,{width/2-72,458,144,31});
		label.draw(renderer,text,{(width-label.Width(text))/2,461},amber);
	}
}

void Game::DrawPanel(const DrawContext& context)
{
	auto& m = mission;
	const auto& player = m.Local();
	// Only the commanded army supplies unit overlays, even in LAN games.
	const auto units = std::span(m.roster).subspan(unsigned(First()),m.Observing() ? 0 : Mission::teamSize);
	const bool onChart = ChartVisible() && minimap.Contains(mouse);
	const auto localRole = m.PlayerRole(m.localSlot);
	const bool tools = m.Strategic() && !debug.open && !m.Observing() && factories.empty() &&
		localRole!=Role::Soldier && m.Builder(m.Side());
	const int hoveredTool = tools ? PickBuild(mouse,Width()) : -1;
	const bool placing = !onChart && hoveredTool<0 && m.Strategic() && m.phase==Phase::Live && mouse.y>=57 && mouse.y<536 &&
		(placement!=Placement::None || (debug.Building() && !debug.Contains(mouse)));
	const auto plan = placing ? PlacementPlan(Unproject(mouse)) : Construction{};
	const auto type = plan.type;
	// Projecting the ghost onto hidden ground would outline slopes and
	// obstructions. Apply the same coverage check as the build order.
	bool preview = placing;
	if (placing && !debug.Building() && context.sight)
		for (unsigned i=0;preview && i<std::max(1u,plan.sections);++i)
			preview = context.sight->Covers(i ? plan.Section(map,i) : plan.point,HalfFootprint(type));
	const auto facing = map.Facing(plan.side,plan.turns);
	const auto* reason = preview && debug.Building() ? m.InstantBuildError(plan) : nullptr;
	const bool valid = preview && (debug.Building() ? !reason : m.Build(plan,true));
	const bool anchor = preview && type==Structure::Wall && !plan.sections && m.PlannedWalls().Friendly(plan.point,plan.side);
	const Color previewColor = anchor ? gold : valid ? Color{82,255,102} : Color{255,55,38};
	std::optional<Vec3> radar;
	if (m.Strategic() && (preview || selectedBuilding))
	{
		const auto kind = preview ? type : m.buildings[*selectedBuilding].type;
		const auto center = preview ? plan.point : m.buildings[*selectedBuilding].point;
		if (kind==Structure::Radar) radar = center;
		if (const auto* spec = Defense(kind))
		{
			const float r = spec->range/ringRadius;
			context.DrawMesh(map.ring,simplegl::translation(center)*simplegl::scaling({r,1,r}),preview ? previewColor : lime);
		}
	}
	if (m.Strategic() && !preview)
		for (const auto& u : units)
			if (u.selected && u.Alive() && u.tank && u.tank->Medic())
			{
				const float r = Tank::serviceRadius/ringRadius;
				context.DrawMesh(map.ring,simplegl::translation(u.Position())*simplegl::scaling({r,1,r}),{130,255,253});
			}
	if (preview)
	{
		// Last 3D pass. Keep invalid previews visible even over occupied cells.
		renderer.clear_depth();
		if (type==Structure::Wall)
		{
			auto previewWalls = m.PlannedWalls();
			auto previewPass = context;
			previewPass.groups = &wallGroups;
			if (anchor) map.DrawWall(previewPass,plan.point,gold,previewWalls.Shape(plan.point,facing),true);
			for (unsigned i=0;i<plan.sections;++i) previewWalls.Add(plan.Section(map,i),plan.side);
			for (unsigned i=0;i<plan.sections;++i)
			{
				const auto p = map.yard.Surface(plan.Section(map,i));
				map.DrawWall(previewPass,p,previewColor,previewWalls.Shape(p,facing),true);
			}
			// Show how placing the next section will turn a neighbouring end cap.
			for (const auto& b : m.buildings)
			{
				if (!b.Ready() || b.type!=type || b.side!=int(plan.side)) continue;
				const auto shape = previewWalls.Shape(b.point,b.facing);
				if (shape!=b.wall) map.DrawWall(previewPass,b.point,previewColor,shape,true);
			}
			previewPass.Flush();
		}
		else if (type==Structure::WirePost)
		{
			for (unsigned i=0;i<plan.sections;++i)
			{
				const auto p = plan.Section(map,i);
				DrawBuilding(context,map,type,p,previewColor,facing,true);
				if (i)
				{
					const auto from = plan.Section(map,i-1);
					if (m.CanLink(from,p)) map.DrawWire(context,from,p,previewColor);
				}
				// Visualize how the proposed endpoints can extend the base.
				if (i && i+1<plan.sections) continue;
				for (const auto& b : m.buildings)
					if (b.Ready() && unsigned(b.side)==plan.side && (b.type==type || b.type==Structure::Tower) &&
						m.CanLink(p,b.point)) map.DrawWire(context,p,b.point,previewColor);
			}
		}
		else if (type==Structure::Door) map.DrawDoor(context,plan.point,previewColor,plan.turns,0,false,true);
		else DrawBuilding(context,map,type,map.yard.Surface(plan.point),previewColor,facing,true);
		if (debug.Building() && debug.Card().upgraded)
			map.structures[unsigned(type)].DrawUpgrade(context,plan.point,previewColor,facing,1,true);
	}
	const auto& army = m.armies[m.Side()];
	// Spectator mode still has a local player slot, but no team.
	const auto showHealth = [&](int side, int current, int maximum) {
		return !m.Observing() && side==int(m.Side()) && current<maximum;
	};
	const auto& colors = hudTeams;
	const auto& teams = teamNames;
	const bool commander = localRole==Role::Commander;
	const float width = Width(), mid = width/2;
	const float tray = width-chartSpace;
	const float s = label.scale;
	const auto& skin = session.skin;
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
	const auto fitted = [&](float x,float y,float space,std::string_view line,Color c) {
		if (label.Width(line)<=space) text(x,y,line,c);
		else small.draw(renderer,line,{x-small.Width(line)/2,y+2},c);
	};
	const auto tip = [&](std::string_view line,Color c) { fitted(tray/2,541,tray-12,line,c); };
	const auto title = [&](float x,float y,std::string_view line,Color c) {
		hud_font.draw(renderer,line,{x-hud_font.Width(line)/2,y},c);
	};
	char buf[128];
	if (m.Strategic())
	{
		if (preview) DrawGrid(plan,previewColor);
		const float zoom = strategy.zoom;
		const bool compact = std::ranges::count(units,true,&SquadMember::selected)>8;
		const auto* route = DrawOrders(*this,units,width,compact);
		if (route) DrawRoute(*route,false);
		const auto worker = std::ranges::find_if(units,[](const auto& u){ return u.selected && u.work; });
		for (const auto& [id,job] : m.projects)
		{
			if (m.Observing() || job.side!=m.Side() || !strategy.CanProject(job.point)) continue;
			const auto p = SiteMarker(job);
			rect(p.x-24,p.y,48,7,ink);
			rect(p.x-23,p.y+1,46*job.Fraction(),5,colors[job.side]);
			if (selectedProject==id) outline(p.x-26,p.y-2,52,11,gold);
			if (!job.builders)
				for (float x : {-4.f,1.f}) rect(p.x+x,p.y+1,3,5,gold);
		}
		// Several selected builders can share the same queue. Label one route
		// once, in the same order as the active dozer shown in the command bar.
		if (worker!=units.end() && !worker->buildQueue.empty())
		{
			const auto number = [&](int id, unsigned position) {
				const auto& job = m.projects.at(id);
				if (!strategy.CanProject(job.point)) return;
				const auto p = SiteMarker(job);
				std::snprintf(buf,sizeof buf,"%u",position);
				const auto w = label.Width(buf)+8;
				rect(p.x-24-w,p.y-6,w,19,ink);
				text(p.x-24-w*.5f,p.y-9,buf,position==1 ? lime : gold);
			};
			number(worker->work,1);
			for (unsigned i=0;i<worker->buildQueue.size();++i) number(worker->buildQueue[i],i+2);
		}
		for (const auto& b : m.buildings)
		{
			if (!b.Ready() || !showHealth(b.side,b.health,b.MaxHealth())) continue;
			const auto box = BuildingBox(b);
			if (box.width==0) continue;
			const float w = std::max(24.f,box.width);
			const float x = box.x+(box.width-w)*.5f;
			rect(x,box.y-8,w,4,ink);
			rect(x,box.y-8,w*float(b.health)/float(b.MaxHealth()),4,colors[unsigned(b.side)]);
		}
		const auto hoverBuilding = hoveredTool<0 && !onChart && !GroupAt(mouse) ? PickBuilding(mouse) : std::nullopt;
		const auto marked = selectedBuilding ? selectedBuilding : hoverBuilding;
		if (marked && placement==Placement::None)
		{
			const auto& building = m.buildings[*marked];
			const auto box = BuildingBox(building);
			if (box.width!=0) outline(box.x,box.y,box.width,box.height,selectedBuilding ? lime : gold);
			if (selectedBuilding && building.fireTarget>=0)
			{
				const auto& target = m.buildings[unsigned(building.fireTarget)];
				const auto hit = BuildingBox(target);
				if (target.health && hit.width!=0 && context.Seen(target.point)) outline(hit.x,hit.y,hit.width,hit.height,{255,90,58});
			}
		}
		DrawRallies(false);
		const auto hoverSite = PickSite(mouse);
		for (const auto& site : army.sites)
		{
			if (m.Observing() || !site.built) continue;
			const auto box = BuildingBox(m.buildings[site.building],&site);
			if (box.width==0) continue;
			const bool active = Selected(site);
			outline(box.x,box.y,box.width,box.height,active ? lime : Color{230,230,190,120});
			if (!site.queue.empty())
			{
				const float total = float(site.queue.front().Seconds());
				rect(box.x,box.y-5,box.width,4,ink);
				rect(box.x,box.y-5,box.width*(1-site.production/total),4,lime);
			}
			if (hoverSite==&site || ShowSiteLabel(site))
			{
				const auto tag = SiteLabel(site,box);
				rect(tag.x,tag.y,tag.width,tag.height,ink);
				text(tag.x+tag.width*.5f,tag.y+1,site.Name(),gold);
			}
		}
		const auto driver = std::ranges::find_if(units,[](const auto& u) {
			return u.selected && u.Alive() && u.tank && u.tank->Collector();
		});
		const int stock = PickStock(mouse);
		const auto marker = [&](int id,Vec3 center,int amount,ResourceKind kind) {
			if (!context.Seen(center)) return;
			const auto p = Project(center);
			if (p.x<0 || p.x>width || p.y<65 || p.y>530) return;
			const bool hover = stock==id;
			if (driver==units.end() && !hover && (zoom>180 || id<0)) return;
			const auto tint = kind==ResourceKind::Energy ? energyColor : id>0 ? gold : lime;
			if (hover || (driver!=units.end() && zoom<120))
			{
				std::snprintf(buf,sizeof buf,"%d %s",amount,hover ? ResourceName(kind) : kind==ResourceKind::Energy ? "E" : "P");
				const float w = label.Width(buf)+14;
				rect(p.x-w/2,p.y-12,w,22,ink);
				text(p.x,p.y-12,buf,tint);
			}
			else { rect(p.x-4,p.y-4,8,8,ink); rect(p.x-2,p.y-2,4,4,tint); }
		};
		for (unsigned i=0;i<map.yard.resources.size();++i)
		{
			const auto& site = map.yard.resources[i];
			if (site.remaining) marker(int(i)+1,site.shape.center,site.remaining,site.kind);
		}
		for (const auto& scrap : map.deposits)
			marker(scrap.scrapId,scrap.origin,scrap.worth,scrap.kind);
		int selected = 0, rearming = 0, wounded = 0, breaching = 0, fighters = 0;
		for (const auto& u : units)
		{
			if (!u.Alive() || u.Passenger()) continue;
			if (!u.tank || u.tank->Combat()) ++fighters;
			if (u.selected && u.clinicGoal) ++wounded;
			else if (u.selected && u.ammoGoal) ++rearming;
			else if (u.selected && u.breach.barrier>=0) ++breaching;
			const int current = u.tank ? u.tank->armor : u.Actor().health;
			const int maximum = u.tank ? u.tank->spec.armor : u.Actor().MaxHealth();
			const bool damaged = current<maximum;
			const bool refill = u.refillUntil>m.ticks;
			const bool collector = u.tank && u.tank->Collector();
			if (!u.selected && !damaged && !refill && !collector && !u.pilot) continue;
			const Color color = colors[unsigned(u.soldier->team)];
			const auto position = u.Position();
			const auto p = strategy.Project(position,width);
			const float scale = strategy.Scale(position);
			if (scale==0) { if (u.selected) ++selected; continue; }
			const float r = u.tank ? std::max(9.f,u.tank->spec.clearance*scale) : std::max(6.f,.75f*scale);
			if (u.pilot) text(p.x,p.y-34,"FPS",color);
			if (collector)
			{
				const float fill = float(u.tank->cargo)/Tank::capacity;
				rect(p.x-r,p.y-r-14,2*r,3,ink);
				rect(p.x-r,p.y-r-14,2*r*fill,3,u.tank->cargoKind==ResourceKind::Energy ? energyColor : gold);
			}
			if (u.selected)
			{
				++selected;
				// Tiny projected infantry need only the lower corners. Four thick
				// brackets per soldier merge into a solid block from far away.
				const float size = scale*(u.tank ? u.tank->spec.clearance : .75f);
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
						rect(a-.5f,y-1,cap+1,2.5f,ink);
						rect(x-1,b-.5f,2.5f,cap+1,ink);
						rect(a,y-.5f,cap,1.5f,paper);
						rect(x-.5f,b,1.5f,cap,paper);
						continue;
					}
					rect(a-1,y-2,cap+2,4,ink);
					rect(x-2,b-1,4,cap+2,ink);
					rect(a,y-1,cap,2,paper);
					rect(x-1,b,2,cap,paper);
				}
			}
			if (!damaged && !refill) continue;
			// At low orbit angles a bar tied to the feet would cover the face.
			const float top = u.tank ? p.y-r : std::min(p.y-r,strategy.Project(position+Vec3{0,2.04f,0},width).y);
			if (damaged)
			{
				const float bar = std::min(32.f,r);
				rect(p.x-bar-1,top-11,2*bar+2,5,ink);
				rect(p.x-bar,top-10,2*bar*float(current)/float(maximum),3,color);
			}
			if (refill)
			{
				const float y = top-27+float(u.refillUntil-m.ticks)*.25f;
				rect(p.x-8,y-2,16,11,ink);
				for (int k=-1;k<=1;++k) rect(p.x-1+5*float(k),y,2,7,gold);
			}
		}
		if (dragging)
		{
			const float x = std::min(mouse.x,dragStart.x), y = std::min(mouse.y,dragStart.y);
			const float w = std::abs(mouse.x-dragStart.x), h = std::abs(mouse.y-dragStart.y);
			rect(x,y,w,h,{100,240,165,42});
			outline(x,y,w,h,lime);
		}
		if (ChartVisible() && !dragging) DrawMinimap(driver!=units.end(),radar,route);
		if (ShowGroups() && (!platform::mobile || touch.squads)) DrawGroups();
		if (const auto refund = SelectedMelt(); refund && !touch.squads)
		{
			const auto [x,y,w,h] = MeltButton();
			const bool over = mouse.x>=x && mouse.x<=x+w && mouse.y>=y && mouse.y<=y+h;
			skin.Plate(s,{x,y,w,h});
			if (over) rect(x+6,y+2,w-12,2,gold);
			if (refund->energy) std::snprintf(buf,sizeof buf,"Melt   +%d P   +%d E",refund->plastik,refund->energy);
			else std::snprintf(buf,sizeof buf,"Melt   +%d PLASTIK",refund->plastik);
			text(x+w*.5f,y+4,buf,gold);
			const auto hint = platform::mobile ? "Double tap" : "Double click    /    Shift Del";
			small.draw(renderer,hint,{x+(w-small.Width(hint))*.5f,y+28},paper);
		}
		skin.Panel(s,{0,536,debug.open ? width : tray,104});
		if (debug.open)
		{
			const auto* name = debug.Name(debug.index);
			std::snprintf(buf,sizeof buf,"%s   /   %s   /   %d PLASTIK   %d energy",teams[debug.side],name,
				m.armies[debug.side].plastik,m.armies[debug.side].energy);
			title(mid,545,buf,colors[debug.side]);
			if (reason) text(mid,579,reason,amber);
			else if (debug.Building())
				text(mid,579,debug.Card().type==Structure::Wall ? "Drag in any direction   /   Start on a wall to extend" :
					debug.Card().type==Structure::WirePost ? "Drag a fence   /   Links to friendly posts and guard towers" :
					debug.Card().type==Structure::Door ? "Fit a door on three straight friendly walls" :
					"Left click to place   /   R rotate   /   Shift R reverse",gold);
			else text(mid,579,"Left click on clear ground to spawn",gold);
			text(mid,606,wallStart ? "Release to place   /   Right click to cancel" :
				"F1 - F4 teams   /   F5 all AI   /   F6 close",paper);
		}
		else if (localRole==Role::Soldier)
		{
			const bool target = selected || selectedBuilding;
			text(tray/2,546,m.Local().redeployFrom ? "Waiting for reinforcements" :
				"Select a friendly unit or defense",paper);
			skin.Plate(s,{8,576,tray-16,56});
			title(tray/2,584,target ? "Possess" : platform::mobile ? "Double tap a unit" : "Double click a unit",target ? lime : gold);
		}
		else if (!factories.empty()) DrawProduction(ProductionMenu(factories));
		else if (const int id = SelectedOperator(); id>=0)
		{
			const auto* call = army.PendingCall(id);
			const bool ready = call && call->ready<=m.ticks;
			tip(platform::mobile ? (targetingCall>=0 ? "Tap visible ground" : ready ? "Tap the ready card to aim" :
				call ? "Hold the card for a refund" : "Request support") :
				targetingCall>=0 ? "Left click visible ground   /   Right click to stop aiming" :
				ready ? "Click the ready card to aim   /   Right click to refund" :
				call ? "Preparing support   /   Right click card to refund" :
				"Radio operator   /   Choose support   /   Z next operator",ready ? lime : gold);
			for (int i=0;i<4;++i)
			{
				const auto [x,y,w,h] = ActionBox(4,i,width);
				const bool current = call && i==int(call->power);
				const bool hover = PickAction(4,mouse,width)==i;
				skin.Plate(s,{x+1,y+1,w-2,h-3});
				if (hover || (current && ready)) rect(x+8,y+2,w-16,3,hover ? gold : lime);
				if (i==3)
				{
					text(x+w/2,y+11,"Tab    Possess");
					text(x+w/2,y+39,"Aim on foot",lime);
					continue;
				}
				const auto& spec = radioPowers[i];
				const bool blocked = call || army.plastik<spec.plastik || army.energy<spec.energy || (!i && army.FreeSlots()<5);
				const Color color = current ? lime : blocked ? Color{170,176,177} : paper;
				constexpr int support[]{11,7,10};
				const float inset = w>180 ? 48.f : 0.f;
				if (inset!=0) skin.Portrait(s,support[i],{x+6,y+11,46,46},hover,blocked && !current);
				fitted(x+(w+inset)/2,y+11,w-inset-8,spec.name,color);
				if (current && ready) std::snprintf(buf,sizeof buf,"Ready   /   Aim");
				else if (current) std::snprintf(buf,sizeof buf,"Ready in %ds",(call->ready-m.ticks+59)/60);
				else std::snprintf(buf,sizeof buf,"%dP  %dE  %ds",spec.plastik,spec.energy,spec.seconds);
				fitted(x+(w+inset)/2,y+39,w-inset-8,buf,current ? lime : blocked ? color : gold);
			}
		}
		else
		{
			if (route)
				std::snprintf(buf,sizeof buf,"%d selected   /   %zu stops   /   Shift right click to add   /   H stop",
					selected,route->waypoints.size()+1);
			else if (!selected)
				std::snprintf(buf,sizeof buf,"Drag to select    /    Double click to possess    /    C for Sarge");
			else if (selected==1)
				std::snprintf(buf,sizeof buf,"1 selected    /    Right click to order    /    Shift to queue");
			else if (fighters>Mission::squadLimit)
				std::snprintf(buf,sizeof buf,"Squad %d/%d   /   Q cycle   /   1-9 squads   /   Shift add   /   C Sarge   /   Right click order",
					selected,Mission::squadLimit);
			else
				std::snprintf(buf,sizeof buf,"%d selected    /    Right click to order    /    Ctrl + 1-9 to save a squad",
					selected);
			if (platform::mobile)
			{
				if (touch.order || groundOrder!=Action::Move) std::snprintf(buf,sizeof buf,"Tap a destination or target");
				else if (selected) std::snprintf(buf,sizeof buf,"%d selected    /    Hold to order    /    Double tap to possess",selected);
				else std::snprintf(buf,sizeof buf,"Drag to pan    /    Hold and drag to select    /    Pinch to zoom");
			}
			const int hovered = hoveredTool;
			if (touch.squads)
				tip(selected ? "Tap to recall    /    Hold a number to save selection" :
					"Tap to recall    /    Hold a number to restore its default squad",gold);
			else if (platform::mobile && placement!=Placement::None)
			{
				const auto kind = PlacementType();
				const auto price = BlueprintFor(kind);
				const bool line = placement==Placement::Wall || placement==Placement::WirePost;
				std::snprintf(buf,sizeof buf,"%s    /    %d PLASTIK    %d energy    /    %s",
					line ? "Drag a line" : kind==Structure::Door ? "Tap a straight wall" : "Drag to place",
					price.plastik,price.energy,touch.queue ? "Queue on" : "Tap Queue to repeat");
				tip(buf,gold);
			}
			else if (platform::mobile && onChart) tip("Drag the map to look    /    Hold to order",gold);
			else if (hovered>=0 && buildMenu[hovered].type)
			{
				const auto hoverType = *buildMenu[hovered].type;
				const auto bp = BlueprintFor(hoverType);
				const auto* lock = army.Requirement(hoverType);
				std::snprintf(buf,sizeof buf,"%s   /   %d PLASTIK   %d energy   /   %ds   /   %s",
					buildMenu[hovered].label,bp.plastik,bp.energy,bp.seconds,lock ? lock : "Select to place");
				tip(buf,lock ? amber : gold);
			}
			else if (placement==Placement::Radar && (onChart || minimap.dragging))
				tip("Radar   /   Drag map to look   /   Right click cancel",gold);
			else if (driver!=units.end() && onChart && !dragging)
				tip("Right click to collect   /   Gold PLASTIK   /   Cyan energy   /   Hollow pins are last sightings",gold);
			else if (!dragging && (minimap.dragging || onChart))
				tip(DebugAllowed() ? "Drag to look   /   Right click order   /   Ctrl G mark   /   F8 hide" :
					"Drag to look   /   Right click order   /   Ctrl G mark   /   F4 hide",gold);
			else if (placing && !preview)
				tip("Scout the whole footprint first   /   Right click to cancel",gold);
			else if (wounded && !preview)
			{
				std::snprintf(buf,sizeof buf,"%d selected   /   %d seeking medical care   /   Orders resume at full health",selected,wounded);
				tip(buf,{118,250,255});
			}
			else if (breaching && !preview)
			{
				std::snprintf(buf,sizeof buf,"%d selected   /   %d breaking through   /   Orders resume once clear",selected,breaching);
				tip(buf,amber);
			}
			else if (rearming && !preview)
			{
				std::snprintf(buf,sizeof buf,"%d selected   /   %d returning for ammo   /   Orders resume after refill",selected,rearming);
				tip(buf,gold);
			}
			else if (selected==1 && !preview && std::ranges::any_of(units,[](const auto& u){
				return u.selected && u.tank && u.tank->Medic();
			}))
				tip(platform::mobile ? "Medic jeep    /    Hold an ally to follow and repair" :
					"Medic jeep   /   Unit repair within 15 m   /   Right click ally to follow",gold);
			else if (driver!=units.end() && placement==Placement::None && selected==1)
			{
				auto& v = *driver->tank;
				const char* status = driver->soldier->facility>=0 ?
					(!v.cargo ? "Leaving platform" : v.haul.progress ? "Unloading" : "Docking") :
					!v.haul.automatic ? "Stopped" :
					v.haul.returning && !army.depotsBuilt ? "Need depot" :
					v.haul.returning ? "Returning" :
					v.haul.progress ? "Loading" : v.haul.source ? "Collecting" : v.haul.escort ? "Need escort" : "Searching";
				std::snprintf(buf,sizeof buf,platform::mobile ? "%s    %d/%d %s    /    Hold a resource to collect it" :
					"%s   %d/%d %s   /   Right click resource   /   J auto   /   H stop",
					status,v.cargo,Tank::capacity,v.cargo ? ResourceName(v.cargoKind) : "cargo");
				tip(buf,gold);
			}
			else if (placement==Placement::None && selected==1 && std::ranges::any_of(units,[](const auto& u){
				return u.selected && u.tank && u.tank->kind==VehicleKind::Jeep;
			}))
				tip(platform::mobile ? "Drive the jeep to deploy mines, glue or tacks" :
					"X Mine 50P   /   Shift X Glue 100P   /   Ctrl X Tacks 100P 200E",gold);
			else if (placement==Placement::None && selected==1 && std::ranges::any_of(units,[](const auto& u){
				return u.selected && !u.tank && u.soldier->rank==Rank::Sweeper;
			}))
				tip("Mine Sweeper   /   Detect within 21 m   /   Approach within 7 m to disarm",gold);
			else if (selectedProject)
			{
				const auto& job = m.projects.at(selectedProject);
				std::snprintf(buf,sizeof buf,platform::mobile ?
					"%s   %d%%   HP %d/%d   /   %u working   /   %d P   %d E" :
					"%s   %d%%   HP %d/%d   /   %u working   /   Delete refunds %d P   %d E   /   Right click to assist",
					SiteStatus(job),int(job.Fraction()*100),job.Health(),job.MaxHealth(),job.builders,job.Value(),BlueprintFor(job.type).energy);
				tip(buf,gold);
			}
			else if (worker!=units.end() && placement==Placement::None)
			{
				const auto& job = m.projects.at(worker->work);
				std::snprintf(buf,sizeof buf,platform::mobile ?
					"%s    %d%%    HP %d/%d    /    %u working    /    %zu queued" :
					"%s   %d%%   HP %d/%d   /   %u working   /   %zu queued   /   Shift queue   /   H stop",
					SiteStatus(job),int(job.Fraction()*100),job.Health(),job.MaxHealth(),job.builders,worker->buildQueue.size());
				tip(buf,gold);
			}
			else if (placement==Placement::None && m.Builder(m.Side()))
			{
				const auto fixing = std::ranges::find_if(units,[](const auto& u){ return u.selected && u.order.repair>=0; });
				if (fixing==units.end())
					tip(platform::mobile ? "Choose a building    /    Tap Auto to toggle repairs" :
						"F Auto-Repair   /   Right click to build   /   Shift queue   /   H hold",gold);
				else
				{
					const auto& b = m.buildings[unsigned(fixing->order.repair)];
					std::snprintf(buf,sizeof buf,platform::mobile ?
						"%s    /    HP %d of %d    /    %d PLASTIK to finish" :
						"%s   /   HP %d of %d   /   %d PLASTIK to finish   /   F toggle",
						army.plastik<b.RepairCost() ? "Need PLASTIK" : "Auto-Repair",
						b.health,b.MaxHealth(),b.ValueAt(b.MaxHealth())-b.Salvage());
					tip(buf,gold);
				}
			}
			else if (placement==Placement::WirePost)
			{
				std::snprintf(buf,sizeof buf,"Drag wire   /   %u posts   /   %d PLASTIK   /   Links up to 16 m   /   Shift queue",
					plan.sections,plan.Value());
				tip(buf,valid ? lime : gold);
			}
			else if (placement==Placement::Wall)
			{
				if (anchor) tip("Drag from this wall to extend   /   Shared cells are free",gold);
				else
				{
					std::snprintf(buf,sizeof buf,"Drag any angle   /   %u new   /   %d PLASTIK   /   Shift queue   /   Right cancel",
						plan.sections,int(plan.sections)*Cost(Structure::Wall));
					tip(buf,valid ? lime : gold);
				}
			}
			else if (placement==Placement::Door)
			{
				tip(valid ? "Door   /   50 PLASTIK   /   Left fit   /   Shift queue   /   Friendly access only" :
					"Door   /   Pick 3 straight friendly walls   /   50 PLASTIK   /   Right cancel",valid ? lime : gold);
			}
			else if (placement==Placement::Radar)
			{
				std::snprintf(buf,sizeof buf,"Radar   /   1x1   /   %d m sight   /   Left place   /   Shift queue   /   Right cancel",Building::radarSight);
				tip(buf,gold);
			}
			else if (placement!=Placement::None)
			{
				const auto size = Cells(PlacementType());
				std::snprintf(buf,sizeof buf,"%dx%d   /   R rotate   /   Left place   /   Shift queue   /   Right cancel",size,size);
				tip(buf,gold);
			}
			else if (selectedBuilding)
			{
				const auto& b = m.buildings[*selectedBuilding];
				if (const auto* gun = Defense(b.type))
				{
					const auto* order = b.fireTarget>=0 ? "Focused" : platform::mobile ?
						"Hold on an enemy building" : "Right click enemy building";
					std::snprintf(buf,sizeof buf,"%s   /   %s   /   %.0f m   /   %d HP   /   %s",gun->name,
						b.type==Structure::Turret ? "Air first" : "Ground first",double(gun->range),b.health,
						b.gunner ? "Occupied" : order);
					tip(buf,gold);
				}
				else if (b.type==Structure::WirePost)
					tip("Wire post   /   Links to posts and guard towers within 16 m   /   Allies pass",gold);
				else if (b.type==Structure::Wall)
					tip("Wall    /    Select a bulldozer to fit a door",gold);
				else if (b.door)
				{
					std::snprintf(buf,sizeof buf,"Door   /   %s   /   Friendly access only   /   HP %d of %d",
						b.door->Open() ? "Open" : "Closed",b.health,b.MaxHealth());
					tip(buf,gold);
				}
				else if (b.type==Structure::Radar)
				{
					std::snprintf(buf,sizeof buf,"Radar tower   /   %d m sight   /   Unarmed   /   HP %d of %d",
						Building::radarSight,b.health,b.MaxHealth());
					tip(buf,gold);
				}
				else if (b.type==Structure::AmmoTent)
					tip("Ammo tent   /   1 spare magazine every 0.5s   /   Friendly units inside the gold ring",gold);
				else if (b.type==Structure::Clinic)
				{
					std::snprintf(buf,sizeof buf,"Field clinic   /   Repairs and resupplies nearby units every %ds",Mission::clinicSeconds);
					tip(buf,gold);
				}
				else
				{
					std::snprintf(buf,sizeof buf,"Depot   /   %d PLASTIK   %d energy delivered   /   %d active",
						b.delivered,b.deliveredEnergy,army.depotsBuilt);
					tip(buf,gold);
				}
			}
			else if (platform::mobile && groundOrder!=Action::Move) tip(buf,gold);
			else if (groundOrder==Action::AttackMove) tip("Attack move   /   Right click destination   /   Shift queue   /   Esc cancel",gold);
			else if (groundOrder==Action::Patrol) tip("Patrol   /   Right click destination   /   Esc cancel",gold);
			else tip(buf,paper);
			if (tools) DrawConstruction(hoveredTool);
			else
			{
				const auto cards = Tactics();
				const int count = int(cards.size());
				const int highlighted = PickAction(count,mouse,width);
				for (int i=0;i<count;++i)
				{
					const auto [x,y,w,h] = ActionBox(count,i,width);
					const auto& card = cards[unsigned(i)];
					const bool armed = (card.tactic==Tactic::Advance && groundOrder==Action::AttackMove) ||
						(card.tactic==Tactic::Patrol && groundOrder==Action::Patrol);
					const bool lit = (!platform::mobile && highlighted==i) || armed;
					skin.Plate(s,{x+3,y+4,w-6,h-8},lit);
					const auto saved = m.savedGroups[m.Side()];
					const bool shortcut = !platform::mobile && !(card.tactic==Tactic::Builders && (saved & GroupBit(7))) &&
						!(card.tactic==Tactic::Trucks && (saved & GroupBit(8)));
					constexpr int badges[]{2,1,13,6,10,3,8};
					const int n = badges[unsigned(card.tactic)];
					const float pad = w>=small.Width(card.title)+58 ? 35.f : 0;
					if (pad>0)
						renderer.draw_region(skin.commands,{32*float(n%4),32*float(n/4),32,32},
							{(x+11)*s,(y+19)*s,32*s,32*s});
					const auto middle = x+(w+pad)/2;
					fitted(middle,shortcut ? y+10 : y+22,w-pad-16,card.title,lit ? ink : paper);
					if (shortcut)
						small.draw(renderer,card.key,{middle-small.Width(card.key)/2,y+37},lit ? ink : HudSkin::muted);
				}
			}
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
		const bool optic = UsingOptic();
		const auto& matrix = context.view_projection.values;
		for (unsigned i = 0; i < m.armies.size(); ++i)
		{
			if (m.armies[i].eliminated || optic || (player.buttons&Player::Aim)) continue;
			const auto point = map.Headquarters(Team(i))+Vec3{0,8,0};
			if (!m.KnowsHQ(i)) continue;
			const auto project = [&](unsigned row) {
				return matrix[row]*point.x+matrix[row+4]*point.y+matrix[row+8]*point.z+matrix[row+12];
			};
			const float depth = project(3);
			if (depth <= 0) continue;
			const float x = mid*(1+project(0)/depth);
			const float y = std::clamp(320*(1-project(1)/depth),98.f,502.f);
			if (x < 32 || x > width-32) continue;
			rect(x-31,y-13,62,31,ink);
			text(x,y-12,i == m.Side() ? "HOME" : teams[i],colors[unsigned(i)]);
		}
		if (vehicle && vehicle->Airborne())
		{
			const auto p = vehicle->patrol.position;
			const bool clear = !m.tracks.blocked[unsigned(m.tracks.Index(p))];
			std::snprintf(buf,sizeof buf,"ALT %.0f m    /    %s",double(p.y-map.yard.Surface(p).y),clear ? "Clear below" : "Landing blocked");
			rect(mid-130,514,260,36,ink);
			text(mid,521,buf,clear ? lime : amber);
		}
		if (player.controlled>=0 && !optic && !(vehicle && vehicle->Airborne()))
		{
			const auto here = m.Position(player.controlled);
			float distance = 1e6f;
			int nearest = -1;
			for (unsigned i=0;i<m.armies.size();++i)
			{
				if (i==m.Side() || m.armies[i].eliminated) continue;
				if (!m.KnowsHQ(i)) continue;
				const auto delta = map.Headquarters(Team(i))-here;
				const float d = std::hypot(delta.x,delta.z);
				if (d<distance) { nearest = int(i); distance = d; }
			}
			if (nearest>=0)
			{
				const auto delta = map.Headquarters(Team(nearest))-here;
				const float angle = std::remainder(std::atan2(delta.x,-delta.z)-player.yaw,6.2831853f);
				std::snprintf(buf,sizeof buf,"%s  %s HQ  %.0f m  %s",angle<-.3f ? "<<<" : "",
					teams[unsigned(nearest)],double(distance),angle>.3f ? ">>>" : "");
				rect(mid-105,523,210,30,ink);
				text(mid,525,buf,colors[unsigned(nearest)]);
			}
		}
		if (!vehicle && !player.defense && !player.swing.Busy() && Spec(player.equipped_weapon).FiresInArc() && (player.buttons&Player::Aim))
		{
			const auto target = player.ArcTarget(m);
			const auto eye = player.View(1).eye;
			const auto arc = player.Launch(eye,target-eye,true,0,0,true);
			Color color = amber;
			if (arc)
			{
				const Trajectory path(m,*arc);
				const auto impact = path.points[path.count-1];
				const auto offset = impact-target;
				const bool visible = context.Seen(impact);
				const bool blocked = !visible || simplegl::dot(offset,offset)>1.f;
				color = blocked ? amber : lime;
				for (std::size_t i=0;i<path.count;++i)
				{
					const auto v = path.points[i];
					if (!context.Seen(v)) break;
					const auto clip = [&](unsigned row) {
						return matrix[row]*v.x+matrix[row+4]*v.y+matrix[row+8]*v.z+matrix[row+12];
					};
					const float depth = clip(3);
					if (depth<.1f) continue;
					const float px = mid*(1+clip(0)/depth), py = 320*(1-clip(1)/depth);
					if (py<60 || py>=562) continue;
					if (i+1==path.count)
					{
						outline(px-10,py-10,20,20,ink);
						outline(px-9,py-9,18,18,color);
					}
					else
					{
						rect(px-2,py-2,4,4,ink);
						rect(px-1,py-1,2,2,color);
					}
				}
				if (!visible) std::snprintf(buf,sizeof buf,"Beyond sight");
				else std::snprintf(buf,sizeof buf,"%s  %.0f m   /   %.1f s",blocked ? "Cover" : "Land",
					double(std::hypot(impact.x-eye.x,impact.z-eye.z)),double(path.seconds));
			}
			else std::snprintf(buf,sizeof buf,"Out of range");
			const float half = label.Width(buf)*.5f+10;
			rect(mid-half,353,2*half,27,ink);
			text(mid,354,buf,color);
		}
		// A chase camera sits above the bore. Project its actual line of fire.
		const auto* defense = m.LocalDefense();
		float x=mid, y=320;
		if (vehicle && HasGunControl() && !optic)
		{
			const auto target = VehicleRay().AimPoint(m);
			const auto clip = [&](unsigned row) {
				return matrix[row]*target.x+matrix[row+4]*target.y+matrix[row+8]*target.z+matrix[row+12];
			};
			// Never pin the dot to a different point when the shot leaves the view.
			const float w = clip(3);
			x = w>0 ? mid*(1+clip(0)/w) : -10.f;
			y = w>0 ? 320*(1-clip(1)/w) : -10.f;
		}
		if (optic)
		{
			// A fixed optical center, independent of aspect ratio and HUD scale.
			constexpr Color glass{8,28,22,24}, sight{184,255,167}, shadow{9,23,21,198};
			rect(0,57,width,513,glass);
			for (float side : {-1.f,1.f})
			{
				const float edge = mid+side*(mid-42);
				for (float end : {-1.f,1.f})
				{
					const float corner = 314+end*218;
					rect(edge-(side>0 ? 58 : 0),corner,60,2,sight);
					rect(edge,corner-(end>0 ? 38 : 0),2,40,sight);
				}
				for (int i=-4;i<=4;++i)
				{
					const float tick = i==0 ? 24.f : i%2 ? 7.f : 13.f;
					rect(edge-(side>0 ? tick : 0),320+float(i)*24,tick,2,sight);
				}
			}
			rect(55,108,136,28,shadow);
			text(123,110,HasGunControl() ? "GUN   /   2X" : "OBS   /   2X",sight);
			if (HasGunControl())
			{
				for (float sign : {-1.f,1.f})
				{
					rect(mid+sign*42-25,319,50,2,shadow);
					rect(mid+sign*42-24,319.5f,48,1,sight);
					rect(mid-1,320+sign*29-12,2,24,shadow);
					rect(mid-.5f,320+sign*29-11,1,22,sight);
				}
				rect(mid-3,317,6,6,ink);
				rect(mid-1.5f,318.5f,3,3,gold);
			}
		}
		else if (!vehicle || (HasGunControl() && x>=4 && x<=width-4 && y>=62 && y<=565))
		{
			if (!vehicle && !defense && player.swing.hit && player.swing.age<Swing::contact+8)
			{
				const float gap = 6+.8f*float(player.swing.age-Swing::contact);
				for (float dx : {-1.f,1.f}) for (float dy : {-1.f,1.f})
					for (float step=0;step<5;step+=1)
						rect(x+dx*(gap+step)-1,y+dy*(gap+step)-1,2,2,gold);
			}
			rect(x-4,y-2,9,5,ink); rect(x-2,y-4,5,9,ink);
			rect(x-3,y-1,7,2,paper); rect(x,y-3,2,7,paper);
		}
		if (!defense && localRole!=Role::Soldier) DrawFieldOrders(context);
		DrawDirectStatus();
	}

	const int elapsed = m.ticks/60;
	std::snprintf(buf,sizeof buf,"%02d:%02d",elapsed/60,elapsed%60);
	if (!m.Strategic())
	{
		// The full team strip is interactive only in the strategy view.
		rect(mid-43,10,86,35,{9,19,15,170});
		text(mid,15,buf,paper);
		rect(mid-43,43,86,2,colors[m.Side()]);
	}
	else
	{
		const float cap = std::min(150.f,width*.155f);
		skin.Panel(s,{0,0,width,57});
		title(mid,9,buf,paper);
		for (unsigned i=0;i<m.armies.size();++i)
		{
			const auto box = HQBox(i,width);
			const float x = box.x+box.width/2;
			const auto& hq = m.armies[i].Headquarters();
			const bool hover = !platform::mobile && mouse.y<57 && std::abs(mouse.x-x)<box.width/2;
			const bool own = !m.Observing() && i==m.Side();
			if (hover || own) rect(box.x,box.y+1,box.width,box.height-2,HudSkin::tile);
			if (hover) rect(box.x,box.y+box.height-3,box.width,3,gold);
			if (!hq.built)
			{
				fitted(x,5,box.width-6,teams[i],HudSkin::muted);
				text(x,26,"Out",HudSkin::muted);
				continue;
			}
			if (!own)
			{
				fitted(x,16,box.width-6,teams[i],colors[i]);
				continue;
			}
			fitted(x,3,box.width-6,teams[i],colors[i]);
			const auto& base = m.buildings[hq.building];
			if (base.health>=base.MaxHealth()) std::snprintf(buf,sizeof buf,"HQ %d",hq.level);
			else
			{
				const float hp = float(base.health)/float(base.MaxHealth());
				std::snprintf(buf,sizeof buf,"%d%%",int(std::ceil(100*hp)));
				rect(box.x+6,49,box.width-12,3,ink);
				rect(box.x+6,49,(box.width-12)*hp,3,hp<.3f ? amber : colors[i]);
			}
			fitted(x,24,box.width-6,buf,paper);
		}
		if (m.Observing())
		{
			text(cap/2,4,"All AI",gold);
			text(cap/2,27,"F6 Debug");
		}
		else
		{
			skin.Icon(s,{47,26,26,26},{10,4,24,24});
			skin.Icon(s,{21,26,26,26},{10,29,24,24});
			std::snprintf(buf,sizeof buf,"%d",army.plastik);
			label.draw(renderer,buf,{41,3},paper);
			std::snprintf(buf,sizeof buf,"%d",army.energy);
			label.draw(renderer,buf,{41,27},energyColor);
		}
		const auto* mode = m.Observing() ? "Spectator" : DebugAllowed() ? "F6 Debug" : "Command";
		const auto* seat = commander ? "Commander" : localRole==Role::Soldier ? "Soldier" : teams[m.Side()];
		fitted(width-cap/2,3,cap-10,multiplayer.Online() ? seat : mode,m.Observing() ? paper : colors[m.Side()]);
		const auto* knockout = army.kills==1 ? "KO" : "KOs";
		if (m.Observing()) std::snprintf(buf,sizeof buf,"%s",DebugMenu::rates[debug.speed].label);
		else if (DebugAllowed()) std::snprintf(buf,sizeof buf,"%d/%d   /   %s",army.strength,Mission::teamSize,DebugMenu::rates[debug.speed].label);
		else std::snprintf(buf,sizeof buf,"%d/%d    %d %s",army.strength,Mission::teamSize,army.kills,knockout);
		fitted(width-cap/2,27,cap-10,buf,paper);
	}
	DrawSupplies();
	if (!m.Observing() && army.sargeWait>0 && m.noticeTime<=0 && m.phase==Phase::Live)
	{
		std::snprintf(buf,sizeof buf,"Sarge returns in %ds",int(std::ceil(army.sargeWait)));
		text(mid,60,buf,gold);
	}
	if (m.noticeTime > 0)
	{
		const float w = label.Width(m.notice)+28;
		rect(mid-w/2,62,w,28,ink);
		text(mid,64,m.notice,gold);
	}
	DrawAlerts();
	if (session.training && !multiplayer.Online() && !m.Observing() && !army.eliminated &&
		!debug.open && !pauseOpen && m.phase==Phase::Live && !IsAiming())
		lessons[m.Side()].Draw(*this);
	if ((m.Observing() || army.eliminated) && !debug.open && m.phase==Phase::Live)
	{
		skin.Panel(s,{0,536,debug.open ? width : tray,104});
		title(tray/2,548,m.Observing() ? (m.armies.size()>4 ?
			"F1 - F4  first four   /   Shift + F1 - F4  next four" : "AI controls all teams   /   F keys to join") : "HQ destroyed   /   Spectating",gold);
		text(tray/2,596,platform::mobile ? "Drag to pan    /    Pinch to zoom" : "Right drag to pan   /   Middle drag to orbit   /   Wheel to zoom");
	}
	if (DebugAllowed() && debug.open && m.phase==Phase::Live)
	{
		constexpr float left = DebugMenu::left, span = DebugMenu::width, center = left+span/2;
		constexpr Color idle{61,65,47}, active{90,102,49};
		skin.Panel(s,{left,104,span,426});
		title(center,108,teams[debug.side],colors[debug.side]);
		const auto teamWidth = DebugMenu::TeamWidth(m.armies.size());
		for (unsigned side=0;side<m.armies.size();++side)
		{
			const float x = left+4+teamWidth*float(side);
			rect(x,143,teamWidth-8,22,m.armies[side].eliminated ? Color{55,56,56} : colors[side]);
			if (side==debug.side) rect(x,168,teamWidth-8,3,paper);
		}
		for (unsigned i=0;i<std::size(DebugMenu::tabs);++i)
		{
			const float x = left+DebugMenu::tabWidth*float(i);
			const bool current = unsigned(debug.tab)==i;
			rect(x+3,176,DebugMenu::tabWidth-6,31,current ? active : idle);
			text(x+DebugMenu::tabWidth/2,181,DebugMenu::tabs[i],current ? gold : paper);
		}
		for (unsigned i=0;i<debug.Count();++i)
		{
			const auto [x,y,w,h] = debug.Box(i);
			const bool hover = mouse.x>=x && mouse.x<x+w && mouse.y>=y && mouse.y<y+h;
			const auto* name = debug.Name(i);
			const bool current = i==debug.index;
			rect(x,y,w,h,hover || current ? active : idle);
			text(x+w/2,y+(h-18)/2,name,current ? colors[debug.side] : paper);
			if (current) rect(x,y,3,h,colors[debug.side]);
		}
		rect(left+3,461,span/2-6,37,idle);
		rect(center+3,461,span/2-6,37,idle);
		text(left+span*.25f,468,"+500 PLASTIK",gold);
		text(left+span*.75f,468,"+500 energy",energyColor);
		for (unsigned i=0;i<std::size(DebugMenu::rates);++i)
		{
			const auto [x,y,w,h] = DebugMenu::SpeedBox(i);
			const bool current = i==debug.speed;
			const bool hover = mouse.x>=x && mouse.x<x+w && mouse.y>=y && mouse.y<y+h;
			rect(x,y,w,h,current || hover ? active : idle);
			text(x+w/2,y+3,DebugMenu::rates[i].label,current ? gold : paper);
			if (current) rect(x,y+h-3,w,3,gold);
		}
	}
	if (pauseOpen) DrawPause();
	renderer.reset_view();
}

// Teach the counters while the player weighs cost against queue time.
static const char* RoleHint(Recruitment order)
{
	static constexpr const char* troops[]{
		"Rifle infantry", "Lob grenades over cover", "Detect and disarm mines", "Anti armor",
		"Automatic fire", "Long range", "High arc siege", "Flamethrower   14 m"};
	static constexpr const char* vehicles[]{
		"Heavy cannon", "Minelayer   Mines, glue bombs and tacks", "Four seats", "Air support", "Build and repair",
		"Haul 150 PLASTIK or energy", "Heal nearby units", "Prioritizes aircraft", "Remote bomb   0.3s fuse"};
	static_assert(std::size(troops)==unsigned(Rank::Sarge) && std::size(vehicles)==std::size(fleet));
	if (order.rank==Rank::Radio) return "Call Paratroopers, a magnifying glass or bombers";
	return order.vehicle ? vehicles[unsigned(*order.vehicle)] : troops[unsigned(order.rank)];
}

// The flag remains visible while the factory is off screen. Use the
// same colors on the chart and the ground, including for group orders.
void Game::DrawRallies(bool onChart)
{
	const float s = label.scale;
	const auto rect = [&](float x, float y, float w, float h, Color c) {
		renderer.fill_rect({x*s,y*s,w*s,h*s},c);
	};
	for (const auto* site : factories)
	{
		const auto point = RallyPoint(*site);
		if (!onChart && !strategy.CanProject(point)) continue;
		auto mark = onChart ? minimap.Plot(point) : Project(point);
		const bool mobile = site->rallyLeader>=0;
		const Color color = mobile ? energyColor : site->attackRally ? amber : gold;
		// Lift the flag clear of the leader, even at the lowest orbit.
		if (!onChart && mobile)
		{
			const auto& leader = mission.roster[unsigned(site->rallyLeader)];
			const float size = leader.tank ? leader.tank->spec.clearance : 1.8f;
			mark.y -= std::max(10.f,size*strategy.Scale(point))+8;
		}
		if (onChart || strategy.CanProject(site->point))
		{
			const auto base = onChart ? minimap.Plot(site->point) : Project(site->point);
			const Vec2 delta{mark.x-base.x,mark.y-base.y};
			const float length = std::hypot(delta.x,delta.y);
			renderer.fill_rect({base.x*s,base.y*s,length*s,(onChart ? 1.f : 1.5f)*s},color,
				{.rotation=std::atan2(delta.y,delta.x)});
		}
		if (onChart)
		{
			rect(mark.x-1,mark.y-9,7,5,ink);
			rect(mark.x,mark.y-8,1,8,color);
			rect(mark.x,mark.y-8,5,3,color);
		}
		else
		{
			rect(mark.x-1,mark.y-22,3,22,ink);
			rect(mark.x,mark.y-22,16,10,color);
			if (site->attackRally)
			{
				for (float x : {4.f,9.f})
					for (float y : {-2.f,0.f,2.f})
						rect(mark.x+x+2-std::abs(y),mark.y-18+y,2,2,ink);
			}
			if (mobile)
			{
				for (float step : {0.f,2.f,4.f})
					rect(mark.x-5+step,mark.y+step,11-2*step,2,color);
			}
			else
			{
				rect(mark.x-4,mark.y-4,8,8,color);
				rect(mark.x-2,mark.y-2,4,4,ink);
			}
		}
	}
}

void Game::DrawProduction(const ProductionMenu& menu)
{
	const auto& army = mission.armies[mission.Side()];
	const float screen = Width(), width = screen-chartSpace, scale = label.scale;
	const int hover = platform::mobile ? -1 : menu.Pick(mouse,screen);
	const auto rect = [&](float x,float y,float w,float h,Color color) {
		renderer.fill_rect({x*scale,y*scale,w*scale,h*scale},color);
	};
	const auto center = [&](float x,float y,std::string_view line,Color color) {
		label.draw(renderer,line,{x-label.Width(line)/2,y},color);
	};
	char buf[160];
	if (hover>=0)
	{
		const auto& card = menu.cards[unsigned(hover)];
		const auto& order = card.order;
		const auto* lock = army.Requirement(order);
		const char* detail = lock ? lock :
			order.hqLevel==2 ? "Garage, AA, pillbox, radar and Super barracks" :
			order.hqLevel==3 ? "Super garage, airfield and Radio Operator" :
			order.upgrade ? (order.Site()==Facility::Garage ? "Dumdum and airfield helicopter" : "Unlocks specialist infantry") :
			RoleHint(order);
		std::snprintf(buf,sizeof buf,"%s   %d PLASTIK   %d energy   %ds   /   %s   /   %u eligible   %u active   %u queued",
			order.Name(),order.Cost(),order.Energy(),order.Seconds(),detail,lock ? 0u : card.eligible,card.active,card.queued);
		if (label.Width(buf)>width-8)
			std::snprintf(buf,sizeof buf,"%s   %d P   %d E   %ds   /   %s   /   %u queued",
				order.Name(),order.Cost(),order.Energy(),order.Seconds(),detail,card.queued);
	}
	else if (platform::mobile)
		std::snprintf(buf,sizeof buf,"%u queued    /    Tap to produce    /    Hold to cancel or set rally",menu.queued);
	else if (groundOrder==Action::AttackMove)
		std::snprintf(buf,sizeof buf,"Attack rally   /   Right click ground   /   Esc to cancel");
	else if (factories.size()==1)
	{
		const auto& site = *factories.front();
		const auto* name = site.Name();
		if (!site.queue.empty())
			std::snprintf(buf,sizeof buf,"%s   /   %s   %.1fs   /   %zu queued   /   Right click card to cancel",
				name,site.queue.front().Name(),double(site.production),site.queue.size());
		else if (site.type==Facility::HQ)
			std::snprintf(buf,sizeof buf,"%s   /   Ctrl H home   /   Shift click to add   /   Ctrl drag factories   /   Right click rally",name);
		else if (site.rallyLeader>=0)
		{
			const auto& leader = mission.roster[unsigned(site.rallyLeader)];
			std::snprintf(buf,sizeof buf,"%s   /   Reinforcing %s   /   Right click ground to reset",name,
				leader.tank ? leader.tank->spec.name : Spec(leader.Actor().rank).name);
		}
		else std::snprintf(buf,sizeof buf,"%s   /   %s   /   Right click ally to reinforce   /   F attack rally",
			name,site.attackRally ? "Attack rally" : "Right click ground to rally");
	}
	else
	{
		const auto& n = menu.buildings;
		std::string summary;
		for (unsigned i=0;i<n.size();++i)
			if (n[i])
			{
				if (!summary.empty()) summary += "   /   ";
				summary += std::to_string(n[i])+" "+siteNames[i];
				if (n[i]>1 && i!=unsigned(Facility::Barracks)) summary += "s";
			}
		std::snprintf(buf,sizeof buf,"%s   /   %u busy   /   %u queued   /   Right click rally or reinforce",
			summary.c_str(),menu.active,menu.queued);
	}
	if (label.Width(buf)<=width-8) center(width/2,539,buf,gold);
	else small.draw(renderer,buf,{(width-small.Width(buf))*.5f,542},gold);

	const bool room = army.HasSlot();
	for (int i=0;i<menu.count;++i)
	{
		const auto& card = menu.cards[unsigned(i)];
		const auto& order = card.order;
		const auto [x,y,w,h] = menu.Box(i,screen);
		const bool full = !order.upgrade && !room;
		const auto* lock = army.Requirement(order);
		const bool disabled = lock || full || !card.eligible || army.plastik<order.Cost() || army.energy<order.Energy();
		const bool details = w>160 && h>60;
		const bool captioned = !details && h>60;
		const float size = std::min(w-4,captioned ? h-20 : h-4);
		const float left = details ? x+3 : x+(w-size)/2;
		if (details) session.skin.Plate(scale,{x+1,y+1,w-2,h-3});
		session.skin.Portrait(scale,Portrait(order),{left,y+1,size,size},hover==i,disabled);
		if (details)
		{
			const float middle = (left+size+x+w)/2;
			const auto caption = [&](std::string_view name,float top,Color color) {
				if (label.Width(name)<=w-size-14) center(middle,top,name,color);
				else small.draw(renderer,name,{middle-small.Width(name)/2,top+2},color);
			};
			caption(order.Name(),y+10,paper);
			std::snprintf(buf,sizeof buf,"%dP  %dE",order.Cost(),order.Energy());
			caption(lock ? "Locked" : full ? "Full" : buf,y+37,disabled ? amber : gold);
		}
		if (captioned)
		{
			const auto name = order.Name();
			const float span = small.Width(name);
			if (span<=w-2) small.draw(renderer,name,{x+(w-span)/2,y+h-20},disabled ? amber : paper);
		}
		if (card.queued)
		{
			std::snprintf(buf,sizeof buf,"%u",card.queued);
			const float number = small.Width(buf);
			rect(left+size-number-7,y+2,number+6,18,ink);
			small.draw(renderer,buf,{left+size-number-4,y+2},lime);
		}
		if (card.active)
		{
			rect(left,y+size-3,size,5,ink);
			rect(left+1,y+size-2,(size-2)*card.progress,3,lime);
		}
	}
}

// The PC sheet has no portraits for our additional buildings. Render
// their actual models once per mission, without loading the map in the menu.
void Game::BakeConstructionIcons()
{
	struct Miniature { Structure type; float radius, height; };
	constexpr Miniature shots[]{
		{Structure::Wall,3,1.4f}, {Structure::Door,7,1.6f}, {Structure::Radar,5,4},
		{Structure::Clinic,4.5f,1.5f}, {Structure::AmmoTent,2.6f,1}, {Structure::Airfield,7,2}
	};
	constexpr simplegl::PhongLighting light{.ambient=.65f,.diffuse=.7f,.specular=.1f};
	constexpr Color green{92,205,58};
	for (const auto& [type,radius,height] : shots)
	{
		auto& icon = constructionIcons[unsigned(type)];
		icon = renderer.create_render_texture({64,64},{simplegl::Filter::linear,true});
		renderer.begin(icon,{120,111,78});
		const Vec3 base = map.yard.Surface({});
		const auto target = base+Vec3{0,height,0};
		const auto eye = target+Vec3{1,1.45f,2.6f}*radius;
		const auto view = simplegl::perspective(.65f,1,.1f,80)*simplegl::look_at(eye,target);
		const DrawContext context{scene,view,eye,light,0,{}};
		if (type==Structure::Door) map.DrawDoor(context,base,green,0,9);
		else if (type==Structure::Wall) map.DrawWall(context,base,green,0x11,false);
		else map.Model(type,1).Draw(context,base,green,0,false);
		renderer.end();
	}
}

void Game::DrawConstruction(int hovered)
{
	const float s = label.scale;
	const auto& army = mission.armies[mission.Side()];
	const auto& skin = session.skin;
	const auto repair = SelectedRepairMode();
	const float width = Width();
	const auto middle = [&](float x,float y,std::string_view line,Color color) {
		label.draw(renderer,line,{x-label.Width(line)/2,y},color);
	};
	const bool placing = placement!=Placement::None;
	for (int i=0;i<int(std::size(buildMenu));++i)
	{
		const auto& card = buildMenu[i];
		const auto [x,y,w,h] = BuildBox(i,width);
		if (!card.type && card.action!=repairButton)
		{
			skin.Plate(s,{x,y,w,h},hovered==i);
			middle(x+w/2,y+21,platform::mobile ? "Drive" : card.label,hovered==i ? ink : lime);
			continue;
		}
		const float center = x+w/2;
		bool active = repair==RepairMode::On, blocked = false;
		std::string_view caption = active ? "F Auto" : repair==RepairMode::Mixed ? "F Mixed" : "F Off";
		int icon = 21;
		const simplegl::Texture* image = nullptr;
		if (card.type)
		{
			const auto type = *card.type;
			const auto price = BlueprintFor(type);
			active = placing && PlacementType()==type;
			blocked = army.Requirement(type) || army.plastik<price.plastik || army.energy<price.energy;
			caption = card.label;
			icon = Portrait(type);
			if (const auto& custom = constructionIcons[unsigned(type)]) image = &custom.texture();
		}
		skin.Portrait(s,icon,{center-23,y,46,46},hovered==i || active,blocked,image);
		if (platform::mobile) caption.remove_prefix(caption.starts_with("Ctrl ") ? 7 : 2);
		const float span = small.Width(caption);
		renderer.fill_rect({(center-span/2-3)*s,(y+43)*s,(span+6)*s,18*s},ink);
		small.draw(renderer,caption,{center-span/2,y+43},hovered==i ? gold : active ? lime : blocked ? amber : paper);
	}
	skin.Portrait(s,24,{10,567,63,63});
	if (platform::mobile) return;
	const auto center = (width-chartSpace-104)/2;
	middle(center,572,"Bulldozer",gold);
	middle(center,600,repair==RepairMode::On ? "F   Auto repair on" :
		repair==RepairMode::Off ? "F   Auto repair off" : "F   Auto repair mixed",paper);
}
