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
	const bool leader = m.localSlot<4;
	switch (m.ticks)
	{
	case 20:
		if (leader)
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
		if (leader)
		{
			construct(Structure::Barracks);
			game.Submit({Action::AutoRepair,0});
		}
		break;
	case 1590:
		assert(!m.roster[unsigned(first+4)].autoRepair && m.roster[unsigned(first+4)].work);
		assert(m.projects.size()==4);
		if (leader)
		{
			game.Submit({Action::Hold});
			for (const auto& [id,job] : m.projects)
				if (job.side!=m.Side()) game.Submit({Action::CancelSite,id});
		}
		break;
	case 1690:
		assert(m.projects.size()==4 && !m.roster[unsigned(first+4)].work);
		if (!leader)
		{
			game.SelectGroup(7);
			for (const auto& [id,job] : m.projects)
				if (job.side==m.Side()) game.Submit({Action::Assist,id});
			construct(Structure::Wall,Action::QueueBuild);
			game.Submit({Action::AutoRepair,1});
		}
		break;
	case 1810:
	{
		const auto& dozer = m.roster[unsigned(first+4)];
		assert(dozer.autoRepair && dozer.work && m.projects.at(dozer.work).type==Structure::Barracks);
		assert(dozer.buildQueue.size()==1 && m.projects.at(dozer.buildQueue.front()).type==Structure::Wall);
		// Green replaces its queue but leaves the paid wall for automatic help.
		if (leader && !m.Side()) game.Submit({Action::Assist,dozer.work});
		else if (leader) game.Submit({Action::CancelSite,dozer.buildQueue.front()});
		break;
	}
	case 2250:
		// Inject the same incoming fire on every peer. The next checksum
		// covers the lost work before the barracks finish and train troops.
		assert(m.projects.size()==5 && m.roster[4].buildQueue.empty());
		for (const auto& [id,job] : m.projects)
		{
			if (job.type==Structure::Wall)
			{
				assert(job.side==0 && !job.assigned && !job.progress);
				continue;
			}
			assert(job.type==Structure::Barracks && job.building>=0 && job.Health()>2);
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
		if (leader)
		{
			auto& army = m.armies[m.Side()];
			game.Submit({Action::Train,-1,int(army.Site(Facility::Barracks).building)});
			// The second click must never skip a tier, even after a late delivery.
			game.Submit({Action::Train,Recruitment::hq2Code,int(army.Headquarters().building)});
			game.Submit({Action::Train,Recruitment::hq2Code,int(army.Headquarters().building)});
		}
		break;
	case 3440:
		if (leader) construct(Structure::Barracks);
		break;
	case 5780:
	{
		const auto& sites = m.armies[m.Side()].sites;
		assert(sites.size()==5 && sites.back().built && sites.back().type==Facility::Barracks);
		if (!leader) game.Submit({Action::Train,-1,int(sites.back().building)});
		break;
	}
	case 5900:
		assert(m.armies[m.Side()].HQLevel()==2);
		assert(m.armies[m.Side()].sites.back().queue.size()==1);
		assert(m.armies[m.Side()].sites.front().queue.empty());
		if (leader)
		{
			construct(m.Side()==0 ? Structure::Turret : m.Side()==1 ? Structure::Tower : Structure::Pillbox);
		}
		else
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
		if (!leader)
		{
			game.factories = {&sites.front(),&sites.back()};
			game.FactoryOrder(Action::Rally,int(Facility::Barracks),home+forward*42);
		}
		break;
	}
	case 6140:
		if (leader)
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
		if (leader)
		{
			game.SelectGroup(7);
			assert(m.Build(int(m.Side()),wall->point,Structure::Door,true));
			game.Submit({Action::Build,int(Structure::Door),0,0,wall->point.x,wall->point.z});
		}
		const auto site = std::ranges::find_if(m.buildings,[&](const auto& b) {
			return b.health && unsigned(b.side)==m.Side() && Defense(b.type);
		});
		assert(site!=m.buildings.end());
		// Both teammates request the same mount. The first committed order wins.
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
		// Both owners request the same refund. Only one can succeed.
		assert(m.armies[1].sites[0].built);
		if (m.Side()==1) game.Submit({Action::Melt,int(m.armies[1].sites[0].building)});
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
		if (leader)
		{
			game.SelectGroup(1);
			game.OrderAt(home+forward*48);
		}
		break;
	}
}

