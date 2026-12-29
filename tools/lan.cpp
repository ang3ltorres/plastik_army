// Exercise actual UDP delivery and fixed ticks without waiting for vsync.
#include "game.hpp"
#include "plastik.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>

static void Commands(Game& game)
{
	auto& m = game.mission;
	const auto first = game.First();
	const auto home = game.map.Home(m.Side());
	const auto forward = Front(game.map.Facing(m.Side(),0));
	const auto right = Front(game.map.Facing(m.Side(),1));
	const auto construct = [&](Structure type, Action action=Action::Build) {
		game.SelectGroup(7);
		for (float z : {12.f,20.f,4.f,-20.f})
			for (float x : {-12.f,12.f,-8.f,8.f})
			{
				const auto p = Snap(home+right*x+forward*z,type);
				if (!m.Build(int(m.Side()),p,type,true)) continue;
				game.Submit({action,int(type),0,0,p.x,p.z});
				return;
			}
		assert(false && "No legal construction site");
	};
	assert(m.PlayerRole(m.localSlot)==Role::Solo);
	switch (m.ticks)
	{
	case 20:
		{
			const int hq = int(m.armies[m.Side()].Site(Facility::HQ).building);
			game.Submit({Action::Train,int(VehicleKind::Bulldozer),hq});
			game.Submit({Action::Train,int(VehicleKind::Truck),hq});
			game.Submit({Action::Cancel,int(VehicleKind::Truck),hq});
		}
		// A commander cannot possess another team or demolish its depot.
		game.Submit({Action::Take,(first+Mission::teamSize)%int(m.roster.size())});
		game.Submit({Action::Demolish,int((m.Side()+1)%4)});
		break;
	case 150:
		assert(m.armies[m.Side()].Site(Facility::HQ).queue.size()==1);
		assert(m.Strategic());
		game.ToggleControl(first);
		break;
	case 270:
		assert(m.roster[unsigned(first)].pilot);
		if (m.Local().InControl())
		{
			game.Submit({Action::Signal,int(FieldOrder::Follow),first,UnitMask::One(1)});
			game.Submit({Action::Input,Player::ForwardKey,-1,0,m.Local().yaw,0});
			game.Submit({Action::Shoot});
		}
		break;
	case 420:
		assert(m.roster[unsigned(first)].Actor().rounds==Spec(Weapon::Sidearm).capacity-1);
		assert(m.roster[unsigned(first+1)].order.escort==first);
		if (m.Local().InControl())
			game.Submit({Action::Signal,int(FieldOrder::Hold),first,UnitMask::One(1)});
		game.Submit({Action::Release});
		break;
	case 1500:
		assert(m.Strategic() && m.armies[m.Side()].builders==1);
		assert(m.roster[unsigned(first+1)].order.hold);
		assert(m.roster[unsigned(first+4)].autoRepair);
		{
			construct(Structure::Barracks);
			game.Submit({Action::AutoRepair,0});
		}
		break;
	case 1590:
		assert(!m.roster[unsigned(first+4)].autoRepair && m.roster[unsigned(first+4)].work);
		assert(m.projects.size()==4);
		{
			game.Submit({Action::Hold});
			for (const auto& [id,job] : m.projects)
				if (job.side!=m.Side()) game.Submit({Action::CancelSite,id});
		}
		break;
	case 1690:
		assert(m.projects.size()==4 && !m.roster[unsigned(first+4)].work);
		{
			game.SelectGroup(7);
			for (const auto& [id,job] : m.projects)
				if (job.side==m.Side()) game.Submit({Action::Assist,id});
			construct(Structure::Wall,Action::QueueBuild);
			game.Submit({Action::AutoRepair,1});
		}
		break;
	case 1720:
	{
		const auto& dozer = m.roster[unsigned(first+4)];
		assert(dozer.autoRepair && dozer.work && m.projects.at(dozer.work).type==Structure::Barracks);
		assert(dozer.buildQueue.size()==1 && m.projects.at(dozer.buildQueue.front()).type==Structure::Wall);
		// Green replaces its queue but leaves the paid wall for automatic help.
		if (!m.Side()) game.Submit({Action::Assist,dozer.work});
		else game.Submit({Action::CancelSite,dozer.buildQueue.front()});
		break;
	}
	case 2250:
		// Inject the same incoming fire on every peer. The next checksum
		// covers the lost work before the barracks finish and train troops.
		assert(m.roster[4].buildQueue.empty());
		assert(std::ranges::count_if(m.projects,[](const auto& entry) {
			return entry.second.type==Structure::Barracks;
		})==4);
		for (const auto& [id,job] : m.projects)
		{
			if (job.type==Structure::Wall)
			{
				assert(job.side==0 && (job.assigned || job.Started()));
				continue;
			}
			assert(job.type==Structure::Barracks && !job.assigned && job.building>=0 && job.Health()>2);
			const auto& foundation = m.buildings[unsigned(job.building)];
			const int before = foundation.health;
			m.Strike(Team((job.side+1)%4),foundation.body,job.point,2,0);
			assert(job.Health()==before-2 && foundation.health==job.Health());
		}
		break;
	case 3300:
		assert(std::ranges::any_of(m.buildings,[](const auto& b) {
			return b.side==0 && b.type==Structure::Wall && b.Ready();
		}));
		assert(m.projects.empty());
		assert(m.armies[m.Side()].sites[0].built);
		{
			auto& army = m.armies[m.Side()];
			game.Submit({Action::Train,-1,int(army.Site(Facility::Barracks).building)});
			// The second click must never skip a tier, even after a late delivery.
			game.Submit({Action::Train,Recruitment::hq2Code,int(army.Headquarters().building)});
			game.Submit({Action::Train,Recruitment::hq2Code,int(army.Headquarters().building)});
		}
		break;
	case 3440:
		construct(Structure::Barracks);
		break;
	case 5780:
	{
		const auto& sites = m.armies[m.Side()].sites;
		assert(sites.size()==5 && sites.back().built && sites.back().type==Facility::Barracks);
		game.Submit({Action::Train,-1,int(sites.back().building)});
		break;
	}
	case 5900:
		assert(m.armies[m.Side()].HQLevel()==2);
		assert(m.armies[m.Side()].sites.back().queue.size()==1);
		assert(m.armies[m.Side()].sites.front().queue.empty());
		{
			construct(m.Side()==0 ? Structure::Turret : m.Side()==1 ? Structure::Tower : Structure::Pillbox);
		}
		{
			// One client issues several orders before the host advances a tick.
			// Only the barracks can train, but all three share the rally.
			const auto& sites = m.armies[m.Side()].sites;
			game.factories = {&sites.front(),&sites.back(),&sites[3]};
			game.FactoryOrder(Action::Rally,int(Facility::Barracks),home+forward*42);
			game.Train({});
			game.Train({});
			game.FactoryOrder(Action::Cancel,-1);
			game.FactoryOrder(Action::Reinforce,first);
			game.factories = {&sites.back()};
			game.FactoryOrder(Action::AttackRally,int(Facility::Barracks),home+forward*42);
		}
		break;
	case 6060:
	{
		const auto& sites = m.armies[m.Side()].sites;
		assert(sites.front().queue.size()==1 && sites.back().queue.size()==1 && sites[3].queue.empty());
		assert(sites.front().rally==sites.back().rally && sites[3].rally==sites.front().rally);
		assert(sites.front().rallyLeader==first && !sites.front().attackRally);
		assert(sites.back().rallyLeader<0 && sites.back().attackRally);
		assert(sites[3].rallyLeader<0 && !sites[3].attackRally);
		{
			game.factories = {&sites.front(),&sites.back()};
			game.FactoryOrder(Action::Rally,int(Facility::Barracks),home+forward*42);
		}
		break;
	}
	case 6140:
		{
			// Queue a diagonal behind the defense under construction. In
			// the four home frames this exercises all signed drag deltas.
			game.SelectGroup(7);
			const auto delta = (right+forward)*2;
			for (float x : {24.f,-24.f,32.f,-32.f})
			{
				const auto start = Snap(home+right*x+forward*24,Structure::Wall);
				const auto job = m.PlanWall(m.Side(),start,start+delta*cellSize);
				if (job.sections!=3 || !m.Build(job,true)) continue;
				game.Submit({Action::QueueWall,int(delta.x),int(delta.z),0,start.x,start.z});
				return;
			}
			assert(false && "No site for the diagonal");
		}
		break;
	case 6260:
		assert(std::ranges::any_of(m.projects,[&](const auto& entry) {
			const auto& job = entry.second;
			return job.side==m.Side() && job.type==Structure::Wall && job.wallPath.size()==3 &&
				Snap(job.wallPath.back(),job.type)-Snap(job.wallPath.front(),job.type)==(right+forward)*(2*cellSize);
		}));
		break;
	case 9060:
	{
		const auto wall = std::ranges::find_if(m.buildings,[&](const auto& b) {
			return unsigned(b.side)==m.Side() && b.Ready() && b.type==Structure::Wall &&
				(b.wall==0x22 || b.wall==0x88) && m.FindDoorSite(m.Side(),b.point);
		});
		assert(wall!=m.buildings.end());
		{
			game.SelectGroup(7);
			assert(m.Build(int(m.Side()),wall->point,Structure::Door,true));
			game.Submit({Action::Build,int(Structure::Door),0,0,wall->point.x,wall->point.z});
		}
		const auto site = std::ranges::find_if(m.buildings,[&](const auto& b) {
			return b.health && unsigned(b.side)==m.Side() && Defense(b.type);
		});
		assert(site!=m.buildings.end());
		// A solo commander may also crew a defense.
		game.Submit({Action::TakeDefense,int(site-m.buildings.begin())});
		break;
	}
	case 9160:
		assert(std::ranges::any_of(m.projects,[&](const auto& pair) {
			return pair.second.side==m.Side() && pair.second.type==Structure::Door;
		}));
		assert(bool(m.pilots[m.Side()]->defense)!=bool(m.pilots[m.Side()+4]->defense));
		if (m.Local().defense) game.Submit({Action::Input,Player::Aim|Player::Fire,-1,0,0,.48f});
		break;
	case 9270:
		if (const auto* gun = m.LocalDefense())
		{
			assert(gun->gunner==&m.Local() && gun->nextShot>=m.ticks && game.UsingOptic());
			game.Submit({Action::Release});
		}
		break;
	case 9380:
		assert(m.Strategic() && !m.pilots[m.Side()]->defense && !m.pilots[m.Side()+4]->defense);
		break;
	case 9400:
		// Losing the host's HQ must leave the shared clock running.
		if (!m.localSlot) game.Submit({Action::Demolish,int(m.armies[0].sites[3].building)});
		break;
	case 9590:
		// A remote opponent attempts to sell Tan's working line.
		if (m.Side()==2) game.Submit({Action::Melt,int(m.armies[1].sites[0].building)});
		break;
	case 9700:
		// Repeat the refund request. Only one can succeed.
		assert(m.armies[1].sites[0].built);
		if (m.Side()==1) for (int n=0;n<2;++n) game.Submit({Action::Melt,int(m.armies[1].sites[0].building)});
		break;
	case 9850:
		assert(!m.armies[1].sites[0].built);
		assert(m.doors.size()==3);
		for (const auto& [index,door] : m.doors)
		{
			const auto& gate = m.buildings[index];
			assert(gate.side && gate.Ready() && gate.door==&door && gate.facing%2);
		}
		break;
	case 4250:
		assert(m.armies[m.Side()].strength==6 && m.armies[m.Side()].delivered>0);
		{
			game.SelectGroup(1);
			game.OrderAt(home+forward*48);
		}
		break;
	}
}

