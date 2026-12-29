#include "game.hpp"
#include "logistics.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using simplegl::Color;
using simplegl::Vec2;
using simplegl::Vec3;

Minimap::Minimap(simplegl::Renderer& renderer, simplegl::Renderer3D& scene, const Yard& yard) :
	scale(size/(2*yard.extent)), display(renderer), terrain(renderer.create_render_texture({320,320},{simplegl::Filter::linear,true}))
{
	// Bake stationary geometry once. Map +X to the right and +Z down,
	// with closer depth for higher ground and the tops of props.
	const float zoom = 1/yard.extent;
	const simplegl::Mat4 overhead{{zoom,0,0,0, 0,0,-.01f,0, 0,-zoom,0,0, 0,0,0,1}};
	constexpr simplegl::PhongLighting sun{.ambient=.46f,.diffuse=.58f,.specular=0};
	renderer.begin(terrain,{28,47,44});
	for (const auto* mesh : {&yard.ground,&yard.props})
		scene.draw_lit(*mesh,{},overhead,{0,250,0},sun);
	renderer.end();
}

bool Game::ChartVisible() const
{
	return minimap.enabled && !debug.open && (!placement || placement==Structure::Radar) &&
		mission.phase==Mission::Phase::Live;
}

void Game::ChartPan(Vec2 p)
{
	strategy.Stop();
	strategy.center = minimap.World(p);
	strategy.Clamp();
}

void Game::ChartOrder(Vec2 cursor)
{
	const auto point = map.yard.Surface(minimap.World(cursor));
	if (!factories.empty())
	{
		// The snap radius follows the marker on smaller maps. Cap it
		// on Test Range so empty ground can still be targeted.
		int leader = -1;
		float nearest = std::min(10.f,2.5f/minimap.scale);
		for (int i=First();i<First()+Mission::teamSize;++i)
		{
			const auto& unit = mission.roster[unsigned(i)];
			if (!unit.Alive() || unit.Passenger()) continue;
			const auto delta = unit.Position()-point;
			const float d = std::hypot(delta.x,delta.z);
			if (d<nearest) { nearest = d; leader = i; }
		}
		RallyAt(point,leader);
		return;
	}
	if (mission.armies[mission.Side()].eliminated) return;
	if (selectedBuilding && !Defense(mission.buildings[*selectedBuilding].type)) return;
	// Snap to dots in map space. Sources can be behind the camera and
	// several hundred world units away from its current center.
	int focus = -1, building = -1;
	float nearest = 10;
	auto closer = [&](Vec3 hit) {
		const float d = std::hypot(hit.x-point.x,hit.z-point.z);
		if (d>=nearest) return false;
		nearest = d;
		return true;
	};
	if (groundOrder==Action::Move || selectedBuilding)
	{
		const bool truck = !selectedBuilding && std::ranges::any_of(mission.roster,[](const auto& u) {
			return u.selected && u.Alive() && u.tank && u.tank->Collector();
		});
		if (truck)
		{
			int source = 0;
			ForEachPickup(mission,mission.Side(),[&](Pickup stock) {
				if (closer(stock.point)) source = stock.id;
			});
			if (source) { Submit({Action::Haul,source}); return; }
		}
		for (unsigned i=0;i<mission.buildings.size();++i)
		{
			const auto& b = mission.buildings[i];
			if (b.health && b.side!=int(mission.Side()) && mission.InView(b.point) && closer(b.point)) building = int(i);
		}
		if (selectedBuilding)
		{
			if (building>=0) Submit({Action::FocusDefense,int(*selectedBuilding),building});
			return;
		}
		for (unsigned i=0;i<mission.roster.size();++i)
		{
			const auto& u = mission.roster[i];
			if (i/Mission::teamSize!=mission.Side() && u.Alive() && !u.Passenger() && mission.InView(u.Position()) && closer(u.Position()))
				focus = int(i);
		}
	}
	if (focus>=0) OrderAt(point,focus);
	else if (building>=0) OrderAt(mission.buildings[unsigned(building)].point,-1,building);
	else OrderAt(point,-1,-1,true);
}

