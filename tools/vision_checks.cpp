#include "game.hpp"
#include "commander_plan.hpp"
#include "hud/command.hpp"
#include "spotter.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <random>
#include <string_view>

using simplegl::Vec3;

// Independent raster and filter oracles exercise clipping, odd sizes,
// 64-bit word boundaries, team switches and multiple ticks between draws.
static void FogGrid(Game& game)
{
	// Isolate every possible X alignment, including discs clipped on
	// both axes. Comparing the packed rows also checks unused tail bits.
	Vision probe;
	probe.Initialize(200);
	std::vector<std::uint64_t> expected(probe.current.size());
	for (const int r : {0,10,57,65,73,81,89,115,Building::radarSight}) for (int x=0;x<=400;++x)
	{
		const int z = (x*127)%401;
		probe.Reveal({float(x-200),0,float(z-200)},r);
		probe.Resolve();
		std::ranges::fill(expected,0);
		for (int j=std::max(0,z-r);j<=std::min(400,z+r);++j)
			for (int i=std::max(0,x-r);i<=std::min(400,x+r);++i)
				if ((i-x)*(i-x)+(j-z)*(j-z)<=r*r)
					expected[unsigned(j)*probe.stride+unsigned(i/64)] |= std::uint64_t{1}<<(i%64);
		assert(probe.current==expected);
	}

	auto& renderer = game.renderer;
	auto& layer = game.fogLayer;

	// After the scout leaves, the sampled mask and render bounds must
	// match a team that never went there, including across team switches.
	Vision patrol, fresh;
	patrol.Initialize(64);
	fresh.Initialize(64);
	patrol.Reveal({-35,0,1},12);
	patrol.Resolve();
	layer.Update(renderer,patrol);
	const auto first = layer.pixels;
	for (auto* sight : {&patrol,&fresh})
	{
		sight->Reveal({35,0,1},12);
		sight->Resolve();
		assert(sight->DrawBounds().x>0);
	}
	layer.Update(renderer,patrol);
	const auto after = layer.pixels;
	assert(first!=after);
	layer.Update(renderer,fresh);
	assert(after==layer.pixels);
	patrol.Resolve();
	layer.Update(renderer,patrol);
	assert(!patrol.DrawBounds().width);
	assert(std::ranges::all_of(layer.pixels,[](auto pixel) { return pixel==255; }));

	std::minstd_rand random(912);
	std::array<Vision,2> teams;
	const auto size = renderer.framebuffer_size();
	std::vector<simplegl::Color> frame(std::size_t(size.width)*size.height);
	for (int n : {32,47,200,400})
	{
		for (auto& team : teams) team.Initialize(n);
		for (int tick=0;tick<20;++tick)
		{
			auto& sight = teams[unsigned(tick/6)%2];
			std::vector<Vision::Source> discs;
			if (tick%7)
			{
				const auto rnd = [&] { return int(random()%sight.width); };
				discs.push_back({0,n,10});
				discs.push_back({2*n,2*n,57});
				for (int i=0;i<tick%6;++i) discs.push_back({rnd(),rnd(),(i+1)*23});
			}
			const auto refresh = [&] {
				for (const auto [x,z,r] : discs) sight.Reveal({float(x-n),9,float(z-n)},r);
				sight.Resolve();
			};
			refresh();
			const auto revision = sight.revision;
			refresh();
			assert(sight.revision==revision);
			assert(!sight.Visible({-float(n)-1,0,0}) && !sight.Visible({0,0,float(n)+1}));
			for (int z=0;z<=2*n;++z) for (int x=0;x<=2*n;++x)
			{
				const bool visible = std::ranges::any_of(discs,[&](Vision::Source s) {
					const int dx=x-s.x, dz=z-s.z;
					return dx*dx+dz*dz<=s.radius*s.radius;
				});
				const Vec3 point{float(x-n),0,float(z-n)};
				assert(sight.Visible(point)==visible);
			}
			if (tick%4==2) continue;
			layer.Update(renderer,sight);
			const int width = n+2*FogLayer::border;
			assert(layer.mask.size().width==width);
			std::vector<int> raw(unsigned(width*width)), temp(unsigned(width*width));
			for (int z=0;z<width;++z) for (int x=0;x<width;++x)
			{
				const Vec3 point{float(2*x+1-width),0,float(2*z+1-width)};
				raw[unsigned(z*width+x)] = sight.Visible(point) ? 0 : 255;
			}
			const auto filter = [&](auto sample) {
				int sum = 8;
				constexpr int weight[]{1,4,6,4,1};
				for (int k=-2;k<=2;++k) sum += sample(k)*weight[k+2];
				return sum/16;
			};
			for (int z=0;z<width;++z) for (int x=0;x<width;++x)
				temp[unsigned(z*width+x)] = filter([&](int k) { return raw[unsigned(z*width+std::clamp(x+k,0,width-1))]; });
			for (int z=0;z<width;++z) for (int x=0;x<width;++x)
				assert(layer.pixels[unsigned(z*width+x)]==filter([&](int k) {
					return temp[unsigned(std::clamp(z+k,0,width-1)*width+x)];
				}));
			// Read back a partial upload through the real GLES sampler.
			if (tick==4 || tick==13 || tick==19)
			{
				renderer.begin({0,0,0});
				renderer.draw(layer.mask,{0,0,float(width),float(width)});
				renderer.read_pixels(frame);
				renderer.end();
				for (int z=0;z<width && z<size.height;++z) for (int x=0;x<width && x<size.width;++x)
					assert(std::abs(frame[unsigned(z*size.width+x)].r-layer.pixels[unsigned(z*width+x)])<=1);
			}
		}
	}
}

