// Exercise the actual briefing and deploy every map at its full army count.
#include "game.hpp"
#include "lobby_layout.hpp"
#include "logistics.hpp"
#include "plastik.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <set>

static void ChooseField(GameSession& session, unsigned id)
{
	session.Show(GameSession::Page::Briefing);
	session.setup = {};
	session.startingTeam = Team::Green;
	session.launch = false;
	session.multiplayer.started = false;
	SDL_Event key{};
	key.type = SDL_EVENT_KEY_DOWN;
	key.key.scancode = SDL_SCANCODE_M;
	assert(session.MenuEvent(key) && session.mapPicker>=0);
	session.DrawMenu();
	session.SetupClick(-360+224.f*float(id%4),130+166.f*float(id/4),1);
	assert(session.level==Battlefield(id) && session.mapPicker<0);
	const auto count = battlefields[id].padCount;
	const LobbyRows rows(count,false);
	const auto y = rows.ArmyY(count-1)+rows.army/2;
	session.SetupClick(410,y,1);
	assert(session.setup.bots[count-1]==MatchSetup::closed);
	session.SetupClick(410,y,1);
	session.SetupClick(113,y,-1);
	session.SetupClick(-80,y,1);
	assert(session.colorPicker==int(count-1));
	session.SetupClick(-130,410,1); // Purple
	session.SetupClick(415,rows.seats+22,1);
	assert(unsigned(session.startingTeam)==count-1);
	session.DrawMenu();
	session.StartMatch();
	const auto settings = session.LobbySettings();
	assert(session.launch && settings.Valid(count));
	assert(settings.starts[count-1]==count-1 && settings.colors[count-1]==8);
	assert(settings.Active(1)==(1u<<count)-1);
}

static void CheckStart(Mission& m, unsigned side)
{
	auto& map = m.map;
	const auto team = Team(side);
	const auto first = int(side)*Mission::teamSize;
	const auto& depot = m.buildings[side];
	const auto truck = m.Position(first+3);
	const auto pass = TruckAccess(team);
	assert(m.armies[side].Headquarters().built && depot.type==Structure::Depot);
	assert(DepotLane(m.tracks,map.navigation,depot,truck));
	for (int i=0;i<3;++i)
		assert(!map.navigation.Blocked(unsigned(map.navigation.Index(m.Position(first+i))),Access(team)));
	for (unsigned i=0;i<map.yard.resources.size();++i)
		assert(LoadingBay(m.tracks,truck,m.Stock(int(i)+1),pass));
	// Check that combat units and harvesters can leave the base. The destination
	// is a pad, not the inside of the enemy HQ.
	const auto reaches = [&](NavigationGrid& grid, unsigned access) {
		const auto& costs = grid.Distances(grid.Index(grid.NearestOpen(truck,access)),access);
		for (auto pad : map.yard.homes)
			assert(costs[unsigned(grid.Index(grid.NearestOpen(pad,access)))]<=anyRoute);
	};
	reaches(map.navigation,Access(team));
	reaches(m.tracks,pass);
	reaches(m.tracks,VehicleAccess(team,VehicleKind::Tank));
}

// Fly toward every edge and corner at full throttle. Rectangular maps
// have less room across than along the length of the battlefield.
static void CheckAirspace(Map& map)
{
	const auto spawn = map.yard.Surface({})+simplegl::Vec3{0,18,0};
	auto& plane = map.SpawnVehicle(Team::Green,VehicleKind::Plane,spawn);
	auto& path = plane.patrol;
	for (int bearing=0;bearing<8;++bearing)
	{
		path.position = spawn;
		path.heading = float(bearing)*.785398163f;
		plane.fighter = {};
		plane.slope = {};
		int turns = 0;
		for (int tick=0;tick<1800;++tick)
		{
			const auto previous = path.position;
			const auto reversing = plane.fighter.recovery;
			plane.PilotPlane({0,1},false,false,false,1.f/60);
			if (!reversing && plane.fighter.recovery) ++turns;
			assert(map.yard.Contains(path.position,8));
			assert(path.position.y-map.yard.Surface(path.position).y>=7.99f);
			const auto step = path.position-previous;
			if (tick>120) assert(std::hypot(step.x,step.z)>.24f);
		}
		assert(turns>0);
	}
}

void CheckCatalog(GameSession& session)
{
	constexpr unsigned expected[]{4,4,2,2,2,4,4,6,8,8};
	static_assert(std::size(expected)==std::size(battlefields));
	for (unsigned id=0;id<std::size(battlefields);++id)
	{
		const auto& field = battlefields[id];
		const auto count = expected[id];
		assert(field.padCount==count);
		ChooseField(session,id);
		session.multiplayer.seed = 116;
		Game game(session);
		assert(game.Start(116));
		auto& map = game.map;
		auto& m = game.mission;
		assert(m.Side()==count-1 && map.starts.back()==count-1);
		assert(std::set<unsigned>(map.starts.begin(),map.starts.end()).size()==count);
		assert(m.armies.size()==count && m.roster.size()==count*Mission::teamSize);
		const int limit = int(m.roster.size());
		for (const auto action : {Action::Reinforce,Action::Escort,Action::Take})
		{
			assert((Command{action,limit-1,0}.Valid(count)));
			assert((!Command{action,limit,0}.Valid(count)));
		}
		assert((Command{Action::LaunchCall,0,limit-1}.Valid(count)));
		assert((!Command{Action::LaunchCall,0,limit}.Valid(count)));
		assert(m.buildings.size()==2*count && map.tanks.size()==count);
		for (unsigned side=0;side<count;++side)
		{
			const auto goal = m.commanders[side].OpeningTarget(m,side);
			assert(goal<count && goal!=map.starts[side]);
			assert(!(Access(Team(side))&(chassisBits|narrowRoad|1)));
			CheckStart(m,side);
		}
		const int last = int(count-1)*Mission::teamSize;
		game.Submit({Action::Take,last});
		assert(m.Local().controlled==last);
		m.Release(m.Local());
		Plastik ledger(m);
		for (unsigned tick=0;tick<600;++tick) game.MissionStep(1.f/60);
		ledger.Check(m);
		game.Draw();
		CheckAirspace(map);
		std::printf("%s   %u armies   %zu deposits   %d PLASTIK   %d energy\n",
			field.title,count,map.yard.resources.size(),ledger.Total(),ledger.Energy());
	}
}
