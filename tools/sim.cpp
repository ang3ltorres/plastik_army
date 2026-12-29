// Exercise the real fixed-step loop with no render pacing. See docs/TESTING.md.
#include "game.hpp"
#include "plastik.hpp"
#include "spotter.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cassert>
#include <bit>
#include <cstdio>
#include <cmath>
#include <string_view>
#include <cstdlib>

void ClickBlueprint(Game& game, Structure type);
void CheckTouch(Game& game);
void CheckTouchSoldier(Game& game);
bool YardCheck(Game& game, std::string_view name);
bool FieldCheck(Game& game, std::string_view name);
bool SaveCheck(std::string_view name);
void CheckSnapshot();
void CheckSaveMenu();
bool MeleeCheck(Game& game, std::string_view name);
bool CommanderCheck(Game& game, std::string_view name);
bool VisionCheck(Game& game, std::string_view name);

static void checks(Game& game)
{
	auto& m = game.mission;
	SDL_Event escape{};
	escape.type = SDL_EVENT_KEY_DOWN;
	escape.key.scancode = SDL_SCANCODE_ESCAPE;
	for (bool paused : {true,false})
	{
		assert(SDL_PushEvent(&escape));
		assert(game.PollEvents() && !game.restart);
		assert(m.phase==(paused ? Mission::Phase::Paused : Mission::Phase::Live));
	}
	for (unsigned side=0;side<4;++side)
	{
		const auto point = game.Unproject(game.Project(game.map.Home(side)));
		assert(simplegl::dot(point-game.map.Home(side),point-game.map.Home(side))<0.001f);
		const auto& field = game.map.navigation.Distances(game.map.navigation.Index(game.map.Home(side)));
		for (auto& u : m.roster) assert(field[unsigned(game.map.navigation.Index(u.soldier->spawn))]<300);
	}
	assert(game.map.tanks.size()==4 && m.buildings.size()==8);
	for (unsigned i=0;i<m.roster.size();++i)
	{
		const auto& member = m.roster[i];
		const auto slot = i%Mission::teamSize;
		assert(member.enlisted==(slot<4) && (member.soldier->rank==Rank::Sarge)==(slot==0));
		assert(member.soldier->health==(slot ? 4 : 12));
		if (!slot)
		{
			const auto side = i/Mission::teamSize;
			assert(m.armies[side].strength==4 && m.armies[side].depotsBuilt==1 && m.armies[side].plastik==2000);
			assert(!m.armies[side].trained && m.armies[side].deployments==1);
			assert(m.armies[side].sites[3].built && !m.armies[side].sites[0].built);
			assert(m.buildings[side].type==Structure::Depot && unsigned(m.buildings[side].side)==side);
			assert(member.soldier->equipped_weapon==Weapon::Sidearm);
		}
	}
	game.ToggleControl(0);
	assert(game.mission.Local().rank==Rank::Sarge && game.mission.Local().health==12);
	game.mission.Local().Hit();
	for (int id=1; id<=9; ++id)
	{
		game.Submit({Action::Equip,id});
		assert(m.Local().equipped_weapon==Weapon(id));
		assert(game.mission.Local().rounds==arsenal[id].capacity);
		game.mission.Local().Tick(2);
		const auto shot = game.mission.Local().FireRifle({0,1,0},{0,0,-10},false,game.map.rifle_random);
		assert(shot && shot->weapon==Weapon(id) && shot->direction.z<0);
		game.mission.Local().Tick(2);
		game.Draw();
	}
	game.mission.Local().Equip(Weapon::None);
	game.ToggleControl();
	for (int i=0;i<12;++i) game.MissionStep(1.f/60);
	assert(m.roster[0].soldier->equipped_weapon==Weapon::None);
	assert(m.roster[0].soldier->health==11);
	game.SelectGroup(1);
	game.OrderAt({0,0,82});
	auto& unit = *m.roster[1].soldier;
	auto& other = *m.roster[2].soldier;
	const auto start = other.character.feet();
	unit.health = 3;
	unit.rounds = 9;
	game.ToggleControl();
	assert(m.Local().controlled==1 && !unit.Active() && game.mission.Local().health==3 && game.mission.Local().rounds==9);
	game.Fire(m.Local(),false);
	assert(game.mission.Local().rounds==8 && !Spec(Weapon::Rifle).automatic);
	game.Submit({Action::Equip,int(Weapon::Bazooka)});
	assert(m.Local().equipped_weapon==Weapon::Rifle);
	game.mission.Local().Equip(Weapon::Rifle);
	assert(game.mission.Local().rounds==8);
	for (int i=0;i<90;++i) game.MissionStep(1.f/60);
	assert(other.character.feet()!=start);
	game.ToggleControl();
	assert(unit.Active() && unit.rounds==8 && unit.health==3 && m.Strategic());
	game.ToggleControl(1);
	auto& flight = game.flight;
	flight.Update(2,game.strategy,1,game.Camera(1));
	const auto previousEye = flight.View(game.strategy).eye;
	// The second grunt advanced while we were shooting. Sarge is closer.
	const auto distance = [&](int i) {
		const auto delta = m.Position(i)-m.Position(1);
		return dot(delta,delta);
	};
	assert(distance(0)<distance(2) && distance(0)<distance(3));
	for (int i=0;i<4;++i) game.mission.Local().Hit();
	game.MissionStep(1.f/60);
	assert(!unit.Active() && m.Local().controlled==0);
	flight.Update(0,game.strategy,m.Local().controlled,game.Camera(1));
	assert(flight.View(game.strategy).eye==previousEye);
	flight.Update(flight.duration/2,game.strategy,m.Local().controlled,game.Camera(1));
	assert(flight.Active() && flight.Blend()==1);
	game.Draw();
	game.ToggleControl();
	flight.Update(1,game.strategy,-1,{});
	assert(m.Strategic() && !m.Local().redeployFrom);
	m.Recruit(0);
	assert(!m.armies[0].sites[0].production);
	m.Construct(0,Structure::Barracks,{-10,0,118});
	m.RefreshRoutes();
	m.Recruit(0);
	assert(m.armies[0].plastik==2000-Spec(Rank::Grunt).price);
	for (int i=0;i<750;++i) game.MissionStep(1.f/60);
	assert(unit.Active() && m.armies[0].strength==4 && m.armies[0].trained==1);
	for (int i=0;i<1120;++i) game.MissionStep(1.f/60);
	assert(unit.Active() && unit.health==4);
	m.armies[0].plastik = Cost(Structure::Depot);
	assert(!m.Build(0,{140,0,100}) && !m.Build(0,{-10,0,118}));
	assert(m.CanBuild(0,{-10,0,90},Structure::Depot));
	m.armies[0].plastik = 45;
	assert(!m.Build(0,{0,0,0},Structure::Clinic));
	m.Construct(0,Structure::Clinic,{-10,0,90});
	unit.character.respawn({-15,0,90});
	unit.health = 2;
	unit.magazines = 1;
	m.ticks = 2158; // Two ticks before the 36-second pulse.
	game.MissionStep(1.f/60);
	assert(unit.health==2 && unit.magazines==1);
	game.MissionStep(1.f/60); // First three-second clinic pulse after construction.
	assert(unit.health==3 && unit.magazines==2);
	for (unsigned side=1;side<m.armies.size();++side)
		m.DamageBuilding(m.armies[side].Headquarters().building,999);
	game.MissionStep(1.f/60);
	assert(m.phase==Mission::Phase::Victory);
	game.Draw();
	SDL_Event enter{};
	enter.type = SDL_EVENT_KEY_DOWN;
	enter.key.scancode = SDL_SCANCODE_RETURN;
	game.MissionEvent(enter);
	assert(game.restart);
	std::puts("routes, possession, shots, simultaneous orders, Sarge, recovery, casting, placement, clinics, victory and restart passed");
}

static void teamColors(Game& game)
{
	using namespace simplegl;
	auto& player = game.mission.Local();
	const auto size = game.renderer.framebuffer_size();
	const float aspect = float(size.width)/float(size.height);
	std::vector<Color> pixels(std::size_t(size.width)*size.height), reference;
	// Keep the pose, camera and light fixed across all armies. Only
	// paint should change. A correct silhouette alone can't catch lost decals.
	enum class Finish { Team, Fixed, Mixed, Fizzo };
	const auto check = [&](auto draw, Finish finish=Finish::Mixed) {
		for (unsigned index=0;index<game.mission.armies.size();++index)
		{
			const auto team = Team(index);
			game.renderer.begin({0,0,0});
			draw(team);
			game.renderer.read_pixels(pixels);
			game.renderer.end();
			if (team==Team::Green)
			{
				reference = pixels;
				continue;
			}
			unsigned visible=0, painted=0, fixed=0, red=0;
			for (std::size_t i=0;i<pixels.size();++i)
			{
				const auto a = reference[i], b = pixels[i];
				if (a.r+a.g+a.b<30) continue;
				++visible;
				if (a==b)
				{
					++fixed;
					if (a.r>100 && a.r>2*a.g && a.r>2*a.b) ++red;
				}
				else if (a.g>a.r+10 && a.g>a.b+10)
				{
					if (team==Team::Tan && b.r>b.g && b.g>b.b) ++painted;
					if (team==Team::Blue && b.b>b.g && b.g>b.r) ++painted;
					if (team==Team::Gray && std::abs(b.r-b.g)<=2 && std::abs(b.g-b.b)<=2) ++painted;
				}
			}
			assert(visible>100);
			if (finish==Finish::Fixed) assert(pixels==reference);
			else assert(painted>visible/10);
			if (finish==Finish::Team) assert(painted>visible/2);
			if (finish==Finish::Mixed || finish==Finish::Fizzo) assert(fixed>visible/100);
			if (finish==Finish::Fizzo) assert(red>visible/5);
		}
	};
	const PhongLighting flat{.ambient=1,.diffuse=0,.specular=0};
	const Vec3 eye{1.85f,1.45f,-2.2f};
	const auto vp = perspective(.86f,aspect,.05f,8)*look_at(eye,{0,1,0});
	const DrawContext context{game.scene,vp,eye,flat,1,{},0};
	const auto& art = game.map.ordnance;
	for (const auto* round : {&art.rocket,&art.grenade,&art.shell})
		check([&](Team team){
			context.DrawMesh(*round,translation({0,1,0}),TeamColor(team),false);
		},round==&art.grenade ? Finish::Fixed : Finish::Team);
	for (unsigned i=0;i<std::size(infantry);++i)
	{
		SoldierAnimation animation;
		check([&](Team team){
			animation.Draw(context,game.map.soldier,{},TeamColor(team),infantry[i].weapon,Motion::Standing,Rank(i),1);
		});
	}
	check([&](Team team){
		player.team = team;
		player.DrawFirstPerson(game.map.soldier,game.renderer,game.scene,aspect,false);
	});
	// From the back of the HQ the red FIZZO label covers most of its roof.
	const Vec3 above{4,14,-17};
	const auto overview = perspective(.88f,aspect,.1f,50)*look_at(above,{});
	const DrawContext world{game.scene,overview,above,flat,1,{},0};
	for (unsigned i=0;i<std::size(fleet);++i)
	{
		Tank vehicle(game.map.physics,game.map.yard.field,i ? *game.map.models[i-1] : game.map.tank,{},VehicleKind(i));
		check([&](Team team){
			vehicle.team = team;
			vehicle.Draw(world);
		},vehicle.kind==VehicleKind::Tank ? Finish::Team : Finish::Mixed);
	}
	for (auto& building : game.map.structures)
	{
		const auto type = building.structure;
		const bool solid = type==Structure::Wall || type==Structure::Turret || type==Structure::Door;
		const auto finish = type==Structure::HQ ? Finish::Fizzo : solid ? Finish::Team : Finish::Mixed;
		check([&](Team team){
			if (type==Structure::Wall)
			{
				const auto p = game.map.yard.Surface({2,0,98});
				const auto view = overview*translation(p*-1);
				game.map.DrawWall({game.scene,view,above+p,flat,1,{},0},p,TeamColor(team),0x11,false,1);
			}
			else if (type==Structure::Door)
				game.map.DrawDoor(world,{},TeamColor(team),0,0);
			else building.Draw(world,{},TeamColor(team),0,false);
		},finish);
	}
	std::puts("Four armies recolor uniforms and machines while preserving fixed details and the red HQ can");
}

static void demolition(Game& game)
{
	auto& m = game.mission;
	auto& force = m.armies[0];
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	const auto select = [&](simplegl::Vec3 point) {
		const auto p = game.Project(point);
		SDL_Event e{};
		e.button.button = SDL_BUTTON_LEFT;
		e.button.x = p.x*float(w)/game.Width();
		e.button.y = p.y*float(h)/640;
		e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
		game.MissionEvent(e);
		e.type = SDL_EVENT_MOUSE_BUTTON_UP;
		game.MissionEvent(e);
	};
	SDL_Event del{};
	del.type=SDL_EVENT_KEY_DOWN;
	del.key.scancode=SDL_SCANCODE_DELETE;
	game.MissionEvent(del);
	game.MissionStep(1.f/60);
	assert(m.roster[0].Alive() && !m.roster[1].Alive() && !m.roster[2].Alive());
	assert(game.map.remains.size()==2 && !force.kills);
	const auto plant = m.buildings[0].point;
	select(plant);
	assert(game.selectedBuilding==0);
	game.MissionEvent(del);
	assert(!m.buildings[0].health && !force.depotsBuilt);
	const auto& generator = game.map.structures[unsigned(Structure::Depot)];
	const auto& debris = game.map.remains.back();
	assert(debris.building==&generator && debris.bodies);
	assert(generator.islands>1 && debris.partCount==generator.islands);
	force.plastik=2000;
	for (float x : {-22.f,-10.f})
		for (float z : {78.f,90.f})
		{
			assert(m.CanBuild(0,{x,0,z},Structure::Depot));
			m.Construct(0,Structure::Depot,{x,0,z});
		}
	m.RefreshRoutes();
	const simplegl::Vec3 extra{2,0,90};
	assert(force.depotsBuilt==4 && m.CanBuild(0,extra,Structure::Depot));
	m.Construct(0,Structure::Depot,extra);
	m.RefreshRoutes();
	assert(force.depotsBuilt==5);
	select({-22,0,78});
	assert(game.selectedBuilding);
	game.MissionEvent(del);
	{
		Spotter scout(m,1,{20,0,90});
		assert(force.depotsBuilt==4 && m.CanBuild(1,{-22,0,78},Structure::Depot));
	}
	assert(!m.CanBuild(0,extra,Structure::Depot));
	// A distant AI unit has no infantry target and attacks the depot.
	auto& attacker = m.roster[Mission::teamSize+1];
	m.roster[0].soldier->character.respawn({-6,0,146});
	attacker.soldier->character.respawn({19,0,90});
	attacker.order = {attacker.Position()};
	m.UpdateVision();
	auto& target = m.buildings.back();
	const auto before = target.health;
	for (int i=0;i<20;++i) game.MissionStep(1.f/60);
	for (int i=20;i<120;++i) game.MissionStep(1.f/60);
	assert(target.health<before);
	for (int i=0;i<3;++i) game.shot_effects.Add({{9,1,90},{-1,0,0},Team::Tan,false,Weapon::Bazooka});
	for (int i=0;i<30;++i) game.MissionStep(1.f/60);
	assert(!target.health && force.depotsBuilt==3);
	// Exercise all original building meshes through the active physics and salvage paths.
	for (auto type : {Structure::Garage,Structure::Airfield,Structure::Barracks,Structure::Clinic,Structure::AmmoTent})
	{
		const auto point = simplegl::Vec3{-30,0,106};
		m.Construct(0,type,point);
		m.DamageBuilding(m.buildings.size()-1,999);
		const auto& wreck = game.map.remains.back();
		assert(wreck.building==&game.map.structures[unsigned(type)]);
		assert(wreck.partCount>1 && wreck.partCount<=wreck.transforms.size());
		assert(wreck.building->islands>=2 && wreck.partCount==wreck.building->islands);
		if (type==Structure::Airfield) assert(wreck.building->marking);
	}
	const auto& barracks = game.map.structures[unsigned(Structure::Barracks)];
	assert(barracks.islands==9);
	const auto size = [&](unsigned i){ return barracks.bounds[i].max-barracks.bounds[i].min; };
	assert(size(0).x>11 && size(0).y<.45f && size(0).z>11);
	assert(size(1).x>6 && size(2).x>5 && size(3).x>1.4f && size(7).x>1.4f);
	assert(size(4).z>4 && size(4).x<1.1f);
	assert(size(5).y>2 && size(6).y>1.8f);
	const auto first = game.map.remains.size();
	for (unsigned facing=0;facing<4;++facing)
	{
		game.map.Shatter({float(facing)*20-40,0,106},Team::Green,Structure::Barracks,facing,Cost(Structure::Barracks));
		const auto& model = game.map.remains.back();
		for (unsigned i=1;i<barracks.islands;++i)
			for (unsigned j=0;j<16;++j)
				assert(std::abs(model.Pose(i,1).values[j]-model.Pose(0,1).values[j])<.001f);
	}
	for (int i=0;i<24;++i) game.map.Step(game.mission.pilots);
	for (unsigned facing=0;facing<4;++facing)
	{
		const auto& pieces = *game.map.remains[first+facing].bodies;
		assert(pieces.transform(0,1).values[13]<.5f);
		assert(pieces.transform(5,1).values[13]>7.f);
		const auto& press = pieces.transform(1,1).values;
		const auto& hopper = pieces.transform(2,1).values;
		assert(simplegl::dot(Front(facing+1),{hopper[12]-press[12],0,hopper[14]-press[14]})>7.f);
	}
	select(game.map.Headquarters(Team::Green));
	assert(!game.factories.empty());
	const auto beforeHQ = game.map.remains.size();
	game.MissionEvent(del);
	assert(!force.sites[3].built);
	const auto hqIndex = beforeHQ;
	const auto& hq = *game.map.remains[hqIndex].building;
	assert(hq.islands==5);
	const auto extent = [&](int i){ return hq.bounds[i].max-hq.bounds[i].min; };
	assert(extent(0).x>11 && extent(0).y<.43f); // Low platform
	assert(extent(1).z>8 && extent(1).x>6 && extent(1).y>3); // Whole can
	assert(extent(2).y>5 && extent(2).z<.2f); // Mast
	assert(extent(3).z<3 && extent(4).z>4); // Separate panels
	assert(!game.map.physics.cast_ray(game.map.Headquarters(Team::Green)+simplegl::Vec3{0,8,0},{0,-7,0}));
	game.Draw();
	for (int i=0;i<20;++i) game.map.Step(m.pilots);
	const auto& pieces = *game.map.remains[hqIndex].bodies;
	assert(pieces.transform(0,1).values[13]<.5f);
	assert(pieces.transform(1,1).values[13]>3.f);
	game.MissionStep(1.f/60);
	// Deleting our HQ eliminates this army. The remaining three still
	// fight, and solo control switches to spectator immediately.
	assert(m.phase==Mission::Phase::Live && m.Observing() && force.eliminated && !force.strength);
	assert(game.factories.empty() && !game.selectedBuilding);
	for (int i=0;i<Remains::freeze;++i) game.map.Step(game.mission.pilots);
	for (const auto& effect : game.map.remains) assert(!effect.bodies);
	game.Draw();
	std::puts("Supr, cell reuse, five depots, collision removal, AI gunfire and explosive damage passed");
}

