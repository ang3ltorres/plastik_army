// Create a solo file, play from it via ENet, host that LAN save again
// with a different roster and continue the result in single player.
#include "game.hpp"
#include "lobby_layout.hpp"
#include "plastik.hpp"

#include <SDL3/SDL.h>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <string_view>

static constexpr int soloTick = 6313, saveAfter = 251, endAfter = 480;

static void WriteBattle()
{
	GameSession s({},true);
	s.level = Battlefield::Doubles;
	s.multiplayer.seed = 733;
	s.setup.plastik = 5200;
	s.setup.energy = 2400;
	s.difficulty = Difficulty::Hard;
	s.setup.bots[5] = MatchSetup::closed;
	Game game(s);
	assert(game.Start(s.multiplayer.seed));
	auto& m = game.mission;
	Plastik ledger(m);
	m.Take(m.Local(),0);
	for (int i=0;i<soloTick;++i) game.MissionStep(1.f/60);
	ledger.Check(m);
	assert(!m.Strategic() && !m.Finished());
	game.Submit({Action::Mark,1,-1,{},-24,18});
	// Solo tools change the shared world. LAN retains the bank but always
	// resumes in real time with no debug commands.
	assert(game.DebugAllowed());
	game.Grant(0,false);
	game.debug.speed = 6;
	game.SwitchTeam(unsigned(m.armies.size()));
	assert(m.Observing());
	assert(game.Save(1));
	const auto data = s.save.Get(1);
	assert(data && data->info.plastik[0]==m.armies[0].plastik && !data->info.lan && data->info.size>28512 && data->info.alive==223);
	std::printf("Solo snapshot at %d, %u compressed bytes\n",m.ticks,data->info.size);
}

static void ResumeSolo()
{
	GameSession s({},true);
	assert(s.LoadCheckpoint(2) && s.MenuFrame());
	Game game(s);
	assert(game.Start(s.multiplayer.seed) && game.Restore());
	auto& m = game.mission;
	assert(game.DebugAllowed());
	assert(m.phase==Mission::Phase::Paused && m.pilots.size()==1 && m.Side()==7);
	assert(m.ticks==soloTick+2*saveAfter);
	assert(m.Strategic() && m.Human(7) && !m.Human(0));
	assert(!m.TeamMarker() && m.armies[0].marker);
	Plastik ledger(m);
	m.phase = Mission::Phase::Live;
	for (int i=0;i<300;++i) game.MissionStep(1.f/60);
	ledger.Check(m);
	assert(game.Save(3) && !s.save.Get(3)->info.lan);
	std::puts("LAN save continued in solo and saved again");
}

static void SetUp(GameSession& s, unsigned count, bool again)
{
	auto& lan = s.multiplayer;
	std::printf("%u\n",unsigned(lan.transport->port()));
	std::fflush(stdout);
	const auto deadline = SDL_GetTicks()+30000;
	while (lan.connected!=(1u<<count)-1)
	{
		assert(SDL_GetTicks()<deadline);
		lan.Poll(s);
		lan.Publish(s);
		SDL_Delay(5);
	}
	const auto seed = lan.seed;
	const auto original = s.setup;
	const auto key = [&](SDL_Scancode code) {
		SDL_Event event{};
		event.type = SDL_EVENT_KEY_DOWN;
		event.key.scancode = code;
		assert(s.MenuEvent(event));
	};
	const auto select = [&] {
		key(SDL_SCANCODE_L);
		assert(s.browser.mode==SaveBrowser::Mode::Host);
		key(again ? SDL_SCANCODE_Q : SDL_SCANCODE_1);
		key(SDL_SCANCODE_RETURN);
		assert(!s.browser.Visible());
		assert(!s.launch && s.Rehosting() && s.level==Battlefield::Doubles);
		assert(!s.HostCheckpoint(5) && s.Rehosting());
		lan.Publish(s);
	};
	select();
	s.SetupClick(-200,590,1);
	assert(!s.Rehosting() && s.setup==original && lan.seed==seed);
	lan.Publish(s);
	select();

	// Lock the map, banks, actual starting pads and vacant base. Change
	// the last row, eighth human seat and commander via the real hit boxes.
	const LobbyRows rows(8,true);
	const auto setup = s.setup;
	s.SelectMap(Battlefield::Hill);
	s.SetupClick(-201,345,1);
	s.SetupClick(85,98,1);
	s.SetupClick(290,rows.ArmyY(5)+10,1);
	assert(s.setup==setup && s.level==Battlefield::Doubles);
	s.setup.teams.fill(7);
	s.setup.teams[0] = again ? 7 : 2;
	s.setup.teams[1] = s.setup.teams[0];
	s.setup.teams[2] = 0;
	s.setup.teams[3] = 3;
	if (count==8)
	{
		s.setup.teams[7] = 4;
		s.SetupClick(220,rows.SeatY(7)+15,1);
		assert(s.setup.teams[7]==6); // Skip vacant slot 5.
	}
	s.setup.commanders[s.setup.teams[0]] = 0;
	s.SetupClick(67,rows.SeatY(1)+15,1);
	assert(s.setup.Leader(s.setup.teams[0],lan.connected)==1);
	s.SetupClick(-79,rows.ArmyY(7)+10,1);
	assert(s.colorPicker==7);
	s.SetupClick(-143,396,1);
	assert(s.setup.colors[7]==8);
	s.setup.bots[4] = 2;
	s.SetupClick(280,rows.ArmyY(4)+10,1);
	assert(s.setup.bots[4]==3);
	assert(s.save.pending->info.Allows(s.LobbySettings(),lan.connected));
	s.StartMatch();
	assert(s.launch);
	lan.Publish(s);
}

