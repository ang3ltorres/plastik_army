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

// A tiny faceted chip, shaded once in vertex colors. Its long edge
// catches the light as it tumbles away from the point of contact.
static MeshData Chip()
{
	MeshData mesh;
	mesh.vertices = {{{0,.45f,0},{255,255,255}}, {{-1,0,0},{154,154,154}},
		{{.42f,0,.56f},{235,235,235}}, {{1,0,-.45f},{216,216,216}}, {{0,-.54f,0},{84,84,84}}};
	mesh.indices = {0,1,2,0,2,3,0,3,1,4,2,1,4,3,2,4,1,3};
	return mesh;
}

// The RTS flame texture tiles horizontally along a beam. Feather both
// ends so consecutive, independently travelling shots overlap cleanly.
static MeshData FlameStrip(const char* path)
{
	auto mesh = load_gltf(path,{.load_textures=true,.root_node="flamethrower"});
	mesh.vertices.clear();
	mesh.texture_coordinates.clear();
	mesh.indices.clear();
	mesh.bounds = {{0,-1,0},{1,1,0}};
	constexpr float stops[]{0,.18f,.72f,1};
	for (float u : stops)
	{
		const auto a = std::uint8_t(u==0 || u==1 ? 0 : 255);
		const float width = .54f+.46f*u;
		const auto i = unsigned(mesh.vertices.size());
		mesh.vertices.push_back({{u,-width,0},{255,196,95,a}});
		mesh.vertices.push_back({{u, width,0},{255,196,95,a}});
		mesh.texture_coordinates.insert(mesh.texture_coordinates.end(),{{u,1},{u,0}});
		if (i) mesh.indices.insert(mesh.indices.end(),{i-2,i,i+1,i-2,i+1,i-1});
	}
	mesh.draw_ranges = {{0,mesh.indices.size(),0}};
	return mesh;
}

Ordnance::Ordnance(Renderer3D& renderer, const std::string& directory)
{
	const auto path = directory+"ordnance.glb";
	const auto load = [&](const char* part, bool lit = false) {
		auto data = load_gltf(path.c_str(),{.load_normals=lit,.load_textures=true,.root_node=part});
		return lit ? CreateTeamMesh(renderer,data) : renderer.create_mesh(data);
	};
	tracer = renderer.create_mesh(Tracer());
	chip = renderer.create_mesh(Chip());
	rocket = load("rocket",true);
	grenade = load("grenade",true);
	shell = load("shell",true);
	dome = load("dome");
	ring = load("ring");
	smoke = load("smoke");
	flame = load("flame_explosion");
	flare = load("lightflare");
	jet = renderer.create_mesh(FlameStrip(path.c_str()));
	fireball = load("fireball");
	spikes = load("spikes");
	shock = load("shock");
	crater = load("crater");
	ember = load("grenadedebris");
}

void ShotEffects::Strike(Vec3 point, Vec3 direction, Team team)
{
	clashes[nextClash] = {point,direction,team,Clash::duration,float(nextClash)*2.3999632f};
	nextClash = (nextClash+1)%clashes.size();
}