static void SharedSight(Game& game)
{
	auto& m = game.mission;
	const auto& green = m.vision[0];
	const auto& tan = m.vision[1];
	const auto home = m.map.Home(0);
	const auto away = m.map.Home(1);
	assert(green.Visible(home) && !green.Visible(away) && !tan.Visible(home));
	assert(m.KnowsHQ(0) && !m.KnowsHQ(1));
	// Probe away from Green so its starting HQ and depot cannot
	// extend the test unit's sight on a shuffled map.
	const Vec3 center{};
	const auto offset = [&](float distance) {
		return Vec3{home.x>0 ? -distance : distance,0,0};
	};
	const auto probe = offset(74);
	assert(!green.Visible(center) && !green.Visible(probe));
	const auto stops = green.scoutStops.size();
	auto& rifleman = m.roster[1];
	auto& scout = m.roster[2];
	rifleman.Actor().character.respawn(center);
	m.UpdateVision();
	assert(green.Visible(offset(65)) && !green.Visible(offset(66)));
	assert(green.Covers(offset(56),8) && !green.Covers(offset(60),8));
	// Use a snapped garage center on either side of the origin. The
	// center is in sight, but the outside corners are beyond 65 m.
	m.armies[0].Site(Facility::HQ).level = 2;
	const auto site = Snap(offset(62),Structure::Garage);
	assert(green.Visible(site) && !green.Covers(site,HalfFootprint(Structure::Garage)));
	const auto* error = m.FootprintError(0,site,Structure::Garage);
	assert(error && std::string_view(error)=="Scout the whole footprint first");
	assert(!tan.Visible(center));
	scout.Actor().rank = Rank::Sniper;
	scout.Actor().character.respawn(center);
	m.UpdateVision();
	assert(green.Visible(offset(89)) && !green.Visible(offset(90)));
	assert(green.Visible(probe));
	auto* tank = m.Deploy(0,{VehicleKind::Tank},center,center);
	assert(tank && tank->tank);
	m.SetCrew(scout,tank->tank);
	m.UpdateVision();
	assert(scout.Passenger() && !green.Visible(probe));
	assert(green.Visible(center) && !green.Visible(offset(66)));
	rifleman.Actor().health = 0;
	tank->tank->armor = 0;
	m.UpdateVision();
	assert(!green.Visible(center) && green.scoutStops.size()<stops);
	m.Construct(0,Structure::Tower,center);
	const auto tower = m.buildings.back().point;
	m.UpdateVision();
	assert(green.Visible(tower+offset(81)) && !green.Visible(tower+offset(82)));
	m.buildings.back().health = 0;
	m.UpdateVision();
	assert(!green.Visible(tower));
	// A lone armed mine can cover a road after the jeep has left.
	// Seeing the road does not tell the passing infantry about the mine.
	auto& visitor = m.roster[Mission::teamSize+1];
	visitor.Actor().character.respawn(offset(24));
	m.mines.push_back({center,0,1,m.ticks+Mine::armTicks});
	m.UpdateVision();
	assert(!green.Visible(center) && tan.Visible(center) && !m.mines[0].Visible(1));
	m.ticks += Mine::armTicks;
	m.UpdateVision();
	m.Sweep();
	assert(m.Spotted(0,visitor) && !green.Visible(offset(25)) && !m.mines[0].Visible(1));
	visitor.Actor().rank = Rank::Sweeper;
	visitor.Actor().character.respawn(offset(6));
	m.Sweep();
	m.UpdateVision();
	assert(m.mines.empty() && !m.Spotted(0,visitor) && !green.Visible(center));
	// F5 observes the whole map without granting any commander extra sight.
	m.participants = 0;
	assert(!m.Viewer() && m.InView(away));
	assert(!green.Visible(away) && !tan.Visible(home));
	m.participants = 1;
	assert(m.Viewer()==&green && !m.InView(away));
}

