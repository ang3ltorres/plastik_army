#include "world.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace simplegl;

// A bright cartridge-sized tip with a tapered amber tail. Local -Z leads
// the round, like the three textured projectile models.
static MeshData Tracer()
{
	MeshData mesh;
	mesh.vertices = {{{0,0,-.16f},{255,252,214}},{{0,0,1},{135,39,3}}};
	for (unsigned i=0;i<6;++i)
	{
		const float a = float(i)*std::numbers::pi_v<float>/3;
		mesh.vertices.push_back({{std::cos(a),std::sin(a),0},{255,190,69}});
		const auto j = 2+(i+1)%6;
		mesh.indices.insert(mesh.indices.end(),{0,j,2+i,1,2+i,j});
	}
	return mesh;
}

Ordnance::Ordnance(Renderer3D& renderer, const std::string& directory)
{
	const auto path = directory+"ordnance.glb";
	const auto load = [&](const char* part, bool lit = false) {
		return renderer.create_mesh(load_gltf(path.c_str(),{.load_normals=lit,.load_textures=true,.root_node=part}));
	};
	tracer = renderer.create_mesh(Tracer());
	rocket = load("rocket",true);
	grenade = load("grenade",true);
	shell = load("shell",true);
	dome = load("dome");
	ring = load("ring");
	smoke = load("smoke");
	flame = load("flame_explosion");
	flare = load("lightflare");
	jet = load("flamethrower");
}

void ShotEffects::Explode(Explosion event)
{
	bursts[nextBurst] = {event,0,float(nextBurst)*2.3999632f};
	nextBurst = (nextBurst+1)%bursts.size();
}

static Mat4 FacingAlong(Vec3 point, Vec3 forward)
{
	const auto back = forward*(-1.f/std::sqrt(std::max(dot(forward,forward),1.e-10f)));
	auto right = cross(std::abs(back.y)<.99f ? Vec3{0,1,0} : Vec3{1,0,0},back);
	right = right*(1.f/std::sqrt(std::max(dot(right,right),1.e-10f)));
	const auto up = cross(back,right);
	return {{right.x,right.y,right.z,0, up.x,up.y,up.z,0, back.x,back.y,back.z,0, point.x,point.y,point.z,1}};
}

static Color Opacity(Color color, float amount)
{
	color.a = std::uint8_t(255*std::clamp(amount,0.f,1.f));
	return color;
}

