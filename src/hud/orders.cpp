#include "command.hpp"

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

CommandHud::CommandHud(const HudFrame& frame) : HudFrame(frame)
{
	if (!mission.Observing())
		units = std::span(mission.roster).subspan(unsigned(game.First()),Mission::teamSize);

	int marked = 0;
	for (const auto& unit : units)
	{
		if (unit.selected)
		{
			++marked;
			if (!worker && unit.work) worker = &unit;
			if (repair<0 && unit.order.repair>=0) repair = unit.order.repair;
			if (!collector && unit.Alive() && unit.tank && unit.tank->Collector()) collector = &unit;
		}
		if (!unit.Alive() || unit.Passenger()) continue;
		if (!unit.tank || unit.tank->Combat()) ++fighters;
		if (!unit.selected) continue;
		++selected;
		single = &unit;
		if (unit.clinicGoal) ++wounded;
		else if (unit.ammoGoal) ++rearming;
		else if (unit.breach.barrier>=0) ++breaching;
	}
	if (selected!=1) single = nullptr;
	compact = marked>8;
	onChart = game.ChartVisible() && game.minimap.Contains(mouse);
	tools = !debug.open && !mission.Observing() && game.factories.empty() &&
		localRole!=Role::Soldier && mission.Builder(mission.Side());
	if (tools) hoveredTool = PickBuild(mouse,width);
}

void CommandHud::Draw()
{
	PreparePlacement();
	DrawRanges();
	if (preview)
	{
		DrawPreview();
		game.DrawGrid(plan,previewColor);
	}

	route = DrawOrders(game,units,width,compact);
	if (route) game.DrawRoute(*route,false);
	DrawSites();
	DrawResources();
	DrawUnits();
	if (game.dragging)
	{
		const float x = std::min(mouse.x,game.dragStart.x), y = std::min(mouse.y,game.dragStart.y);
		const float w = std::abs(mouse.x-game.dragStart.x), h = std::abs(mouse.y-game.dragStart.y);
		Rect(x,y,w,h,{100,240,165,42});
		Outline(x,y,w,h,lime);
	}
	if (game.ChartVisible() && !game.dragging) game.DrawMinimap(collector,radar,route);
	if (game.ShowGroups() && (!platform::mobile || touch.squads)) game.DrawGroups();
	DrawMelt();
	DrawTray();
}