static void Intelligence(Game& game)
{
	auto& m = game.mission;
	auto& green = m.vision[0];
	const auto hq = m.armies[1].Headquarters().building;
	auto& target = m.buildings[hq];
	auto& report = green.bases[m.map.starts[1]];
	assert(!m.Spotted(0,target) && report.team<0);
	const auto tan = int(Mission::teamSize+1);
	const auto enemy = m.Position(tan);
	auto& unit = m.roster[1];
	const auto initialGoal = unit.order.goal;
	const auto focus = [&] { game.Formation(0,{Action::Move,tan,-1,2,enemy.x,enemy.z}); };
	const auto attack = [&] { game.Formation(0,{Action::Move,-1,int(hq),2,target.point.x,target.point.z}); };
	// A LAN peer cannot bypass fog by guessing roster or building indices.
	focus();
	attack();
	assert(unit.order.focus<0 && unit.order.structure<0 && unit.order.goal==initialGoal);
	{
		Spotter spot(m,0,enemy);
		assert(m.Spotted(0,target) && report.team==1);
		attack();
		assert(unit.order.structure==int(hq));
		focus();
		assert(unit.order.focus==tan);
	}
	const auto last = unit.order.goal;
	target.health -= 12;
	m.roster[unsigned(tan)].Actor().character.respawn(enemy+Vec3{18,0,0});
	m.Tick(1.f/60);
	assert(unit.order.focus<0 && unit.order.goal==last);
	assert(m.KnowsHQ(1) && !green.Visible(target.point) && report.health==target.MaxHealth());
	{
		Spotter spot(m,0,enemy);
		assert(report.health==target.health);
		attack();
	}
	m.Tick(1.f/60);
	assert(unit.order.structure<0);
	// A remote deposit is neither known nor dispatchable at the start.
	int id = 0;
	for (unsigned i=0;i<m.map.yard.resources.size();++i)
		if (!m.KnownStock(0,int(i+1)).amount) { id=int(i+1); break; }
	assert(id && !m.KnownStock(0,id).amount);
	const auto toy = m.Stock(id);
	{ Spotter spot(m,0,toy.point); }
	--m.map.yard.resources[unsigned(id-1)].remaining;
	m.UpdateVision();
	assert(!green.Visible(toy.point) && m.KnownStock(0,id).amount==toy.amount);
	{ Spotter spot(m,0,toy.point); }
	assert(m.KnownStock(0,id).amount==toy.amount-1);
	// New stains in the dark must stay unknown, and salvaging a remembered
	// one must not telegraph the new amount across the map.
	const auto pile = m.map.Home(2);
	m.map.Spill(pile,27,{});
	const auto scrap = m.map.deposits.back();
	m.UpdateVision();
	assert(!m.KnownStock(0,scrap.scrapId).amount);
	{ Spotter spot(m,0,scrap.origin); }
	const auto chart = [&](bool collecting) {
		auto& renderer = game.renderer;
		game.fogLayer.Update(renderer,green);
		const auto size = renderer.framebuffer_size();
		std::vector<simplegl::Color> pixels(std::size_t(size.width)*size.height);
		renderer.begin({0,0,0});
		game.DrawMinimap(collecting,{});
		renderer.read_pixels(pixels);
		renderer.end();
		return pixels;
	};
	const auto remembered = chart(true);
	assert(remembered!=chart(false));
	m.map.deposits.pop_back();
	m.UpdateVision();
	assert(remembered==chart(true));
	assert(m.KnownStock(0,scrap.scrapId).amount==27);
	// A player can send a truck back using exactly the information the
	// computer has. The order is valid until somebody checks the site.
	for (auto& u : m.roster) u.selected = false;
	auto& collector = m.roster[3];
	collector.selected = true;
	game.ChartOrder(game.minimap.Plot(toy.point));
	assert(collector.tank->haul.assigned==id);
	game.ChartOrder(game.minimap.Plot(scrap.origin));
	assert(collector.tank->haul.assigned==scrap.scrapId);
	{ Spotter spot(m,0,scrap.origin); }
	assert(!m.KnownStock(0,scrap.scrapId).amount);
	assert(remembered!=chart(true));
	m.Dispatch(0,UnitMask::One(3),0,-1);
	game.ChartOrder(game.minimap.Plot(scrap.origin));
	assert(collector.tank->haul.assigned!=scrap.scrapId);

	// Exercise real ramp payouts before, during and after a scouting pass.
	auto& truck = m.roster[Mission::teamSize+3];
	assert(truck.tank && truck.tank->Collector());
	const auto depot = std::ranges::find_if(m.buildings,[](const Building& b) { return b.AcceptsCargo(1); });
	assert(depot!=m.buildings.end() && !green.Visible(depot->point));
	const auto unload = [&] {
		++m.ticks;
		--m.armies[1].plastik;
		truck.tank->cargo = 1;
		m.Enter(truck,unsigned(depot-m.buildings.begin()),depot->point,truck.Position());
		depot->passage.tick = Passage::approach+Passage::unload-1;
		m.AdvancePassage(truck);
		assert(!truck.tank->cargo && depot->lastDelivery[1]==m.ticks);
		m.Leave(truck);
	};
	unload();
	{
		Spotter spot(m,0,depot->point);
		assert(!depot->lastDelivery[0]);
		unload();
		assert(depot->lastDelivery[0]==m.ticks);
	}
	unload();
	assert(depot->lastDelivery[0]==m.ticks-1);
}