static void defenses(Game& game)
{
	using simplegl::Vec3;
	auto& m = game.mission;
	m.armies[0].Site(Facility::HQ).level = 2;
	const Vec3 site{0,0,96}, yard{0,0,106};
	game.strategy.center = site;
	game.strategy.zoom = 75;
	m.Deploy(0,{VehicleKind::Bulldozer},yard,yard);
	auto& worker = m.roster[4];
	for (auto type : {Structure::Turret,Structure::Tower,Structure::Pillbox})
	{
		game.SelectGroup(7);
		assert(worker.selected && game.ActionCount()==int(std::size(buildMenu)));
		ClickBlueprint(game,type);
		assert(game.placement==type && Cells(type)==2);
		game.mouse = game.Project(site);
		assert(m.Build(0,site,type,true));
		game.Draw();
		const int before = m.armies[0].plastik;
		assert(m.Build(0,site,type));
		assert(m.armies[0].plastik==before-Cost(type));
		worker.tank->patrol.position = worker.order.goal;
		const auto delay = int(m.projects.at(worker.work).SetupTicks())-1;
		for (int tick=0;tick<delay+60*BlueprintFor(type).seconds;++tick) m.Work();
		assert(!worker.work && m.buildings.back().type==type);
		game.placement.reset();
		const auto index = m.buildings.size()-1;
		auto& b = m.buildings.back();
		game.selectedBuilding = index;
		game.Draw();
		m.map.shots.clear();
		if (type==Structure::Turret)
		{
			m.Defend(b);
			assert(m.map.shots.empty());
			const Vec3 foot{0,0,80}, air{0,12,76};
			m.Deploy(1,{},foot,foot);
			m.Defend(b);
			assert(m.map.shots.empty());
			m.Deploy(1,{VehicleKind::Huey},air,air);
			game.map.UpdateCollisions();
		}
		auto& soldier = m.roster[Mission::teamSize+4].Actor();
		auto& aircraft = *m.roster[Mission::teamSize+5].tank;
		if (type==Structure::Turret)
		{
			// Both points are visible. Acquisition uses horizontal range,
			// while the lead accounts for altitude and muzzle offset.
			auto& path = aircraft.patrol;
			const auto original = path;
			path.position = path.previous = site+Vec3{73,16,0};
			game.map.UpdateCollisions();
			m.UpdateVision();
			assert(m.Spotted(0,m.roster[Mission::teamSize+5]));
			m.Defend(b);
			assert(m.map.shots.empty());
			path.position.x -= 1;
			path.previous = path.position-Vec3{0,0,.1f};
			game.map.UpdateCollisions();
			m.Defend(b);
			assert(m.map.shots.size()==1);
			const auto& shot = m.map.shots.front();
			const auto target = path.position+Vec3{0,aircraft.parts.hull_center.y,0};
			const float flight = (target.x-shot.origin.x)/(shot.direction.x*120);
			const auto miss = shot.origin+shot.direction*(120*flight)-target-Vec3{0,0,6*flight};
			assert(simplegl::dot(miss,miss)<.001f);
			m.map.shots.clear();
			path = original;
			game.map.UpdateCollisions();
			b.nextShot = 0;
		}
		const int hp = soldier.health, armor = aircraft.armor;
		const auto wall = game.map.physics.add_kinematic_box({0,6,88},{4,6,1});
		m.Defend(b);
		assert(m.map.shots.empty());
		game.map.physics.remove_kinematic_box(wall);
		// Exercise the normal firing schedule without allowing a target to
		// leave the fixture between the cover check and the first volley.
		const int interval = Defense(type)->interval;
		m.ticks = 1200-int(b.body)%interval-1;
		m.Tick(1.f/60);
		const auto round = std::ranges::find(m.map.shots,ShotSource(b.body),&Shot::source);
		assert(round!=m.map.shots.end());
		assert(round->CrossesYard());
		ShotEffects test;
		test.Add(*round);
		test.Update(m,1.f/60);
		assert(test.projectiles.size()==1);
		const auto step = test.projectiles.front().position-round->origin;
		const float speed = type==Structure::Turret ? 120.f : 80.f;
		assert(std::abs(std::sqrt(simplegl::dot(step,step))*60-speed)<.001f);
		for (int t=1;t<40 && test.impacts.empty();++t) test.Update(m,1.f/60);
		assert(!test.impacts.empty());
		assert(aircraft.armor==armor-(type==Structure::Turret));
		assert(soldier.health==hp-(type!=Structure::Turret));
		game.Draw();
		m.DamageBuilding(index,999);
		assert(!b.health && game.map.remains.back().partCount==(type==Structure::Turret ? 4u : 3u));
		game.ClearBuildingSelection();
		game.Draw();
	}
	std::puts("Defense placement, cost, cover, ground and air damage and destruction passed");
}

static void manualDefenses(Game& game)
{
	using simplegl::Vec3;
	auto& m = game.mission;
	auto& player = m.Local();
	m.pilots.push_back(std::make_unique<Player>(game.map.physics,Team::Green));
	auto& ally = *m.pilots.back();
	const auto original = m.armies[0].strength;
	game.Execute(0,{Action::TakeDefense,0}); // A generator has no gun.
	assert(m.Strategic());
	for (auto type : {Structure::Turret,Structure::Tower,Structure::Pillbox})
	{
		const auto index = m.buildings.size();
		m.Construct(0,type,{-100,0,2});
		auto& b = m.buildings[index];
		const auto interval = Defense(type)->interval;
		game.selectedBuilding = index;
		game.ToggleControl();
		assert(!m.Strategic() && m.LocalDefense()==&b && player.controlled<0 && b.gunner==&player);
		assert(!m.TakeDefense(ally,index) && m.armies[0].strength==original);
		assert(game.HasGunControl() && !game.UsingOptic());
		game.Draw();
		// Put the AA target beyond the former 80 m manual limit.
		game.lookPitch = type==Structure::Turret ? .32f : -.06f;
		game.lookYaw = .6f;
		game.Execute(0,{Action::Input,Player::Aim|Player::Fire,-1,0,game.lookYaw,game.lookPitch});
		const auto view = game.Camera(1);
		assert(game.UsingOptic() && view.eye==b.SightOrigin());
		const auto target = view.eye+view.direction*(type==Structure::Turret ? 110.f : 18.f);
		// Beyond the gun's own sight, another unit must reveal the target
		// before the twin barrels can converge at its exact depth.
		std::optional<Spotter> scout;
		if (type==Structure::Turret) scout.emplace(m,0,m.map.yard.Surface(target));
		const auto box = m.map.physics.add_kinematic_box(target,{.6f,.6f,.6f});
		game.MissionStep(1.f/60);
		const auto round = std::ranges::find(m.map.shots,ShotSource(b.body),&Shot::source);
		assert(round!=m.map.shots.end() && round->team==Team::Green);
		assert(!round->CrossesYard());
		assert(round->Range()==b.Sight(player.yaw,player.pitch).Range());
		assert(round->Range()==(type==Structure::Turret ? 120 : type==Structure::Tower ? 320 : 80));
		assert(Spec(round->weapon).speed==(type==Structure::Turret ? 120 : 80));
		const auto next = b.nextShot;
		assert(next==m.ticks+interval);
		game.Draw();
		ShotEffects test;
		test.Add(*round);
		for (int t=0;t<60 && test.impacts.empty();++t) test.Update(m,1.f/60);
		assert(test.impacts.size()==1);
		const auto contact = test.impacts[0].position;
		const auto offset = simplegl::cross(contact-view.eye,view.direction);
		assert(simplegl::dot(offset,offset)<.00001f && simplegl::dot(contact-target,contact-target)<1);
		for (int t=0;t<interval-1;++t) game.MissionStep(1.f/60);
		assert(b.nextShot==next);
		game.MissionStep(1.f/60);
		assert(b.nextShot==next+interval);
		m.map.physics.remove_kinematic_box(box);
		game.ToggleControl();
		assert(m.Strategic() && !b.gunner && !player.buttons);
		game.selectedBuilding = index;
		game.ChooseBuild(BuilderTool::Drive); // Possess button on the command bar.
		assert(b.gunner==&player);
		m.DamageBuilding(index,999);
		assert(m.Strategic() && !b.gunner && !m.TakeDefense(player,index));
		game.Draw();
	}
	// An idle gunner suppresses automatic fire. Yielding returns the gun to AI.
	m.Construct(0,Structure::Pillbox,{-100,0,2});
	const auto index = m.buildings.size()-1;
	m.Deploy(1,{},Vec3{-100,0,-11},Vec3{-100,0,-11});
	game.Execute(0,{Action::TakeDefense,int(index)});
	for (int i=0;i<20;++i) game.MissionStep(1.f/60);
	assert(!m.buildings[index].nextShot);
	game.Execute(0,{Action::Release});
	for (int i=0;i<20;++i) game.MissionStep(1.f/60);
	assert(m.buildings[index].nextShot>0);
	ally.team = Team::Tan;
	assert(!m.TakeDefense(ally,index));
	game.Execute(0,{Action::TakeDefense,int(index)});
	m.DamageBuilding(m.armies[0].Site(Facility::HQ).building,999);
	assert(m.Strategic() && !m.buildings[index].gunner);
	std::puts("Manual defenses, sight alignment, cooldown, release and destruction passed");
}

static void vehicleSights(Game& game)
{
	auto& m = game.mission;
	int lane = 0;
	for (auto kind : {VehicleKind::Tank,VehicleKind::Jeep,VehicleKind::Huey,VehicleKind::Plane,VehicleKind::Halftrack})
	{
		const auto altitude = fleet[unsigned(kind)].altitude;
		const simplegl::Vec3 start{-13.f+float(lane++)*13,altitude,113};
		const auto* unit = m.Deploy(0,{kind},start,start);
		game.ToggleControl(int(unit-m.roster.data()));
		auto& rig = *game.vehicle;
		assert(rig.kind==kind);
		m.Local().buttons = Player::Aim;
		assert(game.UsingOptic() && game.HasGunControl());
		game.map.UpdateCollisions();
		for (float yaw : {.4f,3.1f})
		{
			rig.cooldown = 0;
			const auto shot = rig.AimCannon(yaw,altitude ? -.32f : .04f,true,false);
			const auto view = game.Camera(1);
			assert(shot && view.eye==shot->origin && view.direction==shot->direction);

			// A real contact beyond our own hull must project onto the dot.
			const auto target = view.eye+view.direction*8.f;
			const auto box = game.map.physics.add_kinematic_box(target,{.45f,.45f,.45f});
			m.UpdateVision();
			const auto predicted = game.VehicleRay().AimPoint(m);
			game.Draw();
			ShotEffects test;
			test.Add(*shot);
			for (int i=0;i<16 && test.impacts.empty();++i) test.Update(m,1.f/60);
			assert(test.impacts.size()==1);
			const auto delta = test.impacts[0].position-view.eye;
			const auto offset = simplegl::cross(delta,view.direction);
			const auto error = test.impacts[0].position-predicted;
			assert(simplegl::dot(error,error)<.000025f && simplegl::dot(delta,view.direction)>7);
			if (kind==VehicleKind::Tank) assert(simplegl::dot(offset,offset)>.001f);
			else assert(simplegl::dot(offset,offset)<.00001f);
			game.map.physics.remove_kinematic_box(box);
		}
		m.Local().buttons = 0;
		assert(!game.UsingOptic() && game.Camera(1).eye!=rig.Shell().origin);

		// In a dive, project the real point of impact and draw the aircraft
		// alone. Its wings and rotors must leave the crosshair clear.
		if (rig.Airborne())
		{
			const auto size = game.renderer.framebuffer_size();
			std::vector<simplegl::Color> pixels(std::size_t(size.width)*size.height);
			const simplegl::PhongLighting light{.ambient=1,.diffuse=0,.specular=0};
			for (float bank : {0.f,-1.09f,1.09f})
			for (float down : {.45f,.78f,1.2f,1.42f})
			{
				if (bank && kind!=VehicleKind::Plane) continue;
				rig.previousSlope = rig.slope = {bank*.25f,0,bank};
				game.lookYaw = 0;
				game.lookPitch = -down;
				(void)rig.AimCannon(3.14159265f,-down,false,false);
				const auto view = game.Camera(1);
				const auto vp = view.Projection(1.13f,float(size.width)/float(size.height),150);
				const auto clip = vp*simplegl::translation(game.VehicleRay().AimPoint(m));
				const int x = int((1+clip.values[12]/clip.values[15])*float(size.width)*.5f);
				const int y = int((1-clip.values[13]/clip.values[15])*float(size.height)*.5f);
				assert(x>8 && x<size.width-8 && y>size.height/8 && y<size.height*4/5);
				game.renderer.begin({0,0,0});
				rig.Draw({game.scene,vp,view.eye,light,1,{}});
				game.renderer.read_pixels(pixels);
				game.renderer.end();
				for (int j=y-6;j<=y+6;++j)
					for (int i=x-6;i<=x+6;++i)
						assert(!pixels[std::size_t(j)*size.width+i].g);
			}
		}

		rig.previousSlope = rig.slope = {};
		// A downward sight must stop on the same terrain triangle as the shot.
		if (kind==VehicleKind::Plane)
		{
			(void)rig.AimCannon(3.14159265f,-.67f,false,false);
			const auto hit = game.VehicleRay().AimPoint(m);
			assert(std::abs(hit.y-game.map.yard.Surface(hit).y)<.001f);
		}
		// A chase camera has substantial parallax beyond the old 50 m cutoff.
		for (float distance : {12.f,74.f})
		{
			rig.cooldown = 0;
			game.lookYaw = 1.5707963f;
			game.lookPitch = kind==VehicleKind::Tank ? .07f : altitude ? -std::atan(altitude/74.f) : -.01f;
			const auto shot = rig.AimCannon(1.5707963f,game.lookPitch,true,false);
			assert(shot);
			auto target = shot->origin+shot->direction*distance;
			const float seconds = distance/80.f;
			if (shot->shell) target.y -= .5f*9.81f*seconds*seconds;
			const auto box = game.map.physics.add_kinematic_box(target,{.5f,.5f,.5f});
			Spotter scout(m,0,target+simplegl::Vec3{0,0,15});
			const auto predicted = game.VehicleRay().AimPoint(m);
			game.Draw();
			ShotEffects test;
			test.Add(*shot);
			for (int i=0;i<65 && test.impacts.empty();++i) test.Update(m,1.f/60);
			assert(test.impacts.size()==1);
			const auto impact = test.impacts[0].position;
			assert(simplegl::dot(impact-target,impact-target)<1.f);
			assert(simplegl::dot(impact-predicted,impact-predicted)<.00001f);
			game.map.physics.remove_kinematic_box(box);
		}
		game.ToggleControl();
	}
	std::puts("Vehicle sights and physical impact alignment passed");
}