// Seven field players and one remote commander co-operate against two
// different bots. Intentionally bypass Submit to exercise host authority.
static void CrewCommands(Game& game)
{
	auto& m = game.mission;
	auto& lan = game.multiplayer;
	const auto slot = m.localSlot;
	if (m.ticks==0)
	{
		assert(m.participants==255 && m.Side()==0 && m.armies[3].eliminated);
		assert(m.armies[0].plastik==3750 && m.armies[0].energy==1200);
		assert(m.Skill(1)==Difficulty::VeryEasy && m.Skill(2)==Difficulty::Hard);
		assert(std::ranges::equal(m.map.starts,std::span(m.setup.starts).first(m.map.starts.size())) && std::string(teamNames[0])=="Purple");
		for (unsigned i=0;i<8;++i)
		{
			assert(m.PlayerRole(i)==(i==7 ? Role::Commander : Role::Soldier));
			assert(m.pilots[i]->InControl()==(i!=7));
			if (i!=7) assert(m.roster[unsigned(m.pilots[i]->controlled)].pilot==m.pilots[i].get());
		}
		const simplegl::Vec3 at{0,0,90};
		game.map.SpawnVehicle(Team::Green,VehicleKind::Huey,at);
		for (int i=0;i<4;++i)
			m.pilots[unsigned(i)]->character.respawn(at+simplegl::Vec3{2*float(i)-3,0,5});
	}
	if (m.ticks==15)
	{
		if (slot==7)
		{
			game.Submit({Action::Mark,1,-1,{},47,-34});
			game.Submit({Action::Train,int(VehicleKind::Bulldozer),int(m.armies[0].Headquarters().building)});
		}
		else
		{
			lan.Submit({Action::Demolish,int(m.armies[0].Headquarters().building)});
		}
	}
	if (slot==7 && m.ticks==30) game.Submit({Action::Take,7});
	// The commander can replace seat six. It stays in RTS and cannot
	// steal the same unit back until the commander has released it.
	if (m.ticks==100)
	{
		assert(m.pilots[7]->controlled==7 && !m.pilots[6]->InControl());
		assert(m.TeamMarker() && *m.TeamMarker()==m.map.yard.Surface({47,0,-34}));
		if (slot==6) game.Submit({Action::Take,7});
		else if (slot==7) game.Submit({Action::Mark,1,-1,{},-13,21}); // In first person.
	}
	if (m.ticks==180)
	{
		assert(m.pilots[7]->controlled==7 && !m.pilots[6]->InControl());
		assert(m.TeamMarker() && *m.TeamMarker()==m.map.yard.Surface({-13,0,21}));
		if (slot==7) game.Submit({Action::Release});
		else lan.Submit({Action::Mark,0}); // Bypass the UI to exercise remote authority.
	}
	if (m.ticks==260)
	{
		assert(m.TeamMarker() && *m.TeamMarker()==m.map.yard.Surface({-13,0,21}));
		if (slot==7) game.Submit({Action::Mark,0});
	}
	if (m.ticks==350) assert(!m.TeamMarker());
	if (slot==6 && m.ticks==270) game.Submit({Action::Take,7});
	if (slot==5 && m.ticks==310) game.Submit({Action::Release});
	if (m.ticks==410)
	{
		assert(!m.pilots[5]->InControl() && m.pilots[6]->controlled==7);
		if (slot==5) game.Submit({Action::Take,6});
	}
	if (slot<4 && m.ticks==100+int(slot)*100) game.Submit({Action::Board});
	if (m.ticks==520)
	{
		assert(!m.armies[0].eliminated && m.armies[0].Headquarters().queue.size()==1);
		assert(!m.pilots[7]->InControl());
		for (unsigned i=0;i<7;++i) assert(m.pilots[i]->InControl());
		auto* heli = m.roster[0].tank;
		assert(heli && heli->kind==VehicleKind::Huey);
		for (unsigned i=0;i<4;++i) assert(heli->crew[i]->pilot==m.pilots[i].get());
		if (slot==1) game.Submit({Action::Shoot});
	}
	if (m.ticks==640)
	{
		assert(m.roster[0].tank->shells<m.roster[0].tank->spec.capacity);
		if (slot==0) game.Submit({Action::Board});
	}
	if (m.ticks==800)
	{
		assert(!m.pilots[0]->mounted);
		assert(m.roster[1].tank->crew[0]->pilot==m.pilots[1].get());
		if (slot==7) game.Submit({Action::Take,1});
	}
	if (m.ticks==875)
	{
		const auto& seats = m.roster[1].tank->crew;
		assert(!m.pilots[1]->InControl() && seats[0]->pilot==m.pilots[7].get());
		assert(seats[1]->pilot==m.pilots[2].get());
		if (slot==1) assert(!game.vehicle && m.Strategic());
	}
	if (m.ticks==920)
	{
		assert(m.participants==127 && m.PlayerRole(0)==Role::Commander);
		assert(m.pilots[0]->InControl() && !m.pilots[1]->InControl());
		assert(m.roster[1].tank->crew[0]->pilot==m.pilots[2].get());
	}
	if (m.ticks==960)
	{
		const auto at = m.pilots[6]->character.feet()+simplegl::Vec3{2,0,0};
		assert(m.Deploy(0,{},at,at));
		m.pilots[6]->Kill();
	}
	if (m.ticks==970) assert(m.pilots[6]->controlled==8);
	if (m.ticks==1000)
	{
		// A commander can take over manually, but a death must leave
		// the nearer occupied body alone and choose the next free one.
		const auto at = m.pilots[0]->character.feet();
		m.pilots[6]->character.respawn(at+simplegl::Vec3{1,0,0});
		const auto free = at+simplegl::Vec3{3,0,0};
		assert(m.Deploy(0,{},free,free)==&m.roster[7]);
		m.pilots[0]->Kill();
	}
	if (m.ticks==1010)
	{
		assert(m.PlayerRole(0)==Role::Commander && m.pilots[0]->controlled==7);
		assert(m.pilots[6]->controlled==8);
		if (slot==0) game.Submit({Action::Release});
	}
	if (m.ticks==1100) assert(!m.pilots[0]->InControl());
}