// Re-run the same strategic decision with different hidden opponents.
// Knowing the map's starts must not reveal their teams, troops or health.
static void BlindRaid(Game& game)
{
	auto& m = game.mission;
	m.SetParticipants(14);
	m.ticks = 180*60;
	const auto home = m.map.Home(0);
	const auto forward = Front(m.map.Facing(0,0));
	for (int i=0;i<10;++i)
	{
		const auto p = m.Ground(home+forward*float(14+i*2));
		assert(m.Deploy(0,{},p,p));
	}
	struct Decision
	{
		int start;
		UnitMask column;
		std::array<Vec3,Mission::teamSize> goals{};
		bool operator==(const Decision&) const = default;
	};
	auto& green = m.vision[0];
	const auto choose = [&] {
		m.UpdateVision();
		Commander bot;
		bot.raid.next = 1; // A follow-up wave evaluates risks at every start.
		const Strategy plan{4,4,14,18,48,114,3,20,3,80,6};
		CommandSquads(m,bot,0,plan,ArmyReport(m,0),{},m.ticks/60);
		assert(bot.raid.start>=0 && bot.raid.units);
		Decision result{bot.raid.start,bot.raid.units};
		for (auto bits=bot.raid.units;bits;bits.DropFirst())
		{
			const auto& order = m.roster[bits.First()].order;
			assert(order.focus<0 && order.structure<0);
			result.goals[bits.First()] = order.goal;
		}
		return result;
	};
	const auto original = choose();
	unsigned weak = 0, strong = 0;
	for (unsigned side=1;side<4;++side)
	{
		if (int(m.map.starts[side])==original.start) strong = side;
		else if (!weak || GroundDistance(m.map.Home(side),home)<GroundDistance(m.map.Home(weak),home))
			weak = side;
	}
	assert(weak && strong);
	auto& hq = m.buildings[m.armies[weak].Headquarters().building];
	hq.health = 1;
	const auto at = m.map.Home(strong);
	assert(m.Deploy(strong,{VehicleKind::Jeep},at,at));
	assert(choose()==original);
	assert(!ArmyReport(m,0).enemyJeep && green.bases[m.map.starts[weak]].team<0);
	{
		Spotter scout(m,0,at);
		assert(ArmyReport(m,0).enemyJeep);
	}
	assert(!ArmyReport(m,0).enemyJeep);
	{ Spotter scout(m,0,hq.point); }
	const auto discovered = choose();
	assert(discovered.start==int(m.map.starts[weak]));
	hq.health = hq.MaxHealth();
	assert(choose()==discovered); // Repair in the dark cannot change a decision.
	{ Spotter scout(m,0,hq.point); }
	assert(choose()==original);
}