static void sharedSeats(Game& game)
{
	auto& m = game.mission;
	for (int i=1;i<3;++i)
		m.pilots.push_back(std::make_unique<Player>(game.map.physics,Team::Green));
	m.setup.teams.fill(0);
	m.ConfigureTeams();
	m.SetParticipants(7);
	auto& driver = *m.pilots[0];
	auto& gunner = *m.pilots[1];
	auto& extra = *m.pilots[2];
	for (auto kind : {VehicleKind::Tank,VehicleKind::Jeep,VehicleKind::Plane,VehicleKind::Halftrack,VehicleKind::Bulldozer})
	{
		const int slot = 4;
		const simplegl::Vec3 start{0,0,90};
		m.Deploy(0,{kind},start,start);
		game.ToggleControl(slot);
		auto& rig = *game.vehicle;
		assert(rig.kind==kind);
		m.Take(gunner,1);
		gunner.character.respawn(start+simplegl::Vec3{0,.1f,6});
		m.Board(gunner);
		if (rig.Builder())
		{
			m.Board(driver);
			assert(driver.mounted && !gunner.mounted && !rig.crew[0]);
			driver.buttons = Player::ForwardKey;
			game.DriveTank(driver,rig,.1f);
			assert(rig.patrol.position!=start);
			game.Draw();
			m.Release(gunner);
			game.ToggleControl();
			continue;
		}
		assert(rig.Seats()==2 && rig.crew[1]->pilot==&gunner);
		driver.buttons = Player::Aim;
		assert(game.UsingOptic() && !game.HasGunControl());
		game.Draw();
		m.Take(extra,2);
		extra.character.respawn(start+simplegl::Vec3{0,.1f,-6});
		m.Board(extra);
		assert(!extra.mounted && rig.crew[1]->pilot==&gunner);
		m.Release(extra);
		driver.buttons = Player::Fire;
		gunner.buttons = Player::ForwardKey;
		game.MissionStep(1.f/60);
		assert(rig.shells==rig.spec.capacity && rig.patrol.position==start);
		gunner.trigger = true;
		game.MissionStep(1.f/60);
		assert(rig.shells==rig.spec.capacity-1);
		game.Draw();
		game.Execute(0,{Action::Board});
		assert(!driver.mounted && rig.crew[0]->pilot==&gunner && !rig.crew[1]);
		gunner.buttons = 0;
		gunner.trigger = true;
		rig.cooldown = 0;
		game.MissionStep(1.f/60);
		assert(rig.shells==rig.spec.capacity-2);
		game.Execute(0,{Action::Board});
		assert(rig.crew[1]->pilot==&driver);
		// The commander stays in the fight through a first-person sight,
		// while destruction in chase view still returns to the RTS camera.
		const bool optic = kind==VehicleKind::Tank;
		driver.buttons = optic ? Player::Aim : 0u;
		assert(game.UsingOptic()==optic);
		rig.attacker = Team::Tan;
		rig.Damage(100);
		const int kills = m.armies[1].kills;
		game.MissionStep(1.f/60);
		assert(driver.InControl()==optic && gunner.InControl() && m.armies[1].kills==kills+1);
		assert(driver.controlled!=gunner.controlled);
		if (optic) game.ToggleControl();
		m.Release(gunner);
		// Train a fresh passenger for the next independent fixture.
		assert(!m.roster[1].enlisted && !m.roster[4].enlisted);
		m.Deploy(0,{},start,start);
	}
	std::puts("Two-seat driving, turret ownership, promotion, shared knockout and remote bulldozer passed");
}

static void pointerClick(Game& game, simplegl::Vec2 p, std::optional<simplegl::Vec2> release = {},
	Uint8 button = SDL_BUTTON_LEFT)
{
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	for (bool pressed : {true,false})
	{
		if (!pressed && release) p = *release;
		SDL_Event e{};
		e.type = pressed ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
		e.button.button = button;
		e.button.x = p.x*float(w)/game.Width();
		e.button.y = p.y*float(h)/640;
		game.MissionEvent(e);
	}
}

static void tower(Game& game)
{
	using simplegl::Vec3;
	auto& m = game.mission;
	// Isolate the two gunners from the initial forces on the nearby road.
	for (auto& u : m.roster) u.enlisted = false;
	for (auto& base : m.buildings) base.health = 0;
	m.Construct(0,Structure::Tower,{-28,0,92});
	auto& b = m.buildings.back();
	const auto origin = b.point;
	const auto start = origin+Vec3{61,0,0};
	auto& member = *m.Deploy(1,{VehicleKind::Tank},start,start);
	auto& tank = *member.tank;
	const int id = int(&member-m.roster.data());
	member.order.structure = int(m.buildings.size()-1);
	const auto duel = [&](float separation, bool towerFires, bool tankFires) {
		tank.patrol.previous = tank.patrol.position = m.map.yard.Surface(origin+Vec3{separation,0,0});
		tank.cooldown = 0;
		m.map.UpdateCollisions();
		m.map.shots.clear();
		m.UpdateVision();
		m.Act(id);
		assert(m.map.shots.size()==unsigned(tankFires));
		if (tankFires)
		{
			ShotEffects reply;
			const auto hp = b.health;
			assert(m.map.shots.front().CrossesYard());
			reply.Add(m.map.shots.front());
			for (int t=0;t<60 && reply.impacts.empty();++t) reply.Update(m,1.f/60);
			assert(b.health<hp);
		}
		m.map.shots.clear();
		m.Defend(b);
		assert(m.map.shots.size()==unsigned(towerFires));
		if (!towerFires) return;
		const int hp = tank.armor;
		ShotEffects flight;
		flight.Add(m.map.shots.front());
		for (int t=0;t<60 && flight.impacts.empty();++t) flight.Update(m,1.f/60);
		assert(tank.armor==hp-1);
	};
	duel(61,false,false);
	duel(60,true,false);
	duel(58,true,false);
	duel(56,true,true);
	assert(b.Sight(0,0).Range()==320 && tank.Shell().Range()==100);

	// Fire high enough that only the direct-control fuse can stop this round.
	auto shell = tank.Shell();
	shell.origin = {-50,50,90};
	shell.direction = {1,0,0};
	ShotEffects flight;
	flight.Add(shell);
	shell.control = Shot::Control::Autonomous;
	flight.Add(shell);
	for (int t=0;t<74;++t) flight.Update(m,1.f/60);
	assert(flight.projectiles.size()==2 && flight.impacts.empty());
	flight.Update(m,1.f/60);
	assert(flight.impacts.size()==1 && flight.projectiles.size()==1);
	const auto hit = flight.impacts.front().position;
	assert(std::abs(hit.x-50)<.001f && std::abs(hit.y-(50-.5f*9.81f*1.25f*1.25f))<.001f);
	flight.Update(m,1.f/60);
	assert(flight.projectiles.front().position.x>50 && flight.projectiles.front().position.y<hit.y);
	std::puts("Guard tower fires first at 60, tank answers at 56, manual reach advantage passed");
}

static void siege(Game& game)
{
	using simplegl::Vec3;
	auto& m = game.mission;
	auto& map = game.map;
	const Vec3 pad{0,0,92};
	game.strategy.center = pad;
	game.strategy.zoom = game.strategy.targetZoom = 62;
	const auto near = m.buildings.size();
	m.Construct(1,Structure::Barracks,{14,0,94});
	const auto far = m.buildings.size();
	m.Construct(2,Structure::Garage,{-22,0,94});
	const auto friendly = m.buildings.size();
	m.Construct(0,Structure::Clinic,{0,0,104});
	assert((!Command{Action::FocusDefense,-1,int(far)}.Valid()));
	assert((!Command{Action::FocusDefense,0,-2}.Valid()));
	for (auto type : {Structure::Turret,Structure::Tower,Structure::Pillbox})
	{
		const auto index = m.buildings.size();
		m.Construct(0,type,pad);
		auto& b = m.buildings[index];
		game.selectedBuilding = index;
		const auto hit = [&](std::size_t victim) {
			const int hp = m.buildings[victim].health;
			map.shots.clear();
			m.Defend(b);
			assert(map.shots.size()==1 && map.shots.back().source==ShotSource(b.body));
			assert(hp==m.buildings[victim].health);
			ShotEffects flight;
			flight.Add(map.shots.back());
			for (int i=0;i<40 && flight.impacts.empty();++i) flight.Update(m,1.f/60);
			assert(!flight.impacts.empty() && m.buildings[victim].health==hp-1);
		};
		hit(near);
		for (int bad : {int(friendly),int(m.armies[1].Site(Facility::HQ).building),999999})
		{
			game.Submit({Action::FocusDefense,int(index),bad});
			assert(b.fireTarget<0);
		}
		pointerClick(game,game.Project(m.buildings[far].point),{},SDL_BUTTON_RIGHT);
		assert(b.fireTarget==int(far) && game.selectedBuilding==index);
		hit(far);
		game.Draw();
		// Cover interrupts this shot, but the designated building remains
		// marked until destroyed, cancelled or replaced by another order.
		const auto wall = map.physics.add_kinematic_box({-9,5,93},{1,6,5});
		hit(near);
		assert(b.fireTarget==int(far));
		map.physics.remove_kinematic_box(wall);
		hit(far);
		SDL_Event key{.type=SDL_EVENT_KEY_DOWN};
		key.key.scancode = SDL_SCANCODE_H;
		game.MissionEvent(key);
		assert(b.fireTarget<0);
		hit(near);
		game.ChartOrder(game.minimap.Plot(m.buildings[far].point));
		assert(b.fireTarget==int(far));
		assert(m.TakeDefense(m.Local(),index));
		game.Submit({Action::FocusDefense,int(index),int(near)});
		assert(b.fireTarget==int(far));
		m.Release(m.Local());
		if (type==Structure::Pillbox)
		{
			m.DamageBuilding(far,999);
			hit(near);
			assert(b.fireTarget<0);
		}
		m.DamageBuilding(index,999);
	}
	game.ClearBuildingSelection();
	assert(m.buildings[friendly].health==m.buildings[friendly].MaxHealth());
	// An enemy gun must also damage paid, partly built structures, using
	// their live HP and preserving the material released by each hit.
	m.DamageBuilding(near,999);
	const Vec3 site{14,0,-94}, yard{30,0,-94};
	auto& builder = *m.Deploy(0,{VehicleKind::Bulldozer},yard,yard);
	m.Construct(1,Structure::Turret,{0,0,-92});
	const auto gun = m.buildings.size()-1;
	m.RefreshRoutes();
	m.UpdateVision();
	assert(m.Build(0,site,Structure::Barracks,false,1ULL<<4));
	builder.tank->patrol.position = builder.order.goal;
	const int job = builder.work;
	for (unsigned i=0;i<m.projects.at(job).SetupTicks()+224;++i) m.Work();
	assert(m.projects.at(job).Health()==25);
	builder.LeaveWork();
	builder.tank->patrol.position = {62,0,-99};
	map.UpdateCollisions();
	const int foundation = m.projects.at(job).building;
	game.Execute(0,{Action::FocusDefense,int(gun),int(friendly)});
	assert(m.buildings[gun].fireTarget<0);
	Plastik balance(m);
	for (int i=0;i<2;++i)
	{
		map.shots.clear();
		m.Defend(m.buildings[gun]);
		assert(!map.shots.empty());
		ShotEffects flight;
		flight.Add(map.shots.front());
		for (int k=0;k<32 && flight.impacts.empty();++k) flight.Update(m,1.f/60);
		balance.Check(m);
	}
	assert(m.buildings[unsigned(foundation)].health==23 && m.projects.at(job).missing==6);
	std::puts("Automatic siege, focus orders, cover, manual control and foundation damage passed");
}

static void debugBuildings(Game& game)
{
	auto& m = game.mission;
	auto& team = m.armies[1];
	team.plastik = 0;
	SDL_Event key{.type=SDL_EVENT_KEY_DOWN};
	key.key.scancode = SDL_SCANCODE_F6;
	game.multiplayer.mode = Multiplayer::Mode::Host;
	game.MissionEvent(key);
	assert(!game.debug.open);
	game.multiplayer.mode = Multiplayer::Mode::Offline;
	game.MissionEvent(key);
	pointerClick(game,{108,152});
	pointerClick(game,{244,192});
	assert(game.debug.Building() && game.debug.side==1);
	key.key.scancode = SDL_SCANCODE_R;
	game.MissionEvent(key);
	assert(game.rotation==1);
	const auto pick = [&](unsigned i){
		const auto [x,y,w,h] = game.debug.Box(i);
		pointerClick(game,{x+w/2,y+h/2});
		assert(game.debug.index==i);
	};
	const auto cursor = [&](simplegl::Vec3 p){
		const auto at = game.map.yard.Surface(p);
		game.strategy.center = at;
		return game.Project(at);
	};
	const auto before = m.buildings.size();
	const auto unit = m.roster[1].Position();
	pointerClick(game,cursor(unit));
	pointerClick(game,cursor(m.roster[3].Position()));
	assert(m.buildings.size()==before);
	// Place every card using the same SDL press and release as the player.
	// Double clicking occupied ground must never duplicate a structure.
	for (unsigned i=0;i<game.debug.Count();++i)
	{
		pick(i);
		const auto card = game.debug.Card();
		const auto n = m.buildings.size();
		assert(card.type!=Structure::HQ);
		if (card.type==Structure::Wall)
		{
			const auto start = cursor({-10,0,94});
			const auto end = game.Project(game.map.yard.Surface({10,0,94}));
			pointerClick(game,start,end);
			assert(m.buildings.size()==n+6 && !game.wallStart);
			const auto extend = cursor({-22,0,94});
			pointerClick(game,extend,game.Project(game.map.yard.Surface({2,0,94})));
			assert(m.buildings.size()==n+9);
			pointerClick(game,extend,game.Project(game.map.yard.Surface({2,0,94})));
			assert(m.buildings.size()==n+9);
			continue;
		}
		else if (card.type==Structure::Door)
		{
			const auto p = cursor({2,0,94});
			pointerClick(game,p);
			pointerClick(game,p);
			assert(m.buildings.size()==n && m.doors.size()==1);
			assert(m.buildings[m.doors.begin()->first].side==1);
			continue;
		}
		else
		{
			// Pick a flat site away from the planned wall and the bases.
			for (int x=-88;x<=88 && m.buildings.size()==n;x+=4)
				for (int z=-124;z<=124 && m.buildings.size()==n;z+=4)
				{
					if (std::abs(x)<30 && z>=80) continue;
					const auto plan = game.PlacementPlan({float(x),0,float(z)});
					if (m.InstantBuildError(plan)) continue;
					const auto p = cursor(plan.point);
					pointerClick(game,p);
					pointerClick(game,p);
				}
		}
		assert(m.buildings.size()==n+1);
		const auto& b = m.buildings[n];
		assert(b.Ready() && b.type==card.type && b.side==1 && b.facing==game.map.Facing(1,1));
		assert(m.tracks.blocked[unsigned(m.tracks.Index(b.point))]);
		if (b.Production())
		{
			const auto* site = team.FindSite(n);
			assert(site && site->Upgraded()==card.upgraded);
			if (card.type==Structure::Garage) assert(site->Offers({VehicleKind::Dumdum})==card.upgraded);
			if (card.type==Structure::Barracks) assert(site->Offers({.rank=Rank::Scorch})==card.upgraded);
		}
		if (card.upgraded) game.Draw();
	}
	assert(!team.plastik && team.depotsBuilt==2 && m.projects.empty() && team.SuperGarage());
	key.key.scancode = SDL_SCANCODE_ESCAPE;
	game.MissionEvent(key);
	assert(!game.debug.open && m.phase==Mission::Phase::Live);
	const auto done = m.buildings.size();
	game.DebugSpawn({0,0,120});
	assert(done==m.buildings.size());
	std::puts("Free construction, rotation, upgraded sites, walls and offline restrictions passed");
}

