#include "game.hpp"

#include <algorithm>
#include <cmath>

using simplegl::Vec2;
using simplegl::Vec3;
using simplegl::Color;

void Game::DrawGrid(bool preview, Vec3 point, Structure type, Color color)
{
	const auto width = Width();
	const float s = label.scale;
	const bool building = placement>=Placement::Depot;
	const int tile = Mission::Tile(point);
	const float half = building ? HalfFootprint(type) : 10.f;
	if (!building && tile>=0) point = Mission::Center(tile);

	// At the shallowest tilt a near edge can fall behind the camera. Clip
	// before perspective division so it cannot wrap across the viewport.
	const float near = strategy.zoom*.5f;
	const auto project = [&](Vec3 p) {
		const auto v = strategy.Project(map.yard.Surface(p),width);
		return Vec2{v.x*s,v.y*s};
	};
	const auto line = [&](Vec3 a,Vec3 b,Color tint,float weight) {
		float da = strategy.Depth(a)-near, db = strategy.Depth(b)-near;
		if (da<0 && db<0) return;
		if (da<0) a = a+(b-a)*(da/(da-db));
		if (db<0) b = b+(a-b)*(db/(db-da));
		const auto p = project(a), q = project(b);
		const float dx=q.x-p.x,dy=q.y-p.y;
		renderer.fill_rect({p.x,p.y,std::hypot(dx,dy),weight*s},tint,{.rotation=std::atan2(dy,dx)});
	};
	const auto square = [&](Vec3 p,float r,Color tint) {
		const Vec3 x{r,0,0}, z{0,0,r};
		std::array<Vec2,5> polygon;
		unsigned count = 0;
		auto a = p-x+z;
		for (auto b : {p-x-z,p+x-z,p+x+z,p-x+z})
		{
			const auto da = strategy.Depth(a)-near, db = strategy.Depth(b)-near;
			if ((da<0)!=(db<0)) polygon[count++] = project(a+(b-a)*(da/(da-db)));
			if (db>=0) polygon[count++] = project(b);
			a = b;
		}
		for (unsigned i=2;i<count;++i) renderer.fill_triangle(polygon[0],polygon[i-1],polygon[i],tint);
	};
	const auto grid = [&](Vec3 p,float r,int divisions,Color tint,float weight) {
		for (int i=0;i<=divisions;++i)
		{
			const float t = 2*r*float(i)/float(divisions)-r;
			line(p+Vec3{t,0,-r},p+Vec3{t,0,r},tint,weight);
			line(p+Vec3{-r,0,t},p+Vec3{r,0,t},tint,weight);
		}
	};
	constexpr Color colors[]{{143,240,126},{255,155,83},{114,190,255},{212,209,217}};
	const auto& owners = mission.owners;
	for (unsigned i=0;i<owners.size();++i)
	{
		if (owners[i]<0) continue;
		auto tint = colors[owners[i]];
		tint.a = placement==Placement::None ? 36 : 72;
		square(Mission::Center(int(i)),10,tint);
	}
	const auto plan = type==Structure::Wall ? WallPlan(point) : Construction{type,point,rotation};
	if (preview)
	{
		auto fill = color;
		fill.a = 60;
		for (unsigned i=0;i<plan.sections;++i) square(plan.Section(mission.Side(),i),half,fill);
	}
	for (unsigned i=0;i<owners.size();++i)
	{
		const int owner = owners[i];
		if (owner<0 && placement==Placement::None) continue;
		const auto p = Mission::Center(int(i));
		auto tint = owner<0 ? Color{248,242,211,60} : colors[owner];
		if (owner>=0) tint.a = 140;
		grid(p,10,1,tint,1.5f);
		if (building && owner==int(mission.Side())) grid(p,10,20/cellSize,{245,255,236,100},1);
	}
	if (!preview) return;
	for (unsigned i=0;i<plan.sections;++i) grid(plan.Section(mission.Side(),i),half,building ? Cells(type) : 1,color,2);
	if (!building || type==Structure::Wall) return;
	const auto facing = Facing(mission.Side(),rotation);
	const auto front = Front(facing), side = Front(facing+1);
	const float reach = type>=Structure::Garage ? 14.f : half+2;
	const auto tip = point+front*reach;
	line(point+front*half,tip,color,3);
	for (float d : {-1.f,1.f}) line(tip,tip-front*1.8f+side*d,color,3);
}