// A stray can cross a scout's view on its way between two unseen armies.
// Exercise real collision and interpolated draws at both edges of sight.
static void FireAcrossFog(Game& game)
{
	using namespace simplegl;
	auto& m = game.mission;
	// Clear eastbound shot along the far bank of A Hose Too Far.
	const Vec3 start{-114,1,-164}, end{74,0,-164};
	auto* victim = m.Deploy(1,{},end,end);
	assert(victim && victim->Alive());
	const Shot aim{{-20,1,-164},{1,0,0},Team::Green,false,Weapon::Sniper};
	{
		Spotter spot(m,0,end+Vec3{0,0,8});
		assert(std::abs(aim.AimPoint(m).x-end.x)<.3f);
	}
	Spotter scout(m,0,{-20,0,-156});
	assert(!m.InView(start) && m.InView(aim.origin) && !m.InView(end));
	assert(aim.AimPoint(m)==aim.origin+aim.direction*aim.Range());

	const Vec3 eye{0,120,-60};
	const auto vp = perspective(1.3f,1.5f,.2f,300)*look_at(eye,aim.origin);
	const PhongLighting light{};
	DrawContext context{game.scene,vp,eye,light,1,{},0};
	context.sight = m.Viewer();
	ShotEffects effects(m.map.yard.extent);
	Shot stray{start,{1,0,0},Team::Gray,false,Weapon::Sniper};
	stray.control = Shot::Control::Autonomous;
	effects.Add(stray);
	const auto drawn = [&] {
		game.renderer.begin();
		effects.Draw(context,m.map.ordnance);
		game.renderer.end();
		return game.renderer.stats().triangles>0;
	};
	assert(!drawn()); // Muzzle flash and tracer are hidden.
	bool inside = false;
	int crossings = 0;
	for (int tick=0;tick<90 && !effects.projectiles.empty();++tick)
	{
		effects.Update(m,1.f/60);
		if (effects.projectiles.empty()) break;
		const auto& p = effects.projectiles.front();
		// Draw when crossing a cell boundary or sampling the open center.
		if (m.InView(p.previous)==m.InView(p.position) && tick%12) continue;
		for (float alpha : {0.f,.25f,.5f,.75f,1.f})
		{
			context.interpolation = alpha;
			const bool visible = m.InView(p.previous+(p.position-p.previous)*alpha);
			assert(drawn()==visible);
			if (visible!=inside) ++crossings;
			inside = visible;
		}
	}
	assert(crossings==2 && effects.projectiles.empty() && !victim->Alive());
	assert(effects.impacts.size()==1 && effects.impacts.front().hurt && !drawn());
}