// Drive a real second-seat soldier from a scripted host clock. Keeping
// delivery independent of the display reproduces packet bursts reliably.
static void soldierMotion(GameSession& session)
{
	auto& lan = session.multiplayer;
	lan.mode = Multiplayer::Mode::Join;
	lan.connected = 3;
	session.slot = 1;
	session.setup.teams[1] = 0;
	Game game(session);
	auto& m = game.mission;
	m.phase = Mission::Phase::Live;
	assert(m.PlayerRole(m.localSlot)==Role::Soldier && !m.Strategic());
	lan.history.push_back({0,1,{Action::Input,Player::ForwardKey,-1,{},0,0}});
	const auto feet = [&] { return game.Camera(float(game.accumulated*60)).feet; };

	// Host delivers pairs at 30 Hz. Switch from high refresh to a slower
	// fullscreen frame rate and back without ever stepping past the host.
	for (const int hz : {120,30,60,120})
	{
		for (int frame=0;frame<hz;++frame)
		{
			if (frame%(hz/30)==0) lan.through += 2;
			const auto before = feet();
			game.AdvanceSimulation(1./hz);
			assert(unsigned(m.ticks)<=lan.through && game.accumulated>=0 && game.accumulated<=1./60);
			if (m.ticks<10) continue;
			const float speed = (before.z-feet().z)*float(hz);
			assert(speed>2.2f && speed<2.6f);
		}
	}
	// If packets stop, freeze at the last confirmed pose. Resume from
	// there without integrating the paused wall time as extra movement.
	game.AdvanceSimulation(.1);
	assert(unsigned(m.ticks)==lan.through);
	const auto last = feet();
	for (int i=0;i<20;++i) game.AdvanceSimulation(.1);
	assert(feet()==last);
	lan.through += 2;
	game.AdvanceSimulation(1./120);
	assert(last.z-feet().z>.018f && last.z-feet().z<.022f);
	lan.through += 150;
	const int previous = m.ticks;
	game.AdvanceSimulation(.1);
	assert(m.ticks==previous+120);
	game.AdvanceSimulation(1./60);
	assert(unsigned(m.ticks)<=lan.through && lan.through-unsigned(m.ticks)<=2);
	std::puts("LAN soldier camera, burst pacing, stalls and bounded catch-up passed");
}

// Local soldier, remote commander. Replay the same orders through the host
// queue as the LAN harness, but also drive the SDL picker and camera here.
static void soldierRoles(GameSession& session)
{
	using simplegl::Vec3;
	auto& lan = session.multiplayer;
	lan.mode = Multiplayer::Mode::Host;
	lan.connected = 3;
	session.setup.teams[1] = 0;
	session.setup.commanders[0] = 1;
	Game game(session);
	auto& m = game.mission;
	m.phase = Mission::Phase::Live;
	auto& player = m.Local();
	auto& flight = game.flight;
	auto& orbit = game.strategy;
	const auto camera = [&](float dt) {
		flight.Update(dt,orbit,player.controlled,game.Camera(1),player.defense);
	};
	const auto step = [&] {
		lan.Step(game);
		game.MissionStep(1.f/60);
	};
	const auto tab = [&] {
		SDL_Event e{};
		e.type = SDL_EVENT_KEY_DOWN;
		e.key.scancode = SDL_SCANCODE_TAB;
		assert(game.MissionEvent(e));
		step();
	};
	assert(m.PlayerRole(0)==Role::Soldier && player.controlled==0);
	orbit.zoom = orbit.targetZoom = 36;
	camera(2);
	tab();
	camera(1);
	for (int i=0;i<12;++i) step();
	assert(m.Strategic() && !player.redeployFrom);
	orbit.center = m.Position(1);
	orbit.Clamp();
	pointerClick(game,game.Project(m.Position(1)));
	assert(game.Selection()==UnitMask::One(1));
	pointerClick(game,{430,290},{},SDL_BUTTON_RIGHT);
	game.Submit({Action::Delete});
	assert(lan.pending.empty());
	lan.Submit({Action::Delete,-1,-1,UnitMask::One(1)});
	step();
	assert(m.roster[1].Alive());
	game.Draw();
	CheckTouchSoldier(game);
	step();
	assert(player.controlled==1);
	camera(2);
	const int rounds = player.rounds;
	lan.pending.push_back({0,1,{Action::Take,1}});
	step();
	assert(m.Strategic() && !game.vehicle && !player.redeployFrom);
	assert(m.pilots[1]->controlled==1 && m.pilots[1]->rounds==rounds);
	camera(1);
	game.ToggleControl(1);
	step();
	assert(m.Strategic());
	lan.pending.push_back({0,1,{Action::Release}});
	step();
	game.ToggleControl(0);
	step();
	assert(player.controlled==0);

	// The lower roster slot is farther away. Death parks the old capsule
	// underground, so range must be measured from its actual last position.
	const auto at = game.map.yard.Surface({0,0,90});
	player.character.respawn(at);
	m.roster[1].soldier->character.respawn(at+Vec3{12,0,0});
	m.roster[2].soldier->character.respawn(at+Vec3{3,0,0});
	camera(2);
	const auto old = flight.View(orbit);
	const int worth = player.material;
	player.Kill();
	step();
	assert(player.controlled==2 && !player.redeployFrom);
	assert(!m.map.remains.empty() && m.map.remains.back().rank==Rank::Sarge && m.map.remains.back().worth==worth);
	camera(0);
	assert(flight.View(orbit).eye==old.eye && flight.Blend()==1);
	camera(flight.duration/2);
	assert(flight.Active() && flight.Blend()==1 && flight.duration<.3f);
	const auto midpoint = flight.View(orbit).eye;
	assert(std::abs(midpoint.x-(old.eye.x+flight.destination.eye.x)*.5f)<.001f);
	game.Draw();
	camera(1);
	assert(flight.View(orbit).eye==game.Camera(1).eye);
	game.Draw();

	// A surviving soldier must never usurp another pilot or be replaced by
	// a new free unit after choosing the RTS camera voluntarily.
	lan.pending.push_back({0,1,{Action::Take,1}});
	step();
	player.Kill();
	step();
	assert(player.controlled==3 && game.vehicle==m.roster[3].tank);
	game.vehicle->Damage(game.vehicle->armor);
	step();
	assert(m.Strategic() && player.redeployFrom && !game.vehicle);
	lan.pending.push_back({0,1,{Action::Release}});
	step();
	assert(player.controlled==1 && !player.redeployFrom);
	tab();
	m.Construct(0,Structure::Tower,{-28,0,92});
	const auto tower = int(m.buildings.size()-1);
	game.Submit({Action::TakeDefense,tower});
	step();
	assert(player.defense==unsigned(tower));
	lan.pending.push_back({0,1,{Action::TakeDefense,tower}});
	step();
	assert(m.Strategic() && m.pilots[1]->defense==unsigned(tower));
	lan.pending.push_back({0,1,{Action::Release}});
	game.Submit({Action::TakeDefense,tower});
	step();
	assert(player.defense==unsigned(tower));
	m.DamageBuilding(unsigned(tower),m.buildings.back().health);
	step();
	assert(player.controlled==1 && !player.defense);
	std::puts("Soldier RTS selection, authority, takeover, nearest handoff and reinforcement wait passed");
}

static void speedControls(Game& game)
{
	const auto key = [&](SDL_Scancode code) {
		SDL_Event event{};
		event.type = SDL_EVENT_KEY_DOWN;
		event.key.scancode = code;
		game.MissionEvent(event);
	};
	assert(game.DebugAllowed() && game.GameSpeed()==1 && game.debug.speed==DebugMenu::normal);
	key(SDL_SCANCODE_MINUS);
	assert(game.GameSpeed()==.5);
	key(SDL_SCANCODE_F6);
	assert(game.debug.open);
	// Keep half a tick in reserve so floating point roundoff at a tick
	// boundary cannot change the expected count. Carry it across changes.
	game.accumulated = 1./120;
	constexpr int expected[]{12,30,60,90,120,180,300};
	static_assert(std::size(expected)==std::size(DebugMenu::rates));
	for (unsigned i=0;i<std::size(expected);++i)
	{
		const auto box = DebugMenu::SpeedBox(i);
		pointerClick(game,{box.x+box.width/2,box.y+box.height/2});
		assert(game.debug.speed==i && game.debug.open);
		const auto start = game.mission.ticks;
		for (int frame=0;frame<60;++frame) game.AdvanceSimulation(1./60);
		assert(game.mission.ticks-start==expected[i]);
		game.Draw();
	}
	key(SDL_SCANCODE_F6);
	key(SDL_SCANCODE_EQUALS);
	assert(!game.debug.open && game.GameSpeed()==5);
	game.ToggleControl(0);
	key(SDL_SCANCODE_KP_MINUS);
	assert(game.GameSpeed()==3);
	for (int i=0;i<8;++i) key(SDL_SCANCODE_MINUS);
	assert(game.GameSpeed()==.2);
	key(SDL_SCANCODE_KP_PLUS);
	assert(game.GameSpeed()==.5);
	game.ToggleControl();
	game.flight.progress = 0;
	for (auto mode : {Multiplayer::Mode::Host,Multiplayer::Mode::Join})
	{
		game.multiplayer.mode = mode;
		key(SDL_SCANCODE_F6);
		key(SDL_SCANCODE_EQUALS);
		assert(!game.debug.open && game.debug.speed==1 && game.GameSpeed()==1);
	}
	game.multiplayer.mode = Multiplayer::Mode::Offline;
	key(SDL_SCANCODE_EQUALS);
	assert(game.GameSpeed()==1);
	// Pausing partway between two ticks must keep the exact same pose.
	const double remainder = game.accumulated;
	const auto before = game.mission.ticks;
	assert(remainder>0);
	key(SDL_SCANCODE_ESCAPE);
	assert(game.mission.phase==Mission::Phase::Paused && game.Update());
	assert(game.mission.ticks==before && game.accumulated==remainder);
	key(SDL_SCANCODE_ESCAPE);
	std::puts("Seven fixed-step game speeds, shortcuts, normal mode and LAN lockout passed");
}

static void debugControls(Game& game)
{
	auto& m = game.mission;
	SDL_Event key{};
	key.type = SDL_EVENT_KEY_DOWN;
	key.key.scancode = SDL_SCANCODE_F6;
	assert(game.DebugAllowed() && !game.debug.open);
	game.MissionEvent(key);
	assert(game.debug.open);
	game.Draw();
	const auto click = [&](simplegl::Vec2 p) { pointerClick(game,p); };
	click({96,478});
	assert(m.armies[0].plastik==2500 && m.armies[0].energy==1000);
	click({230,478});
	assert(m.armies[0].energy==1500 && m.armies[0].plastik==2500);
	constexpr int count = int(std::size(fleet))+1;
	for (int i=0;i<count;++i)
	{
		if (i==1) click({164,190});
		click({96,game.debug.Box(unsigned(std::max(0,i-1))).y+12});
		const auto cursor = game.Project({-15.f+15*float(i%4),0,i<8 ? 92+16.f*float(i/4) : 78.f});
		click(cursor);
		click(cursor);
		assert(m.armies[0].strength==5+i && !m.armies[0].trained);
		if (i>0 && i<5) assert(m.roster[4+i].tank->crew[0]==&m.roster[4+i]);
	}
	assert(m.armies[0].plastik==2500);
	click({88,152});
	assert(game.debug.side==1);
	click({96,478});
	assert(m.armies[1].plastik==2500 && m.armies[0].plastik==2500);
	click({72,190});
	for (int i=0;i<int(Rank::Sarge);++i)
	{
		click({96,game.debug.Box(unsigned(i)).y+12});
		assert(!game.debug.Order(game.debug.index).vehicle && game.debug.Order(game.debug.index).rank==Rank(i));
	}
	game.DebugSpawn({10,0,79});
	assert(m.roster[Mission::teamSize+4].Alive() && m.roster[Mission::teamSize+4].soldier->rank==Rank::Scorch);
	game.Draw();
	game.MissionEvent(key);
	assert(!game.debug.open);
	for (int i=4;i<4+count;++i)
	{
		game.ToggleControl(i);
		assert(!m.Strategic());
		for (float angle : {-.3f,0.f,.6f})
		{
			game.lookPitch = angle;
			const auto view = game.Camera(1);
			const auto delta = view.eye-view.feet;
			if (game.vehicle) assert(simplegl::dot(delta,delta)>36);
			game.Draw();
		}
		if (game.vehicle && game.vehicle->kind==VehicleKind::Jeep)
		{
			auto& path = game.vehicle->patrol;
			path.previous = path.position = {0,0,90};
			const auto obstacle = game.map.physics.add_kinematic_box({5,5,90},{.4f,5,5});
			game.lookYaw = -1.5707963f;
			game.lookPitch = 0;
			const auto wall = game.Camera(1);
			assert(wall.eye.x>0 && wall.eye.x<5 && wall.direction.y<-.5f);
			game.map.physics.remove_kinematic_box(obstacle);
			game.Draw();
		}
		game.ToggleControl();
	}
	std::puts("Single-player debug menu, PLASTIK, deployment and chase cameras passed");
}

