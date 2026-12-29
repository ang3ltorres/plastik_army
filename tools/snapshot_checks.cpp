#include "game.hpp"
#include "lobby_layout.hpp"
#include "plastik.hpp"

#include <SDL3/SDL.h>
#include <filesystem>
#include <cstdlib>
#include <cassert>
#include <cstdio>

// Restore the same large battle twice. Neither copy should need any
// commands or physics state from the process that wrote the file.
void CheckSnapshot()
{
	GameSession session({},true);
	session.level = Battlefield::Doubles;
	session.difficulty = Difficulty::Hard;
	session.setup.plastik = 5200;
	session.setup.energy = 2400;
	constexpr unsigned seed = 733;
	session.multiplayer.seed = seed;
	auto battle = std::make_unique<Game>(session);
	assert(battle->Start(seed));
	battle->SwitchTeam(8);
	Plastik ledger(battle->mission);
	for (unsigned i=0;i<12000;++i) battle->MissionStep(1.f/60);
	auto& m = battle->mission;
	ledger.Check(m);
	assert(!m.Finished() && m.Observing() && m.armies.size()==8 && m.buildings.size()>30);
	// Include a fresh, zero-value falling body even if the AI has no
	// casualties at this tick in a future balance pass.
	battle->map.Fall(battle->map.Home(0),0,Motion::Running,Team::Green,{1,1,0},Rank::Grunt,0);
	// An AA tracer must retain its mounted weapon profile across a restore.
	battle->shot_effects.Add({{0,50,0},{0,1,0},Team::Green,false,Weapon::AntiAir});
	const auto before = Multiplayer::Checksum(*battle);
	Checkpoint file;
	assert(file.Capture(*battle) && file.Verified() && file.info.size<file.info.rawSize);
	assert(file.info.tick==12000 && file.info.Valid() && !file.info.legacyDebug && !file.info.participants);
	auto previous = file.info;
	previous.rules = 0x434e5165;
	assert(previous.Valid());
	battle.reset();

	const auto resume = [&] {
		session.save.pending = file;
		auto game = std::make_unique<Game>(session);
		assert(game->Start(seed) && game->Restore());
		assert(Multiplayer::Checksum(*game)==before && game->mission.Observing());
		game->mission.phase = Mission::Phase::Live;
		return game;
	};
	auto one = resume();
	auto two = resume();
	for (unsigned i=0;i<600;++i)
	{
		one->MissionStep(1.f/60);
		two->MissionStep(1.f/60);
		ledger.Check(one->mission);
		ledger.Check(two->mission);
		assert(Multiplayer::Checksum(*one)==Multiplayer::Checksum(*two));
	}
	std::printf("Eight armies resumed twice for 600 matching ticks, %u / %u bytes\n",
		file.info.size,file.info.rawSize);
}

static SDL_Event Key(SDL_Scancode key)
{
	SDL_Event event{};
	event.type = SDL_EVENT_KEY_DOWN;
	event.key.scancode = key;
	return event;
}

// Exercise the same scaled controls as real clicks at two window sizes.
// The menu uses a letterboxed 940 x 640 layout. The HUD uses the full height.
static SDL_Event Click(GameSession& session, float x, float y, bool hud = false)
{
	int w,h;
	assert(SDL_GetWindowSize(session.window,&w,&h));
	const auto scale = hud ? h/640.f : std::min(w/940.f,h/640.f);
	SDL_Event event{};
	event.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
	event.button.x = w*.5f+x*scale;
	event.button.y = h*.5f+(y-320)*scale;
	event.button.button = SDL_BUTTON_LEFT;
	return event;
}