// The mortar's last three metres require someone else to call the target.
// A long gun must not turn into a second sensor, even for the computer.
static void FogCombat(Game& game)
{
	auto& m = game.mission;
	const auto origin = m.map.yard.Surface({0,0,0});
	const auto target = m.map.yard.Surface({66,0,2});
	auto* team = m.Deploy(0,{.rank=Rank::Mortar},origin,origin);
	assert(team);
	m.Construct(1,Structure::Barracks,target);
	const auto index = int(m.buildings.size()-1);
	const auto& barracks = m.buildings.back();
	assert(GroundDistance(team->Position(),barracks.point)>Spec(Rank::Mortar).sight);
	assert(GroundDistance(team->Position(),barracks.point)<=Spec(Rank::Mortar).reach);
	m.UpdateVision();
	const auto shoot = [&] {
		for (int i=0;i<6;++i)
		{
			m.Tick(1.f/60);
			for (const auto& shot : m.map.shots)
				if (shot.team==Team::Green && shot.weapon==Weapon::Mortar) return true;
		}
		return false;
	};
	assert(!m.Spotted(0,barracks) && !shoot());
	{
		Spotter calls(m,0,origin+Vec3{20,0,0});
		assert(m.Spotted(0,barracks));
		const auto bit = UnitMask::One(unsigned(team-m.roster.data()));
		game.Formation(0,{Action::Move,-1,index,bit,target.x,target.z});
		assert(team->order.structure==index && shoot());
	}
	team->Actor().cooldown = team->soldier->brain.cooldown = 0;
	assert(!shoot() && team->order.structure<0);

	// The AI can investigate a hit, but not identify an unseen attacker,
	// measure their distance or learn their origin when a spotter arrives late.
	m.SetParticipants(14);
	auto& bot = m.commanders[0];
	const auto hq = m.armies[0].Headquarters().point;
	const auto dir = Front(m.map.Facing(0,0));
	const auto volley = [&](float range,bool late) {
		bot.contact = {};
		const auto from = hq+dir*range+Vec3{0,late ? 14.f : 2.f,0};
		assert(!m.vision[0].Visible(from));
		game.AddShot({from,dir*-1,Team::Gray,true,Weapon::Rifle});
		const auto& shot = game.shot_effects.projectiles.back();
		assert(!(shot.witnesses&1));
		std::optional<Spotter> reinforcement;
		if (late) reinforcement.emplace(m,0,from);
		m.ReportFire(shot,hq,0,1);
		assert(bot.contact.enemy==Commander::Contact::unknown && !bot.contact.seen);
		return bot.contact.origin;
	};
	const auto near = volley(103,true);
	const auto far = volley(169,false);
	assert(near==far && GroundDistance(near,hq)>100);
	{
		Spotter scout(m,0,hq+dir*103);
		game.AddShot({scout.unit.character.feet(),dir*-1,Team::Gray,true,Weapon::Rifle});
		assert(game.shot_effects.projectiles.back().witnesses&1);
	}
	m.ReportFire(game.shot_effects.projectiles.back(),hq,0,1);
	assert(bot.contact.enemy==int(Team::Gray));

	// A newly deployed robot cannot arm against an unobserved building
	// until it contributes its own sight on the next sensor update.
	const auto approach = barracks.point+Vec3{0,0,10};
	auto* robot = m.Deploy(0,{VehicleKind::Dumdum},approach,approach);
	assert(robot && !m.Spotted(0,barracks));
	m.ticks += 6-m.ticks%6;
	m.Fuses();
	assert(!robot->tank->fuse);
	m.UpdateVision();
	m.Fuses();
	assert(m.Spotted(0,barracks) && robot->tank->fuse);
	FireAcrossFog(game);
}

// Compare the fast path against shading every in-frustum terrain range.
// In particular, a dark ridge between the eye and a scout still needs depth.
static void FogTerrain(Game& game)
{
	using namespace simplegl;
	auto& renderer = game.renderer;
	const auto screen = renderer.framebuffer_size();
	std::vector<Color> reference(unsigned(screen.width*screen.height)), actual(reference.size());
	const auto& m = game.mission;
	const auto& yard = m.map.yard;
	const auto& sight = m.vision[0];
	game.fogLayer.Update(renderer,sight);
	const float r = yard.extent+2*FogLayer::border;
	const PhongLighting sun{};
	const auto compare = [&](Vec3 at, float yaw, float pitch, float zoom, bool blank = false) {
		auto cam = game.strategy;
		cam.center = at;
		cam.zoom = zoom;
		cam.Orbit(yaw-cam.yaw,pitch-cam.pitch);
		const auto vp = cam.Projection(game.Width());
		const auto eye = cam.View().eye;
		const auto clear = FogLayer::dark;
		PlanarOverlay overlay{game.fogLayer.mask,{-r,-r,2*r,2*r},clear};
		DrawContext context{game.scene,vp,eye,sun,1,{},0};
		context.sight = &sight;
		context.overlay = &overlay;
		const auto render = [&](auto& pixels) {
			renderer.begin(clear);
			yard.Draw(context);
			renderer.read_pixels(pixels);
			renderer.end();
			return renderer.stats().triangles;
		};
		const auto before = render(reference);
		overlay.draw_bounds = sight.DrawBounds();
		const auto after = render(actual);
		assert(before && after<=before && reference==actual);
		if (blank) assert(!after);
	};
	compare(m.map.Home(1),0,1.46f,18,true);
	compare({},0,1.3f,2*yard.extent);
	compare(m.map.Home(0),1.8f,.12f,32);
	compare(m.map.Home(0)*.5f,3,.5f,105);
}

