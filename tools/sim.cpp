// Exercise the real fixed-step loop with no render pacing. See docs/TESTING.md.
#include "game.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cmath>
#include <string_view>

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
	for (auto& flag : game.map.flags)
	{
		const auto point = game.Unproject(game.Project(flag.home));
		assert(simplegl::dot(point-flag.home,point-flag.home)<0.001f);
		const auto& field = game.map.navigation.Distances(game.map.navigation.Index(flag.home));
		for (auto& u : m.roster) assert(field[unsigned(game.map.navigation.Index(u.soldier->spawn))]<300);
	}
	assert(game.map.tanks.empty() && m.buildings.size()==8);
	for (unsigned i=0;i<m.roster.size();++i)
	{
		const auto& member = m.roster[i];
		const auto slot = i%Mission::squad;
		assert(member.enlisted==(slot<3) && member.soldier->sarge==(slot==0));
		assert(member.soldier->health==(slot ? 4 : 12));
		if (!slot)
		{
			const auto side = i/Mission::squad;
			assert(m.armies[side].strength==3 && m.armies[side].plants==1 && m.armies[side].plastik==400);
			assert(m.armies[side].sites[3].built && !m.armies[side].sites[0].built);
			assert(m.buildings[side].type==Structure::Generator && unsigned(m.buildings[side].side)==side);
			assert(member.soldier->equipped_weapon==Weapon::M60);
		}
	}
	game.ToggleControl(0);
	assert(game.mission.Local().sarge && game.mission.Local().health==12);
	game.mission.Local().Hit();
	game.mission.Local().Equip(Weapon::None);
	game.ToggleControl();
	for (int i=0;i<12;++i) game.MissionStep(1.f/60);
	assert(m.roster[0].soldier->equipped_weapon==Weapon::None);
	assert(m.roster[0].soldier->health==11);
	game.SelectGroup(1,false);
	game.OrderAt({0,0,-36});
	auto& unit = *m.roster[1].soldier;
	auto& other = *m.roster[2].soldier;
	const auto start = other.character.feet();
	unit.health = 3;
	unit.rounds = 9;
	game.ToggleControl();
	assert(m.Local().controlled==1 && !unit.Active() && game.mission.Local().health==3 && game.mission.Local().rounds==9);
	game.Fire(m.Local(),false);
	assert(game.mission.Local().rounds==8 && !Spec(Weapon::Rifle).automatic);
	for (int id=2; id<=7; ++id)
	{
		game.mission.Local().Equip(Weapon(id));
		assert(game.mission.Local().rounds==arsenal[id].capacity);
		game.mission.Local().Tick(2);
		const auto shot = game.mission.Local().FireRifle({0,1,0},{0,0,-10},false,game.map.rifle_random);
		assert(shot && shot->weapon==Weapon(id) && shot->direction.z<0);
		game.mission.Local().Tick(2);
		game.Draw();
	}
	game.mission.Local().Equip(Weapon::Rifle);
	assert(game.mission.Local().rounds==8);
	for (int i=0;i<90;++i) game.MissionStep(1.f/60);
	assert(other.character.feet()!=start);
	game.ToggleControl();
	assert(unit.Active() && unit.rounds==8 && unit.health==3 && m.Strategic());
	m.Take(m.Local(),1);
	for (int i=0;i<4;++i) game.mission.Local().Hit();
	game.MissionStep(1.f/60);
	assert(m.Strategic() && !unit.Active());
	m.Recruit(0);
	assert(!m.armies[0].sites[0].production);
	m.Construct(0,Structure::Barracks,{-127,0,99});
	m.RefreshRoutes();
	m.Recruit(0);
	assert(m.armies[0].plastik==360);
	for (int i=0;i<750;++i) game.MissionStep(1.f/60);
	assert(unit.Active() && m.armies[0].strength==3 && m.armies[0].trained==1);
	for (int i=0;i<1120;++i) game.MissionStep(1.f/60);
	assert(unit.Active() && unit.health==4);
	m.armies[0].plastik = 85;
	assert(!m.Build(0,{140,0,100}) && !m.Build(0,{-121,0,100}));
	assert(!m.Buy(0,{0,0,0}) && !m.Buy(0,{-150,0,100}));
	assert(m.Buy(0,{-150,0,60}) && !m.Buy(1,{-150,0,60}));
	assert(m.CanBuild(0,{-150,0,60},Structure::Generator));
	m.armies[0].plastik = 45;
	assert(!m.Build(0,{0,0,0},Structure::Depot));
	m.Construct(0,Structure::Depot,{-140,0,100});
	unit.character.respawn({-145,0,100});
	unit.health = 2;
	unit.magazines = 1;
	m.ServiceDepots();
	assert(unit.health==3 && unit.magazines==2);
	auto& flag = game.map.flags[2];
	unit.character.respawn(flag.home);
	m.Capture();
	assert(flag.carrier==1 && !m.armies[0].score);
	m.Take(m.Local(),1);
	game.mission.Local().character.respawn(game.map.flags[0].home);
	m.Capture();
	assert(!flag.carrier && m.armies[0].score==1);
	m.Release(m.Local());
	unit.character.respawn(flag.home);
	m.Capture();
	unit.health=0;
	m.Capture();
	assert(!flag.carrier && flag.position==flag.home && m.armies[0].score==1);
	m.ticks = Mission::limit*60-1;
	m.armies[1].score = 1;
	game.MissionStep(1.f/60);
	assert(m.phase==Mission::Phase::Draw);
	m.phase = Mission::Phase::Live;
	m.ticks = Mission::limit*60-1;
	m.armies[3].score = 2;
	game.MissionStep(1.f/60);
	assert(m.phase==Mission::Phase::Defeat);
	m.phase = Mission::Phase::Live;
	m.ticks = 0;
	m.armies[0].score = Mission::target-1;
	auto& runner = *m.roster[2].soldier;
	runner.character.respawn(flag.home);
	m.Capture();
	assert(flag.carrier==2);
	runner.character.respawn(game.map.flags[0].home);
	game.MissionStep(1.f/60);
	assert(m.phase==Mission::Phase::Victory && m.armies[0].score==Mission::target);
	game.Draw();
	SDL_Event enter{};
	enter.type = SDL_EVENT_KEY_DOWN;
	enter.key.scancode = SDL_SCANCODE_RETURN;
	game.MissionEvent(enter);
	assert(game.restart);
	std::puts("routes, possession, shots, simultaneous orders, Sarge, recovery, casting, land, depots, flags, draw, defeat, victory and restart passed");
}