void Game::DrawMinimap(bool collecting, std::optional<Vec3> radar, const Order* route)
{
	const auto x = minimap.Left(), y = Minimap::top, d = Minimap::size;
	const auto plot = [&](Vec3 point) { return minimap.Plot(point); };
	constexpr Color base{11,25,32}, gold{255,196,61}, white{246,245,224};
	const float s = label.scale;
	const auto rect = [&](float a,float b,float w,float h,Color color) {
		renderer.fill_rect({a*s,b*s,w*s,h*s},color);
	};
	const auto marker = [&](Vec3 point,float radius,Color tint) {
		const auto p = plot(point);
		rect(p.x-radius-1,p.y-radius-1,radius*2+2,radius*2+2,base);
		rect(p.x-radius,p.y-radius,radius*2,radius*2,tint);
	};
	session.skin.Plate(s,{x-9,y-9,d+18,d+18});
	rect(x-4,y-4,d+8,d+8,base);
	rect(x-4,y-4,d+8,2,minimap.Contains(mouse) || minimap.dragging ? gold : hudTeams[mission.Side()]);
	renderer.draw(minimap.terrain.texture(),{x*s,y*s,d*s,d*s},{.tint={169,192,185}});
	const auto* sight = mission.Viewer();
	if (sight)
	{
		const float n = float(sight->extent);
		renderer.draw_region(fogLayer.mask,{FogLayer::border,FogLayer::border,n,n},{x*s,y*s,d*s,d*s},{.tint=FogLayer::dark});
	}
	renderer.set_clip(simplegl::PixelRect{int(x*s),int(y*s),int(d*s),int(d*s)});
	if (route) DrawRoute(*route,true);
	// A flat world-space ring would cut through hills. Draw only the
	// outline over the clipped chart so placement never reveals terrain.
	if (radar)
	{
		const auto center = plot(*radar);
		const float radius = Building::radarSight*minimap.scale;
		constexpr int dots = 64;
		for (int i=0;i<dots;++i)
		{
			const float angle = float(i)*(2*std::numbers::pi_v<float>/dots);
			rect(center.x+radius*std::cos(angle)-.85f,center.y+radius*std::sin(angle)-.85f,1.7f,1.7f,{113,238,244});
		}
	}
	if (sight && collecting)
	{
		// A hollow pin is a place to check, never a live stock report.
		// Use the same remembered pickups as automatic haulers.
		const auto pin = [&](Vec3 point, ResourceKind kind) {
			if (sight->Visible(point)) return;
			marker(point,2,kind==ResourceKind::Energy ? Color{67,157,185} : Color{171,140,74});
			const auto p = plot(point);
			rect(p.x-1,p.y-1,2,2,base);
		};
		for (unsigned i=0;i<sight->stock.size();++i)
			if (sight->stock[i]>0) pin(map.yard.resources[i].shape.center,map.yard.resources[i].kind);
		for (const auto& scrap : sight->salvage) pin(scrap.origin,scrap.kind);
	}
	for (const auto& site : map.yard.resources)
		if (site.remaining && mission.InView(site.shape.center)) marker(site.shape.center,1.6f,site.kind==ResourceKind::Energy ? energyColor : gold);
	for (const auto& scrap : map.deposits) if (mission.InView(scrap.origin)) marker(scrap.origin,1.2f,scrap.kind==ResourceKind::Energy ? energyColor : Color{248,162,40});
	for (const auto& mine : mission.mines)
		if (!sight || (mine.Visible(mission.Side()) && sight->Visible(mine.point))) marker(mine.point,1.25f,{255,56,35});
	for (const auto& b : mission.buildings)
	{
		if (!b.health || !mission.InView(b.point)) continue;
		marker(b.point,b.type==Structure::HQ ? 4 : (b.type==Structure::Wall || b.type==Structure::WirePost) ? 1 : 2.4f,hudTeams[unsigned(b.side)]);
		if (b.type==Structure::HQ) marker(b.point,1,white);
	}
	for (const auto& u : mission.roster)
		if (u.Alive() && !u.Passenger() && mission.InView(u.Position()))
			marker(u.Position(),u.tank ? 1.8f : 1.2f,u.selected ? white : hudTeams[unsigned(u.Actor().team)]);
	for (const auto& drop : mission.drops)
		if (drop.Present(mission.ticks) && mission.InView(drop.point))
			KitBadge(drop.kind,plot(drop.point),10);
	DrawRallies(true);
	for (const auto& hit : mission.alarm.reports)
	{
		if (!hit.Active(mission.ticks)) continue;
		const auto at = plot(hit.point);
		const float phase = float((mission.ticks-hit.opened)%60)/60;
		const bool troops = hit.kind==Alarm::Squad;
		const float r = troops ? 5+phase*6 : 7+phase*10;
		const auto opacity = static_cast<std::uint8_t>(255-155*phase);
		const Color flash = troops ? Color{255,172,61,opacity} : Color{255,76,45,opacity};
		for (float sign : {-1.f,1.f})
		{
			rect(at.x-r,at.y+sign*r-1,2*r,2,flash);
			rect(at.x+sign*r-1,at.y-r,2,2*r,flash);
		}
	}
	// Show the visible ground, including the perspective widening at the far edge.
	const float bottom = FieldBottom();
	const Vec2 corners[]{plot(Unproject({0,57})),plot(Unproject({Width(),57})),
		plot(Unproject({Width(),bottom})),plot(Unproject({0,bottom}))};
	Vec2 a = corners[3];
	for (auto b : corners)
	{
		const float dx = b.x-a.x, dy = b.y-a.y;
		renderer.fill_rect({a.x*s,a.y*s,std::hypot(dx,dy)*s,s},{251,251,219,210},{.rotation=std::atan2(dy,dx)});
		a = b;
	}
	if (const auto* mark = mission.TeamMarker())
	{
		const auto p = plot(*mark);
		const auto color = hudTeams[mission.Side()];
		const float r = 5+float(mission.ticks%60)/12;
		marker(*mark,2.5f,color);
		for (float sign : {-1.f,1.f})
		{
			rect(p.x-1,p.y+sign*r-2,2,4,color);
			rect(p.x+sign*r-2,p.y-1,4,2,color);
		}
	}
	renderer.set_clip({});
}
