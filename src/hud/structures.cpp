#include "command.hpp"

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
	// A whole beam shares one opaque mesh. Keep its segments in order
	// and submit them together, before the next translucent effect.
	constexpr int steps = 7;
	constexpr float droplets[]{0.f,.33f,.67f};
	std::array<UnlitInstance,1+2*steps+std::size(droplets)> pieces;
	auto piece = pieces.begin();
	const auto ray = [&](Vec3 a, Vec3 b, float width, Color tint) {
		const auto x = r*width, y = b-a, z = up*width;
		const Mat4 model{{x.x,x.y,x.z,0,y.x,y.y,y.z,0,z.x,z.y,z.z,0,a.x,a.y,a.z,1}};
		*piece++ = {context.view_projection*model,tint};
	};
	ray(start,end,.11f,{255,250,197});
	for (float sign : {-1.f,1.f})
	{
		auto at = start;
		for (int i=1;i<=steps;++i)
		{
			const float t = float(i)/steps;
			const float spin = 8*t-time*9;
			const float spread = .45f*std::sin(t*3.1415926f)*sign;
			const auto next = start+axis*t+(r*std::cos(spin)+up*std::sin(spin))*spread;
			ray(at,next,.07f,color);
			at = next;
		}
	}
	for (float offset : droplets)
	{
		const float t = std::fmod(time*1.5f+offset,1.f);
		const auto p = start+axis*t;
		ray(p-axis*(.18f/length),p+axis*(.18f/length),.35f,{255,212,65});
	}
	context.renderer.draw_instances(cube,pieces);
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

void CommandHud::PreparePlacement()
{
	placing = !onChart && hoveredTool<0 && mission.phase==Phase::Live && mouse.y>=57 && mouse.y<536 &&
		(game.placement || (debug.Building() && !debug.Contains(mouse)));
	if (!placing) return;
	plan = game.PlacementPlan(game.Unproject(mouse));
	const auto type = plan.type;
	// Projecting the ghost onto hidden ground would outline slopes and
	// obstructions. Apply the same coverage check as the build order.
	preview = true;
	if (!debug.Building() && context.sight)
		for (unsigned i=0;preview && i<std::max(1u,plan.sections);++i)
			preview = context.sight->Covers(i ? plan.Section(map,i) : plan.point,HalfFootprint(type));
	reason = preview && debug.Building() ? mission.InstantBuildError(plan) : nullptr;
	valid = preview && (debug.Building() ? !reason : mission.Build(plan,true));
	anchor = preview && type==Structure::Wall && !plan.sections && mission.PlannedWalls().Friendly(plan.point,plan.side);
	previewColor = anchor ? gold : valid ? Color{82,255,102} : Color{255,55,38};
}

void CommandHud::DrawRanges()
{
	if (preview || game.selectedBuilding)
	{
		const auto kind = preview ? plan.type : mission.buildings[*game.selectedBuilding].type;
		const auto center = preview ? plan.point : mission.buildings[*game.selectedBuilding].point;
		if (kind==Structure::Radar) radar = center;
		if (const auto* spec = Defense(kind))
		{
			const float r = spec->range/ringRadius;
			context.DrawMesh(map.ring,simplegl::translation(center)*simplegl::scaling({r,1,r}),preview ? previewColor : lime);
		}
	}
	if (!preview)
		for (const auto& u : units)
			if (u.selected && u.Alive() && u.tank && u.tank->Medic())
			{
				const float r = Tank::serviceRadius/ringRadius;
				context.DrawMesh(map.ring,simplegl::translation(u.Position())*simplegl::scaling({r,1,r}),{130,255,253});
			}
}

void CommandHud::DrawPreview()
{
	const auto type = plan.type;
	const auto facing = map.Facing(plan.side,plan.turns);
	// Last 3D pass. Keep invalid previews visible even over occupied cells.
	renderer.clear_depth();
	if (type==Structure::Wall)
	{
		auto previewWalls = mission.PlannedWalls();
		auto previewPass = context;
		previewPass.groups = &game.wallGroups;
		if (anchor) map.DrawWall(previewPass,plan.point,gold,previewWalls.Shape(plan.point,facing),true);
		for (unsigned i=0;i<plan.sections;++i) previewWalls.Add(plan.Section(map,i),plan.side);
		for (unsigned i=0;i<plan.sections;++i)
		{
			const auto p = map.yard.Surface(plan.Section(map,i));
			map.DrawWall(previewPass,p,previewColor,previewWalls.Shape(p,facing),true);
		}
		// Show how placing the next section will turn a neighbouring end cap.
		for (const auto& b : mission.buildings)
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
				if (mission.CanLink(from,p)) map.DrawWire(context,from,p,previewColor);
			}
			// Visualize how the proposed endpoints can extend the base.
			if (i && i+1<plan.sections) continue;
			for (const auto& b : mission.buildings)
				if (b.Ready() && unsigned(b.side)==plan.side && (b.type==type || b.type==Structure::Tower) &&
					mission.CanLink(p,b.point)) map.DrawWire(context,p,b.point,previewColor);
		}
	}
	else if (type==Structure::Door) map.DrawDoor(context,plan.point,previewColor,plan.turns,0,false,true);
	else DrawBuilding(context,map,type,map.yard.Surface(plan.point),previewColor,facing,true);
	if (debug.Building() && debug.Card().upgraded)
		map.structures[unsigned(type)].DrawUpgrade(context,plan.point,previewColor,facing,1,true);
}