static void cameraControls(Game& game)
{
	auto& camera = game.strategy;
	// At full zoom the camera can look across the battlefield. Dragging
	// and zooming over sky must not throw the pivot to the opposite edge.
	{
		StrategyCamera low;
		low.center = {};
		low.zoom = low.targetZoom = 16;
		low.Orbit(0,-2);
		assert(low.View().eye.y>1.8f && low.View().eye.y<2.2f);
		assert(low.Ray({0,-200}).y>0);
		low.Grab({0,-200},{32,-180});
		assert(low.center.x<0 && std::hypot(low.center.x,low.center.z)<1);
		const auto pivot = low.center;
		low.Wheel(-3,{100,-200});
		for (int i=0;i<40;++i) low.Update(.016f,{});
		assert(low.zoom>25 && simplegl::dot(low.center-pivot,low.center-pivot)<.001f);

		// Orbit past the uphill side, then recover the requested low tilt.
		const simplegl::HeightField slope({-20,0,-20},2,3,40,{8,8,8,8,24,24});
		low.field = &slope;
		low.center = {0,0,20};
		low.Clamp();
		const auto eye = low.View().eye;
		assert(eye.y>slope.height(eye.x,eye.z)+1);
		low.Orbit(3.14159265f,0);
		assert(std::abs(low.direction.y+std::sin(StrategyCamera::minPitch))<.0001f);
	}
	// Cursor rejection must retain the padded corners of the exact screen
	// box, even on a diagonal gate and a tall roof at a shallow pitch.
	{
		const auto saved = camera;
		auto& buildings = game.mission.buildings;
		const auto index = buildings.size();
		auto& test = buildings.emplace_back(simplegl::Vec3{4,0,5},int(game.mission.Side()),Structure::Wall,1u);
		test.health = 1;
		camera.center = {};
		for (auto type : {Structure::Wall,Structure::Door,Structure::Depot,Structure::Tower})
		for (float zoom : {24.f,75.f,230.f})
		for (float yaw : {-2.6f,-.9f,0.f,1.4f})
		for (float pitch : {StrategyCamera::minPitch,.54f,1.47f})
		{
			test.type = type;
			camera.zoom = zoom;
			camera.Orbit(yaw-camera.yaw,pitch-camera.pitch);
			const auto box = game.BuildingBox(test);
			assert(box.width>0);
			for (float x : {box.x,box.x+box.width})
			for (float y : {box.y,box.y+box.height})
				assert(game.PickBuilding({x,y})==index);
			const ViewBounds bounds(camera.Projection(game.Width()));
			assert(bounds.Visible(test.point,1));
			assert(!bounds.Visible(camera.center+camera.right*1000,1));
		}
		buildings.pop_back();
		camera = saved;
	}
	for (float yaw : {-3.f,-.81f,0.f,1.47f,3.f})
	for (float pitch : {StrategyCamera::minPitch,.54f,1.f,1.47f})
	{
		camera.Orbit(yaw-camera.yaw,pitch-camera.pitch);
		const simplegl::Vec2 cursor{game.Width()*.58f,366};
		auto at = game.Unproject(cursor);
		const auto screen = game.Project(at);
		assert(std::hypot(screen.x-cursor.x,screen.y-cursor.y)<.001f);
		camera.Wheel(1,{cursor.x-game.Width()/2,cursor.y-320});
		for (int i=0;i<40;++i) camera.Update(.016f,{});
		const auto diff = game.Unproject(cursor)-at;
		assert(simplegl::dot(diff,diff)<.001f);
	}
	for (bool middleFirst : {false,true})
	{
		camera = {};
		auto button = [&](bool down,bool middle) {
			SDL_Event e{};
			e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
			e.button.button = middle ? SDL_BUTTON_MIDDLE : SDL_BUTTON_RIGHT;
			game.MissionEvent(e);
		};
		button(true,middleFirst);
		button(true,!middleFirst);
		SDL_Event move{};
		move.type = SDL_EVENT_MOUSE_MOTION;
		move.motion.xrel=46;
		move.motion.yrel=-30;
		game.MissionEvent(move);
		assert(camera.yaw>0 && camera.center.z<16);
		button(false,middleFirst);
		button(false,!middleFirst);
		assert(!camera.rightDown && !camera.rightDragged && camera.drag==StrategyCamera::Drag::None);
	}
	// A low orbit must never climb into a bird's-eye view on possession.
	// An off-center unit tests lateral travel as well as the height.
	for (float pitch : {StrategyCamera::minPitch,1.4f})
	{
		StrategyCamera orbit;
		orbit.zoom = 16;
		orbit.Orbit(.5f,pitch-orbit.pitch);
		const auto start = orbit.View();
		const PlayerView unit{{5,0,12},{5,1.7f,12},{1,0,0}};
		CameraFlight transition;
		const auto path = unit.eye-start.eye;
		transition.Update(0,orbit,0,unit);
		CameraFlight far;
		auto distant = unit;
		distant.eye.x += 200;
		far.Update(0,orbit,0,distant);
		assert(transition.duration<far.duration && far.duration<=1.15f);
		float previous = 0;
		for (int i=0;i<=50;++i)
		{
			transition.Update(i ? transition.duration/50 : 0,orbit,0,unit);
			const auto view = transition.View(orbit);
			const auto offset = view.eye-start.eye;
			const float t = simplegl::dot(offset,path)/simplegl::dot(path,path);
			const auto error = offset-path*t;
			assert(t>=previous-.00001f && t<=1.00001f && simplegl::dot(error,error)<.00001f);
			assert(std::abs(view.direction.y)<=std::abs(start.direction.y)+.00001f);
			if (i==25) assert(std::abs(t-.5f)<.0001f);
			previous = t;
		}
		assert(previous>.9999f);
	}
	game.ToggleControl(0);
	auto& flight = game.flight;
	const auto end = game.Camera(1);
	flight.Update(0,camera,0,end);
	auto near = [](auto a, auto b){return simplegl::dot(a-b,a-b)<.0001f;};
	assert(near(flight.View(camera).eye,camera.View().eye));
	for (int i=0;i<60;++i)
	{
		flight.Update(.02f,camera,0,end);
		assert(flight.View(camera).eye.y>=end.eye.y-.001f);
		if (!(i%10)) game.Draw();
	}
	assert(near(flight.View(camera).eye,end.eye) && near(flight.View(camera).direction,end.direction));
	game.ToggleControl();
	flight.Update(.45f,camera,-1,{});
	assert(flight.Active());
	game.Draw();
	flight.Update(.46f,camera,-1,{});
	assert(!flight.Active() && near(flight.View(camera).eye,camera.View().eye));
	std::puts("Perspective picking, anchored zoom, combined steering and camera flights passed");
}

static void barracksControls(Game& game)
{
	auto& m = game.mission;
	auto& green = m.armies[0];
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	const auto click = [&](simplegl::Vec2 at, Uint8 button=SDL_BUTTON_LEFT) {
		SDL_Event event{};
		event.button.x = at.x*float(w)/game.Width();
		event.button.y = at.y*float(h)/640;
		event.button.button = button;
		event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
		game.MissionEvent(event);
		event.type = SDL_EVENT_MOUSE_BUTTON_UP;
		game.MissionEvent(event);
	};
	SDL_Event r{};
	r.type = SDL_EVENT_KEY_DOWN;
	r.key.scancode = SDL_SCANCODE_R;
	game.MissionEvent(r);
	auto& barracks = green.Site(Facility::Barracks);
	const auto home = game.map.Headquarters(Team::Green);
	const simplegl::Vec3 foundation{-10,0,118};
	assert(!barracks.built && green.plastik==2000 && !m.Build(0,foundation,Structure::Barracks));
	click(game.Project(game.map.Headquarters(Team::Tan)));
	assert(game.factories.empty());
	click(game.Project(home));
	assert(game.factories.front()==&green.Site(Facility::HQ) && game.ActionCount()==3);
	game.MissionEvent(r);
	assert(green.plastik==2000);
	const auto card = [&](int index) {
		const auto area = ProductionMenu(game.factories).Box(index,game.Width());
		return simplegl::Vec2{area.x+area.width/2,area.y+area.height/2};
	};
	click(card(0));
	auto& hq = green.Site(Facility::HQ);
	assert(green.plastik==1800 && hq.production==20);
	FastProduce(m,0,2);
	click(card(1));
	click(card(0));
	assert(hq.queue.size()==3 && green.plastik==1450);
	click(card(0),SDL_BUTTON_RIGHT);
	assert(hq.queue.size()==2 && hq.production==18 && green.plastik==1650);
	click(card(0),SDL_BUTTON_RIGHT);
	assert(hq.queue.size()==1 && hq.production==20 && green.plastik==1850);
	click(card(1),SDL_BUTTON_RIGHT);
	click(card(1),SDL_BUTTON_RIGHT);
	assert(hq.queue.empty() && !hq.production && green.plastik==2000 && game.factories.front()==&green.Site(Facility::HQ));
	click(card(0));
	for (int t=0;t<1320;++t) game.MissionStep(1.f/60);
	game.SelectGroup(7);
	auto& dozer = m.roster[4];
	assert(dozer.selected && dozer.tank && dozer.tank->Builder());
	assert(!dozer.tank->crew[0] && dozer.soldier->parked);
	assert(!dozer.tank->AimCannon(0,0,true,false));
	// Exercise the actual builder steering on clear ground and through the yard.
	auto path = dozer.tank->patrol;
	path.position = {-25,0,90};
	int diagonal = 0;
	for (simplegl::Vec3 goal : {simplegl::Vec3{5,0,110}, {26,0,90}})
	{
		for (int tick=0;tick<720 && path.position!=goal;++tick)
		{
			if (!tick || path.position==path.target)
			{
				path.target = m.tracks.Waypoint(path.position,goal);
				assert(m.tracks.ClearSegment(path.position,path.target));
			}
			path.Update(1.f/60);
			if (path.previous.x!=path.position.x && path.previous.z!=path.position.z) ++diagonal;
			if (goal.x==5) assert(tick<240);
		}
		assert(path.position==goal && diagonal>185);
	}
	for (const auto type : {Structure::Depot,Structure::Clinic,Structure::Garage,Structure::Airfield,Structure::Barracks})
	{
		game.ChooseBuild(type);
		game.mouse = game.Project(foundation);
		game.Draw();
	}
	game.MissionEvent(r);
	assert(game.rotation==1);
	click(game.Project(home)); // Occupied footprint keeps the ghost.
	assert(!dozer.work && game.placement==Structure::Barracks);
	r.key.mod = SDL_KMOD_SHIFT;
	game.MissionEvent(r);
	r.key.mod = 0;
	assert(!game.rotation);
	game.strategy.center = {0,0,119};
	game.strategy.zoom = 65;
	game.strategy.Orbit(.68f,-.34f);
	click(game.Project(foundation));
	assert(dozer.work && m.projects.at(dozer.work).point==Snap(foundation,Structure::Barracks));
	game.strategy.Orbit(-.68f,.34f);
	assert(dozer.work && !barracks.built);
	const auto start = dozer.Position();
	for (int i=0;i<2700 && !barracks.built;++i) game.MissionStep(1.f/60);
	assert(barracks.built && !dozer.work && start!=dozer.Position());
	click(game.Project(foundation));
	assert(game.factories.front()==&barracks && !dozer.selected);
	const simplegl::Vec3 rally{2,0,102};
	click(game.Project(rally),SDL_BUTTON_RIGHT);
	game.Train({VehicleKind::Plane});
	assert(!barracks.production);
	click(card(3));
	assert(!barracks.Upgrading());
	assert(m.Train(0,hq,Recruitment::HQ(2)));
	FastProduce(m,0,40);
	const int budget = green.plastik;
	click(card(3));
	assert(barracks.Upgrading() && green.plastik==budget-400);
	click(card(3),SDL_BUTTON_RIGHT);
	assert(!barracks.Upgrading() && green.plastik==budget);
	assert((!Command{Action::Cancel,Recruitment::radioCode-1,0}.Valid()));
	assert((!Command{Action::Cancel,int(std::size(fleet)),0}.Valid()));
	game.MissionEvent(r);
	assert(barracks.production==10);
	game.SelectGroup(1);
	FastProduce(m,0,13);
	assert(m.roster[5].order.goal==m.tracks.Position(m.tracks.Index(rally)));
	for (int i=0;i<6;++i) m.Recruit(0);
	assert(barracks.queue.size()==6);

	game.SelectGroup(7);
	green.plastik=500;
	// Keep the site on the field after placing it brings back the squad buttons.
	game.strategy.center = {17,0,119};
	game.ChooseBuild(Structure::Garage);
	game.MissionEvent(r);
	click(game.Project({30,0,130}));
	assert(dozer.work && m.projects.at(dozer.work).turns==1);
	const auto garage = dozer.work;
	game.OrderAt({10,0,100});
	assert(!dozer.work && green.plastik==500-Cost(Structure::Garage) && m.projects.contains(garage));
	assert(!m.Build(0,{30,0,130},Structure::Garage));
	click(game.Project({30,0,130}),SDL_BUTTON_RIGHT);
	assert(dozer.work==garage && green.plastik==500-Cost(Structure::Garage));
	SDL_Event del{};
	del.type=SDL_EVENT_KEY_DOWN;
	del.key.scancode=SDL_SCANCODE_DELETE;
	game.MissionEvent(del);
	game.MissionStep(1.f/60);
	assert(!dozer.Alive() && !dozer.work && !green.sites[1].built && green.plastik==500-Cost(Structure::Garage));
	click(game.Project({30,0,130}));
	assert(game.selectedProject==garage);
	game.MissionEvent(del);
	assert(!m.projects.contains(garage) && green.plastik==500);
	game.Submit({Action::CancelSite,garage});
	assert(green.plastik==500);
	std::puts("HQ, bulldozer travel, construction, production, cancellation and builder loss passed");
}

static void factories(Mission& m)
{
	// Set up an established base for tests unrelated to construction.
	assert(!m.Purchase(0,VehicleKind::Tank,{-90,0,78}));
	m.Construct(0,Structure::Garage,{30,0,134});
	m.Construct(0,Structure::Airfield,{-28,0,132});
	m.armies[0].Site(Facility::Garage).level = 2;
	m.Construct(0,Structure::Barracks,{-10,0,118});
	m.RefreshRoutes();
	m.armies[0].Site(Facility::HQ).level = 3;
	m.armies[0].plastik=200;
}

// Render perpendicular to the seat so the windshield and gun cannot hide it.
static auto jeepPixels(Game& game, const Tank& jeep)
{
	using namespace simplegl;
	const auto size = game.renderer.framebuffer_size();
	const auto target = jeep.patrol.position+Vec3{0,1.9f,0};
	const auto eye = target+Vec3{0,0,6};
	const auto view = perspective(.6f,float(size.width)/float(size.height),.1f,15)*look_at(eye,target);
	std::vector<Color> pixels(std::size_t(size.width)*size.height);
	game.renderer.begin({0,0,0});
	jeep.Draw({game.scene,view,eye,{},1,{},0});
	game.renderer.read_pixels(pixels);
	game.renderer.end();
	return pixels;
}

static void vehicleShop(Game& game)
{
	auto& m = game.mission;
	auto& force = m.armies[0];
	factories(m);
	const simplegl::Vec3 rally{4,0,88};
	assert(m.Purchase(0,VehicleKind::Plane,rally,true));
	assert(!m.Purchase(0,VehicleKind::Jeep,game.map.Headquarters(Team::Green)));
	assert(!m.Purchase(0,VehicleKind::Jeep,{201,0,0}));
	assert(force.plastik==200 && !force.sites[0].production && game.map.tanks.size()==4);
	force.plastik=1000;
	for (unsigned type=0; type<4; ++type)
	{
		const int before = force.plastik;
		assert(m.Purchase(0,VehicleKind(type),rally));
		assert(force.plastik==before-fleet[type].price);
		FastProduce(m,0,15);
		assert(game.map.tanks.size()==4+type);
		FastProduce(m,0,float(fleet[type].seconds)-15);
		// A parked vehicle at the preferred pad must leave the next order
		// free to deploy through another lane without moving the first.
		assert(game.map.tanks.size()==5+type);
		assert(force.plastik==before-fleet[type].price);
		auto& member = m.roster[4+type];
		assert(member.Alive() && member.tank && member.tank->crew[0]==&member);
		assert(member.tank->kind==VehicleKind(type));
		const auto& pad = force.Site(Factory(VehicleKind(type)));
		// Tank then jeep share the garage. Helicopter then plane share the airfield.
		const unsigned firstSlot = pad.type==Facility::Airfield ? 6u : 4u;
		if (4+type==firstSlot) assert(member.Position()==pad.yard);
		else
		{
			const auto& first = m.roster[firstSlot];
			const auto d = member.Position()-first.Position();
			assert(first.Position()==pad.yard);
			assert(std::hypot(d.x,d.z)>=first.tank->spec.clearance+member.tank->spec.clearance);
		}
		auto& vehicle = *member.tank;
		assert(member.soldier->parked);
		const auto shot = vehicle.AimCannon(vehicle.patrol.heading,-.32f,true,false);
		assert(shot);
		std::vector<simplegl::Color> occupied;
		if (vehicle.kind==VehicleKind::Jeep)
		{
			assert(!shot->shell && shot->weapon==Weapon::Auto);
			assert(shot->origin.y>2.5f && shot->direction.y<-.3f);
			assert(!game.map.physics.cast_ray(shot->origin,shot->direction*3));
			occupied = jeepPixels(game,vehicle);
		}
		game.ToggleControl(int(4+type));
		assert(game.vehicle==member.tank);
		m.Board(m.Local());
		assert(!vehicle.crew[0] && !m.Local().mounted);
		const auto parked = vehicle.patrol.position;
		vehicle.Update(2);
		assert(!vehicle.AimCannon(0,0,true,false));
		m.Local().buttons = Player::ForwardKey;
		game.DriveTank(m.Local(),vehicle,.1f);
		m.Local().buttons = 0;
		assert(vehicle.patrol.position==parked);
		if (!occupied.empty()) assert(jeepPixels(game,vehicle)!=occupied);
		m.Board(m.Local());
		assert(vehicle.crew[0]==&member && m.Local().mounted);
		if (!occupied.empty()) assert(jeepPixels(game,vehicle)==occupied);
		game.Draw();
		game.ToggleControl();
	}
	assert(force.purchases==4 && m.Purchase(0,VehicleKind::Jeep,rally,true));
	auto& first = *game.map.tanks[4].actor;
	auto& second = *game.map.tanks[5].actor;
	first.Damage(50);
	second.Damage(50);
	m.Tick(1.f/60);
	m.Tick(50);
	assert(!first.armor && !second.armor && force.purchases==2);
	m.Recruit(0);
	FastProduce(m,0,13);
	assert(force.strength==7 && m.roster[4].Alive() && !m.roster[4].tank);
	for (unsigned side=1;side<4;++side)
	{
		m.armies[side].plastik = 500;
		const auto kind = VehicleKind(side);
		m.Construct(side,SiteType(Structure::Garage)==Factory(kind) ? Structure::Garage : Structure::Airfield,
			game.map.Home(side)+Front(game.map.Facing(side,1))*30);
		if (kind==VehicleKind::Huey)
		{
			m.Construct(side,Structure::Garage,game.map.Home(side)-Front(game.map.Facing(side,1))*30);
			m.armies[side].Site(Facility::Garage).level = 2;
		}
		m.RefreshRoutes();
		assert(m.Purchase(int(side),kind,m.armies[side].Site(Factory(kind)).rally));
		FastProduce(m,side,float(fleet[side].seconds));
		assert(m.armies[side].purchases==1 && m.roster[side*Mission::teamSize+4].tank);
	}
	game.Draw();
	std::puts("vehicle queues, prices, blocked exit, crews, seats, AI orders and recruitment passed");
}