static void ExerciseBrowser(GameSession& session)
{
	using Mode = SaveBrowser::Mode;
	auto& browser = session.browser;
	const auto menu = [&](const SDL_Event& event) { assert(session.MenuEvent(event)); };
	menu(Click(session,-275,417));
	assert(browser.mode==Mode::Load && !browser.rows[0].present);
	menu(Key(SDL_SCANCODE_RETURN));
	assert(browser.Visible() && !session.launch);
	menu(Key(SDL_SCANCODE_ESCAPE));
	assert(!browser.Visible());
	menu(Click(session,-275,285));
	assert(session.page==GameSession::Page::Briefing);
	session.SelectMap(Battlefield::Doubles);
	session.multiplayer.seed = 733;
	for (unsigned side=0;side<8;++side)
	{
		menu(Click(session,-115+75.f*float(side),LobbyRows(8,false).seats+22));
		assert(unsigned(session.startingTeam)==side);
	}
	menu(Click(session,250,588));
	assert(session.launch && session.MenuFrame());
	{
		Game game(session);
		assert(game.Start(733));
		auto& m = game.mission;
		assert(m.Side()==7 && m.armies.size()==8 && game.DebugAllowed());
		game.Grant(7,false);
		game.debug.speed = 5;
		const auto play = [&](const SDL_Event& event) { assert(game.MissionEvent(event)); };
		game.MissionStep(1.f/60);
		game.OpenPause();
		play(Click(session,-90,490,true));
		assert(browser.mode==Mode::Save && browser.selected==1);
		game.Draw();
		play(Click(session,0,464,true));
		assert(browser.selected==5);
		play(Click(session,0,565,true));
		assert(game.pauseOpen && !browser.Visible() && session.save.Get(5)->info.tick==1);
		assert(!session.save.Get(0));
		play(Key(SDL_SCANCODE_ESCAPE));
		game.MissionStep(1.f/60);
		game.OpenPause();
		play(Key(SDL_SCANCODE_S));
		play(Key(SDL_SCANCODE_5));
		play(Key(SDL_SCANCODE_RETURN));
		assert(browser.confirm && session.save.Get(5)->info.tick==1);
		play(Key(SDL_SCANCODE_ESCAPE));
		assert(!browser.confirm && browser.Visible());
		play(Key(SDL_SCANCODE_RETURN));
		play(Key(SDL_SCANCODE_RETURN));
		assert(!browser.Visible() && session.save.Get(5)->info.tick==2);
		play(Click(session,90,490,true));
		assert(browser.mode==Mode::Load && browser.selected==5);
		play(Key(SDL_SCANCODE_RETURN));
		assert(game.disconnect && session.save.pending && !browser.Visible());
	}
	session.ResetLobby();
	assert(session.MenuFrame());
	{
		Game game(session);
		assert(game.Start(session.multiplayer.seed) && game.Restore());
		assert(game.pauseOpen && game.mission.ticks==2 && game.mission.Side()==7);
		assert(game.GameSpeed()==3 && game.DebugAllowed());
	}
	session.ResetLobby();
	session.Show(GameSession::Page::Main);
	assert(SDL_SetWindowSize(session.window,1344,756));
	SDL_SyncWindow(session.window);
	menu(Click(session,-275,351));
	assert(session.page==GameSession::Page::Network);
	session.port = 0;
	menu(Click(session,-275,417));
	assert(browser.mode==Mode::Host);
	session.DrawMenu();
	menu(Click(session,-100,464));
	menu(Click(session,0,560));
	assert(session.Rehosting() && !session.launch && !browser.Visible());
	session.DrawMenu();
	menu(Click(session,-178,591));
	assert(!session.Rehosting() && session.multiplayer.Online());
	session.SelectMap(Battlefield::Bench);
	menu(Click(session,-360,591));
	assert(session.page==GameSession::Page::Network && session.startingTeam==Team::Green);
	menu(Key(SDL_SCANCODE_ESCAPE));
	assert(session.page==GameSession::Page::Main);
	menu(Key(SDL_SCANCODE_L));
	assert(browser.mode==Mode::Load && browser.selected==5);
	menu(Key(SDL_SCANCODE_RETURN));
	assert(session.launch && session.save.pending->info.tick==2);
}

void CheckSaveMenu()
{
	char folder[] = "/tmp/plastik-files-XXXXXX";
	assert(mkdtemp(folder));
	assert(SDL_setenv_unsafe("XDG_DATA_HOME",folder,1)==0);
	{
		GameSession session({},true);
		ExerciseBrowser(session);
	}
	{
		GameSession session({},true);
		const auto slot = std::filesystem::path(session.save.FileName(5));
		const auto old = slot.parent_path()/"debug-5.pasav";
		assert(session.save.Get(5) && slot.filename()=="mission-5.pasav");
		std::filesystem::rename(slot,old);
		session.Show(GameSession::Page::Network);
		assert(session.save.Get(5) && session.save.ReadPath(5)==old);
		std::filesystem::copy_file(old,slot);
		session.Show(GameSession::Page::Main);
		assert(session.save.Get(5) && session.save.ReadPath(5)==slot);
	}
	std::filesystem::remove_all(folder);
	std::puts("Save picker, slot 5, overwrites, rehosting and all eight solo choices passed");
}