// A long-range attack must provoke the same response on both peers.
static void RidgeVolley(Game& game)
{
	auto& m = game.mission;
	const bool host = !game.multiplayer.Client();
	if (host && m.ticks==60) game.Submit({Action::Take,0});
	auto& shooter = *m.pilots[0];
	if (m.ticks==61)
	{
		assert(shooter.controlled==0);
		const bool hose = game.session.level==Battlefield::Hose;
		shooter.character.respawn(m.Ground(hose ? simplegl::Vec3{-94,0,18} : simplegl::Vec3{-102,0,130}));
		if (host) game.Submit({Action::Equip,int(Weapon::Sniper)});
	}
	if (!host || shooter.controlled!=0 || (m.ticks!=75 && m.ticks!=180 && m.ticks!=285)) return;
	const auto& hq = m.buildings[m.armies[2].Headquarters().building];
	const auto d = hq.point+simplegl::Vec3{0,2.2f,0}-shooter.View(1).eye;
	assert(std::hypot(d.x,d.z)>100);
	game.Submit({Action::Input,Player::Aim,-1,0,std::atan2(d.x,-d.z),std::atan2(d.y,std::hypot(d.x,d.z))-.0024f});
	game.Submit({Action::Shoot});
}

// A third peer tries to join after two minutes. The two initial players
// continue without giving away an AI army or streaming any history.
static void CommanderMatch(Game& game)
{
	auto& lan = game.multiplayer;
	auto& m = game.mission;
	constexpr int join = 120*60;
	const auto deadline = SDL_GetTicks()+120000;
	Plastik balance(m);
	bool invited = false, responded = false;
	while (!m.Finished())
	{
		assert(SDL_GetTicks()<deadline && m.ticks<60*60*60);
		lan.Poll(game.session,&m);
		int limit = int(lan.through);
		if (!lan.Client())
		{
			if (m.ticks==join && !invited)
			{
				std::puts("invite");
				std::fflush(stdout);
				invited = true;
			}
			// Keep the handoffs deterministic across different CPU speeds.
			limit = m.ticks+60;
			if (m.ticks<join) limit = std::min(limit,join);
			assert(lan.connected==3);
		}
		while (lan.started && m.ticks<limit && !m.Finished())
		{
			if (m.ticks<300) RidgeVolley(game);
			lan.Step(game);
			assert(m.difficulty==Difficulty::Hard);
			const auto& report = m.commanders[2].contact;
			const auto& shooter = *m.pilots[0];
			if (report.direct && report.enemy==0 && report.units && report.seen &&
				shooter.health<shooter.MaxHealth()) responded = true;
			assert(!m.Human(2));
			if (m.ticks==join) assert(responded && !m.armies[2].eliminated && m.armies[2].delivered>0);
			game.MissionStep(1.f/60);
			balance.Check(m);
		}
		lan.Publish(game.session,unsigned(m.ticks));
		SDL_Delay(1);
	}
	int remote = 0;
	for (const auto& b : m.buildings)
		if (b.type==Structure::Depot && b.side>=2)
		{
			const auto offset = b.point-game.map.Home(unsigned(b.side));
			if (dot(offset,offset)>50*50) remote += b.delivered;
		}
	assert(remote>=100 && m.ticks>join);
	assert(std::ranges::count(m.armies,false,&Force::eliminated)==1);
	for (unsigned i=0;i<4;++i)
		if (!m.armies[i].eliminated)
			std::printf("Conquest %d ticks, team %u won, AI forward income %d PLASTIK\n",m.ticks,i,remote);
	if (!lan.Client())
		while (lan.connected!=1)
		{
			assert(SDL_GetTicks()<deadline);
			lan.Poll(game.session,&m);
			SDL_Delay(1);
		}
}

