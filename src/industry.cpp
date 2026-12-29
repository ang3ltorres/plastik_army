#include "industry.hpp"
#include "mission.hpp"
#include "particles.hpp"

#include <numbers>

using namespace simplegl;

Pour::Pour(float halfFootprint, float progress, float setup)
{
	// The pool expands on blade contact, then recedes around the base.
	const float pour = std::clamp((setup-contact)/(1-contact),0.f,1.f);
	const float spread = std::min(pour*pour*(3-2*pour),std::clamp((1-progress)*5,0.f,1.f));
	radius = halfFootprint*1.32f*spread;
	const float t = std::clamp(progress,0.f,1.f);
	rise = t*t*(3-2*t);
}

// Translucent center, bright rim and a highlight in the upper left. Vertex
// gradients keep both sizes of bubble in the same instanced draw.
static MeshData Bubble()
{
	MeshData mesh;
	constexpr unsigned sides = 14;
	mesh.vertices.push_back({{}, {255,255,255,35}});
	for (float radius : {.53f,.78f,1.f})
	{
		const auto base = unsigned(mesh.vertices.size());
		for (unsigned i=0;i<sides;++i)
		{
			const float angle = 2*std::numbers::pi_v<float>*float(i)/sides;
			const float x = std::cos(angle), y = std::sin(angle);
			const float shine = std::max(0.f,(y-x)*.71f);
			const float alpha = radius==1 ? 0 : (base==1 ? .2f : .61f)+.39f*shine*shine*shine;
			mesh.vertices.push_back({{x*radius,y*radius,0},Opacity({},alpha)});
			const auto a = base+i, b = base+(i+1)%sides;
			if (base==1) mesh.indices.insert(mesh.indices.end(),{0,a,b});
			else mesh.indices.insert(mesh.indices.end(),{a-sides,a,b,b,b-sides,a-sides});
		}
	}
	return mesh;
}

static MeshData Ribbon()
{
	MeshData mesh;
	for (float y : {-1.f,-.14f,.14f,1.f})
	{
		const auto i = unsigned(mesh.vertices.size());
		const auto tint = Opacity({},std::abs(y)==1 ? 0.f : 1.f);
		mesh.vertices.push_back({{0,y,0},tint});
		mesh.vertices.push_back({{1,y,0},tint});
		if (i) mesh.indices.insert(mesh.indices.end(),{i-2,i-1,i,i,i-1,i+1});
	}
	return mesh;
}

// The truck GLB has no collector. Build an octagonal swivel and a ribbed
// suction pipe as a single cosmetic mesh. The negative Z axis points out.
static constexpr float reach = 2.42f;
static MeshData Nozzle()
{
	MeshData mesh;
	const auto ring = [&](float z, float r, std::uint8_t shade, bool post = false, bool newSection = false) {
		const auto n = unsigned(mesh.vertices.size());
		for (unsigned i=0;i<8;++i)
		{
			const float angle = std::numbers::pi_v<float>*float(i)/4;
			const float x = std::cos(angle), y = std::sin(angle);
			const Vec3 p = post ? Vec3{r*x,-z,r*y} : Vec3{r*x,r*y,-z};
			mesh.vertices.push_back({p,{shade,shade,shade}});
			mesh.normals.push_back(post ? Vec3{x,0,y} : Vec3{x,y,0});
			const auto a = n+i, b = n+(i+1)%8;
			if (n && !newSection) mesh.indices.insert(mesh.indices.end(),{a-8,a,b,b,b-8,a-8});
		}
	};
	ring(.98f,.25f,73,true);
	ring(0,.24f,154,true);
	ring(-.48f,.04f,64,false,true);
	ring(-.26f,.42f,145);
	ring(.4f,.38f,158);
	ring(.48f,.21f,64);
	for (int i=0;i<6;++i)
	{
		const float at = .54f+.18f*float(i);
		ring(at,.22f,184);
		ring(at+.09f,.19f,87);
	}
	ring(1.65f,.2f,139);
	ring(1.83f,.35f,185);
	ring(reach,.31f,157);
	ring(reach,.18f,64);
	ring(reach-.1f,0,19);
	return mesh;
}

Industry::Industry(Renderer3D& renderer) :
	bubble(renderer.create_mesh(Bubble())), ribbon(renderer.create_mesh(Ribbon())), nozzle(renderer.create_mesh(Nozzle()))
{
}

// Use the simulation clock and a stable per-emitter phase. Camera cuts,
// pauses and save loads require no particle history or random simulation ticks.
static float Cycle(float t) { return t-std::floor(t); }