static void planeMissiles(Game& game)
{
	using simplegl::Vec3;
	auto& m = game.mission;
	auto& map = game.map;
	const Vec3 start{-24,18,90};
	auto& pilot = *m.Deploy(0,{VehicleKind::Plane},start,start);
	auto& plane = *pilot.tank;
	const auto& hub = plane.parts.turret_center;
	assert(hub.x==0 && std::abs(hub.y-1.52f)<.001f);
	// Turning the aircraft and spinning the prop must leave the spinner
	// on the fuselage axis. Shots can pass between the wings and the tail.
	for (float angle : {0.f,1.37f,3.14f,4.9f})
	{
		plane.patrol.heading = plane.patrol.previous_heading = angle;
		plane.phase = angle;
		const auto pose = plane.PartTransforms(1);
		const auto axis = simplegl::translation({0,hub.y,-hub.z});
		const auto fixed = pose[0]*axis, spinning = pose[1]*axis;
		for (unsigned i=12;i<15;++i) assert(std::abs(fixed.values[i]-spinning.values[i])<.0001f);
		map.UpdateCollisions();
		map.physics.step();
		const auto hit = [&](float x, float z) {
			const Vec3 top{x*std::cos(angle)+z*std::sin(angle),4,z*std::cos(angle)-x*std::sin(angle)};
			std::optional<std::size_t> body;
			(void)map.physics.cast_ray(start+top,{0,-6,0},&body);
			return body;
		};
		assert(hit(-4,1.5f)==plane.colliders[0] && hit(4,1.5f)==plane.colliders[0]);
		assert(hit(1.3f,-4)==plane.colliders[0] && !hit(3,-2));
		assert(hit(-1.3f,hub.z)==plane.colliders[1] && hit(1.3f,hub.z)==plane.colliders[1]);
	}
	assert(!(Command{Action::Equip,int(Weapon::Missile)}.Valid()));
	auto& exposed = *map.units[Mission::teamSize+1];
	auto& covered = *map.units[Mission::teamSize+2];
	auto& ally = *map.units[1];
	exposed.character.respawn({14,0,92.5f});
	covered.character.respawn({14,0,87.5f});
	ally.character.respawn({14,0,91});
	const auto cover = map.physics.add_kinematic_box({14,1,88.7f},{1,1,.2f});
	const auto shot = plane.AimCannon(1.5707963f,-std::atan2(start.y+hub.y,38.f),true,false);
	assert(shot && shot->weapon==Weapon::Missile && shot->source.count==2);
	assert(plane.shells==plane.spec.capacity-1 && !plane.AimCannon(0,0,true,false));
	const auto predicted = shot->AimPoint(m);
	auto& fx = game.shot_effects;
	game.AddShot(*shot);
	for (int i=0;i<60 && fx.impacts.empty();++i)
	{
		fx.Update(m,1.f/60);
		if (i==10) { assert(exposed.health==exposed.MaxHealth()); game.Draw(); }
	}
	assert(fx.impacts.size()==1 && fx.impacts[0].blast==planeMissile.radius && fx.nextBurst==1);
	const auto error = predicted-fx.impacts[0].position;
	assert(dot(error,error)<.0001f && exposed.health<exposed.MaxHealth());
	assert(covered.health==covered.MaxHealth() && ally.health==ally.MaxHealth());
	map.physics.remove_kinematic_box(cover);

	// A crossing truck travels several metres while the missile is airborne.
	// Check lead using the same one-tick motion sample used by the AI.
	const Vec3 target{22,0,90}, speed{0,0,14};
	auto& truck = *m.roster[Mission::teamSize+3].tank;
	truck.patrol.position = target;
	truck.patrol.previous = target-speed*(1.f/60);
	map.UpdateCollisions();
	plane.cooldown = 0;
	pilot.order.focus = Mission::teamSize+3;
	// The last propeller test left the plane pointing away from the
	// truck. Acquire it, turn onto the attack line, then fire with lead.
	m.Act(int(&pilot-m.roster.data()));
	assert(map.shots.empty() && plane.fighter.intercept);
	plane.patrol.heading = plane.patrol.previous_heading = 1.5707963f;
	map.UpdateCollisions();
	m.Act(int(&pilot-m.roster.data()));
	assert(map.shots.size()==1 && map.shots[0].weapon==Weapon::Missile);
	const auto& lead = map.shots.front();
	assert(lead.CrossesYard() && !shot->CrossesYard());
	const float flight = (target.x-lead.origin.x)/(lead.direction.x*planeMissile.speed);
	const auto aim = lead.origin+lead.direction*(flight*planeMissile.speed)-target-speed*flight;
	assert(std::abs(aim.z)<.1f && flight*speed.z>planeMissile.radius);
	ShotEffects run;
	run.Add(lead);
	const int armor = truck.armor;
	for (int i=0;i<60 && run.impacts.empty();++i)
	{
		truck.patrol.position = truck.patrol.position+speed*(1.f/60);
		map.UpdateCollisions();
		map.physics.step();
		run.Update(m,1.f/60);
	}
	assert(run.impacts.size()==1 && truck.armor<armor);
	std::puts("Fighter missile travel, sight, near miss, cover and moving target passed");
}

// Fire at a nearby soldier who ducks out of the way. Keep the test lane
// above the terrain so that a missed round can cross either entire yard.
static void crossfire(Game& game)
{
	using simplegl::Vec3;
	auto& m = game.mission;
	auto& grunt = *m.roster[1].soldier;
	auto& bait = m.roster[Mission::teamSize+1].Actor();
	auto& distant = m.roster[2*Mission::teamSize+1].Actor();
	grunt.character.respawn({-170,45,20});
	bait.character.respawn({-140,45,20});
	m.UpdateVision();
	game.Formation(0,{Action::Move,Mission::teamSize+1,-1,2});
	m.Act(1);
	assert(m.map.shots.size()==1);
	const Shot round = m.map.shots.front();
	assert(round.weapon==Weapon::Rifle && round.direction.x>.99f && std::abs(round.targetDistance-30)<.1f);
	bait.character.respawn({-140,45,40});
	distant.character.respawn(round.origin+round.direction*345.f-Vec3{0,1,0});
	const auto hp = distant.health;
	ShotEffects flight;
	flight.Add({round.origin,round.direction,round.team});
	flight.Add(round);
	for (int i=0;i<258;++i)
	{
		flight.Update(m,1.f/60);
		if (i==62) assert(flight.projectiles.size()==1 && flight.projectiles.front().CrossesYard());
	}
	assert(distant.health==hp);
	flight.Update(m,1.f/60);
	assert(distant.health==hp-1 && flight.impacts.size()==1 && flight.impacts[0].hurt);
	assert(flight.projectiles.empty());
	// Blue is now AI. Two strays on the same line must both hurt, without
	// telling Blue where Green's firefight happened on the far side.
	m.SetParticipants(11);
	flight.Add(round);
	flight.Add(round);
	for (int i=0;i<260 && !flight.projectiles.empty();++i) flight.Update(m,1.f/60);
	assert(distant.health==hp-3 && flight.impacts.size()==2);
	assert(m.commanders[2].contact.enemy<0 && !m.commanders[2].watch.Holding(m.ticks));
	m.SetParticipants(15);

	// More than 512 live rounds must all stop at the same intervening box.
	const auto cover = m.map.physics.add_kinematic_box(round.origin+round.direction*100.f,{1,1,1});
	for (int i=0;i<768;++i) flight.Add(round);
	assert(flight.projectiles.size()==768);
	for (int i=0;i<80 && !flight.projectiles.empty();++i) flight.Update(m,1.f/60);
	assert(flight.projectiles.empty() && flight.impacts.size()==768);
	assert(distant.health==hp-3);
	m.map.physics.remove_kinematic_box(cover);

	// Keep the player's airburst. An autonomous rocket leaving the map
	// must not explode near a player standing just inside the boundary.
	for (auto weapon : {Weapon::Bazooka,Weapon::Missile})
	{
		Shot rocket{{-180,60,0},{1,0,0},Team::Green,false,weapon};
		flight.Add(rocket);
		rocket.control = Shot::Control::Autonomous;
		flight.Add(rocket);
		int hits = 0;
		for (int i=0;i<520 && !flight.projectiles.empty();++i)
		{
			flight.Update(m,1.f/60);
			for (const auto& hit : flight.impacts)
			{
				assert(hit.blast>0 && std::abs(hit.position.x+180-Spec(weapon).range)<.002f);
				++hits;
			}
		}
		assert(hits==1 && flight.projectiles.empty());
	}
	Shot stray = round;
	stray.origin = {198,50,-198};
	stray.direction = {-.6f,0,.8f};
	assert(std::abs(stray.Range()-497.5f)<.001f);
	stray.direction = {0,1,0};
	assert(stray.Range()==150);
	stray.weapon = Weapon::Flame;
	assert(stray.Range()==Spec(Weapon::Flame).range);
	// Two rounds in one tick. The second must pass the first casualty
	// and find the possessed soldier immediately behind him.
	m.Take(m.Local(),1);
	assert(m.Local().controlled==1);
	bait.character.respawn({0,50,0});
	bait.health = 1;
	m.Local().character.respawn({.7f,50,0});
	const int before = m.Local().health;
	for (int i=0;i<2;++i) flight.Add({{-.25f,51,0},{1,0,0},Team::Gray});
	flight.Update(m,1.f/60);
	assert(!bait.health && m.Local().health==before-1 && flight.impacts.size()==2);
	std::puts("Grunt hit at 345 m, 768 rounds stopped by cover, direct fire and map edges passed");
}

static void arsenalChecks(Game& game)
{
	auto& map = game.map;
	auto& m = game.mission;
	auto* victim = map.units[Mission::teamSize+1];
	const auto impact = [&](Weapon id, simplegl::Vec3 origin, simplegl::Vec3 axis) {
		ShotEffects shots;
		shots.Add({origin,axis,Team::Green,false,id});
		for (int tick=0; tick<360; ++tick)
		{
			shots.Update(m,1.f/60);
			if (!shots.impacts.empty())
			{
				if (id==Weapon::Flame)
					assert(shots.impacts[0].flame && !shots.impacts[0].blast && !shots.nextBurst);
				return shots.impacts[0].position;
			}
		}
		assert(false);
		return simplegl::Vec3{};
	};
	const auto grenade = impact(Weapon::Frag,{-36,1,114},{.8f,.6f,0});
	const auto mortar = impact(Weapon::Mortar,{-36,1,114},{.6f,.8f,0});
	assert(grenade.x+36>24 && grenade.x+36<32 && mortar.x+36>75 && mortar.x+36<90);
	// An exposed soldier between the old and new radii takes one wound.
	// Equal distance behind cover, beyond the plume, and allies stay safe.
	auto* shielded = map.units[Mission::teamSize+2];
	auto* distant = map.units[2*Mission::teamSize+1];
	auto* friendly = map.units[1];
	victim->character.respawn({14,0,92.8f});
	shielded->character.respawn({14,0,87.2f});
	distant->character.respawn({14,0,93.6f});
	friendly->character.respawn({14,0,91.5f});
	const auto cover = map.physics.add_kinematic_box({14,1,88.5f},{2,1,.25f});
	const auto fire = impact(Weapon::Flame,{0,1,90},{1,0,0});
	assert(std::abs(fire.x-14)<.1f);
	assert(victim->health==victim->MaxHealth()-1 && shielded->health==shielded->MaxHealth());
	assert(distant->health==distant->MaxHealth() && friendly->health==friendly->MaxHealth());
	map.physics.remove_kinematic_box(cover);
	victim->character.respawn({7,0,90});
	friendly->character.respawn({7,0,91});
	impact(Weapon::Bazooka,{0,1,90},{1,0,0});
	assert(victim->health==0 && friendly->health==ArmyMen::full_health);
	game.MissionStep(1.f/60);
	assert(m.armies[0].kills==1 && m.armies[0].plastik==2000);

	factories(m);
	m.armies[0].plastik=999;
	for (int i : {4,5,6})
	{
		assert(m.Purchase(0,VehicleKind(i-3),{4,0,86}));
		FastProduce(m,0,float(fleet[unsigned(i-3)].seconds));
		game.ToggleControl(i);
		assert(game.vehicle && game.vehicle==map.tanks[unsigned(i)].actor);
		const auto start = game.vehicle->patrol.position;
		m.Local().buttons = Player::ForwardKey;
		for (int tick=0; tick<130; ++tick) game.DriveTank(m.Local(),*game.vehicle,1.f/60);
		const auto now = game.vehicle->patrol.position;
		assert(now.z<start.z-10);
		if (i!=4)
		{
			assert(now.y>=game.vehicle->spec.altitude);
			m.Board(m.Local());
			assert(game.mission.Local().mounted);
		}
		game.Draw();
		game.ToggleControl();
	}
	auto* heli = map.tanks[5].actor;
	auto* plane = map.tanks[6].actor;
	for (auto* air : {heli,plane})
	{
		for (int i=0; i<1400; ++i) air->Approach({},1.f/60);
		const auto start = air->patrol.position;
		for (int i=0; i<60; ++i) air->Approach({},1.f/60);
		const auto delta = air->patrol.position-start;
		assert(air==heli ? delta==simplegl::Vec3{} : simplegl::dot(delta,delta)>100);
	}
	std::puts("blast damage, arcs, flame range, crew control, flight, hover and orbit passed");
}

// One lethal rocket per target, then a second volley at the resting parts.
static void blastDebris(Game& game)
{
	using simplegl::Vec3;
	auto& map = game.map;
	auto& m = game.mission;
	map.debrisRandom.seed(177);
	const Vec3 feet{0,0,90}, pad{23,0,90}, site{-23,0,90};
	auto* victim = map.units[1];
	victim->character.respawn(feet);
	victim->health = 1;
	auto* driver = m.Deploy(0,{VehicleKind::Tank},pad,pad);
	assert(driver && driver->tank);
	driver->tank->armor = 1;
	m.Construct(0,Structure::Barracks,site);
	m.buildings.back().health = 1;
	const auto rocket = [&](Vec3 point) {
		game.shot_effects.Add({map.yard.Surface(point)+Vec3{0,.5f,0},{0,-1,0},Team::Tan,false,Weapon::Bazooka});
	};
	rocket(feet-Vec3{2,0,0});
	rocket(pad-Vec3{4,0,0});
	rocket(site-Vec3{7,0,0});
	game.MissionStep(1.f/60);
	assert(!victim->health && !driver->tank && !m.buildings.back().health);
	assert(map.remains.size()==3 && map.explosions.empty());
	const auto advance = [&](int age) {
		while (map.remains.front().age<age) map.Step(m.pilots);
	};
	advance(18);
	for (const auto& wreck : map.remains)
	{
		const auto pos = wreck.bodies->center(0);
		if (!wreck.building && !wreck.vehicle) assert(pos.x>2 && pos.y>2);
		if (wreck.vehicle) assert(pos.x>pad.x && pos.y>1);
		if (wreck.building) assert(wreck.bodies->center(5).y>5);
	}
	game.Draw();
	advance(6*Remains::rate);
	std::array<Vec3,3> rest;
	for (unsigned i=0;i<rest.size();++i)
	{
		const auto& wreck = map.remains[i];
		rest[i] = wreck.bodies->center(wreck.vehicle || wreck.building ? 1 : 0);
		rocket(rest[i]-Vec3{1.5f,0,0});
	}
	game.MissionStep(1.f/60);
	advance(6*Remains::rate+15);
	for (unsigned i=0;i<rest.size();++i)
	{
		const auto& wreck = map.remains[i];
		const auto delta = wreck.bodies->center(wreck.vehicle || wreck.building ? 1 : 0)-rest[i];
		std::printf("%s second launch: +%.2f across, +%.2f up\n",wreck.vehicle ? "turret" : wreck.building ? "press" : "soldier",delta.x,delta.y);
		assert(delta.x>.4f && delta.y>.4f);
	}
	game.Draw();
	advance(599);
	assert(map.remains.size()==3);
	map.Step(m.pilots);
	assert(map.remains.empty());
}