static void FogDraw(Game& game)
{
	using namespace simplegl;
	FogTerrain(game);
	auto& m = game.mission;
	const auto center = m.map.yard.Surface({});
	const auto point = center+Vec3{0,1,0};
	auto* member = m.Deploy(1,{VehicleKind::Jeep},center,center);
	assert(member);
	auto* rifle = m.Deploy(1,{},point,point);
	assert(rifle);
	m.Construct(1,Structure::Barracks,center+Vec3{12,0,12});
	const auto id = m.buildings.size()-1;
	const auto position = m.buildings[id].point;
	auto& renderer = game.renderer;
	const auto eye = center+Vec3{4,38,32};
	const auto vp = perspective(1.2f,1.3f,.1f,100)*look_at(eye,center);
	const PhongLighting flat{.ambient=1,.diffuse=0,.specular=0};
	DrawContext context{game.scene,vp,eye,flat,1,{},0};
	context.sight = &m.vision[0];
	game.strategy.center = center;
	game.strategy.zoom = game.strategy.targetZoom = 95;
	game.strategy.Clamp();
	auto drawn = [&](auto draw) {
		renderer.begin({0,0,0});
		draw();
		renderer.end();
		return renderer.stats().triangles>0;
	};
	const auto check = [&](bool visible) {
		m.UpdateVision();
		assert(m.Spotted(0,*member)==visible && ArmyReport(m,0).enemyJeep==visible);
		assert((game.Pick(game.Project(center),1)>=0)==visible);
		assert((game.PickBuilding(game.Project(position),true)==id)==visible);
		assert(drawn([&]{ rifle->soldier->Draw(context); })==visible);
		assert(drawn([&]{ member->tank->Draw(context); })==visible);
		assert(drawn([&]{ game.DrawMission(context); })==visible);
		for (Weapon weapon : {Weapon::Rifle,Weapon::Bazooka,Weapon::Missile,Weapon::Flame,Weapon::Frag,Weapon::Mortar})
		{
			ShotEffects effects;
			effects.Add({point,{1,0,0},Team::Tan,false,weapon});
			auto& round = effects.projectiles.front();
			round.previous = round.position;
			round.position.x += 5;
			round.remaining -= 5;
			round.age = .2f;
			for (auto& flash : effects.flashes) flash.life = 0;
			assert(drawn([&]{ effects.Draw(context,m.map.ordnance); })==visible);
		}
		ShotEffects blast;
		blast.Explode({point,6,Explosion::Building});
		blast.bursts[0].age = .26f;
		assert(drawn([&]{ blast.Draw(context,m.map.ordnance); })==visible);
		// Rendering must not change flight or cancel unseen shots.
		assert(blast.bursts[0].age==.26f);
	};
	check(false);
	{
		Spotter spot(m,0,center+Vec3{0,0,30});
		check(true);
	}
	check(false);
	assert(!m.vision[0].Visible(center));
	FogTerrain(game);
	// With hidden units beneath the cursor, the minimap issues a ground
	// move, never a lock on an invisible building or a moving target.
	game.ChartOrder(game.minimap.Plot(center));
	assert(m.roster[1].order.commanded && m.roster[1].order.focus<0 && m.roster[1].order.structure<0);

	m.map.Wreck(*member->tank);
	m.map.Fall(point,0,Motion::Standing,Team::Tan,{},Rank::Grunt,0);
	m.map.Shatter(center,Team::Tan,Structure::HQ,0,0);
	for (const auto& wreck : m.map.remains)
	{
		const auto draw = [&] { wreck.Draw(m.map,context); };
		assert(!drawn(draw));
		{
			Spotter spot(m,0,center+Vec3{0,0,30});
			assert(drawn(draw));
		}
	}
	// Even with the platform hidden, a piece thrown across the boundary
	// must be submitted when the viewer sees just that island.
	const auto& wreck = m.map.remains.back();
	Vision edge;
	edge.Initialize(m.vision[0].extent);
	bool separated = false;
	for (unsigned i=1;i<wreck.partCount && !separated;++i)
	{
		edge.Reveal(wreck.bodies->center(i),0);
		edge.Resolve();
		separated = !edge.Visible(wreck.bodies->center(0));
	}
	assert(separated);
	context.sight = &edge;
	assert(drawn([&] { wreck.Draw(m.map,context); }));
}

