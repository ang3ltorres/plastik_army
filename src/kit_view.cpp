#include "game.hpp"
#include "platform.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

using namespace simplegl;

// One flat-shaded mesh per case, including the insignia and webbing.
// Building the short runs of colored faces once keeps the draw count fixed.
static void Quad(MeshData& mesh, Color color, Vec3 a, Vec3 b, Vec3 c, Vec3 d)
{
	const auto i = unsigned(mesh.vertices.size());
	const auto n = cross(b-a,d-a);
	const auto normal = n*(1/std::sqrt(dot(n,n)));
	for (auto p : {a,b,c,d})
	{
		mesh.vertices.push_back({p,color});
		mesh.normals.push_back(normal);
	}
	mesh.indices.insert(mesh.indices.end(),{i,i+1,i+2,i,i+2,i+3});
}

static MeshData Case(Kit kind)
{
	MeshData mesh;
	mesh.bounds = {{-1.2f,0,-1.2f},{1.2f,1.76f,1.2f}};
	const auto shell = Spec(kind).color;
	constexpr Color steel{37,55,66}, paper{255,251,221}, trim{88,111,117};
	constexpr Vec3 up{0,1,0};
	// Chamfer the corners, with a dark lip under the lid.
	constexpr float w = 1.12f, c = .92f;
	constexpr Vec3 corners[]{{-c,0,w},{c,0,w},{w,0,c},{w,0,-c},{c,0,-w},{-c,0,-w},{-w,0,-c},{-w,0,c}};
	const auto band = [&](float y, float top, float lo, float hi, Color color) {
		for (unsigned i=0;i<std::size(corners);++i)
		{
			auto a = corners[i], b = corners[(i+1)%std::size(corners)];
			Quad(mesh,color,a*lo+up*y,b*lo+up*y,b*hi+up*top,a*hi+up*top);
		}
	};
	band(0,.14f,.94f,1,steel);
	band(.14f,1.32f,1,1,shell);
	band(1.32f,1.43f,1,1.035f,steel);
	band(1.43f,1.56f,1.035f,1.035f,shell);
	band(1.56f,1.68f,1.035f,.91f,paper);
	// The symbol has the same orientation on each side, including from
	// above. Shape alone distinguishes the three kits in the distance.
	const auto badge = [&](Vec3 center, Vec3 right, Vec3 top) {
		const auto at = [&](float x,float y){ return center+right*x+top*y; };
		const auto bar = [&](float x,float y,float half,float height, float tilt = 0) {
			Quad(mesh,paper,at(x-half,y-height-tilt),at(x+half,y-height+tilt),
				at(x+half,y+height+tilt),at(x-half,y+height-tilt));
		};
		if (kind==Kit::FirstAid)
		{
			bar(0,0,.85f,.26f);
			bar(0,.55f,.26f,.29f);
			bar(0,-.55f,.26f,.29f);
		}
		else if (kind==Kit::DoubleTime)
		{
			for (const float y : {-.4f,.34f})
			{
				bar(-.38f,y,.38f,.19f,.24f);
				bar( .38f,y,.38f,.19f,-.24f);
			}
		}
		else for (const float x : {-.52f,0.f,.52f})
		{
			bar(x,-.02f,.17f,.49f);
			bar(x,-.71f,.17f,.1f);
			Quad(mesh,paper,at(x-.17f,.47f),at(x+.17f,.47f),at(x+.05f,.82f),at(x-.05f,.82f));
		}
	};
	for (unsigned i=0;i<8;i+=2)
	{
		const auto normal = (corners[i]+corners[i+1])*(.5f/w);
		const auto right = cross(up,normal);
		const auto center = normal*(w+.01f);
		for (float x : {-.75f,.75f})
		{
			const auto p = center+right*x, dx = right*.079f;
			Quad(mesh,steel,p-dx+up*.14f,p+dx+up*.14f,p+dx+up*1.32f,p-dx+up*1.32f);
			const auto buckle = p+normal*.009f, edge = right*.12f;
			Quad(mesh,trim,buckle-edge+up*.94f,buckle+edge+up*.94f,buckle+edge+up*1.18f,buckle-edge+up*1.18f);
		}
		const auto plate = center+up*.73f, edge = right*.55f, tall = up*.54f;
		Quad(mesh,steel,plate-edge-tall,plate+edge-tall,plate+edge+tall,plate-edge+tall);
		badge(plate+normal*.014f,right*.56f,up*.56f);
	}
	for (unsigned i=0;i<8;i+=2)
	{
		const auto at = [&](unsigned j){ return corners[j%8]*.91f+up*1.68f; };
		Quad(mesh,steel,at(i),at(i+1),at(i+2),up*1.68f);
	}
	badge(up*1.701f,{1,0,0},{0,0,-1});
	Quad(mesh,steel,{-1,0,-1},{1,0,-1},{1,0,1},{-1,0,1});
	return mesh;
}