static void teamColors(Game& game)
{
	using namespace simplegl;
	auto& player = game.mission.Local();
	const auto size = game.renderer.framebuffer_size();
	const float aspect = float(size.width)/float(size.height);
	std::vector<Color> pixels(std::size_t(size.width)*size.height);
	const Vec3 eye{2,1.4f,0};
	const auto vp = perspective(.85f,aspect,.05f,6)*look_at(eye,{0,1.28f,-.37f});
	const PhongLighting light{.toward_light={1,1,0},.ambient=.8f};
	const DrawContext context{game.scene,vp,eye,light,1,{},player.weapon_view,0};
	for (auto team : default_teams)
		for (bool direct : {false,true})
		{
			player.team = team;
			game.renderer.begin({0,0,0});
			if (direct) player.DrawFirstPerson(game.map.soldier,game.renderer,game.scene,aspect,false);
			else player.weapon_view.DrawHeld(context,Weapon::Rifle,TeamColor(team),{});
			game.renderer.read_pixels(pixels);
			game.renderer.end();
			long r=0,g=0,b=0;
			for (auto color : pixels) { r+=color.r; g+=color.g; b+=color.b; }
			assert(r+g+b>1000);
			if (team==Team::Green) assert(g>r && g>b);
			if (team==Team::Blue) assert(b>g && b>r);
			if (team==Team::Tan) assert(r>g && g>b);
			if (team==Team::Gray) assert(r==g && g==b);
		}
	// Uniform white light isolates the tint from scene lighting. Allow small
	// unpainted details such as the helipad markings and depot cross.
	const Vec3 above{0,18,10};
	const auto overview = perspective(.88f,aspect,.1f,50)*look_at(above,{});
	const PhongLighting flat{.ambient=1,.diffuse=0,.specular=0};
	const DrawContext world{game.scene,overview,above,flat,1,{},player.weapon_view,0};
	const auto check = [&](Team team, auto draw) {
		game.renderer.begin({0,0,0});
		draw();
		game.renderer.read_pixels(pixels);
		game.renderer.end();
		const auto tint = TeamColor(team);
		int visible=0, matched=0;
		for (auto c : pixels)
		{
			if (c.r+c.g+c.b<30) continue;
			++visible;
			// Ratios survive texture shading. Allow rounding to eight bits.
			if (std::abs(c.r*tint.g-c.g*tint.r)<=255 &&
				std::abs(c.b*tint.g-c.g*tint.b)<=255) ++matched;
		}
		assert(visible>100 && matched*2>visible);
	};
	for (auto team : default_teams)
	{
		for (unsigned i=0;i<std::size(fleet);++i)
		{
			Tank vehicle(i ? *game.map.models[i-1] : game.map.tank,{},VehicleKind(i));
			vehicle.team = team;
			check(team,[&]{ vehicle.Draw(world); });
		}
		for (auto& building : game.map.structures)
			check(team,[&]{ building.Draw(world,game.map.cube,{},TeamColor(team),0,false); });
		SoldierAnimation animation;
		check(team,[&]{ animation.Draw(world,game.map.soldier,{},TeamColor(team),Weapon::Rifle,Motion::Standing,0); });
	}
	std::puts("Soldiers, rifles, all vehicles and buildings match all four teams");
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
	assert(!m.buildings[0].health && !force.plants && !m.GeneratorCount(plant));
	assert(m.owners[unsigned(m.Tile(plant))]==-1 && m.Buy(0,plant));
	const auto& generator = game.map.structures[unsigned(Structure::Generator)];
	const auto& debris = game.map.remains.back();
	assert(debris.building==&generator && debris.bodies);
	assert(generator.blocks.empty() && generator.islands>1 && debris.partCount==generator.islands);
	force.plastik=2000;
	assert(m.Buy(0,{-130,0,60}));
	for (float x : {-137.f,-130.f})
		for (float z : {53.f,60.f})
		{
			assert(m.CanBuild(0,{x,0,z},Structure::Generator));
			m.Construct(0,Structure::Generator,{x,0,z});
		}
	m.RefreshRoutes();
	const simplegl::Vec3 extra{-123,0,60};
	assert(m.GeneratorCount(extra)==4 && !m.CanBuild(0,extra,Structure::Generator));
	assert(!m.Build(0,extra) && force.plants==4);
	select({-137,0,53});
	assert(game.selectedBuilding);
	game.MissionEvent(del);
	assert(m.GeneratorCount(extra)==3 && m.owners[unsigned(m.Tile(extra))]==0);
	assert(m.CanBuild(0,extra,Structure::Generator));
	m.Construct(0,Structure::Generator,extra);
	m.RefreshRoutes();
	// A distant AI unit has no infantry target and attacks the generator.
	auto& attacker = m.roster[Mission::squad+1];
	attacker.soldier->character.respawn({-100,0,60});
	attacker.order = {attacker.Position()};
	auto& target = m.buildings.back();
	const auto before = target.health;
	for (int i=0;i<20;++i) game.MissionStep(1.f/60);
	for (int i=20;i<120;++i) game.MissionStep(1.f/60);
	assert(target.health<before);
	for (int i=0;i<3;++i) game.shot_effects.Add({{-112,1,60},{-1,0,0},Team::Tan,false,Weapon::Bazooka});
	for (int i=0;i<30;++i) game.MissionStep(1.f/60);
	assert(!target.health && m.GeneratorCount(extra)==3);
	// Exercise all original building meshes through the active and frozen paths.
	for (auto type : {Structure::Garage,Structure::Airfield,Structure::Barracks,Structure::Depot})
	{
		const auto point = simplegl::Vec3{-40,0,20};
		m.Construct(0,type,point);
		m.DamageBuilding(m.buildings.size()-1,999);
		const auto& wreck = game.map.remains.back();
		assert(wreck.building==&game.map.structures[unsigned(type)]);
		assert(wreck.partCount>1 && wreck.partCount<=wreck.transforms.size());
		if (type!=Structure::Depot) assert(wreck.building->islands>=2);
	}
	const auto& barracks = game.map.structures[unsigned(Structure::Barracks)];
	assert(barracks.islands==7);
	const auto size = [&](unsigned i){ return barracks.bounds[i].max-barracks.bounds[i].min; };
	assert(size(0).x>11 && size(0).y<.45f && size(0).z>11);
	assert(size(1).x>6 && size(2).x>5 && size(3).x>3);
	assert(size(4).z>4 && size(4).x<1.1f);
	assert(size(5).y>2 && size(6).y>1.8f);
	const auto first = game.map.remains.size();
	for (unsigned facing=0;facing<4;++facing)
	{
		game.map.Shatter({-110,0,float(facing)*20-40},Team::Green,Structure::Barracks,facing);
		const auto& model = game.map.remains.back();
		for (unsigned i=1;i<7;++i)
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
	select(Map::Headquarters(Team::Green));
	assert(game.selectedSite);
	const auto beforeHQ = game.map.remains.size();
	game.MissionEvent(del);
	assert(!force.sites[3].built && m.owners[unsigned(m.Tile(Map::Headquarters(Team::Green)))]==-1);
	const auto hqIndex = beforeHQ;
	const auto& hq = *game.map.remains[hqIndex].building;
	assert(hq.islands==5);
	const auto extent = [&](int i){ return hq.bounds[i].max-hq.bounds[i].min; };
	assert(extent(0).x>11 && extent(0).y<.43f); // Low platform
	assert(extent(1).z>8 && extent(1).x>6 && extent(1).y>3); // Whole can
	assert(extent(2).y>5 && extent(2).z<.2f); // Mast
	assert(extent(3).z<3 && extent(4).z>4); // Separate panels
	assert(!game.map.physics.cast_ray(Map::Headquarters(Team::Green)+simplegl::Vec3{0,8,0},{0,-7,0}));
	game.Draw();
	for (int i=0;i<20;++i) game.map.Step(m.pilots);
	const auto& pieces = *game.map.remains[hqIndex].bodies;
	assert(pieces.transform(0,1).values[13]<.5f);
	assert(pieces.transform(1,1).values[13]>3.f);
	game.MissionStep(1.f/60);
	assert(m.phase==Mission::Phase::Defeat && force.eliminated && !force.strength);
	for (int i=0;i<Remains::freeze;++i) game.map.Step(game.mission.pilots);
	for (const auto& effect : game.map.remains) assert(!effect.bodies);
	game.Draw();
	std::puts("Supr, shared plots, generator limit, collision removal, AI gunfire and explosive damage passed");
}

static void defenses(Game& game)
{
	using simplegl::Vec3;
	auto& m = game.mission;
	const Vec3 site{-100,0,2}, yard{-100,0,12};
	game.strategy.center = site;
	game.strategy.zoom = 75;
	m.Deploy(0,{VehicleKind::Bulldozer},yard,yard);
	auto& worker = m.roster[3];
	int i=0;
	for (auto type : {Structure::Turret,Structure::Tower,Structure::Pillbox})
	{
		game.SelectGroup(64,false);
		assert(worker.selected && game.ActionCount()==10);
		int w,h;
		SDL_GetWindowSize(game.window,&w,&h);
		SDL_Event e{};
		e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
		e.button.button = SDL_BUTTON_LEFT;
		e.button.x = float(w)*(.3f+.2f*float(i++));
		e.button.y = float(h)*.96f;
		game.MissionEvent(e);
		assert(game.PlacementType()==type && Cells(type)==2);
		game.mouse = game.Project(site);
		assert(!m.Build(0,site,type,true));
		for (float x : {-101.f,-99.f}) m.owners[unsigned(m.Tile({x,0,2}))]=0;
		game.Draw();
		const int before = m.armies[0].plastik;
		assert(m.Build(0,site,type));
		assert(m.armies[0].plastik==before-Cost(type));
		worker.tank->patrol.position = worker.order.goal;
		m.Work(worker,8.f);
		assert(!worker.work && m.buildings.back().type==type);
		game.placement = Game::Placement::None;
		const auto index = m.buildings.size()-1;
		auto& b = m.buildings.back();
		game.selectedBuilding = index;
		game.Draw();
		m.map.shots.clear();
		if (type==Structure::Turret)
		{
			m.Defend(b);
			assert(m.map.shots.empty());
			const Vec3 foot{-100,0,-14}, air{-100,12,-20};
			m.Deploy(1,{},foot,foot);
			m.Defend(b);
			assert(m.map.shots.empty());
			m.Deploy(1,{VehicleKind::Huey},air,air);
			game.map.UpdateCollisions();
		}
		auto& soldier = m.roster[Mission::squad+3].Actor();
		auto& aircraft = *m.roster[Mission::squad+4].tank;
		const int hp = soldier.health, armor = aircraft.armor;
		const auto wall = game.map.physics.add_kinematic_box({-100,6,-6},{4,6,1});
		m.Defend(b);
		assert(m.map.shots.empty());
		game.map.physics.remove_kinematic_box(wall);
		// Exercise the normal firing schedule without allowing a target to
		// leave the fixture between the cover check and the first volley.
		const int interval = Defense(type)->interval;
		m.ticks = 1200-int(b.body)%interval-1;
		m.Tick(1.f/60);
		const auto round = std::ranges::find(m.map.shots,b.body,&Shot::emplacement);
		assert(round!=m.map.shots.end());
		ShotEffects test;
		test.Add(*round);
		for (int t=0;t<40 && !test.impact_count;++t) test.Update(m,1.f/60);
		assert(test.impact_count);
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
	m.pilots.push_back(std::make_unique<Player>(game.map.physics,game.weapons,Team::Green));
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
		game.lookPitch = -.06f;
		game.lookYaw = .6f;
		game.Execute(0,{Action::Input,Player::Aim|Player::Fire,-1,0,game.lookYaw,game.lookPitch});
		const auto view = game.Camera(1);
		assert(game.UsingOptic() && view.eye==b.SightOrigin());
		const auto target = view.eye+view.direction*18.f;
		const auto box = m.map.physics.add_kinematic_box(target,{.6f,.6f,.6f});
		game.MissionStep(1.f/60);
		const auto round = std::ranges::find(m.map.shots,b.body,&Shot::emplacement);
		assert(round!=m.map.shots.end() && round->team==Team::Green);
		const auto next = b.nextShot;
		assert(next==m.ticks+interval);
		game.Draw();
		ShotEffects test;
		test.Add(*round);
		for (int t=0;t<20 && !test.impact_count;++t) test.Update(m,1.f/60);
		assert(test.impact_count==1);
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
		game.CommandAction(5); // Possess button on the command bar.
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
	for (auto kind : {VehicleKind::Tank,VehicleKind::Jeep,VehicleKind::Huey,VehicleKind::Plane})
	{
		const auto altitude = fleet[unsigned(kind)].altitude;
		constexpr float lanes[]{-124,-105,-90,-27};
		const simplegl::Vec3 start{lanes[unsigned(kind)],altitude,0};
		m.Deploy(0,{kind},start,start);
		game.ToggleControl(3+int(kind));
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
			game.Draw();

			// A real contact beyond our own hull must project onto the dot.
			const auto target = view.eye+view.direction*8.f;
			const auto box = game.map.physics.add_kinematic_box(target,{.45f,.45f,.45f});
			ShotEffects test;
			test.Add(*shot);
			for (int i=0;i<16 && !test.impact_count;++i) test.Update(m,1.f/60);
			assert(test.impact_count==1);
			const auto delta = test.impacts[0].position-view.eye;
			const auto offset = simplegl::cross(delta,view.direction);
			assert(simplegl::dot(offset,offset)<.00001f && simplegl::dot(delta,view.direction)>7);
			game.map.physics.remove_kinematic_box(box);
		}
		m.Local().buttons = 0;
		assert(!game.UsingOptic() && game.Camera(1).eye!=rig.Shell().origin);

		if (kind==VehicleKind::Plane)
		{
			// Aim exactly at the visual seam between two planks.
			(void)rig.AimCannon(3.14159265f,0,false,false);
			(void)rig.AimCannon(3.14159265f,-std::atan(rig.Shell().origin.y/70),false,false);
			const auto seam = game.VehicleRay().AimPoint(m);
			assert(std::abs(seam.y)<.001f && std::abs(seam.z+70)<.001f);
		}
		// A chase camera has substantial parallax beyond the old 50 m cutoff.
		for (float distance : {12.f,74.f})
		{
			rig.cooldown = 0;
			game.lookYaw = 0;
			game.lookPitch = altitude ? -std::atan(altitude/74.f) : -.01f;
			const auto shot = rig.AimCannon(3.14159265f,game.lookPitch,true,false);
			assert(shot);
			const auto target = shot->origin+shot->direction*distance;
			const auto box = game.map.physics.add_kinematic_box(target,{.5f,.5f,.5f});
			const auto predicted = game.VehicleRay().AimPoint(m);
			game.Draw();
			ShotEffects test;
			test.Add(*shot);
			for (int i=0;i<65 && !test.impact_count;++i) test.Update(m,1.f/60);
			assert(test.impact_count==1);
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
		m.pilots.push_back(std::make_unique<Player>(game.map.physics,game.weapons,Team::Green));
	m.ConfigureTeams(true);
	m.SetParticipants(7);
	auto& driver = *m.pilots[0];
	auto& gunner = *m.pilots[1];
	auto& extra = *m.pilots[2];
	for (auto kind : {VehicleKind::Tank,VehicleKind::Jeep,VehicleKind::Plane,VehicleKind::Bulldozer})
	{
		const int slot = 3;
		const simplegl::Vec3 start{-90.f+30*float(unsigned(kind)),0,0};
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
		rig.attacker = Team::Tan;
		rig.Damage(100);
		const int kills = m.armies[1].kills;
		game.MissionStep(1.f/60);
		assert(driver.controlled<0 && gunner.controlled<0 && m.armies[1].kills==kills+1);
		// Train a fresh passenger for the next independent fixture.
		assert(!m.roster[1].enlisted && !m.roster[3].enlisted);
		m.Deploy(0,{},start,start);
	}
	std::puts("Two-seat driving, turret ownership, promotion, shared knockout and remote bulldozer passed");
}

static void debugControls(Game& game)
{
	auto& m = game.mission;
	SDL_Event key{};
	key.type = SDL_EVENT_KEY_DOWN;
	key.key.scancode = SDL_SCANCODE_F3;
	game.MissionEvent(key);
	assert(!game.debugMenu);
	game.cheats = true;
	game.MissionEvent(key);
	assert(game.debugMenu);
	game.Draw();
	int w,h;
	SDL_GetWindowSize(game.window,&w,&h);
	const auto click = [&](simplegl::Vec2 p) {
		SDL_Event e{};
		e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
		e.button.button = SDL_BUTTON_LEFT;
		e.button.x = p.x*float(w)/game.Width();
		e.button.y = p.y*float(h)/640;
		game.MissionEvent(e);
		e.type = SDL_EVENT_MOUSE_BUTTON_UP;
		game.MissionEvent(e);
	};
	click({96,432});
	assert(m.armies[0].plastik==900);
	for (int i=0;i<7;++i)
	{
		click({96,166+44.f*float(i%6)});
		const auto cursor = game.Project({-70.f+20*float(i),0,0});
		click(cursor);
		click(cursor);
		assert(m.armies[0].strength==4+i);
		if (i>0 && i<5) assert(m.roster[3+i].tank->crew[0]==&m.roster[3+i]);
	}
	assert(m.armies[0].plastik==900);
	game.MissionEvent(key);
	assert(!game.debugMenu);
	for (int i=3;i<=8;++i)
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
			path.previous = path.position = {155,0,0};
			game.lookYaw = -1.5707963f;
			game.lookPitch = 0;
			const auto wall = game.Camera(1);
			assert(wall.eye.x>155 && wall.eye.x<160 && wall.direction.y<-.5f);
			game.Draw();
		}
		game.ToggleControl();
	}
	std::puts("Opt-in debug menu, PLASTIK, deployment and chase cameras passed");
}

static void cameraControls(Game& game)
{
	auto& camera = game.strategy;
	for (float yaw : {-3.f,-.81f,0.f,1.47f,3.f})
	for (float pitch : {.54f,1.f,1.47f})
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
	const auto home = Map::Headquarters(Team::Green);
	const simplegl::Vec3 foundation{-127,0,99};
	assert(!barracks.built && green.plastik==400 && !m.Build(0,foundation,Structure::Barracks));
	click(game.Project(Map::Headquarters(Team::Tan)));
	assert(!game.selectedSite);
	click(game.Project(home));
	assert(game.selectedSite==Facility::HQ && game.ActionCount()==1);
	game.MissionEvent(r);
	assert(green.plastik==400);
	click({game.Width()/2,600});
	assert(green.plastik==350 && green.sites[3].production==12);
	for (int t=0;t<745;++t) game.MissionStep(1.f/60);
	game.SelectGroup(64,false);
	auto& dozer = m.roster[3];
	assert(dozer.selected && dozer.tank && dozer.tank->Builder());
	assert(!dozer.tank->crew[0] && dozer.soldier->parked);
	assert(!dozer.tank->AimCannon(0,0,true,false));
	// Exercise the actual builder steering on clear ground and around a book.
	auto path = dozer.tank->patrol;
	path.position = {-120,0,0};
	int diagonal = 0;
	for (simplegl::Vec3 goal : {simplegl::Vec3{-90,0,20}, {-24,0,44}})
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
			if (goal.x==-90) assert(tick<240);
		}
		assert(path.position==goal && diagonal>185);
	}
	for (const auto mode : {0,1,6,7,8})
	{
		game.CommandAction(mode);
		game.mouse = game.Project(foundation);
		game.Draw();
	}
	game.MissionEvent(r);
	assert(game.rotation==1);
	click(game.Project(foundation)); // Facing off the table. Keep the ghost.
	assert(!dozer.work && game.placement==Game::Placement::Barracks);
	r.key.mod = SDL_KMOD_SHIFT;
	game.MissionEvent(r);
	r.key.mod = 0;
	assert(!game.rotation);
	game.strategy.center = {-130,0,90};
	game.strategy.zoom = 65;
	game.strategy.Orbit(.68f,-.34f);
	click(game.Project(foundation));
	assert(dozer.work && dozer.work->point==Snap(foundation,Structure::Barracks));
	game.strategy = {};
	assert(dozer.work && !barracks.built);
	const auto start = dozer.Position();
	for (int i=0;i<2700 && !barracks.built;++i) game.MissionStep(1.f/60);
	assert(barracks.built && !dozer.work && start!=dozer.Position());
	click(game.Project(foundation));
	assert(game.selectedSite==Facility::Barracks && !dozer.selected);
	const simplegl::Vec3 rally{-90,0,60};
	click(game.Project(rally),SDL_BUTTON_RIGHT);
	game.Train({VehicleKind::Plane});
	assert(!barracks.production);
	game.MissionEvent(r);
	assert(barracks.production==12);
	game.SelectGroup(1,false);
	m.Produce(0,13);
	assert(m.roster[4].order.goal==m.tracks.Position(m.tracks.Index(rally)));
	for (int i=0;i<6;++i) m.Recruit(0);
	assert(barracks.Full());
	for (unsigned side=1;side<4;++side)
		assert(m.armies[side].builders==1 && (m.armies[side].sites[0].built || m.roster[side*Mission::squad+3].work));
	game.SelectGroup(64,false);
	green.plastik=500;
	assert(m.Buy(0,{-130,0,60}));
	game.CommandAction(6);
	r.key.mod = SDL_KMOD_SHIFT;
	game.MissionEvent(r);
	click(game.Project({-126,0,58}));
	assert(dozer.work && dozer.work->turns==3);
	game.OrderAt({-105,0,60});
	assert(!dozer.work && green.plastik==475);
	assert(m.Build(0,{-126,0,58},Structure::Garage));
	SDL_Event del{};
	del.type=SDL_EVENT_KEY_DOWN;
	del.key.scancode=SDL_SCANCODE_DELETE;
	game.MissionEvent(del);
	game.MissionStep(1.f/60);
	assert(!dozer.Alive() && !dozer.work && !green.sites[1].built && green.plastik==475);
	std::puts("HQ, bulldozer travel, construction, production, AI builders, cancellation and builder loss passed");
}