static void Play(unsigned count, bool again, unsigned port)
{
	MultiplayerOptions options;
	options.mode = port ? Multiplayer::Mode::Join : Multiplayer::Mode::Host;
	options.address = "127.0.0.1";
	options.port = std::uint16_t(port);
	GameSession s(options,true);
	auto& lan = s.multiplayer;
	if (lan.Client())
	{
		assert(!s.save.Get(1) && !s.save.Get(0));
		while (!s.launch) { assert(s.MenuFrame()); SDL_Delay(5); }
	}
	else SetUp(s,count,again);
	assert(s.launch && s.Rehosting() && !lan.receiving && s.save.pending->Verified());
	const auto info = s.save.pending->info;
	const auto start = soloTick+(again ? saveAfter : 0);
	assert(info.tick==unsigned(start) && info.lan==unsigned(again));
	assert(s.setup.colors[7]==8 && s.setup.bots[4]==3);
	Game game(s);
	assert(game.Start(lan.seed));
	while (lan.loading) { assert(game.PollLoading()); SDL_Delay(5); }
	auto& m = game.mission;
	assert(!s.save.pending && m.ticks==start && m.phase==Mission::Phase::Live);
	assert(!game.DebugAllowed() && game.GameSpeed()==1 && game.debug.speed==DebugMenu::normal);
	assert(m.participants==(1u<<count)-1 && m.pilots.size()==8);
	// The original commander's mark follows the army, even on a new host.
	assert(m.armies[0].marker==m.map.yard.Surface({-24,0,18}));
	assert(bool(m.TeamMarker())==(m.Side()==0));
	assert(m.PlayerRole(0)==Role::Soldier && m.PlayerRole(1)==Role::Commander);
	assert(m.pilots[0]->InControl() && !m.pilots[1]->InControl());
	for (unsigned i=0;i<m.armies.size();++i)
	{
		const auto& f = m.armies[i];
		assert(f.eliminated!=info.Alive(i) && f.plastik==info.plastik[i] && f.energy==info.energy[i]);
		assert(m.map.starts[i]==info.pads[i]);
	}
	Plastik ledger(m);
	assert(!game.Load());
	const auto initial = Multiplayer::Checksum(game);
	const auto deadline = SDL_GetTicks()+30000;
	while (m.ticks<start+endAfter)
	{
		assert(SDL_GetTicks()<deadline);
		lan.Poll(s,&m);
		if (lan.Client() && lan.through<=unsigned(m.ticks)) { SDL_Delay(1); continue; }
		if (m.ticks==start+saveAfter)
		{
			if (lan.Client()) assert(!game.Save(2) && !game.Save());
			else
			{
				SDL_Event key{};
				key.type = SDL_EVENT_KEY_DOWN;
				key.key.scancode = SDL_SCANCODE_F9;
				assert(game.MissionEvent(key));
				auto saved = s.save.Get(0);
				assert(saved && saved->info.tick==unsigned(m.ticks) && saved->info.lan==1);
				game.OpenPause();
				const auto press = [&](SDL_Scancode code) {
					key.key.scancode = code;
					assert(game.MissionEvent(key));
				};
				press(SDL_SCANCODE_S);
				assert(s.browser.mode==SaveBrowser::Mode::Save && m.phase==Mission::Phase::Live);
				press(SDL_SCANCODE_2);
				press(SDL_SCANCODE_RETURN);
				if (again)
				{
					assert(s.browser.confirm);
					press(SDL_SCANCODE_RETURN);
				}
				assert(!s.browser.Visible() && s.save.Get(2)->info.tick==unsigned(m.ticks));
				press(SDL_SCANCODE_ESCAPE);
				assert(!game.pauseOpen);
			}
		}
		lan.Step(game);
		game.MissionStep(1.f/60);
		ledger.Check(m);
		lan.Publish(s,unsigned(m.ticks));
		if (!lan.Client() && m.ticks%3==0) SDL_Delay(2);
	}
	if (!lan.Client())
		while (lan.connected!=1 && SDL_GetTicks()<deadline)
		{
			lan.Poll(s,&m);
			SDL_Delay(5);
		}
	if (lan.Client()) assert(!s.save.Get(0) && !s.save.Get(2));
	std::printf("Resumed %u players at %d, %u to %u\n",count,start,initial,Multiplayer::Checksum(game));
}

int main(int argc,char** argv)
{
	assert(argc>=2);
	const std::string_view mode(argv[1]);
	if (mode=="write") WriteBattle();
	else if (mode=="solo") ResumeSolo();
	else Play(unsigned(std::atoi(argv[2])),mode=="again",argc==4 ? unsigned(std::atoi(argv[3])) : 0);
}