static void destruction(Game& game)
{
	auto& map = game.map;
	factories(game.mission);
	assert(game.mission.Purchase(0,VehicleKind::Tank,{3,0,90}));
	FastProduce(game.mission,0,float(fleet[0].seconds));
	map.debrisRandom.seed(177);
	auto* tank = map.tanks.back().actor;
	auto* victim = map.units[1];
	victim->character.respawn({0,0,90});
	victim->health = 1;
	game.shot_effects.Add({{-1,1,90},{1,0,0},Team::Tan});
	const auto start = tank->patrol.start;
	const int scrap = tank->spec.price;
	const auto count = map.Entities().size();
	auto shell = tank->Shell();
	shell.origin.y += 10;
	shell.direction = {1,0,0};
	game.shot_effects.Add(shell);
	tank->Damage(20);
	game.MissionStep(1.f/60);
	assert(!victim->health && map.remains.size()==2 && map.tanks.size()==4);
	assert(map.Entities().size()+1==count && !game.mission.roster[4].tank);
	assert(!map.physics.cast_ray(start+simplegl::Vec3{0,6,0},{0,-5,0}));
	// Its shell must keep flying after the firing unit is freed.
	assert(game.shot_effects.projectiles.size()==1);
	const auto& round = game.shot_effects.projectiles.front();
	const float before = round.remaining;
	game.shot_effects.Update(game.mission,1.f/60);
	assert(game.shot_effects.projectiles.size()==1 && round.remaining>0 && round.remaining<before);
	assert(map.remains.front().vehicle);
	game.strategy.center = {15,0,105};
	game.strategy.zoom = game.strategy.targetZoom = 27;
	game.Draw();
	// Follow the same lifetime clock as MissionStep, with no further combat.
	auto& wreck = map.remains[0];
	auto& body = map.remains[1];
	for (int i=2; i<=Remains::freeze; ++i)
	{
		map.Step(game.mission.pilots);
		if (i==20 || i==57 || i==180 || i==600) game.Draw();
		if (i==57)
		{
			assert(wreck.bodies->transform(1).values[13]>8);
			assert(wreck.bodies->transform(2).values[13]>9);
		}
		if (i==Remains::freeze-1)
		{
			assert(body.bodies && wreck.bodies);
			const auto height = body.bodies->transform(0).values[13];
			assert(height>0 && height<0.7f);
		}
	}
	assert(map.remains.empty() && !map.deposits.empty());
	int value = 0;
	for (const auto& pile : map.deposits) value += pile.worth;
	assert(value==Spec(Rank::Grunt).price+scrap);
	game.Draw();
	std::puts("death, launch, terrain collisions and salvage passed");
}

// High army IDs, the very last recruit and a large number of
// active Jolt bodies must all survive a snapshot of a full battlefield.
static void CheckFullSave(Game& game, Plastik& ledger)
{
	auto& session = game.session;
	Checkpoint file;
	assert(file.Capture(game) && file.Verified());
	std::printf("%zu roster slots, %zu wrecks, %u compressed bytes\n",
		game.mission.roster.size(),game.map.remains.size(),file.info.size);
	session.save.pending = std::move(file);
	auto restored = std::make_unique<Game>(session);
	assert(restored->Start(session.multiplayer.seed) && restored->Restore());
	assert(Multiplayer::Checksum(*restored)==Multiplayer::Checksum(game));
	ledger.Check(restored->mission);
	restored->mission.phase = Mission::Phase::Live;
	restored->MissionStep(1.f/60);
	restored->Draw();
}

static void fullArmies(Game& game)
{
	auto& m = game.mission;
	const auto sides = unsigned(m.armies.size());
	const bool hill = game.session.level==Battlefield::Hill;
	for (unsigned side=0;side<sides;++side)
	{
		const auto home = m.map.Home(side);
		for (int i=4;i<Mission::teamSize;++i)
		{
			// Preserve the original Hill stress layout for timing comparisons.
			const float x = side<2 ? -1.f : 1.f;
			const float z = side==0 || side==3 ? 1.f : -1.f;
			const auto at = hill ? simplegl::Vec3{x*(98.f+float(i%8)*3),0,z*(20.f+float(i/8)*4)} :
				m.map.yard.Surface({home.x+float(i%10)*2-10,0,home.z+float(i/10)*2-12});
			assert(m.Deploy(side,{},at,at));
		}
		assert(m.armies[side].strength==Mission::teamSize && !m.armies[side].HasSlot());
	}
	Plastik ledger(m);
	if (!hill)
	{
		const int last = int(m.roster.size())-1;
		game.Submit({Action::Take,last});
		assert(m.Local().controlled==last);
		CheckFullSave(game,ledger);
		m.Release(m.Local());
	}
	game.Draw();
	const auto start = SDL_GetTicksNS();
	for (int i=0;i<60;++i) game.MissionStep(1.f/60);
	const auto elapsed = SDL_GetTicksNS()-start;
	for (unsigned side=0;side<sides;++side) m.KillSelected(side,~UnitMask{});
	for (int i=0;i<5;++i) game.MissionStep(1.f/60);
	// The outer squads can also destroy a nearby depot during the first second.
	assert(std::ranges::count_if(game.map.remains,[](const auto& r) { return !r.building; })==sides*Mission::teamSize);
	ledger.Check(m);
	if (!hill) CheckFullSave(game,ledger);
	game.Draw();
	std::printf("%u full teams and simultaneous losses passed, %.2f ms per live tick\n",sides,double(elapsed)/6e7);
}

// Reproduce a command from two sides of the yard, with a hedge in each path.
static void formation(Game& game)
{
	auto& m = game.mission;
	auto& grid = game.map.navigation;
	// The ranks sort by approach direction. Cover both the direct
	// path to the near slots and the shared approach point.
	for (float z : {94.f,98.f,102.f,106.f}) m.Construct(0,Structure::Wall,{-34,0,z},1);
	m.RefreshRoutes();
	for (int i=0;i<42;++i)
	{
		if (i==3) continue;
		const auto p = game.map.yard.Surface({(i<23 ? -1.f : 1.f)*(42+float(i%6)*3),0,108+float(i%5)*3});
		if (i>=4) m.Deploy(0,{},p,p);
		else m.roster[unsigned(i)].soldier->character.respawn(p);
	}
	game.SelectGroup(0);
	game.OrderAt({-12,0,86});
	game.Draw();
	for (int tick=0;tick<6;++tick) game.MissionStep(1.f/60);
	assert(grid.fields.size()==1);
	int arrived = 0;
	for (int tick=6;tick<3000;++tick)
	{
		game.MissionStep(1.f/60);
		if (tick%30) continue;
		arrived = 0;
		for (unsigned i=0;i<42;++i)
		{
			if (i==3) continue;
			const auto delta = m.roster[i].Position()-m.roster[i].order.goal;
			if (simplegl::dot(delta,delta)<1.f) ++arrived;
		}
		if (arrived==41) break;
	}
	if (arrived!=41)
		for (unsigned i=0;i<42;++i)
		{
			const auto p = m.roster[i].Position(), goal = m.roster[i].order.goal;
			if (std::hypot(p.x-goal.x,p.z-goal.z)>1)
				std::fprintf(stderr,"Unit %u at %.1f %.1f expected %.1f %.1f\n",i,p.x,p.z,goal.x,goal.z);
		}
	assert(arrived==41);
	game.Draw();
	// Orders over a hedge snap to the closest free cell and split routes
	// where cover would prevent the final approach.
	game.OrderAt({-56,0,-36});
	for (unsigned i=0;i<42;++i)
	{
		if (i==3) continue;
		const auto& order = m.roster[i].order;
		assert(!grid.blocked[unsigned(grid.Index(order.goal))]);
		assert(order.approach>=0 && grid.ClearSegment(grid.Position(order.approach),order.goal));
	}
	const auto hot = grid.Index({0,0,0});
	for (int i=0;i<140;++i)
	{
		grid.Distances(hot);
		grid.Distances(grid.Index({float(2*i-140),0,0}));
	}
	assert(grid.fields.size()==128 && grid.fields.contains(hot));
	m.RefreshRoutes();
	assert(grid.fields.empty());
	std::puts("41 infantry shared one route, arrived around cover and passed cache checks");
}

static void limits(Game& game)
{
	auto& m = game.mission;
	auto& green = m.armies[0];
	factories(m);
	green.plastik = 2000;
	constexpr int last = Mission::teamSize-1;
	for (int i=4;i<last;++i)
	{
		const simplegl::Vec3 at{-110.f+3*float(i%10),0,5.f*float(i/10)};
		m.Deploy(0,{},at,at);
	}
	m.Recruit(0);
	assert(!green.HasSlot() && !m.Purchase(0,VehicleKind::Tank,{-90,0,78}));
	FastProduce(m,0,13);
	assert(green.strength==Mission::teamSize && !green.HasSlot());
	const auto selected = [&] { return std::ranges::count(m.roster,true,&SquadMember::selected); };
	game.SelectGroup(0);
	assert(selected()==Mission::squadLimit && m.roster[0].selected && !m.roster[last].selected);
	game.SelectGroup(0);
	assert(selected()==Mission::teamSize-Mission::squadLimit-1 && !m.roster[0].selected && m.roster[last].selected);
	game.OrderAt({-90,0,0});
	assert(m.roster[last].order.commanded && !m.roster[Mission::teamSize].order.commanded);
	game.Draw();
	for (auto& u : m.roster) u.selected=false;
	m.roster[last].selected=true;
	game.Submit({Action::Delete});
	game.MissionStep(1.f/60);
	assert(!m.roster[last].enlisted && green.strength==last && green.HasSlot());
	m.Tick(60);
	assert(!m.roster[last].Alive() && !m.roster[last].soldier->Active());

	// Sarge is the only survivor of this wreck, returning on foot even
	// without a barracks. His place stays reserved for the entire wait.
	const simplegl::Vec3 yard{-96,0,-40};
	m.Deploy(0,{VehicleKind::Jeep},yard,yard);
	auto& jeep = *m.roster[last].tank;
	m.Take(m.Local(),0);
	m.Local().character.respawn(yard+simplegl::Vec3{0,0,5});
	m.Board(m.Local());
	assert(m.Local().mounted);
	m.DamageBuilding(green.sites[0].building,999);
	const auto retired = jeep.colliders;
	const auto vehicles = m.map.tanks.size();
	jeep.Damage(100);
	game.MissionStep(1.f/60);
	assert(!m.roster[last].tank && !m.roster[0].tank && m.map.tanks.size()+1==vehicles);
	std::optional<std::size_t> hit;
	(void)m.map.physics.cast_ray(yard+simplegl::Vec3{0,8,0},{0,-12,0},&hit);
	assert(hit!=retired[0] && hit!=retired[1]);
	assert(green.strength==last-1 && green.sargeWait>0 && m.Strategic());
	m.Deploy(0,{},yard,yard);
	assert(!green.HasSlot());
	m.Tick(29);
	assert(!m.roster[0].Alive());
	m.Tick(2);
	assert(green.strength==Mission::teamSize && m.roster[0].Alive() && !m.roster[0].tank);
	assert(m.roster[0].soldier->health==12 && m.roster[0].soldier->equipped_weapon==Weapon::Sidearm);

	auto& tan = m.armies[1];
	auto& captain = *m.roster[Mission::teamSize].soldier;
	captain.Kill();
	game.MissionStep(1.f/60);
	assert(tan.sargeWait>0);
	m.DamageBuilding(tan.sites[3].building,999);
	m.Tick(60);
	assert(!captain.Active() && !tan.sargeWait && !tan.strength && !tan.plastik);
	for (const auto& b : m.buildings) assert(b.side!=1 || !b.health);
	for (const auto& site : tan.sites) assert(!site.built && site.queue.empty());
	for (unsigned i=2;i<4;++i) m.DamageBuilding(m.armies[i].sites[3].building,999);
	game.MissionStep(1.f/60);
	assert(m.phase==Mission::Phase::Victory);
	game.Draw();
	std::puts("128 slots, two selection pages, queue reservations, permanent loss, Sarge, HQ elimination and last team victory passed");
}

// Record actual deliveries rather than relying on the commander's plans.
// Each working depot contributes one sample per second, even if several
// depots are running at once. Exclude exhausted sites after one minute.
struct DepotSample
{
	int delivered{}, last{};
};

struct FieldCoverage
{
	int working{}, armed{}, walled{}, staffed{}, combined{};

	void Observe(const Mission& m, const Building& depot, DepotSample& sample)
	{
		if (depot.Unloaded()!=sample.delivered) sample = {depot.Unloaded(),m.ticks};
		if (depot.Unloaded()<Tank::capacity || m.ticks-sample.last>=60*60) return;
		++working;
		const auto near = [&](simplegl::Vec3 point, float radius) {
			const auto d = depot.point-point;
			return d.x*d.x+d.z*d.z<=radius*radius;
		};
		bool gun = false, guard = false;
		int walls = 0;
		for (const auto& b : m.buildings)
		{
			if (b.side!=depot.side || !b.Ready()) continue;
			gun |= (b.type==Structure::Tower || b.type==Structure::Pillbox) && near(b.point,36);
			walls += b.type==Structure::Wall && near(b.point,44);
		}
		const auto side = unsigned(depot.side);
		const auto raid = m.commanders[side].raid.units;
		for (unsigned slot=0;slot<Mission::teamSize;++slot)
		{
			const auto& u = m.roster[side*Mission::teamSize+slot];
			if (!u.Alive() || u.Passenger() || u.soldier->facility>=0 || u.ServiceGoal() ||
				u.OutOfAmmo() || raid.Contains(slot)) continue;
			if (u.tank ? !u.tank->Combat() : u.Actor().rank==Rank::Sweeper) continue;
			// Passing troops and distant reinforcements are not yet defending.
			if (near(u.order.goal,36) && near(u.Position(),44)) { guard = true; break; }
		}
		armed += gun;
		walled += walls>=2;
		staffed += guard;
		combined += gun && guard;
	}
};

// Sample the actual queues and deployed roster, independently of what
// the planner believes it has reserved. Sampling never changes orders.
static void PrintArmy(const Mission& m, unsigned side, bool csv, std::vector<DepotSample>& samples)
{
	const auto& army = m.armies[side];
	assert(army.plastik>=0 && army.energy>=0 && army.strength<=Mission::teamSize);
	unsigned lines[4]{}, upgrades[4]{};
	int delivered = 0, energyDelivered = 0, outposts = 0, remote = 0, remoteEnergy = 0;
	int radars = 0, forwardRadars = 0;
	int fieldGuns = 0, fieldLines = 0, training = 0, supplies = 0;
	FieldCoverage coverage;
	if (csv) samples.resize(m.buildings.size());
	const auto forward = [&](simplegl::Vec3 p) {
		const auto d = p-m.map.Home(side);
		return d.x*d.x+d.z*d.z>75*75;
	};
	int defenses = 0, walls = 0, doors = 0, busy = 0, trucks = 0, halftracks = 0, robots = 0, scorch = 0, aircraft = 0;
	int operators = 0, troopers = 0, posts = 0;
	for (const auto& site : army.sites)
	{
		if (!site.built) continue;
		++lines[unsigned(site.type)];
		upgrades[unsigned(site.type)] += site.Upgraded();
		busy += !site.queue.empty();
		if (site.type==Facility::Barracks && forward(site.point))
		{
			++fieldLines;
			training += !site.queue.empty() && !site.queue.front().upgrade;
		}
	}
	for (std::size_t i=0;i<m.buildings.size();++i)
	{
		const auto& b = m.buildings[i];
		if (unsigned(b.side)!=side) continue;
		if (b.type==Structure::Depot)
		{
			delivered += b.delivered;
			energyDelivered += b.deliveredEnergy;
			const auto delta = b.point-m.map.Home(side);
			if (dot(delta,delta)>50*50)
			{
				outposts += b.Ready();
				remote += b.delivered;
				remoteEnergy += b.deliveredEnergy;
			}
		}
		if (!b.Ready()) continue;
		if (forward(b.point))
		{
			if (csv && b.type==Structure::Depot) coverage.Observe(m,b,samples[i]);
			forwardRadars += b.type==Structure::Radar;
			fieldGuns += b.type==Structure::Tower;
			supplies += b.type==Structure::AmmoTent;
		}
		radars += b.type==Structure::Radar;
		defenses += Defense(b.type)!=nullptr;
		walls += b.type==Structure::Wall;
		doors += b.type==Structure::Door;
		posts += b.type==Structure::WirePost;
	}
	for (const auto& u : std::span(m.roster).subspan(side*Mission::teamSize,Mission::teamSize))
	{
		if (!u.Alive() || u.Passenger()) continue;
		if (!u.tank)
		{
			const auto rank = u.Actor().rank;
			scorch += rank==Rank::Scorch;
			operators += rank==Rank::Radio;
			troopers += rank==Rank::Paratrooper;
			continue;
		}
		trucks += u.tank->Collector();
		halftracks += u.tank->kind==VehicleKind::Halftrack;
		robots += u.tank->Robot();
		aircraft += u.tank->Airborne();
	}
	assert(delivered==army.delivered && energyDelivered==army.deliveredEnergy);
	const auto& hq = army.Headquarters();
	const int health = hq.built ? m.buildings[hq.building].health : 0;
	if (csv)
	{
		const auto& bot = m.commanders[side];
		std::printf("%d,%u,%d,%d,%d,%d,%d,%d,%d,%d,%u,%u,%u,%u,%u,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,"
			"%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%zu,%d,%zu,%d,%d\n",
			m.ticks,side,army.eliminated,army.strength,army.trained,army.plastik,army.delivered,army.trips,army.kills,health,
			lines[0],upgrades[0],lines[1],upgrades[1],lines[2],busy,defenses,trucks,halftracks,robots,scorch,aircraft,walls,doors,
			army.depotsBuilt,army.builders,army.recycled,bot.raid.units.Count(),bot.raid.start,outposts,remote,
			bot.raid.units ? bot.rally.road : -1,int(bot.rally.Active(m.ticks)),int(bot.watch.Holding(m.ticks)),
			fieldGuns,fieldLines,training,supplies,
			coverage.working,coverage.armed,coverage.walled,coverage.staffed,coverage.combined,bot.raid.strikers.Count(),
			radars,forwardRadars,hq.built ? hq.level : 0,army.energy,army.deliveredEnergy,army.spentEnergy,operators,troopers,army.calls.size(),posts,
			std::size_t(std::ranges::count(m.wires,side,&WireLink::side)),remoteEnergy,army.supplies.collected);
		return;
	}
	std::printf("  team %u%s  units %d  trained %d  PLASTIK %d  trips %d  KO %d  HQ %d  "
		"barracks %u (%u super)  garages %u (%u super)  airfields %u  busy %d  defenses %d  "
		"trucks %d  Half-tracks %d  Dumdums %d  Scorch %d  aircraft %d  walls %d  doors %d\n",
		side,army.eliminated ? " OUT" : "",army.strength,army.trained,army.plastik,army.trips,army.kills,health,
		lines[0],upgrades[0],lines[1],upgrades[1],lines[2],busy,defenses,trucks,halftracks,robots,scorch,aircraft,walls,doors);
}

