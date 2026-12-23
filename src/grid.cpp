#include "game.hpp"

#include <algorithm>
#include <cmath>

using simplegl::Vec2;
using simplegl::Vec3;
using simplegl::Color;

void Game::DrawGrid(const Construction& plan, Color color)
{
	const auto width = Width();
	const float s = label.scale;
	const auto point = plan.point;
	const auto type = plan.type;
	const float half = HalfFootprint(type);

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
	// Align the guide to cell edges for both odd and even footprints.
	// Follow the terrain one cell at a time, including along long walls.
	const auto end = plan.Section(plan.sections-1);
	const float margin = half+4*cellSize;
	const float left = std::max(-Yard::extent,std::min(point.x,end.x)-margin);
	const float right = std::min(Yard::extent,std::max(point.x,end.x)+margin);
	const float top = std::max(-Yard::extent,std::min(point.z,end.z)-margin);
	const float bottom = std::min(Yard::extent,std::max(point.z,end.z)+margin);
	constexpr Color guide{245,255,236,100};
	for (float z=top;z<=bottom;z+=cellSize)
		for (float x=left;x<=right;x+=cellSize)
		{
			if (x<right) line({x,0,z},{x+cellSize,0,z},guide,1);
			if (z<bottom) line({x,0,z},{x,0,z+cellSize},guide,1);
		}
	auto fill = color;
	fill.a = 60;
	for (unsigned i=0;i<plan.sections;++i)
	{
		square(plan.Section(i),half,fill);
		grid(plan.Section(i),half,Cells(type),color,2);
	}
	if (type==Structure::Wall) return;
	const auto facing = Facing(mission.Side(),plan.turns);
	const auto front = Front(facing), side = Front(facing+1);
	const float reach = type>=Structure::Garage ? 14.f : half+2;
	const auto tip = point+front*reach;
	line(point+front*half,tip,color,3);
	for (float d : {-1.f,1.f}) line(tip,tip-front*1.8f+side*d,color,3);
}