// Render the site layer alone. A visible model under the pointer must
// only have a name and outline while that exact site is selected.
static void BuildingLabels(Game& game)
{
	auto& m = game.mission;
	game.ClearSelection();
	game.strategy.center = game.map.yard.Surface({-30,0,68});
	game.strategy.zoom = game.strategy.targetZoom = 45;
	game.mouse = game.Project(game.strategy.center);
	game.Draw(); // Prepare the fonts at the current framebuffer size.
	const auto size = game.renderer.framebuffer_size();
	std::vector<Color> pixels(std::size_t(size.width)*size.height);
	const DrawContext context{game.scene,{}, {},{},1,{}};
	const auto check = [&](simplegl::Rect tag, bool selected) {
		game.renderer.begin({0,0,0});
		CommandHud(HudFrame{game,context}).DrawSites();
		game.renderer.read_pixels(pixels);
		game.renderer.end();
		assert(tag.width>0 && tag.y>=57 && tag.y+tag.height<=game.FieldBottom());
		const float scale = game.label.scale;
		int letters = 0;
		for (int y=int(tag.y*scale);y<int((tag.y+tag.height)*scale);++y)
			for (int x=int(tag.x*scale);x<int((tag.x+tag.width)*scale);++x)
			{
				const auto c = pixels[std::size_t(y)*size.width+x];
				letters += c.r==gold.r && c.g==gold.g && c.b==gold.b;
			}
		assert((letters>8)==selected);
		assert(selected==std::ranges::any_of(pixels,[](Color c) {
			return c.r==lime.r && c.g==lime.g && c.b==lime.b;
		}));
	};

	// One fixed location keeps the same camera and pointer for all models.
	const auto id = m.buildings.size();
	auto& b = m.buildings.emplace_back(Building{game.strategy.center,0,Structure::Depot});
	for (unsigned i=0;i<=unsigned(Structure::HQ);++i)
	{
		b.type = Structure(i);
		b.health = b.MaxHealth();
		auto* site = b.Production() ? &m.armies[0].Site(SiteType(b.type)) : nullptr;
		if (site)
		{
			site->built = true;
			site->point = b.point;
			site->building = id;
		}
		const auto tag = game.BuildingLabel(game.BuildingBox(b,site),StructureName(b.type));
		check(tag,false);
		if (site) game.factories = {site};
		else game.selectedBuilding = id;
		check(tag,true);
		game.ClearBuildingSelection();
		check(tag,false);
		if (site) site->built = false;
	}
	m.buildings.pop_back();
	const Construction job{Structure::Barracks,game.strategy.center};
	m.projects.emplace(1,job);
	const auto tag = game.BuildingLabel(game.BuildingBox({job.point,0,job.type}),StructureName(job.type));
	game.selectedProject = 1;
	check(tag,true);
	game.ClearBuildingSelection();
	check(tag,false);
}

bool VisionCheck(Game& game, std::string_view name)
{
	if (name=="fog") FogGrid(game);
	else if (name=="sight") SharedSight(game);
	else if (name=="intel") Intelligence(game);
	else if (name=="blindraid") BlindRaid(game);
	else if (name=="fogcombat") FogCombat(game);
	else if (name=="fogdraw") FogDraw(game);
	else if (name=="labels") BuildingLabels(game);
	else return false;
	std::printf("%s passed\n",name.data());
	return true;
}