// The fixture adds two pillboxes immediately after the eight home sites.
constexpr int firstPillbox = 8;

// Two four-player crews in a deterministic fixture. Only the host sets
// the team layout. The clients learn it through the welcome record.
static void CrewCommands(Game& game)
{
	auto& m = game.mission;
	const unsigned role = m.localSlot%4;
	const int ours = firstPillbox+int(m.Side()), theirs = firstPillbox+1-int(m.Side());
	assert(m.Side()==m.localSlot/4);
	const int first = game.First();
	auto& heli = *m.roster[unsigned(first+4)].tank;
	auto& me = m.Local();
	if (m.ticks==40)
	{
		// Waiting passengers must not trigger an automatic takeoff.
		assert(heli.patrol.position==heli.patrol.start);
		assert(heli.magazines==1);
		assert(m.roster[unsigned(first+5)].ammoGoal);
		assert(m.roster[unsigned(first+6)].clinicGoal);
		for (int i=0;i<3;++i) assert(m.roster[unsigned(first+i)].Actor().magazines==1);
		game.ToggleControl(first+(role ? int(role)-1 : 4));
	}
	if (role && m.ticks==100+int(role)*100) game.Submit({Action::Board});
	constexpr auto rate = Tank::Haul::ticksPerUnit;
	if (m.ticks==12*rate+1 || m.ticks==83*rate || m.ticks==(Tank::capacity+10)*rate)
	{
		const auto& truck = *m.roster[unsigned(first+3)].tank;
		const int loaded = std::min(Tank::capacity,m.ticks/rate);
		assert(truck.cargo==loaded && m.armies[m.Side()].recycled==loaded);
		assert(truck.haul.returning==(loaded==Tank::capacity));
		if (!truck.haul.returning) assert(truck.haul.source<0);
	}
	if (m.ticks==500)
	{
		assert(me.controlled>=0 && me.mounted);
		assert(heli.crew[role]->pilot==&me);
		assert(heli.magazines==Tank::reserves && me.magazines==ArmyMen::reserves);
		if (role>=2) game.Submit({Action::Equip,int(Weapon::Bazooka)});
		game.Submit({Action::Input,role==0 ? int(Player::ForwardKey|Player::Fire) : 0,-1,0,me.yaw,0});
	}
	if (m.ticks==580)
	{
		assert(heli.shells==heli.spec.capacity && heli.patrol.position.y>1);
		if (role>=2) assert(me.equipped_weapon==Weapon::Rifle);
		if (role) game.Submit({Action::Shoot});
	}
	if (m.ticks==660)
	{
		assert(heli.shells==heli.spec.capacity-1);
		if (role>=2) assert(me.rounds==ArmyMen::capacity-1);
		if (!role) game.Submit({Action::Release});
	}
	if (m.ticks==760)
	{
		assert(heli.crew[0]->pilot==m.pilots[m.Side()*4+1].get());
		if (role>=2) game.Submit({Action::Release});
		if (!role)
		{
			game.Submit({Action::FocusDefense,ours,theirs});
			const auto garage = int(m.armies[m.Side()].Site(Facility::Garage).building);
			game.Submit({Action::Train,Recruitment::garageCode,garage});
			// Neither a duplicate upgrade nor an early Dumdum can slip through.
			game.Submit({Action::Train,Recruitment::garageCode,garage});
			game.Submit({Action::Train,int(VehicleKind::Dumdum),garage});
			game.Submit({Action::Train,int(VehicleKind::Halftrack),garage});
			const auto& barracks = m.armies[m.Side()].Site(Facility::Barracks);
			const Recruitment scorch{.rank=Rank::Scorch};
			game.Submit({Action::Train,scorch.Code(),int(barracks.building)});
		}
	}
	if (m.ticks==860 && role==1) game.Submit({Action::Shoot});
	if (m.ticks==860 && !role) game.Submit({Action::FocusDefense,theirs,-1});
	if (m.ticks==960)
	{
		const auto& line = m.armies[m.Side()].Site(Facility::Garage);
		const auto& gun = m.buildings[unsigned(ours)];
		assert(gun.fireTarget==theirs && gun.health>0 && gun.health<gun.MaxHealth());
		if (!role) game.Submit({Action::FocusDefense,ours,-1});
		assert(!line.Upgraded() && line.queue.size()==2 && line.queue[0].Code()==Recruitment::garageCode);
		assert(line.queue[1].vehicle==VehicleKind::Halftrack);
		const auto& infantry = m.armies[m.Side()].Site(Facility::Barracks).queue;
		assert(infantry.size()==1 && infantry.front().rank==Rank::Scorch);
		const auto& runner = m.roster[unsigned(first+5)];
		assert(!runner.ammoGoal && runner.Actor().magazines==ArmyMen::reserves);
		const auto& patient = m.roster[unsigned(first+6)];
		assert(!patient.clinicGoal && patient.Actor().health==patient.Actor().MaxHealth());
		if (heli.shells!=heli.spec.capacity-2)
		{
			std::fprintf(stderr,"Slot %u saw %d shells at tick %d\n",m.localSlot,heli.shells,m.ticks);
			for (const auto& item : game.multiplayer.history)
				if (item.command.action==Action::Shoot || item.command.action==Action::Release)
					std::fprintf(stderr,"Tick %u slot %u action %u\n",item.tick,item.slot,unsigned(item.command.action));
		}
		assert(heli.shells==heli.spec.capacity-2);
	}
	// The second crew member already controls the helicopter. The first
	// takes a freshly trained specialist while both production lines run.
	if (m.ticks==2450)
	{
		assert(!m.buildings[unsigned(ours)].health || !m.buildings[unsigned(theirs)].health);
		const auto& scorch = m.roster[unsigned(first+7)];
		assert(scorch.Alive() && scorch.Actor().rank==Rank::Scorch && scorch.Actor().equipped_weapon==Weapon::Flame);
		if (!role) game.Submit({Action::Take,first+7});
	}
	if (!role && m.ticks==2540)
	{
		assert(me.controlled==first+7);
		game.Submit({Action::Equip,int(Weapon::Bazooka)});
		game.Submit({Action::Shoot});
	}
	if (!role && m.ticks==2650)
	{
		assert(me.equipped_weapon==Weapon::Flame && me.rounds<Spec(Weapon::Flame).capacity);
		game.Submit({Action::Release});
	}
	if (m.ticks==3300)
	{
		const auto& line = m.armies[m.Side()].Site(Facility::Garage);
		assert(line.Upgraded() && line.queue.size()==1 && line.queue.front().vehicle==VehicleKind::Halftrack);
		if (!role) game.Submit({Action::Train,int(VehicleKind::Dumdum),int(line.building)});
	}
	if (m.ticks==3430)
	{
		const auto& line = m.armies[m.Side()].Site(Facility::Garage);
		assert(line.queue.size()==2 && line.queue.back().vehicle==VehicleKind::Dumdum);
	}
	if (m.ticks==7000)
	{
		// Earlier troops can fall during the two long manufacturing runs.
		// Deployment reuses dead slots, so verify both actual vehicles.
		const auto squad = std::span(m.roster).subspan(unsigned(first),Mission::teamSize);
		const auto exits = [&](VehicleKind kind) {
			return std::ranges::count_if(squad,[&](const auto& member) {
				return member.Alive() && member.tank && member.tank->kind==kind && member.soldier->facility<0 &&
					(kind==VehicleKind::Dumdum ? !member.tank->crew[0] : member.tank->crew[0]==&member);
			});
		};
		assert(exits(VehicleKind::Halftrack)==1 && exits(VehicleKind::Dumdum)==1);
		assert(m.armies[m.Side()].Site(Facility::Garage).queue.empty());
	}
}