static MeshData CargoChute()
{
	MeshData mesh;
	mesh.bounds = {{-3.2f,1,-3.2f},{3.2f,8,3.2f}};
	constexpr float angle = std::numbers::pi_v<float>/6;
	for (unsigned i=0;i<12;++i)
	{
		const auto radial = [](float a){ return Vec3{std::cos(a),0,-std::sin(a)}; };
		const Vec3 a = radial(float(i)*angle), b = radial(float(i+1)*angle), up{0,1,0};
		const auto color = i%2 ? Color{255,246,212} : Color{204,82,42};
		Quad(mesh,color,a*3.1f+up*5,b*3.1f+up*5,b*2.2f+up*6.7f,a*2.2f+up*6.7f);
		Quad(mesh,color,a*2.2f+up*6.7f,b*2.2f+up*6.7f,b*.24f+up*7.5f,a*.24f+up*7.5f);
		const auto base = a*1.08f+up*1.54f, edge = a*3.1f+up*5, width = cross(a,up)*.032f;
		Quad(mesh,{72,59,47},base-width,base+width,edge+width,edge-width);
	}
	return mesh;
}

void Map::LoadKits(Renderer3D& renderer)
{
	for (unsigned i=0;i<kits.size();++i) kits[i] = renderer.create_mesh(Case(Kit(i)));
	canopy = renderer.create_mesh(CargoChute());
}

void Map::DrawKits(const DrawContext& context, std::span<const FieldDrop> drops, int ticks) const
{
	const float now = float(ticks)-1+context.interpolation;
	for (const auto& drop : drops)
	{
		const bool claimed = drop.taken && ticks-drop.taken<=FieldDrop::pulse;
		if ((!claimed && !drop.Present(ticks)) || !context.Seen(drop.point) || !context.bounds.Visible(drop.point,38)) continue;
		const auto color = drop.contested ? Color{255,63,62} : Spec(drop.kind).color;
		const auto age = std::max(0.f,now-float(drop.taken))/FieldDrop::pulse;
		const float radius = claimed ? 2+6*age : FieldDrop::reach*(1+.05f*std::sin(.09f*now));
		const Vec3 up{0,1,0};
		context.DrawMesh(ring,translation(drop.point+up*.17f)*scaling({radius/ringRadius,1,radius/ringRadius}),
			color,false,{},{},claimed ? age : 0);
		if (claimed && age>.3f) continue;
		const float t = std::max(0.f,float(drop.arrival)-now)/FieldDrop::fall;
		const float hover = std::sin(now*.045f);
		const auto p = drop.point+up*(.34f+.085f*hover+23*t);
		const auto pose = translation(p)*rotation_y(.28f*std::sin(now*.012f))*rotation_x(.08f*t*hover);
		if (t>0) context.DrawMesh(canopy,pose,{},false);
		const float size = claimed ? 1-3*age : 1;
		context.DrawMesh(kits[unsigned(drop.kind)],pose*scaling({size,size,size}));
	}
}

// Draw and hit-test the same spot even when a low camera angle puts
// the crate well above its footprint. The marker stays below the chute.
static Vec3 Marker(const FieldDrop& drop) { return drop.point+Vec3{0,1.2f,0}; }

const FieldDrop* Game::PickKit(Vec2 cursor) const
{
	for (const auto& drop : mission.drops)
	{
		if (!drop.Present(mission.ticks) || !mission.InView(drop.point)) continue;
		const float scale = strategy.Scale(Marker(drop));
		if (scale==0) continue;
		const auto p = Project(Marker(drop));
		if (std::max(std::abs(cursor.x-p.x),std::abs(cursor.y-p.y))<=std::max(11.f,1.35f*scale)) return &drop;
	}
	return nullptr;
}