struct WorkEffects
{
	const DrawContext& view;
	const Industry& art;
	const Ordnance& ordnance;
	float now = float(view.seconds);
	EffectBatch<> smoke{view.renderer,ordnance.smoke,Blend::alpha};
	EffectBatch<> foam{view.renderer,art.bubble,Blend::alpha};
	EffectBatch<> gold{view.renderer,art.bubble,Blend::additive};
	EffectBatch<> light{view.renderer,ordnance.flare,Blend::additive};
	EffectBatch<> strands{view.renderer,art.ribbon,Blend::additive};

	void Strip(Vec3 a, Vec3 b, float width, Color color)
	{
		const auto d = b-a;
		auto side = cross(d,a-view.eye);
		side = side*(width/std::sqrt(std::max(1.e-8f,dot(side,side))));
		const Mat4 frame{{d.x,d.y,d.z,0, side.x,side.y,side.z,0, 0,0,1,0, a.x,a.y,a.z,1}};
		strands.Add(view.view_projection*frame,color);
	}

	// Emit from the back of the actual hull, even when the turret faces
	// backwards or the vehicle pitches over a crest. Reuse the energy batch.
	void Nitro(const Tank& unit, float phase)
	{
		const auto hull = unit.Hull(view.interpolation);
		const auto half = unit.parts.half_extent;
		const float clock = now*28+phase*17;
		const float length = 1.8f+.09f*unit.drive.speed;
		for (float side : {-1.f,1.f})
		{
			const Vec3 vent{side*half.x*.57f,half.y*.87f,unit.parts.bounds[0].max.z-.12f};
			auto start = TransformPoint(hull,vent);
			if (!view.Seen(start)) continue;
			const float flicker = clock+side*2;
			const float jet = length*(1+.11f*std::sin(flicker));
			light.Billboard(view,start,.95f,{103,204,255});
			// A bright, tapering core and a softer blue halo share the
			// same points. Animate the bends without spawning particles.
			for (int i=1;i<=7;++i)
			{
				const float t = float(i)/7;
				const float a = flicker+float(i)*4;
				const Vec3 bend{side*.42f*t+.18f*std::cos(a),.28f*t+.16f*std::sin(a*1.4f),jet*t};
				const auto end = TransformPoint(hull,vent+bend);
				if (!view.Seen(end)) break;
				const float width = .18f-.13f*t;
				Strip(start,end,3.f*width,{34,82,245,159});
				Strip(start,end,width,{145,242,255});
				if (i==2 || i==5) light.Billboard(view,end,width*4,{65,164,255});
				start = end;
			}
		}
	}

	// One straight PLASTIK stream or three tapered, flickering energy arcs.
	void Transfer(Vec3 from, Vec3 to, bool energy, float time)
	{
		if (!view.Seen(from) || !view.Seen(to)) return;
		const auto axis = to-from;
		if (dot(axis,axis)<.0025f) return;
		const Color glow = energy ? Color{125,140,255} : Color{255,245,59};
		if (energy)
		{
			for (int arc=0;arc<3;++arc)
			{
				auto start = from;
				for (int i=1;i<=6;++i)
				{
					const float t = float(i)/6;
					const float phase = float(i*3+arc*2)+time*26;
					const Vec3 jitter{std::cos(phase),std::sin(phase*1.3f),std::sin(phase)};
					const auto end = from+axis*t+jitter*(1.75f*t*(1-t));
					Strip(start,end,.126f-.075f*t,glow);
					start = end;
				}
			}
		}
		else
		{
			Strip(from,to,.24f,{245,255,33,188});
			Strip(from,to,.064f,{255,255,196});
			const float t = Cycle(time*1.7f);
			light.Billboard(view,to-axis*t,.68f,glow);
		}
		const float pulse = .9f+.12f*std::sin(time*9);
		light.Billboard(view,from,1.35f*pulse,glow);
		light.Billboard(view,to,3.1f*pulse,glow);
		for (int i=0;i<7;++i)
		{
			const float t = Cycle(time*1.4f+float(i)/7);
			const float a = float(i)*2.4f;
			const Vec3 drift{1.7f*std::cos(a),3.7f*(1-t),1.7f*std::sin(a)};
			light.Billboard(view,to+drift*t,.54f,Opacity(glow,1-t));
		}
	}

	void Exhaust(const Tank& dozer, float phase)
	{
		const auto vent = TransformPoint(dozer.Hull(view.interpolation),{-.17f,3.46f,-.32f});
		const auto velocity = (dozer.patrol.position-dozer.patrol.previous)*60;
		for (int i=0;i<5;++i)
		{
			const float t = Cycle(now/1.5f+phase+float(i)*.2f);
			const float a = float(i)*2.4f+phase;
			const Vec3 drift{.47f*std::cos(a),2.65f,.47f*std::sin(a)};
			smoke.Billboard(view,vent+(drift-velocity*.42f)*t,.42f+1.75f*t,
				Opacity({},.64f*(1-t)*std::min(1.f,t*12)));
		}
	}