int main(int argc,char** argv)
{
	MultiplayerOptions options;
	options.mode = argc==1 ? MultiplayerOptions::Mode::Host : MultiplayerOptions::Mode::Join;
	options.address = "127.0.0.1";
	options.port = argc==1 ? 0 : std::uint16_t(std::atoi(argv[1]));
	const bool crew = std::getenv("PLASTIK_TEST_CREW")!=nullptr;
	GameSession session(options,true);
	SDL_Event coach{};
	coach.type = SDL_EVENT_KEY_DOWN;
	coach.key.scancode = SDL_SCANCODE_F12;
	assert(session.MenuEvent(coach) && !session.training);
	const bool hose = std::getenv("PLASTIK_TEST_HOSE")!=nullptr;
	assert(!hose || (std::getenv("PLASTIK_TEST_AI") && !crew));
	auto& lan = session.multiplayer;
	const bool sandbox = std::getenv("PLASTIK_TEST_SANDBOX")!=nullptr;
	assert(!sandbox || (!hose && !crew && !std::getenv("PLASTIK_TEST_AI")));
	const auto level = sandbox ? Battlefield::Sandbox : hose ? Battlefield::Hose : Battlefield::Hill;
	if (lan.Client())
	{
		if (argc==3)
		{
			const auto deadline = SDL_GetTicks()+8000;
			while (!lan.hostLeft && SDL_GetTicks()<deadline)
			{
				lan.Poll(session);
				assert(!lan.welcomed && lan.history.empty());
				SDL_Delay(2);
			}
			assert(lan.hostLeft);
			std::puts("Late join refused before Welcome");
			return 0;
		}
		while (!session.launch) { assert(session.MenuFrame()); SDL_Delay(5); }
		assert(session.level==level);
	}
	else
	{
		session.level = level;
		// Fix the drill layout before deployment and before the first Welcome.
		const bool ai = std::getenv("PLASTIK_TEST_AI");
		lan.seed = sandbox ? 100 : ai ? 731 : 6;
		std::printf("%u\n",unsigned(lan.transport->port()));
		std::fflush(stdout);
		const auto deadline = SDL_GetTicks()+25000;
		while (lan.connected!=(ai ? 3u : crew ? 255u : 15u))
		{
			assert(SDL_GetTicks()<deadline);
			lan.Poll(session);
			lan.Publish(session);
			SDL_Delay(10);
		}
		if (ai) session.difficulty = Difficulty::Hard;
		// Fund one extra depot in the Hill logistics drill. A normal start
		// can end in conquest with the first remote trucks still en route.
		if (ai && !hose) session.setup.plastik = 2500;
		if (crew)
		{
			auto& settings = session.setup;
			settings.teams.fill(0);
			settings.commanders[0] = 7;
			settings.colors = {8,4,5,7,0,1,2,3};
			settings.starts = {0,1,3,2,4,5,6,7};
			settings.bots[1] = 0; settings.bots[2] = 3; settings.bots[3] = MatchSetup::closed; settings.bots[0] = 2;
			settings.plastik = 3750;
			settings.energy = 1200;
		}
		session.StartMatch();
		assert(session.launch);
		lan.Publish(session);
	}
	Game game(session);
	game.MissionEvent(coach);
	assert(!session.training);
	assert(!game.Save() && !game.Load() && !session.save.pending);
	assert(game.Start(lan.seed));
	while (lan.loading) { assert(game.PollLoading()); SDL_Delay(5); }
	auto& m = game.mission;
	// Fill a remote player's roster on every peer. A real LAN order must
	// survive each word boundary, including slot 127, without selecting
	// adjacent units or crossing into Blue's roster.
	constexpr unsigned probes[]{31,32,63,64,95,96,127};
	if (sandbox)
	{
		// Keep the two captains off the group order. A remote player will
		// strike once on a tap and once via the held-input state.
		for (unsigned i=0;i<2;++i)
		{
			const auto p = m.map.yard.Surface({0,0,106.f+1.25f*float(i)});
			auto& captain = m.roster[i*Mission::teamSize];
			captain.soldier->character.respawn(p);
			captain.order = {p};
		}
		m.armies[2].Site(Facility::HQ).level = 2;
		m.armies[3].Site(Facility::HQ).level = 3;
		const auto point = m.Ground(game.map.Home(3)*.88f);
		assert(m.Deploy(3,{.rank=Rank::Radio},point,point));
		const auto minefield = m.Ground(game.map.Home(2)*.72f,true);
		assert(m.Deploy(2,{VehicleKind::Jeep},minefield,minefield));
		const auto field = m.map.yard.Surface(game.map.Home(2)*.91f);
		assert(m.Deploy(2,{VehicleKind::Plane},field,field));
		for (int i=4;i<Mission::teamSize;++i)
		{
			const auto at = m.Ground(game.map.Home(1)*.35f+simplegl::Vec3{float(i%12)*3,0,float(i/12)*3});
			assert(m.Deploy(1,{},at,at));
		}
	}
	if (std::getenv("PLASTIK_TEST_AI"))
	{
		assert(!crew);
		CommanderMatch(game);
		return 0;
	}
	const auto deadline = SDL_GetTicks()+60000;
	const int finish = sandbox ? 3601 : crew ? 1201 : 9901;
	bool boosted = false, banked = false;
	while (m.ticks<finish)
	{
		assert(SDL_GetTicks()<deadline);
		lan.Poll(game.session,&m);
		// The remote commander leaves. Promote the host and commit the
		// handoff at a deterministic tick before advancing any other peer.
		if (crew && m.ticks==900)
		{
			if (m.localSlot==7) return 0;
			if (!lan.Client() && lan.connected==255) { SDL_Delay(2); continue; }
		}
		const auto limit = lan.Client() ? int(lan.through) : std::min(finish,m.ticks+4);
		while (lan.started && m.ticks<limit)
		{
			if (sandbox)
			{
				if (m.localSlot==1)
				{
					if (m.ticks==250) game.Submit({Action::Take,Mission::teamSize});
					if (m.ticks==500)
					{
						game.Submit({Action::Input,0,-1,{},0,0});
						game.Submit({Action::Melee});
					}
					if (m.ticks==800) game.Submit({Action::Input,Player::Melee});
					if (m.ticks==830) game.Submit({Action::Input,0});
					if (m.ticks==990) game.Submit({Action::Release});
					if (m.ticks==2350)
					{
						UnitMask squad;
						for (auto i : probes) squad.Add(i);
						const auto to = game.map.Home(1)*-.55f;
						game.Submit({Action::AttackMove,-1,-1,squad,to.x,to.z});
						game.Submit({Action::QueueMove,-1,-1,squad,to.x*.6f,to.z*.6f});
						game.Submit({Action::QueueAttackMove,-1,-1,squad,0,0});
					}
				}
				// A remote player orders a real radar through the host. All
				// eight peers must resolve the same structure ID and sight.
				if (m.localSlot==3)
				{
					// The request, refund, restart and target all cross the LAN.
					constexpr int id = 3*Mission::teamSize+4;
					if (m.ticks==20) game.Submit({Action::PrepareCall,int(RadioPower::Magnifier),id});
					if (m.ticks==140) game.Submit({Action::CancelCall,int(RadioPower::Magnifier),id});
					if (m.ticks==260) game.Submit({Action::PrepareCall,int(RadioPower::Paratroopers),id});
					if (m.ticks==3140)
					{
						const auto at = m.Position(id);
						game.Submit({Action::LaunchCall,int(RadioPower::Paratroopers),id,{},at.x,at.z});
					}
				}
				if (m.localSlot==2 && m.ticks==60)
					game.Submit({Action::Plant,int(Trap::Tacks),0,UnitMask::One(4)});
				// Drive the minelayer from a remote peer using a partial
				// thumbstick turn. Every peer must see the same burst.
				constexpr int jeep = 2*Mission::teamSize+4;
				if (m.localSlot==2)
				{
					if (m.ticks==380) game.Submit({Action::Take,jeep});
					if (m.ticks==520) game.Submit({Action::Input,int(Player::Stick(.43f,1)|Player::Sprint)});
					if (m.ticks==585) game.Submit({Action::Input,0});
					if (m.ticks==700) game.Submit({Action::Release});
				}
				if (m.ticks>520 && m.ticks<700)
				{
					const auto& d = m.roster[jeep].tank->drive;
					boosted |= d.boosting && d.turn<0 && d.charge<GroundDrive::full;
				}
				// Hand the same commander a fighter. Verify throttle, roll
				// and control transfer with the real network input word.
				constexpr int plane = 2*Mission::teamSize+5;
				if (m.localSlot==2)
				{
					if (m.ticks==2400) game.Submit({Action::Take,plane});
					if (m.ticks==2500) game.Submit({Action::Input,int(Player::Stick(-.55f,1))});
					if (m.ticks==2710) game.Submit({Action::Input,0});
					if (m.ticks==2820) game.Submit({Action::Release});
				}
				if (m.ticks>2500 && m.ticks<2710)
				{
					const auto& aircraft = *m.roster[plane].tank;
					banked |= aircraft.fighter.speed>22 && aircraft.slope.z>.4f;
				}
				if (m.localSlot==2 && m.ticks==20)
					game.Submit({Action::Train,int(VehicleKind::Bulldozer),int(m.armies[2].Headquarters().building)});
				if (m.localSlot==2 && m.ticks==1500)
				{
					game.SelectGroup(7);
					const auto point = game.map.Home(2)+Front(game.map.Facing(2,0))*20;
					assert(m.Build(2,point,Structure::Radar,true));
					game.Submit({Action::Build,int(Structure::Radar),0,0,point.x,point.z});
				}
				if (m.localSlot==2 && m.ticks==1690)
				{
					game.SelectGroup(7);
					const auto at = game.map.Home(2)+Front(game.map.Facing(2,0))*28;
					const auto start = Snap(at,Structure::WirePost);
					const auto delta = Front(game.map.Facing(2,1))*(-16);
					const auto job = m.PlanWire(2,start,start+delta);
					assert(job.sections==2 && m.Build(job,true));
					game.Submit({Action::QueueWire,int(delta.x)/cellSize,int(delta.z)/cellSize,0,start.x,start.z});
				}
				if (m.ticks==120 && m.localSlot<4)
				{
					game.SelectGroup(1);
					if (m.Side()==1)
						for (auto i : probes) m.roster[Mission::teamSize+i].selected = true;
					game.OrderAt(game.map.Home(m.Side())*.4f);
				}
			}
			else if (crew) CrewCommands(game);
			else Commands(game);
			lan.Step(game);
			game.MissionStep(1.f/60);
		}
		lan.Publish(game.session,unsigned(m.ticks));
		// The crew script schedules remote actions only 80 ticks apart.
		// Give the eight local processes time to submit between checkpoints.
		SDL_Delay(lan.Client() ? 1 : crew ? 16 : 3);
	}
	if (sandbox)
	{
		assert(game.session.level==Battlefield::Sandbox && lan.seed==100);
		assert(boosted && banked);
		assert(m.roster[0].Actor().health==Spec(Rank::Sarge).health-4);
		assert(m.roster[Mission::teamSize].Actor().rounds==Spec(Weapon::Sidearm).capacity);
		assert(m.armies[3].calls.empty() && m.armies[3].spentEnergy==200);
		assert(std::ranges::count_if(m.roster,[](const SquadMember& u) {
			return u.Alive() && u.Actor().rank==Rank::Paratrooper;
		})==5);
		assert(m.mines.size()==1 && m.mines[0].kind==Trap::Tacks && m.mines[0].side==2);
		assert(m.wires.size()==1 && m.wires[0].side==2);
		assert(std::ranges::any_of(m.buildings,[](const Building& b) {
			return b.side==2 && b.type==Structure::Radar && b.Ready();
		}));
		assert(std::ranges::count(m.vision[2].previous,Building::radarSight,&Vision::Source::radius)==1);
		for (auto i : probes)
		{
			const auto& order = m.roster[Mission::teamSize+i].order;
			assert(order.commanded && order.attackMove && order.focus<0);
			assert(order.waypoints.size()==2 && !order.waypoints[0].attackMove && order.waypoints[1].attackMove);
		}
		assert(!m.roster[Mission::teamSize+126].order.commanded && !m.roster[2*Mission::teamSize].order.commanded);
		for (unsigned i=0;i<4;++i)
		{
			assert(m.armies[i].delivered>=100);
			const auto delta = m.Position(int(i)*Mission::teamSize+1)-game.map.Home(i);
			assert(dot(delta,delta)>100*100);
		}
	}
	else if (!crew)
	{
		assert(!m.Finished() && m.armies[0].eliminated && !m.armies[0].strength);
		for (unsigned i=1;i<4;++i) assert(!m.armies[i].eliminated && m.armies[i].depotsBuilt==1);
	}
	if (!lan.Client())
		while (lan.connected!=1 && SDL_GetTicks()<deadline)
		{
			lan.Poll(game.session,&m);
			SDL_Delay(3);
		}
	assert(!session.save.pending);
	std::printf("slot %u passed %d ticks\n",m.localSlot+1,m.ticks);
}