void CheckCatalog(GameSession& session);

int main(int argc, char** argv)
{
	Battlefield level = Battlefield::Hill;
	if (argc>=3 && std::string_view(argv[argc-2])=="--map")
	{
		const std::string_view name(argv[argc-1]);
		const auto field = std::ranges::find(battlefields,name,&MapInfo::asset);
		if (field==std::end(battlefields)) return 2;
		level = Battlefield(field-std::begin(battlefields));
		argc -= 2;
	}
	if (argc>1 && std::string_view(argv[1])=="snapshot") { CheckSnapshot(); return 0; }
	if (argc>1 && std::string_view(argv[1])=="savebrowser") { CheckSaveMenu(); return 0; }
	if (argc>1 && SaveCheck(argv[1])) return 0;
	GameSession session({},true);
	session.level = level;
	const std::string_view scenario = argc>1 ? argv[1] : "core";
	if (scenario=="catalog") { CheckCatalog(session); return 0; }
	// Run on real terrain. The creek banks have level strips for tests
	// that compare exact lane clearances or unassisted walking distances.
	if (scenario=="workertraffic" || scenario=="worksites" || scenario=="hairpin" || scenario=="passing" ||
		scenario=="cutwire" || scenario=="pockets" || scenario=="runners" || scenario=="advance" ||
		scenario=="firelane" || scenario=="alerts" || scenario=="fogcombat" || scenario=="fieldworks")
		session.level = Battlefield::Hose;
	else if (scenario=="armoredcolumn")
		session.level = Battlefield::Sixway;
	else if (scenario=="closecontrols")
		session.level = Battlefield::Romp;
	else if (scenario.starts_with("kit") || scenario=="melee" || scenario=="knifeedge" || scenario=="bashgate" ||
		scenario=="meleesfx" || scenario=="brawl" || scenario=="meleerigs" || scenario=="junction" ||
		scenario=="muster" || scenario=="producers" || scenario=="squadbuttons" || scenario=="flightplan" ||
		scenario=="breachhead" || scenario=="march" || scenario=="garrison" || scenario=="squads")
		session.level = Battlefield::Sandbox;
	if (scenario=="hose")
	{
		session.level = Battlefield::Hill;
		session.DrawMenu();
		SDL_Event event{};
		event.type = SDL_EVENT_KEY_DOWN;
		event.key.scancode = SDL_SCANCODE_RETURN;
		assert(session.MenuEvent(event) && session.page==GameSession::Page::Briefing);
		const auto defaults = session.setup;
		unsigned paints = 0;
		for (int i=0;i<9;++i)
		{
			session.SetupClick(-60,105,1);
			session.SetupClick(130.f*float(i%3-1),230+84.f*float(i/3),1);
			paints |= 1u<<session.setup.colors[0];
			assert(session.setup.Valid());
		}
		assert(paints==511);
		for (int i=1;i<4;++i) session.SetupClick(410,105+48.f*float(i),1);
		session.StartMatch();
		assert(!session.launch && !session.error.empty());
		session.SetupClick(103,105,1);
		session.SetupClick(103,153,1);
		assert(session.setup.starts[1]==0 && session.setup.starts[0]==MatchSetup::random);
		session.setup = defaults;
		session.error.clear();
		for (const auto& card : session.previews) assert(!card);
		session.DrawMenu();
		int w,h;
		assert(SDL_GetWindowSize(session.window,&w,&h));
		const float scale = std::min(float(w)/940,float(h)/640);
		SDL_Event click{};
		click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
		click.button.button = SDL_BUTTON_LEFT;
		for (unsigned i=unsigned(std::size(battlefields));i-- > 0;)
		{
			session.DrawMenu();
			assert((session.previews[unsigned(session.level)].size()==simplegl::Size{200,200}));
			click.button.x = float(w)/2-395*scale;
			click.button.y = float(h)/2-108*scale;
			assert(session.MenuEvent(click) && unsigned(session.level)==i && !session.launch);
		}
		click.button.x = float(w)/2-310*scale;
		click.button.y = float(h)/2+135*scale;
		assert(session.MenuEvent(click) && session.training && !session.launch);
		event.key.scancode = SDL_SCANCODE_F12;
		assert(session.MenuEvent(event) && !session.training);
		event.key.scancode = SDL_SCANCODE_ESCAPE;
		assert(session.MenuEvent(event) && session.page==GameSession::Page::Main);
		for (const auto& card : session.previews) assert(!card);
		event.key.scancode = SDL_SCANCODE_RETURN;
		assert(session.MenuEvent(event) && session.page==GameSession::Page::Briefing);
		event.key.scancode = SDL_SCANCODE_DOWN;
		assert(session.MenuEvent(event) && session.level==Battlefield::Hose);
		event.key.scancode = SDL_SCANCODE_RETURN;
		assert(session.MenuEvent(event) && session.launch && !session.multiplayer.started);
	}
	// Keep coordinate fixtures stable. A supplied vision-test seed also
	// shuffles the starts so every corner can exercise sight and culling.
	const unsigned seed = argc>=4 ? unsigned(std::strtoul(argv[3],nullptr,10)) : 100;
	const bool visionSeed = argc>=4 && (scenario=="sight" || scenario=="intel" ||
		scenario=="blindraid" || scenario=="fogdraw");
	session.multiplayer.seed = scenario=="battle" || scenario=="starts" || visionSeed ? seed : 6;
	if (scenario=="roles") { soldierRoles(session); return 0; }
	if (scenario=="lanmotion") { soldierMotion(session); return 0; }
	const bool fullSave = scenario=="full" && session.level!=Battlefield::Hill;
	if (fullSave)
	{
		session.multiplayer.seed = seed;
		session.startingTeam = Team(battlefields[unsigned(session.level)].Teams()-1);
		session.StartMatch();
	}
	Game game(session);
	assert(!game.music && !game.battlefield.enabled && game.impacts[0].clear.empty());
	auto& m = game.mission;
	game.Start(seed);
	const int difficulty = argc>2 ? std::atoi(argv[2]) : int(Difficulty::Normal);
	if (difficulty<0 || difficulty>=int(std::size(difficulties))) return 2;
	m.difficulty = Difficulty(difficulty);
	if (!fullSave) m.participants=15;
	if (argc==1 || std::string_view(argv[1])=="core")
	{
		checks(game);
		return 0;
	}
	if (scenario=="touch") { CheckTouch(game); return 0; }
	if (VisionCheck(game,argv[1]) || YardCheck(game,argv[1]) ||
		MeleeCheck(game,argv[1]) || FieldCheck(game,argv[1]) || CommanderCheck(game,argv[1])) return 0;
	if (std::string_view(argv[1])=="tower") { tower(game); return 0; }
	if (std::string_view(argv[1])=="siege") { siege(game); return 0; }
	if (std::string_view(argv[1])=="defenses") { defenses(game); return 0; }
	if (std::string_view(argv[1])=="manual") { manualDefenses(game); return 0; }
	if (std::string_view(argv[1])=="sights") { vehicleSights(game); return 0; }
	if (std::string_view(argv[1])=="missiles") { planeMissiles(game); return 0; }
	if (std::string_view(argv[1])=="crossfire") { crossfire(game); return 0; }
	if (std::string_view(argv[1])=="formation") { formation(game); return 0; }
	if (std::string_view(argv[1])=="full") { fullArmies(game); return 0; }
	if (std::string_view(argv[1])=="limits") { limits(game); return 0; }
	if (std::string_view(argv[1])=="crew") { sharedSeats(game); return 0; }
	if (std::string_view(argv[1])=="debugbuild") { debugBuildings(game); return 0; }
	if (std::string_view(argv[1])=="debug") { debugControls(game); return 0; }
	if (std::string_view(argv[1])=="speed") { speedControls(game); return 0; }
	if (std::string_view(argv[1])=="camera") { cameraControls(game); return 0; }
	if (std::string_view(argv[1])=="colors") { teamColors(game); return 0; }
	if (std::string_view(argv[1])=="demolition") { demolition(game); return 0; }
	if (std::string_view(argv[1])=="controls") { barracksControls(game); return 0; }
	if (std::string_view(argv[1])=="shop") { vehicleShop(game); return 0; }
	if (std::string_view(argv[1])=="arsenal") { arsenalChecks(game); return 0; }
	if (std::string_view(argv[1])=="blast") { blastDebris(game); return 0; }
	if (std::string_view(argv[1])=="destruction") { destruction(game); return 0; }
	if (std::string_view(argv[1])=="traffic")
	{
		m.armies[0].plastik=300;
		m.Construct(0,Structure::Garage,{30,0,134});
		m.Construct(0,Structure::Barracks,{-10,0,118});
		m.RefreshRoutes();
		assert(m.Purchase(0,VehicleKind::Tank,{0,0,88}));
		FastProduce(m,0,Recruitment{VehicleKind::Tank}.Seconds());
		assert(m.roster[4].tank && m.Recruit(0));
		FastProduce(m,0,13);
		auto& tank = *m.roster[4].tank;
		tank.patrol.previous = tank.patrol.position = tank.patrol.target = {-7,0,94};
		m.roster[4].order = {tank.patrol.position};
		game.map.UpdateCollisions();
		// Keep combat away from the route so casualties cannot mask a blockage.
		for (unsigned i=Mission::teamSize; i<m.roster.size(); ++i)
			m.roster[i].order = {m.roster[i].Position()};
		game.SelectGroup(1);
		for (int i=1; i<=2; ++i)
			m.roster[unsigned(i)].soldier->character.respawn({-20,0,90+float(i)*2});
		game.OrderAt({16,0,94});
		const auto guard = m.roster[4].order.goal;
		float clearance = 0;
		for (int tick=0; tick<1100; ++tick)
		{
			game.MissionStep(1.f/60);
			clearance = std::max(clearance,std::abs(m.Position(4).z-guard.z));
		}
		assert(clearance>7 && m.roster[4].order.goal==guard);
		assert(!m.roster[4].order.yieldUntil && std::abs(m.Position(4).z-guard.z)<1);
		for (int i=1; i<=2; ++i)
		{
			const auto gap = m.Position(i)-m.roster[unsigned(i)].order.goal;
			assert(simplegl::dot(gap,gap)<1);
		}
		game.Draw();

		// Recreate a queue on foot. A fresh order must cancel the sidestep.
		auto& blocker = m.roster[5];
		m.roster[1].soldier->character.respawn({-23.5f,0,98});
		m.roster[1].order = {{-16,0,98}};
		blocker.order = {{-22,0,98}};
		blocker.soldier->character.respawn(blocker.order.goal);
		blocker.selected = true;
		m.ClearLane(1,{1,0,0});
		assert(!blocker.order.yieldUntil);
		blocker.selected = false;
		m.ClearLane(1,{1,0,0});
		assert(blocker.order.yieldUntil>m.ticks);
		game.SelectGroup(2);
		game.OrderAt({-36,0,0});
		assert(!blocker.order.yieldUntil);
		std::puts("squad passage, tank return, infantry yield, selection and command priority passed");
		return 0;
	}
	const std::string_view mode = argv[1];
	if (mode!="battle" && mode!="idle" && mode!="attack")
	{
		std::fprintf(stderr,"Unknown test case %s\n",argv[1]);
		return 2;
	}
	m.participants = mode=="battle" ? 0 : 1;
	if (mode=="battle")
	{
		// Keep simulating after Green falls, as a spectator on a LAN would.
		// No slot is human and neither observer has a body in the yard.
		m.pilots.push_back(std::make_unique<Player>(m.map.physics,Team::Tan));
		m.pilots.back()->character.set_external_position({0,-120,0});
		for (auto& u : m.roster) u.selected = false;
	}
	Plastik balance(m);
	balance.Print(m.ticks);
	const bool csv = argc>=5 && std::string_view(argv[4])=="--csv";
	std::vector<DepotSample> samples;
	if (csv) std::puts("tick,side,out,units,trained,bank,delivered,trips,kills,hq,barracks,super_barracks,"
		"garages,super_garages,airfields,busy,defenses,trucks,halftracks,dumdums,scorch,aircraft,walls,doors,"
		"depots,dozers,recycled,attackers,enemy,outposts,remote,road,regroup,guard,"
		"outpost_guards,forward_lines,forward_training,forward_supply,"
		"working_posts,armed_posts,walled_posts,staffed_posts,combined_posts,strikers,radars,forward_radars,hq_level,energy,energy_delivered,energy_spent,operators,paratroopers,calls,wire_posts,wire_links,remote_energy,kits");
	else std::printf("Simulating %s\n",difficulties[difficulty]);
	// A laboratory cutoff exposes stalemates without ever declaring a winner.
	const int minutes = argc>5 ? std::clamp(std::atoi(argv[5]),1,240) : 40;
	while (!m.Finished() && m.ticks<minutes*60*60)
	{
		if (mode=="attack" && m.ticks%300==0)
		{
			auto& army = m.armies[0];
			if (!army.builders && army.sites[3].built && army.sites[3].queue.empty())
				m.Purchase(0,VehicleKind::Bulldozer,army.sites[3].rally);
			else if (!army.sites[0].built)
			{
				game.SelectGroup(7);
				m.Build(0,{-10,0,118},Structure::Barracks);
			}
			else
			{
				if (army.strength<18 && !army.sites[0].production) m.Recruit(0);
				game.SelectGroup(1);
				for (unsigned side : {2u,3u,1u})
				{
					const auto& hq = m.armies[side].Headquarters();
					if (!hq.built) continue;
					game.OrderAt(hq.point,-1,int(hq.building));
					break;
				}
			}
		}
		game.MissionStep(1.f/60);
		balance.Check(m);
		if (m.ticks%(csv ? 60 : 3600)==0 || m.Finished())
		{
			if (!csv) std::printf("%ds\n",m.ticks/60);
			for (unsigned side=0;side<m.armies.size();++side) PrintArmy(m,side,csv,samples);
			std::fflush(stdout);
		}
	}
	balance.Print(m.ticks);
	if (!m.Finished()) std::fprintf(stderr,"Unresolved after %d simulated minutes\n",minutes);
	else if (mode=="battle") assert(std::ranges::count(m.armies,false,&Force::eliminated)<=1);
}