void ShotEffects::Explode(Explosion event)
{
	if (event.kind==Explosion::Building || event.kind==Explosion::Demolition)
	{
		marks[nextMark] = {event.point,event.radius*.72f,30.f};
		nextMark = (nextMark+1)%marks.size();
	}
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

// A bounded queue per frequently repeated mesh. Smoke stays in its sorted
// order. Additive sparks can share a draw even when emitted by different hits.
template<std::size_t size = 48>
struct EffectBatch
{
	Renderer3D& scene;
	const Mesh3D& mesh;
	Blend blend;
	bool cull{};
	std::array<UnlitInstance,size> items{};
	unsigned count{};

	void Add(const Mat4& transform, Color tint = {})
	{
		items[count++] = {transform,tint};
		if (count==items.size()) Flush();
	}

	void Flush()
	{
		if (count) scene.draw_instances(mesh,std::span(items).first(count),cull,blend);
		count = 0;
	}
};

void ShotEffects::Draw(const DrawContext& context, const Ordnance& art) const
{
	// During base construction and quiet stretches avoid preparing any
	// particle buffers. Neither this check nor drawing advances the effects.
	if (std::ranges::none_of(bursts,[](const Burst& b) { return b.blast.radius>0; }) &&
		std::ranges::none_of(marks,[](const Scorch& m) { return m.life>0; }) &&
		std::ranges::none_of(flashes,[](const Flash& f) { return f.life>0; }) &&
		std::ranges::none_of(clashes,[](const Clash& c) { return c.life>0; }) &&
		projectiles.empty()) return;
	auto& scene = context.renderer;
	const auto& vp = context.view_projection;
	EffectBatch<> tracers{scene,art.tracer,Blend::opaque}, haze{scene,art.smoke,Blend::alpha};
	EffectBatch<> flares{scene,art.flare,Blend::additive}, flames{scene,art.flame,Blend::additive};
	EffectBatch<> embers{scene,art.ember,Blend::additive}, shocks{scene,art.shock,Blend::additive};
	const auto billboard = [&](EffectBatch<>& batch, Vec3 point, float radius, Color tint) {
		const auto axis = point-context.eye;
		if (!tint.a || !context.Seen(point) || dot(axis,axis)<.16f) return;
		auto frame = vp*FacingAlong(point,axis);
		// Scale the right and up columns of the billboard in clip space.
		for (unsigned i=0;i<8;++i) frame.values[i] *= radius;
		batch.Add(frame,tint);
	};

	EffectBatch<> chips{scene,art.chip,Blend::opaque};
	for (const auto& hit : clashes)
	{
		if (hit.life<=0 || !context.Seen(hit.point) || !context.bounds.Visible(hit.point,1)) continue;
		const float t = Clash::duration-hit.life;
		if (t<.085f) billboard(flares,hit.point,.22f,Opacity({255,226,147},.9f-10*t));
		const auto tint = TeamColor(hit.team);
		const auto side = Vec3{hit.direction.z,0,-hit.direction.x};
		for (int i=0;i<5;++i)
		{
			const float a = hit.phase+float(i)*2.4f;
			const auto spread = side*(2.1f*std::cos(a))-hit.direction*(.76f+.56f*std::sin(3*a));
			const auto p = hit.point+spread*t+Vec3{0,t*(1.4f+1.35f*std::sin(a)-7*t),0};
			if (!context.Seen(p)) continue;
			const float r = (.024f+.006f*float(i%3))*std::min(1.f,hit.life*9);
			chips.Add(vp*translation(p)*rotation_y(a+24*t)*rotation_x(a-18*t)*scaling({r,r,r}),tint);
		}
	}
	chips.Flush();

	const auto ground = [&](EffectBatch<>& batch, Vec3 point, float r, Color tint) {
		batch.Add(vp*translation(point)*rotation_x(-std::numbers::pi_v<float>*.5f)*scaling({r,r,1}),tint);
	};
	EffectBatch<> craters{scene,art.crater,Blend::alpha};
	for (const auto& mark : marks)
		if (mark.life>0 && context.Seen(mark.point) && context.bounds.Visible(mark.point,mark.radius))
			ground(craters,mark.point,mark.radius,Opacity({255,255,255},mark.life/6));
	craters.Flush();

	// Draw solid projectiles first. Store only a bounded set of smoke
	// puffs, with analytic motion instead of simulated particle bodies.
	struct Puff { Vec3 point; float size, distance; Color tint; };
	std::array<Puff,512> smoke;
	std::size_t count = 0;
	const auto puff = [&](Vec3 p,float size,Color tint) {
		if (count==smoke.size() || !tint.a || !context.Seen(p)) return;
		smoke[count++] = {p,size,dot(p-context.eye,p-context.eye),tint};
	};
	const auto head = [&](const Projectile& p) {
		return p.previous+(p.position-p.previous)*context.interpolation;
	};
	for (const auto& p : projectiles)
	{
		const auto point = head(p);
		if (!context.Seen(point)) continue;
		const auto delta = point-context.eye;
		const float distance = std::sqrt(dot(delta,delta));
		if (distance<(p.source.count ? 3.5f : .85f)) continue;
		if (p.weapon==Weapon::Flame) continue;
		auto transform = FacingAlong(point,p.direction);
		const bool missile = p.weapon==Weapon::Missile;
		const float scale = std::clamp(distance*.023f,1.f,2.6f)*(missile ? .72f : 1.f);
		const bool rocket = missile || p.weapon==Weapon::Bazooka;
		if (p.shell || rocket || p.weapon==Weapon::Mortar || p.weapon==Weapon::Frag)
		{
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
					const float lag = (missile ? .009f : .018f)*float(i);
					if (p.age<lag) break;
					const float gap = (rocket ? .4f : .24f)*scale + p.Ballistics().speed*lag;
					puff(point-p.direction*gap+Vec3{0,lag*3,0},scale*(.22f+lag*4),
						Opacity({219,199,159},.68f-lag*5));
				}
			}
		}
		else
		{
			const float r = std::clamp(.018f+distance*.0018f,.018f,.3f);
			tracers.Add(vp*transform*scaling({r,r,.57f*scale}));
		}
	}

	// Tracers and solid rounds both write depth. Finish both batches
	// before the sorted smoke pass so a puff can never cover a nearer shot.
	tracers.Flush();
	context.Flush();
	for (const auto& fx : bursts)
	{
		const auto [point,r,kind,source] = fx.blast;
		if (r<=0 || fx.age<.09f || !context.Seen(point) || !context.bounds.Visible(point,r*3)) continue;
		const float t = fx.age*(1.55f/fx.blast.Lifetime());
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
		billboard(haze,cloud.point,cloud.size,cloud.tint);
	haze.Flush();

	// The remaining additive effects test depth but never write it.
	for (const auto& f : flashes)
		if (f.life>0) billboard(flares,f.point,f.size*(.5f+f.life*9),Opacity({255,197,90},f.life*18));
	for (const auto& p : projectiles)
	{
		const auto point = head(p);
		if (!context.Seen(point)) continue;
		const auto delta = point-context.eye;
		const float d2 = dot(delta,delta);
		if (d2<(p.source.count ? 14.f : 1.5f)) continue;
		if (p.weapon==Weapon::Flame)
		{
			// Clip the moving ribbon to the nozzle and the actual flight path.
			// A head-on view sees the hot tip even when the beam is edge-on.
			const auto& flame = Spec(Weapon::Flame);
			const float travel = flame.range-p.remaining-dot(p.position-point,p.direction);
			// Leave room for the separately projected hands in first person.
			const auto source = delta-p.direction*travel;
			const bool close = dot(source,source)<1.4f;
			const float span = std::min(travel-(close ? 1.6f : .3f),4.8f);
			if (span<=0) continue;
			const auto plume = [&](float back) {
				const float drop = close ? 0.f : .48f*std::max(0.f,1-(travel-back)*.17f);
				return point-p.direction*back-Vec3{0,drop,0};
			};
			const auto base = plume(span), end = plume(0);
			if (!context.Seen(base)) continue;
			const auto beam = end-base;
			auto side = cross(beam,base-context.eye);
			const float width = (close ? .34f : 1.f)*std::lerp(.44f,flame.radius*.75f,travel/flame.range);
			side = side*(width/std::sqrt(std::max(dot(side,side),1.e-7f)));
			const Mat4 model{{beam.x,beam.y,beam.z,0, side.x,side.y,side.z,0,
				0,0,1,0, base.x,base.y,base.z,1}};
			scene.draw(art.jet,vp*model,Opacity({},(close ? .62f : .95f)-.71f*p.age),false,Blend::additive);
			billboard(flames,end,width*.46f,{255,188,77,178});
		}
		else if (p.shell || p.weapon==Weapon::Bazooka || p.weapon==Weapon::Missile)
			billboard(flames,point-p.direction*(p.shell ? .32f : p.weapon==Weapon::Missile ? .44f : .61f),.48f,{255,174,84,237});
		else if (p.weapon!=Weapon::Frag && p.weapon!=Weapon::Mortar)
			billboard(flares,point,.10f+std::min(1.2f,std::sqrt(d2)*.009f),{255,196,114,236});
	}
	// The solid explosion shells keep their original backface culling.
	// Small queues bound temporary storage even in a chain reaction.
	EffectBatch<16> domes{scene,art.dome,Blend::additive,true}, rings{scene,art.ring,Blend::additive,true};
	EffectBatch<16> spikes{scene,art.spikes,Blend::additive,true}, fireballs{scene,art.fireball,Blend::additive,true};
	for (const auto& fx : bursts)
	{
		const auto [point,r,kind,source] = fx.blast;
		const float t = fx.age;
		if (r<=0 || !context.Seen(point) || !context.bounds.Visible(point,r*3)) continue;
		const bool impact = kind==Explosion::Impact;
		const bool large = kind==Explosion::Building || kind==Explosion::Demolition;
		const float duration = impact ? .83f : fx.blast.Lifetime();
		const float age = t/duration;
		if (age>=1) continue;
		const auto root = vp*translation(point)*rotation_y(fx.angle);
		const auto expand = [&](EffectBatch<16>& batch, float radius, float height, Color color) {
			if (color.a) batch.Add(root*scaling({radius,height,radius}),color);
		};
		// A brief, flat impact leaves the target visible. Large vehicle and
		// building effects use their own geometry, timings and color keys.
		if (impact && t<.36f)
		{
			const float wave = r*(.1f+std::sqrt(t*2.8f));
			billboard(shocks,point,wave,Opacity({255,171,36},.75f-2.1f*t));
			expand(domes,wave*.8f,wave*.68f,Opacity({255,172,48},.77f-2.2f*t));
		}
		if (kind==Explosion::Vehicle && t<.75f)
		{
			const float wave = r*(.35f+1.3f*t);
			expand(rings,wave,r*.64f,Opacity({255,133,15},.68f-.9f*t));
		}
		if (large && t<1.5f)
		{
			const float p = t/1.5f;
			ground(shocks,point,r*(.14f+1.24f*p),
				Opacity({255,std::uint8_t(255-155*p),std::uint8_t(100-100*p)},.64f*(1-p)));
			if (kind==Explosion::Building)
			{
				const float size = r*(.51f+p);
				expand(spikes,size,size,Opacity({255,std::uint8_t(255-205*p),50},.76f*(1-p)));
			}
		}
		if (kind==Explosion::Building && t<2)
		{
			const float size = r*(.58f+.23f*t);
			expand(domes,size,size,Opacity({255,std::uint8_t(255-63*t),0},.85f*(1-t*.5f)));
		}
		else if (!impact && t<1.5f)
		{
			const float p = t/1.5f;
			const float size = r*(.2f+.72f*p);
			// White ignition, lemon yellow, then an orange shell cooling to red.
			const Color heat{255,std::uint8_t(255-205*std::clamp((p-.25f)*1.7f,0.f,1.f)),
				std::uint8_t(255-213*std::min(1.f,p*3))};
			expand(fireballs,size,size,Opacity(heat,.86f*(1-p)));
		}
		if (t<.75f)
		{
			const auto core = point+Vec3{0,r*(.16f+t*.52f),0};
			billboard(flames,core,r*(.2f+std::sqrt(t)*.74f),Opacity({255,149,44},1.1f-t*1.6f));
			billboard(flares,core,r*(.9f+.5f*t),Opacity({255,226,150},1-t*2.35f));
		}
		// Two interleaved sprays of hot embers. Evaluate their parabolic
		// paths at draw time, independently of physics and match randomness.
		const int particles = impact ? 7 : large ? 20 : 12;
		for (int i=0;i<particles;++i)
		{
			const float a = fx.angle+float(i)*2.3999632f;
			const float speed = .8f+.16f*float(i%5);
			const float lift = 2.8f+.92f*float((i*3)%5);
			const float y = age*(lift-age*6.8f);
			if (y<0) continue;
			const auto p = point+Vec3{std::cos(a)*speed*age,y,std::sin(a)*speed*age}*r;
			const auto size = r*(1-age)*(impact ? .16f : .12f);
			billboard(i%2 ? embers : flares,p,size,
				Opacity({255,std::uint8_t(255-173*age),std::uint8_t(i%2 ? 60 : 143)},1-age));
		}
	}
	shocks.Flush();
	rings.Flush();
	spikes.Flush();
	domes.Flush();
	fireballs.Flush();
	flames.Flush();
	flares.Flush();
	embers.Flush();
}