// Start the host on a distant ridge. All peers set up the same fixture,
// including the late guest during replay. Only the host sends inputs.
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

// Join a live AI team after two minutes, let the new player take over,
// then hand it back and finish the match on both of the original peers.
static void CommanderMatch(Game& game)
{
	auto& lan = game.multiplayer;
	auto& m = game.mission;
	constexpr int join = 120*60, leave = 150*60+1, captain = 2*Mission::teamSize;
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
			if (!lan.started && lan.connected==3)
			{
				m.difficulty = Difficulty::Hard;
				game.Start(lan.seed);
			}
			if (m.ticks==join && !invited)
			{
				std::puts("invite");
				std::fflush(stdout);
				invited = true;
			}
			// Keep the handoffs deterministic across different CPU speeds.
			limit = m.ticks+60;
			if (m.ticks<join) limit = std::min(limit,join);
			else if (m.ticks<leave) limit = std::min(limit,leave);
			if (m.ticks==join && (lan.connected!=7 || lan.pending.empty())) limit = join;
			if (m.ticks==leave && lan.connected!=3) limit = leave;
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
			assert(m.Human(2)==(m.ticks>=join && m.ticks<leave));
			if (m.ticks==join)
			{
				assert(responded && report.enemy<0 && !report.units);
				assert(!m.armies[2].eliminated && m.armies[2].delivered>0);
				assert(m.pilots[2]->controlled==captain);
				assert(!m.commanders[2].raid.units && !m.commanders[2].rally.failures);
			}
			game.MissionStep(1.f/60);
			balance.Check(m);
			if (m.localSlot==2 && m.ticks==join) game.Submit({Action::Take,captain});
			if (m.ticks==leave+1)
			{
				assert(!m.pilots[2]->InControl() && !m.roster[captain].pilot);
				assert(m.commanders[2].nextThink>=m.ticks);
			}
		}
		lan.Publish(game.session,unsigned(m.ticks));
		if (m.localSlot==2 && m.ticks==leave)
		{
			assert(lan.joinTick==join);
			std::printf("Replayed %d ticks, controlled Blue for %d more\n",join,leave-join);
			return;
		}
		SDL_Delay(1);
	}
	int remote = 0;
	for (const auto& b : m.buildings)
		if (b.type==Structure::Depot && b.side>=2)
		{
			const auto offset = b.point-game.map.Home(unsigned(b.side));
			if (dot(offset,offset)>50*50) remote += b.delivered;
		}
	assert(remote>=100 && m.ticks>leave);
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
	options.coop = crew && argc==1;
	GameSession session(options,true);
	SDL_Event coach{};
	coach.type = SDL_EVENT_KEY_DOWN;
	coach.key.scancode = SDL_SCANCODE_F12;
	assert(session.MenuEvent(coach) && !session.training);
	const bool hose = std::getenv("PLASTIK_TEST_HOSE")!=nullptr;
	assert(!hose || (std::getenv("PLASTIK_TEST_AI") && !crew));
	auto& lan = session.multiplayer;
	const bool range = std::getenv("PLASTIK_TEST_RANGE")!=nullptr;
	assert(!range || (!hose && !crew && !std::getenv("PLASTIK_TEST_AI")));
	const auto level = range ? Battlefield::Range : hose ? Battlefield::Hose : Battlefield::Hill;
	if (lan.Client())
	{
		assert(session.Menu());
		assert(session.level==level && session.coop==crew);
	}
	else
	{
		session.level = level;
		// Fix the drill layout before deployment and before the first Welcome.
		lan.seed = range ? 100 : std::getenv("PLASTIK_TEST_AI") ? 731 : 6;
	}
	Game game(session);
	game.MissionEvent(coach);
	assert(!session.training);
	assert(!game.Save() && !game.Load() && !session.save.pending);
	if (lan.Client()) game.Start(lan.seed);
	auto& m = game.mission;
	// Fill a remote player's roster on every peer. A real LAN order must
	// survive each word boundary, including slot 127, without selecting
	// adjacent units or crossing into Blue's roster.
	constexpr unsigned probes[]{31,32,63,64,95,96,127};
	if (range)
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
		for (int i=4;i<Mission::teamSize;++i)
		{
			const auto at = m.Ground(game.map.Home(1)*.35f+simplegl::Vec3{float(i%12)*3,0,float(i/12)*3});
			assert(m.Deploy(1,{},at,at));
		}
	}
	if (crew)
	{
		assert(m.buildings.size()==firstPillbox);
		m.Construct(0,Structure::Pillbox,{-12,0,0});
		m.Construct(1,Structure::Pillbox,{12,0,0});
		for (unsigned side=0;side<2;++side)
		{
			// Two salvage piles per truck. Only the first is explicitly ordered.
			auto& truck = *m.roster[side*Mission::teamSize+3].tank;
			const auto start = truck.patrol.position;
			truck.haul.assigned = m.map.nextScrap;
			m.map.deposits.push_back({m.map.nextScrap--,12,start,{}});
			m.map.deposits.push_back({m.map.nextScrap--,Tank::capacity-12,start+simplegl::Vec3{6,0,0},{}});
			const simplegl::Vec3 yard{0,0,side ? -92.f : 92.f};
			m.Deploy(side,{VehicleKind::Huey},yard,yard);
			m.roster[side*Mission::teamSize+4].tank->magazines = 0;
			m.Construct(side,Structure::AmmoTent,yard+simplegl::Vec3{6,0,2});
			// The north post is on a bank almost a meter above the yard.
			const auto post = m.map.yard.Surface(yard+simplegl::Vec3{26,0,2});
			m.Deploy(side,{},post,post);
			auto& runner = m.roster[side*Mission::teamSize+5].Actor();
			runner.rounds = runner.magazines = 0;
			const float z = side ? -104.f : 104.f;
			m.Construct(side,Structure::Clinic,{-28,0,z});
			m.Construct(side,Structure::Garage,{44,0,z});
			m.Construct(side,Structure::Barracks,{-50,0,z});
			m.armies[side].Site(Facility::Barracks).level = 2;
			m.armies[side].Site(Facility::HQ).level = 3;
			const simplegl::Vec3 guard{-10,0,z};
			m.Deploy(side,{},guard,guard)->Actor().health = 1;
			m.RefreshRoutes();
			for (unsigned i=0;i<3;++i)
			{
				auto& member = m.roster[side*Mission::teamSize+i];
				const auto at = yard+simplegl::Vec3{2*float(i)-2,0,5};
				member.soldier->character.respawn(at);
				member.soldier->magazines = 0;
				member.order = {at};
			}
		}
	}
	if (!lan.Client())
	{
		std::printf("%u\n",unsigned(lan.transport->port()));
		std::fflush(stdout);
	}
	if (std::getenv("PLASTIK_TEST_AI"))
	{
		assert(!crew);
		CommanderMatch(game);
		return 0;
	}
	const auto deadline = SDL_GetTicks()+60000;
	const int finish = range ? 3601 : crew ? 7201 : 9901;
	while (m.ticks<finish)
	{
		assert(SDL_GetTicks()<deadline);
		lan.Poll(game.session,&m);
		if (!lan.Client() && !lan.started && lan.connected==255) game.Start(lan.seed);
		const auto limit = lan.Client() ? int(lan.through) : std::min(finish,m.ticks+4);
		while (lan.started && m.ticks<limit)
		{
			if (range)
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
					const auto delta = Front(game.map.Facing(2,1))*16;
					const auto job = m.PlanWire(2,start,start+delta);
					assert(job.sections==2 && m.Build(job,true));
					game.Submit({Action::QueueWire,int(delta.x)/cellSize,int(delta.z)/cellSize,0,start.x,start.z});
				}
				if (m.ticks==120 && m.localSlot<4)
				{
					game.SelectGroup(1);
					if (m.Side()==1)
						for (auto i : probes) m.roster[Mission::teamSize+i].selected = true;
					game.OrderAt(game.map.Home(m.Side())*.6f);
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
	if (range)
	{
		assert(game.map.yard.extent==400 && lan.seed==100);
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
	assert(game.journal.empty());
	std::printf("slot %u passed %d ticks\n",m.localSlot+1,m.ticks);
}