void Game::KitBadge(Kit kind, Vec2 at, float size)
{
	const float s = label.scale*size/20;
	const auto box = [&](float x,float y,float w,float h,Color color,float angle=0.f) {
		renderer.fill_rect({at.x*label.scale+x*s,at.y*label.scale+y*s,w*s,h*s},color,{.rotation=angle});
	};
	const auto tint = Spec(kind).color;
	box(-10,-10,20,20,{11,23,29});
	if (kind==Kit::FirstAid)
	{
		box(-7,-2.5f,14,5,tint);
		box(-2.5f,-7,5,14,tint);
	}
	else if (kind==Kit::RapidFire)
		for (float x : {-6.5f,-1.5f,3.5f})
		{
			box(x,-5,3,11,tint);
			box(x+.5f,-7,2,2,tint);
		}
	else for (float y : {-8.f,-1.f})
	{
		box(-8,y+4,9,3.5f,tint,-.49f);
		box(.3f,y-.2f,9,3.5f,tint,.49f);
	}
}

void Game::DrawSupplies()
{
	const auto& m = mission;
	const float s = label.scale;
	const auto rect = [&](float x,float y,float w,float h,Color color) {
		renderer.fill_rect({x*s,y*s,w*s,h*s},color);
	};
	constexpr Color panel{15,29,36,245};
	char buf[96];
	if (!m.Observing() && !m.armies[m.Side()].eliminated)
	{
		const auto& kits = m.armies[m.Side()].supplies;
		float y = platform::mobile ? 130.f : 63.f;
		const auto timer = [&](Kit kind, int until) {
			if (until<=m.ticks) return;
			const auto& info = Spec(kind);
			std::snprintf(buf,sizeof buf,"%s   %ds",info.name,(until-m.ticks+59)/60);
			const float w = small.Width(buf)+42;
			rect(10,y,w,26,panel);
			rect(10,y+24,w*float(until-m.ticks)/FieldSupplies::duration,2,info.color);
			KitBadge(kind,{24,y+12},20);
			small.draw(renderer,buf,{39,y+2},info.color);
			y += 30;
		};
		timer(Kit::DoubleTime,kits.speedUntil);
		timer(Kit::RapidFire,kits.rapidUntil);
	}
	if (!m.Strategic()) return;
	const bool hover = !dragging && placement==Placement::None && !debug.open &&
		!pauseOpen && mouse.y>=57 && mouse.y<536 && !(ChartVisible() && minimap.Contains(mouse));
	const auto* selected = hover ? PickKit(mouse) : nullptr;
	for (const auto& drop : m.drops)
	{
		if (!drop.Present(m.ticks) || !m.InView(drop.point)) continue;
		const auto scale = strategy.Scale(Marker(drop));
		if (scale==0) continue;
		const auto p = Project(Marker(drop));
		if (p.x<0 || p.x>Width() || p.y<69 || p.y>524 || (ChartVisible() && minimap.Contains(p))) continue;
		if (scale<8) KitBadge(drop.kind,p,20);
		if (&drop!=selected && !drop.contested) continue;
		const auto& info = Spec(drop.kind);
		const int left = (drop.arrival+FieldDrop::lifetime-m.ticks+59)/60;
		if (drop.contested) std::snprintf(buf,sizeof buf,"%s   /   Contested",info.name);
		else if (!drop.Available(m.ticks)) std::snprintf(buf,sizeof buf,"%s   /   Inbound",info.name);
		else std::snprintf(buf,sizeof buf,"%s   /   %s   /   %ds left",info.name,info.effect,left);
		const float w = small.Width(buf)+18;
		const float x = std::clamp(p.x-w/2,4.f,std::max(4.f,Width()-w-4));
		const float y = std::max(60.f,p.y-std::max(42.f,scale*1.4f+30));
		rect(x,y,w,24,panel);
		small.draw(renderer,buf,{x+9,y+2},drop.contested ? Color{255,130,113} : info.color);
	}
}