void ShotEffects::Draw(const DrawContext& context, const Ordnance& art) const
{
	auto& scene = context.renderer;
	const auto& vp = context.view_projection;
	auto billboard = [&](const Mesh3D& image, Vec3 point, float radius, Color tint, Blend blend) {
		const auto axis = point-context.eye;
		if (!tint.a || dot(axis,axis)<.16f) return;
		scene.draw(image,vp*FacingAlong(point,axis)*scaling({radius,radius,1}),tint,false,blend);
	};

	// Draw solid projectiles first. Store only a bounded set of smoke
	// puffs, with analytic motion instead of simulated particle bodies.
	struct Puff { Vec3 point; float size, distance; Color tint; };
	std::array<Puff,512> smoke;
	std::size_t count = 0;
	const auto puff = [&](Vec3 p,float size,Color tint) {
		if (count==smoke.size() || !tint.a) return;
		smoke[count++] = {p,size,dot(p-context.eye,p-context.eye),tint};
	};
	const auto head = [&](const Projectile& p) {
		return p.previous+(p.position-p.previous)*context.interpolation;
	};
	for (const auto& p : projectiles)
	{
		if (p.remaining<=0) continue;
		const auto point = head(p);
		const auto delta = point-context.eye;
		const float distance = std::sqrt(dot(delta,delta));
		if (distance<(p.source || p.emplacement ? 3.5f : .85f)) continue;
		if (p.weapon==Weapon::Flame) continue;
		auto transform = FacingAlong(point,p.direction);
		const float scale = std::clamp(distance*.023f,1.f,2.6f);
		if (p.shell || p.weapon==Weapon::Bazooka || p.weapon==Weapon::Mortar || p.weapon==Weapon::Frag)
		{
			const bool rocket = p.weapon==Weapon::Bazooka;
			const bool grenade = p.weapon==Weapon::Frag;
			if (grenade) transform = transform*rotation_x(13*p.age)*rotation_y(5*p.age);
			const auto& mesh = grenade ? art.grenade : rocket ? art.rocket : art.shell;
			auto tint = TeamColor(p.team);
			tint.r = std::uint8_t(65+3*tint.r/4);
			tint.g = std::uint8_t(65+3*tint.g/4);
			tint.b = std::uint8_t(65+3*tint.b/4);
			context.DrawMesh(mesh,transform*scaling({scale,scale,scale}),tint,false);
			if (rocket || p.shell)
			{
				for (int i=1;i<=(rocket ? 6 : 3);++i)
				{
					const float lag = .018f*float(i);
					if (p.age<lag) break;
					const float gap = (rocket ? .4f : .24f)*scale + Spec(p.weapon).speed*lag;
					puff(point-p.direction*gap+Vec3{0,lag*3,0},scale*(.22f+lag*4),
						Opacity({219,199,159},.68f-lag*5));
				}
			}
		}
		else
		{
			const float r = std::clamp(.018f+distance*.0018f,.018f,.3f);
			scene.draw(art.tracer,vp*transform*scaling({r,r,.57f*scale}));
		}
	}

	for (const auto& fx : bursts)
	{
		const auto [point,r] = fx.blast;
		if (r<=0 || fx.age<.09f) continue;
		const float t = fx.age;
		for (int i=0;i<4;++i)
		{
			const float a = fx.angle+float(i)*2.4f;
			const auto drift = Vec3{std::cos(a)*.26f,.46f+.12f*float(i),std::sin(a)*.26f};
			puff(point+drift*(r*(.4f+t)),r*(.33f+.38f*t),Opacity({66,56,48},1.2f-t*.8f));
		}
	}
	auto clouds = std::span(smoke).first(count);
	std::ranges::sort(clouds,std::greater{},&Puff::distance);
	for (const auto& cloud : clouds)
		billboard(art.smoke,cloud.point,cloud.size,cloud.tint,Blend::alpha);

	const auto glow = [&](const Mesh3D& image, Vec3 p, float size, Color tint) {
		billboard(image,p,size,tint,Blend::additive);
	};
	for (const auto& f : flashes)
		if (f.life>0) glow(art.flare,f.point,f.size*(.5f+f.life*9),Opacity({255,197,90},f.life*18));
	for (const auto& p : projectiles)
	{
		if (p.remaining<=0) continue;
		const auto point = head(p);
		const auto delta = point-context.eye;
		const float d2 = dot(delta,delta);
		if (d2<(p.source || p.emplacement ? 14.f : 1.5f)) continue;
		if (p.weapon==Weapon::Flame)
			glow(art.jet,point,.32f+1.8f*p.age,{255,198,115,200});
		else if (p.shell || p.weapon==Weapon::Bazooka)
			glow(art.flame,point-p.direction*(p.shell ? .32f : .61f),.48f,{255,174,84,237});
		else if (p.weapon!=Weapon::Frag && p.weapon!=Weapon::Mortar)
			glow(art.flare,point,.10f+std::min(1.2f,std::sqrt(d2)*.009f),{255,196,114,236});
	}
	for (const auto& fx : bursts)
	{
		const auto [point,r] = fx.blast;
		const float t = fx.age;
		if (r<=0 || t>.83f) continue;
		if (t<.42f)
		{
			const float wave = r*(.1f+std::sqrt(t*2.4f));
			const auto root = vp*translation(point)*rotation_y(fx.angle+t);
			scene.draw(art.ring,root*scaling({wave,r*.48f,wave}),Opacity({255,124,39},.51f-t*1.22f),false,Blend::additive);
			scene.draw(art.dome,root*scaling({wave*.87f,wave,wave*.87f}),Opacity({255,183,79},1-t*2.38f),false,Blend::additive);
		}
		const float size = r*(.22f+std::sqrt(t)*1.1f);
		const auto core = point+Vec3{0,r*(.17f+t*.65f),0};
		glow(art.flame,core,size,Opacity({255,164,64},1.15f-t*1.62f));
		if (t<.21f) glow(art.flare,core,r*1.3f,Opacity({255,224,158},1-t*4.8f));
		// Short ballistic sparks vary their spread independently of the match RNG.
		for (int i=0;i<7;++i)
		{
			const float a = fx.angle+float(i)*2.4f;
			const float lift = 1.15f+.33f*float(i%4);
			const Vec3 spark{std::cos(a),lift-t*2.4f,std::sin(a)};
			glow(art.flame,point+spark*(r*t*1.27f),r*(.16f-.12f*t),Opacity({255,171,55},1.35f-t*1.63f));
		}
	}
}