	void Truck(const Tank& truck, const Yard& yard, float phase)
	{
		const auto& h = truck.haul;
		const bool loading = h.progress>0 && !h.returning && view.Seen(h.beam);
		const bool draining = h.returning && h.progress>=Passage::suctionStart && h.progress<Passage::suctionEnd;
		const auto hull = truck.Hull(view.interpolation);
		const auto joint = TransformPoint(hull,{-.05f,4.38f,-1.8f});
		Vec3 target = h.beam;
		bool energy = truck.cargoKind==ResourceKind::Energy;
		if (loading && h.source>0 && unsigned(h.source)<=yard.resources.size())
		{
			// Stop at the near face of large props. A flare at the center
			// would be buried inside a battery or a water pistol.
			const auto& source = yard.resources[unsigned(h.source-1)];
			energy = source.kind==ResourceKind::Energy;
			const auto d = joint-target;
			const auto half = source.shape.half;
			const auto edge = [](float v,float size) { return size/std::max(.001f,std::abs(v)); };
			target = target+d*std::min({.78f,edge(d.x,half.x),edge(d.y,half.y),edge(d.z,half.z)});
		}
		else if (loading) target.y += .25f;

		// Keep the swivel on the cab. Only the stream bends down to reach
		// nearby salvage, so the intake cannot disappear through the roof.
		const Vec3 forward{-hull.values[8],-hull.values[9],-hull.values[10]};
		auto direction = loading ? target-joint : forward;
		if (dot(direction,direction)<.001f) direction = forward;
		direction.y = std::clamp(direction.y,-.24f*std::hypot(direction.x,direction.z),.75f);
		const auto swivel = FacingAlong(joint,direction);
		view.DrawMesh(art.nozzle,swivel,{},false);
		if (loading) Transfer(TransformPoint(swivel,{0,0,-reach}),target,energy,float(h.progress)/60);
		if (!truck.cargo || truck.CargoScale()<=0) return;
		const auto bed = truck.CargoPoint(view.interpolation);
		if (draining) Transfer(bed,target,energy,float(h.progress)/60);
		for (int i=0;i<5;++i)
		{
			const float t = Cycle(now*(energy ? 1.f : .5f)+phase+float(i)*.2f);
			const float a = 2.4f*float(i)+phase;
			const auto p = bed+Vec3{.63f*std::sin(a),.15f+2.85f*t,.7f*std::cos(a)};
			const float fade = std::min(t*10,(1-t)*5);
			if (energy) light.Billboard(view,p,.69f,Opacity({179,200,255},fade));
			else gold.Billboard(view,p,.41f,Opacity({200,190,49},fade*.94f));
		}
	}

	void Vat(Vec3 center, float radius, Color color, float phase)
	{
		for (int i=0;i<10;++i)
		{
			const float t = Cycle(.5f*now+phase+float(i)*.1f);
			const float a = 2.4f*float(i)+phase;
			const float spread = radius*(.24f+.13f*float(i%5));
			const Vec3 offset{spread*std::sin(a),1.38f*t,spread*std::cos(a)};
			const float size = radius*(.16f+.16f*t+.8f*std::max(0.f,t-.75f));
			foam.Billboard(view,center+offset,size,Opacity(color,.8f*std::min(t*5,(1-t)*4)));
		}
	}

	static Color FoamColor(unsigned side)
	{
		const auto color = TeamColor(Team(side));
		// The translucent rim catches more light than the opaque team paint.
		const auto highlight = [](int value) { return std::uint8_t(std::min(255,36+value*5/4)); };
		return {highlight(color.r),highlight(color.g),highlight(color.b)};
	}