static void factories(Mission& m)
{
	// Set up an established base for tests unrelated to construction.
	assert(!m.Purchase(0,VehicleKind::Tank,{-90,0,78}));
	m.Construct(0,Structure::Garage,{-126,0,58});
	m.Construct(0,Structure::Airfield,{-127,0,99});
	m.Construct(0,Structure::Barracks,{-150,0,40});
	m.RefreshRoutes();
	m.armies[0].plastik=100;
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
	jeep.Draw({game.scene,view,eye,{},1,{},game.mission.Local().weapon_view,0});
	game.renderer.read_pixels(pixels);
	game.renderer.end();
	return pixels;
}

static void vehicleShop(Game& game)
{
	auto& m = game.mission;
	auto& force = m.armies[0];
	factories(m);
	const simplegl::Vec3 rally{-80,0,78};
	assert(m.Purchase(0,VehicleKind::Plane,rally,true));
	assert(!m.Purchase(0,VehicleKind::Jeep,Map::Headquarters(Team::Green)));
	assert(!m.Purchase(0,VehicleKind::Jeep,{161,0,0}));
	assert(force.plastik==100 && !force.sites[0].production && game.map.tanks.empty());
	force.plastik=1000;
	for (unsigned type=0; type<4; ++type)
	{
		const int before = force.plastik;
		assert(m.Purchase(0,VehicleKind(type),rally));
		assert(force.plastik==before-fleet[type].price);
		m.Produce(0,15);
		assert(game.map.tanks.size()==type);
		m.Produce(0,10);
		if (type%2)
		{
			// An occupied exit delays delivery without charging a second time.
			assert(force.sites[type/2+1].production>0 && game.map.tanks.size()==type);
			auto& path = game.map.tanks.back().actor->patrol;
			path.position = path.previous = path.target = {-90,0,20*float(type)};
			const auto& moved = game.map.tanks.back();
			game.map.physics.set_kinematic_pose(moved.hull,path.position,0);
			game.map.physics.set_kinematic_pose(moved.turret,path.position,0);
			m.Produce(0,2);
		}
		auto& member = m.roster[3+type];
		assert(member.Alive() && member.tank && member.tank->crew[0]==&member);
		assert(member.Position()==force.sites[type/2+1].yard && member.tank->kind==VehicleKind(type));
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
		game.ToggleControl(int(3+type));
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
	auto& first = *game.map.tanks[0].actor;
	auto& second = *game.map.tanks[1].actor;
	first.Damage(50);
	second.Damage(50);
	m.Tick(1.f/60);
	m.Tick(50);
	assert(!first.armor && !second.armor && force.purchases==2);
	m.Recruit(0);
	m.Produce(0,13);
	assert(force.strength==6 && m.roster[3].Alive() && !m.roster[3].tank);
	for (unsigned side=1;side<4;++side)
	{
		m.armies[side].plastik = 500;
		const auto kind = VehicleKind(side);
		m.Construct(side,SiteType(Structure::Garage)==Factory(kind) ? Structure::Garage : Structure::Airfield,
			{side==1 ? -126.f : 126.f,0,side==3 ? 58.f : -58.f});
		m.RefreshRoutes();
		assert(m.Reinforce(int(side)));
		m.Produce(side,25);
		assert(m.armies[side].purchases==1 && m.roster[side*Mission::squad+3].tank);
	}
	game.Draw();
	std::puts("vehicle queues, prices, blocked exit, crews, seats, AI orders and recruitment passed");
}

static void arsenalChecks(Game& game)
{
	auto& map = game.map;
	auto& m = game.mission;
	auto* victim = map.units[Mission::squad+1];
	const auto impact = [&](Weapon id, simplegl::Vec3 origin, simplegl::Vec3 axis) {
		ShotEffects shots;
		shots.Add({origin,axis,Team::Green,false,id});
		for (int tick=0; tick<360; ++tick)
		{
			shots.Update(m,1.f/60);
			if (shots.impact_count) return shots.impacts[0].position;
		}
		assert(false);
		return simplegl::Vec3{};
	};
	const auto grenade = impact(Weapon::Frag,{0,1,0},{.8f,.6f,0});
	const auto mortar = impact(Weapon::Mortar,{0,1,0},{.6f,.8f,0});
	assert(grenade.x>24 && grenade.x<32 && mortar.x>75 && mortar.x<90);
	const auto fire = impact(Weapon::Flame,{0,1,0},{1,0,0});
	assert(std::abs(fire.x-14)<.1f);
	victim->character.respawn({7,0,0});
	auto* friendly = map.units[1];
	friendly->character.respawn({7,0,1});
	impact(Weapon::Bazooka,{0,1,0},{1,0,0});
	assert(victim->health==0 && friendly->health==ArmyMen::full_health);
	game.MissionStep(1.f/60);
	assert(m.armies[0].kills==1 && m.armies[0].plastik==403);

	factories(m);
	m.armies[0].plastik=999;
	for (int i : {3,4,5})
	{
		assert(m.Purchase(0,VehicleKind(i-2),{-90,0,78}));
		m.Produce(0,25);
		game.ToggleControl(i);
		assert(game.vehicle && game.vehicle==map.tanks[unsigned(i-3)].actor);
		const auto start = game.vehicle->patrol.position;
		m.Local().buttons = Player::ForwardKey;
		for (int tick=0; tick<130; ++tick) game.DriveTank(m.Local(),*game.vehicle,1.f/60);
		const auto now = game.vehicle->patrol.position;
		assert(now.x>start.x+10);
		if (i!=3)
		{
			assert(now.y>=game.vehicle->spec.altitude);
			m.Board(m.Local());
			assert(game.mission.Local().mounted);
		}
		game.Draw();
		game.ToggleControl();
	}
	auto* heli = map.tanks[1].actor;
	auto* plane = map.tanks[2].actor;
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

static void destruction(Game& game)
{
	auto& map = game.map;
	factories(game.mission);
	assert(game.mission.Purchase(0,VehicleKind::Tank,{-90,0,78}));
	game.mission.Produce(0,25);
	map.debrisRandom.seed(177);
	auto* tank = map.tanks.front().actor;
	auto* victim = map.units[1];
	victim->character.respawn({-45,0,-6});
	victim->health = 1;
	game.shot_effects.Add({{-46,1,-6},{1,0,0},Team::Tan});
	tank->Damage(20);
	game.MissionStep(1.f/60);
	assert(!victim->health && map.remains.size()==2 && tank->wrecked);
	assert(!map.physics.cast_ray(tank->patrol.start+simplegl::Vec3{0,6,0},{0,-5,0}));
	assert(map.remains.front().vehicle);
	game.strategy.center = {-51,0,-3};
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
	assert(!body.bodies && !wreck.bodies);
	const auto hip = body.Pose(0,1);
	for (auto& pose : body.transforms)
		for (float value : pose.values) assert(std::isfinite(value));
	for (int i=Remains::freeze; i<Remains::fade; ++i) map.Step(game.mission.pilots);
	assert(body.Dissolve()==0 && body.Pose(0,1).values==hip.values);
	for (int i=0;i<90;++i) map.Step(game.mission.pilots);
	assert(body.Dissolve()==0.5f && wreck.Dissolve()==0.5f);
	game.Draw();
	for (int i=0;i<90;++i) map.Step(game.mission.pilots);
	assert(map.remains.empty());
	game.Draw();
	std::puts("death, launch, terrain collisions, freeze and fade passed");
}

// Four full teams can produce 2,560 debris bodies in a single tick.
static void fullArmies(Game& game)
{
	auto& m = game.mission;
	for (unsigned side=0;side<4;++side)
	{
		const float x = side<2 ? -1.f : 1.f;
		const float z = side==0 || side==3 ? 1.f : -1.f;
		for (int i=3;i<Mission::squad;++i)
		{
			const simplegl::Vec3 at{x*(98.f+float(i%8)*3),0,z*(20.f+float(i/8)*4)};
			m.Deploy(side,{},at,at);
		}
		assert(m.armies[side].strength==64 && !m.armies[side].HasSlot());
	}
	game.Draw();
	const auto start = SDL_GetTicksNS();
	for (int i=0;i<60;++i) game.MissionStep(1.f/60);
	const auto elapsed = SDL_GetTicksNS()-start;
	for (unsigned side=0;side<4;++side) m.KillSelected(side,~0ULL);
	for (int i=0;i<5;++i) game.MissionStep(1.f/60);
	assert(game.map.remains.size()==256);
	game.Draw();
	std::printf("Four full teams and simultaneous losses passed, %.2f ms per live tick\n",double(elapsed)/6e7);
}

// Reproduce a command from two sides of the desk, with a book in each path.
static void formation(Game& game)
{
	auto& m = game.mission;
	auto& grid = game.map.navigation;
	for (int i=0;i<41;++i)
	{
		const simplegl::Vec3 p{(i<23 ? -1.f : 1.f)*(82+float(i%6)*3),0,54+float(i%5)*3};
		if (i>=3) m.Deploy(0,{},p,p);
		else m.roster[unsigned(i)].soldier->character.respawn(p);
	}
	game.SelectGroup(0,false);
	game.OrderAt({-12,0,0});
	game.Draw();
	for (int tick=0;tick<6;++tick) game.MissionStep(1.f/60);
	assert(grid.fields.size()==1);
	int arrived = 0;
	for (int tick=6;tick<3000;++tick)
	{
		game.MissionStep(1.f/60);
		if (tick%30) continue;
		arrived = 0;
		for (unsigned i=0;i<41;++i)
		{
			const auto delta = m.roster[i].Position()-m.roster[i].order.goal;
			if (simplegl::dot(delta,delta)<1.f) ++arrived;
		}
		if (arrived==41) break;
	}
	if (arrived!=41)
		for (unsigned i=0;i<41;++i)
		{
			const auto p = m.roster[i].Position(), goal = m.roster[i].order.goal;
			if (std::hypot(p.x-goal.x,p.z-goal.z)>1)
				std::fprintf(stderr,"Unit %u at %.1f %.1f expected %.1f %.1f\n",i,p.x,p.z,goal.x,goal.z);
		}
	assert(arrived==41);
	game.Draw();
	// Orders over a book snap to the closest free cell and split routes
	// where cover would prevent the final approach.
	game.OrderAt({-56,0,-36});
	for (unsigned i=0;i<41;++i)
	{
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
	for (int i=3;i<63;++i)
	{
		const simplegl::Vec3 at{-110.f+3*float(i%10),0,5.f*float(i/10)};
		m.Deploy(0,{},at,at);
	}
	m.Recruit(0);
	assert(!green.HasSlot() && !m.Purchase(0,VehicleKind::Tank,{-90,0,78}));
	m.Produce(0,13);
	assert(green.strength==64 && !green.HasSlot());
	game.SelectGroup(0,false);
	game.OrderAt({-90,0,0});
	assert(m.roster[63].order.commanded && !m.roster[64].order.commanded);
	game.Draw();
	for (auto& u : m.roster) u.selected=false;
	m.roster[63].selected=true;
	game.Submit({Action::Delete});
	game.MissionStep(1.f/60);
	assert(!m.roster[63].enlisted && green.strength==63 && green.HasSlot());
	m.Tick(60);
	assert(!m.roster[63].Alive() && !m.roster[63].soldier->Active());

	// Sarge is the only survivor of this wreck, returning on foot even
	// without a barracks. His place stays reserved for the entire wait.
	const simplegl::Vec3 yard{-96,0,-40};
	m.Deploy(0,{VehicleKind::Jeep},yard,yard);
	auto& jeep = *m.roster[63].tank;
	m.Take(m.Local(),0);
	m.Local().character.respawn(yard+simplegl::Vec3{0,0,5});
	m.Board(m.Local());
	assert(m.Local().mounted);
	m.DamageBuilding(green.sites[0].building,999);
	jeep.Damage(100);
	game.MissionStep(1.f/60);
	assert(green.strength==62 && green.sargeWait>0 && m.Strategic());
	m.Deploy(0,{},yard,yard);
	assert(!green.HasSlot());
	m.Tick(29);
	assert(!m.roster[0].Alive());
	m.Tick(2);
	assert(green.strength==64 && m.roster[0].Alive() && !m.roster[0].tank);
	assert(!jeep.armor && m.roster[0].soldier->health==12 && m.roster[0].soldier->equipped_weapon==Weapon::M60);

	auto& tan = m.armies[1];
	auto& captain = *m.roster[Mission::squad].soldier;
	captain.Kill();
	game.MissionStep(1.f/60);
	assert(tan.sargeWait>0);
	m.map.flags[0].carrier = Mission::squad+1;
	m.map.flags[1].carrier = 2;
	tan.score=7;
	m.DamageBuilding(tan.sites[3].building,999);
	m.Tick(60);
	assert(!captain.Active() && !tan.sargeWait && !tan.strength && !tan.plastik);
	assert(!m.map.flags[0].carrier && !m.map.flags[1].carrier);
	for (auto owner : m.owners) assert(owner!=1);
	for (const auto& b : m.buildings) assert(b.side!=1 || !b.health);
	for (const auto& site : tan.sites) assert(!site.built && site.queue.empty());
	for (unsigned i=2;i<4;++i) m.DamageBuilding(m.armies[i].sites[3].building,999);
	game.MissionStep(1.f/60);
	assert(m.phase==Mission::Phase::Victory);
	game.Draw();
	std::puts("64 slots, queue reservations, permanent loss, Sarge, HQ elimination and last team victory passed");
}

int main(int argc, char** argv)
{
	Game game({},true);
	assert(!game.music && game.gunshot.clear.empty() && game.impacts[0].clear.empty());
	auto& m = game.mission;
	m.phase = Mission::Phase::Live;
	game.map.rifle_random.seed(100);
	if (argc==1)
	{
		checks(game);
		return 0;
	}
	if (std::string_view(argv[1])=="defenses") { defenses(game); return 0; }
	if (std::string_view(argv[1])=="manual") { manualDefenses(game); return 0; }
	if (std::string_view(argv[1])=="sights") { vehicleSights(game); return 0; }
	if (std::string_view(argv[1])=="formation") { formation(game); return 0; }
	if (std::string_view(argv[1])=="full") { fullArmies(game); return 0; }
	if (std::string_view(argv[1])=="limits") { limits(game); return 0; }
	if (std::string_view(argv[1])=="crew") { sharedSeats(game); return 0; }
	if (std::string_view(argv[1])=="debug") { debugControls(game); return 0; }
	if (std::string_view(argv[1])=="camera") { cameraControls(game); return 0; }
	if (std::string_view(argv[1])=="colors") { teamColors(game); return 0; }
	if (std::string_view(argv[1])=="demolition") { demolition(game); return 0; }
	if (std::string_view(argv[1])=="controls") { barracksControls(game); return 0; }
	if (std::string_view(argv[1])=="shop") { vehicleShop(game); return 0; }
	if (std::string_view(argv[1])=="arsenal") { arsenalChecks(game); return 0; }
	if (std::string_view(argv[1])=="destruction") { destruction(game); return 0; }
	if (std::string_view(argv[1])=="traffic")
	{
		m.armies[0].plastik=300;
		m.Construct(0,Structure::Garage,{-126,0,58});
		m.Construct(0,Structure::Barracks,{-150,0,40});
		m.RefreshRoutes();
		assert(m.Purchase(0,VehicleKind::Tank,{-90,0,78}));
		m.Produce(0,25);
		m.Recruit(0);
		m.Produce(0,13);
		auto& tank = *m.roster[3].tank;
		tank.patrol.previous = tank.patrol.position = tank.patrol.target = {-119,0,94};
		m.roster[3].order = {tank.patrol.position};
		tank.wrecked = true;
		game.map.UpdateCollisions();
		// Keep combat away from the route so casualties cannot mask a blockage.
		for (unsigned i=Mission::squad; i<m.roster.size(); ++i)
			m.roster[i].order = {m.roster[i].Position()};
		game.SelectGroup(1,false);
		for (int i=1; i<=2; ++i)
			m.roster[unsigned(i)].soldier->character.respawn({-132,0,90+float(i)*2});
		game.OrderAt({-86,0,94});
		const auto guard = m.roster[3].order.goal;
		float clearance = 0;
		for (int tick=0; tick<1100; ++tick)
		{
			game.MissionStep(1.f/60);
			clearance = std::max(clearance,std::abs(m.Position(3).z-guard.z));
		}
		assert(clearance>7 && m.roster[3].order.goal==guard);
		assert(!m.roster[3].order.yieldUntil && std::abs(m.Position(3).z-guard.z)<1);
		for (int i=1; i<=2; ++i)
		{
			const auto gap = m.Position(i)-m.roster[unsigned(i)].order.goal;
			assert(simplegl::dot(gap,gap)<1);
		}
		game.Draw();

		// Recreate a queue on foot. A fresh order must cancel the sidestep.
		auto& blocker = m.roster[4];
		m.roster[1].soldier->character.respawn({-23.5f,0,-2});
		m.roster[1].order = {{-16,0,-2}};
		blocker.order = {{-22,0,-2}};
		blocker.soldier->character.respawn(blocker.order.goal);
		blocker.selected = true;
		m.ClearLane(1,{1,0,0});
		assert(!blocker.order.yieldUntil);
		blocker.selected = false;
		m.ClearLane(1,{1,0,0});
		assert(blocker.order.yieldUntil>m.ticks);
		game.SelectGroup(2,false);
		game.OrderAt({-36,0,0});
		assert(!blocker.order.yieldUntil);
		std::puts("squad passage, tank return, infantry yield, selection and command priority passed");
		return 0;
	}
	const bool attack = std::string_view(argv[1])=="attack";
	while (!m.Finished())
	{
		if (attack && m.ticks%300 == 0)
		{
			auto& army = m.armies[0];
			if (!army.builders && army.sites[3].built && army.sites[3].queue.empty())
				m.Purchase(0,VehicleKind::Bulldozer,army.sites[3].rally);
			else if (!army.sites[0].built)
			{
				game.SelectGroup(64,false);
				m.Build(0,{-127,0,99},Structure::Barracks);
			}
			else if (army.strength < 12 && !army.sites[0].production) m.Recruit(0);
			else if (!army.boost) m.Supply(0);
			for (unsigned i=0; i<Mission::squad; ++i)
			{
				auto& u = m.roster[i];
				if (!i || !u.enlisted || u.tank || m.Carrying(int(i))) continue;
				for (auto& member : m.roster) member.selected=false;
				u.selected=true;
				auto goal = game.map.flags[i==6 ? 0 : i==2 || i==8 || i==4 ? 3 : 1].home;
				if (u.tank) goal.x += goal.x<0 ? 14.f : -14.f;
				game.OrderAt(goal);
			}
		}
		game.MissionStep(1.f/60);
		if (m.ticks%3600 == 0 || m.Finished())
		{
			std::printf("%d sec",m.ticks/60);
			for (auto& team : m.armies)
				std::printf("  score %d kills %d units %d vehicles %d",team.score,team.kills,team.strength,team.purchases);
			for (auto& flag : game.map.flags) std::printf("  carrier %d",flag.carrier ? int(*flag.carrier) : -1);
			std::puts("");
			std::fflush(stdout);
		}
	}
	assert(m.Finished() && m.ticks<=Mission::limit*60);
}
