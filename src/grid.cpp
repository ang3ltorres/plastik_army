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
	const auto* sight = debug.Building() ? nullptr : mission.Viewer();

	// At the shallowest tilt a near edge can fall behind the camera. Clip
	// before perspective division so it cannot wrap across the viewport.
	const float near = strategy.zoom*.5f;
	const auto project = [&](Vec3 p) {
		const auto v = strategy.Project(map.yard.Surface(p),width);
		return Vec2{v.x*s,v.y*s};
	};
	const auto segment = [&](Vec2 p,Vec2 q,Color tint,float weight) {
		const float dx=q.x-p.x,dy=q.y-p.y;
		renderer.fill_rect({p.x,p.y,std::hypot(dx,dy),weight*s},tint,{.rotation=std::atan2(dy,dx)});
	};
	const auto line = [&](Vec3 a,Vec3 b,Color tint,float weight) {
		if (sight && (!sight->Visible(a) || !sight->Visible(b))) return;
		float da = strategy.Depth(a)-near, db = strategy.Depth(b)-near;
		if (da<0 && db<0) return;
		if (da<0) a = a+(b-a)*(da/(da-db));
		if (db<0) b = b+(a-b)*(db/(db-da));
		segment(project(a),project(b),tint,weight);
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
	// Limit the grid to a strip around the dragged cells. A diagonal
	// across the yard should not draw the entire placement grid.
	const float extent = map.yard.extent;
	struct Row { float left = Yard::maxExtent, right = -Yard::maxExtent; };
	std::array<Row,WallGrid::maxWidth+1> rows;
	const float margin = half+4*cellSize;
	const auto include = [&](Vec3 p) {
		const float top = std::max(-extent,p.z-margin);
		const float bottom = std::min(extent,p.z+margin);
		for (float z=top;z<=bottom;z+=cellSize)
		{
			auto& row = rows[unsigned(z+extent)/cellSize];
			row.left = std::min(row.left,std::max(-extent,p.x-margin));
			row.right = std::max(row.right,std::min(extent,p.x+margin));
		}
	};
	include(point);
	for (unsigned i=1;i<plan.sections;++i) include(plan.Section(map,i));
	if ((type==Structure::Wall || type==Structure::WirePost) && wallStart) include(*wallStart);
	constexpr Color guide{245,255,236,100};
	// Each grid intersection can belong to four segments. Sample the
	// terrain and project it once, keeping just the two adjacent rows.
	struct Vertex { Vec3 point; Vec2 screen; bool visible; };
	std::array<Vertex,WallGrid::maxWidth+1> strip[2];
	const auto prepare = [&](unsigned i) {
		const auto [left,right] = rows[i];
		const float z = float(i*cellSize)-extent;
		auto& row = strip[i%2];
		for (float x=left;x<=right;x+=cellSize)
		{
			const Vec3 p{x,0,z};
			const bool visible = strategy.Depth(p)>=near && (!sight || sight->Visible(p));
			row[unsigned(x+extent)/cellSize] = {p,visible ? project(p) : Vec2{},visible};
		}
	};
	const auto edge = [&](const Vertex& a,const Vertex& b) {
		if (a.visible && b.visible) segment(a.screen,b.screen,guide,1);
		else if (a.visible!=b.visible) line(a.point,b.point,guide,1);
	};
	prepare(0);
	const unsigned gridWidth = unsigned(mission.walls.width);
	for (unsigned i=0;i<=gridWidth;++i)
	{
		const auto [left,right] = rows[i];
		if (i<gridWidth) prepare(i+1);
		const auto& row = strip[i%2];
		for (float x=left;x<=right;x+=cellSize)
		{
			const auto j = unsigned(x+extent)/cellSize;
			if (x<right) edge(row[j],row[j+1]);
			if (i<gridWidth && x>=rows[i+1].left && x<=rows[i+1].right)
				edge(row[j],strip[(i+1)%2][j]);
		}
	}
	auto fill = color;
	fill.a = 60;
	if ((type==Structure::Wall || type==Structure::WirePost) && wallStart) grid(*wallStart,half,1,{255,206,91},3);
	// The sections share one color. Draw the translucent interiors together
	// and then the edges, avoiding two batch switches per wall section.
	for (unsigned i=0;i<plan.sections;++i) square(plan.Section(map,i),half,fill);
	for (unsigned i=0;i<plan.sections;++i) grid(plan.Section(map,i),half,Cells(type),color,2);
	if (type==Structure::Wall || type==Structure::WirePost) return;
	if (type==Structure::Door)
	{
		const auto axis = WallGrid::Direction(plan.turns);
		const auto normal = simplegl::cross(axis,{0,1,0});
		for (float sign : {-1.f,1.f})
		{
			const auto at = point+WallGrid::step[plan.turns]*(cellSize*sign);
			square(at,half,fill);
			grid(at,half,1,color,2);
			const auto tip = point+normal*(5*sign);
			line(point,tip,color,3);
			for (float d : {-1.f,1.f}) line(tip,tip-normal*(1.6f*sign)+axis*d,color,3);
		}
		return;
	}
	const auto facing = map.Facing(plan.side,plan.turns);
	const auto front = Front(facing), side = Front(facing+1);
	const float reach = type>=Structure::Garage ? 14.f : half+2;
	const auto tip = point+front*reach;
	line(point+front*half,tip,color,3);
	for (float d : {-1.f,1.f}) line(tip,tip-front*1.8f+side*d,color,3);
}