	void Site(const Construction& job, float height, float phase)
	{
		const float progress = job.Fraction();
		const Pour pour(HalfFootprint(job.type),progress,job.SetupFraction());
		const auto tint = FoamColor(job.side);
		// Only bubbles born since contact can be visible. Fade them out
		// with the pool, without storing an emitter for every project.
		const float age = ((job.SetupFraction()-Pour::contact)*float(job.SetupTicks())+
			progress*float(job.Duration()))/float(PhysicsWorld::ticks_per_second);
		const float strength = std::clamp(std::min(age*3,(1-progress)*10),0.f,1.f);
		const float ceiling = 2.6f+height*pour.rise;
		const int count = 6+Cells(job.type)*4;
		for (int i=0;i<count;++i)
		{
			const auto index = float(i);
			const float rate = .45f+.07f*float(i%4);
			const float t = Cycle(now*rate+phase+.618f*index);
			if (t>age*rate) continue;
			const float angle = index*2.4f+phase*6+.12f*std::sin(t*5+index);
			const float distance = pour.radius*(.60f+.085f*float(i%5));
			const Vec3 offset{distance*std::sin(angle),.12f+ceiling*t,distance*std::cos(angle)};
			const float size = (i%4 ? .27f : .46f)*(.82f+.36f*t);
			const float fade = std::min({1.f,t*7,(1-t)*6});
			foam.Billboard(view,job.point+offset,size,Opacity(tint,.92f*strength*fade));
		}
	}

	void Factory(const Building& b, const BuildingModel& model, MachineTime time, float phase)
	{
		const auto color = FoamColor(unsigned(b.side));
		const auto point = [&](Vec3 local) {
			return b.point+Front(b.facing+1)*local.x-Front(b.facing)*local.z+Vec3{0,local.y,0};
		};
		// Follow the liquid as the press drains and rises. These are the
		// factory rig's Reservoir and Press/Melt joints, respectively.
		BuildingModel::Palette pose{};
		model.Pose(pose,time);
		if (b.type==Structure::Garage)
			Vat(point(TransformPoint(pose[3],{-.07f,3.58f,-1.47f})),1.f,color,phase);
		else
		{
			Vat(point({2.91f,2.39f,2.47f}),1.93f,color,phase);
			Vat(point(TransformPoint(pose[8],{-2.95f,3.29f,1.96f})),1.16f,color,phase+.4f);
			if (time.progress<=0) return;
			for (auto stack : {Vec3{-2,6.63f,4.18f},Vec3{-4.04f,6.01f,3.98f}})
				for (int i=0;i<6;++i)
				{
					const float t = Cycle(now*.4f+phase+stack.x+float(i)/6);
					smoke.Billboard(view,point(stack)+Vec3{t,3.6f*t,t*.6f},.48f+t,Opacity({},.43f*(1-t)));
				}
		}
	}
};

void Industry::Draw(const DrawContext& context, Mission& mission) const
{
	const auto& map = mission.map;
	WorkEffects fx{context,*this,map.ordnance};
	// Skip small details in a distant strategic overview. No emitters
	// are stored or updated for hidden actors.
	const auto visible = [&](Vec3 point, float radius) {
		if (!context.Seen(point) || !context.bounds.Visible(point,radius)) return false;
		const auto d = point-context.eye;
		const float limit = context.fog ? context.fog->end_distance : 185.f;
		return dot(d,d)<limit*limit;
	};
	unsigned index = 0;
	for (const auto& body : map.tanks)
	{
		const auto& unit = *body.actor;
		const float phase = Cycle(float(++index)*.618f);
		if (!unit.armor || (!unit.drive.boosting && !unit.Worker() && !unit.Medic()) || !visible(unit.patrol.position,12)) continue;
		if (unit.drive.boosting) fx.Nitro(unit,phase);
		if (unit.Medic())
		{
			if (unit.aidUntil>mission.ticks)
			{
				const float t = float(unit.aidUntil-mission.ticks)/35;
				fx.light.Billboard(context,unit.aidPoint+Vec3{0,2-t,0},1.5f,Opacity({109,248,255},t));
			}
		}
		else if (unit.Builder()) fx.Exhaust(unit,phase);
		else if (unit.Collector()) fx.Truck(unit,map.yard,phase);
	}
	for (const auto& [id,job] : mission.projects)
	{
		if (!job.Started() && (mission.Observing() || job.side!=mission.Side())) continue;
		if (job.SetupFraction()<=Pour::contact || job.blocker==Construction::Blocker::Funds || !visible(job.point,18)) continue;
		const float height = job.type==Structure::Wall ? WallLayout::height : map.Model(job.type).RoofHeight();
		fx.Site(job,height,Cycle(job.point.x*.161f+job.point.z*.133f));
	}
	for (std::size_t i=0;i<mission.buildings.size();++i)
	{
		const auto& b = mission.buildings[i];
		if ((b.type!=Structure::Barracks && b.type!=Structure::Garage) || !b.Ready() || !visible(b.point,14)) continue;
		fx.Factory(b,map.Model(b.type),mission.AnimationTime(i,context.interpolation),Cycle(float(i)*.618f));
	}
	fx.smoke.Flush();
	fx.foam.Flush();
	fx.strands.Flush();
	fx.gold.Flush();
	fx.light.Flush();
}
