#include "game.hpp"
#include "plastik.hpp"

#include <cassert>
#include <cstdio>

// Restore the same large battle twice. Neither copy should need any
// commands or physics state from the process that wrote the file.
void CheckSnapshot()
{
	GameSession session({},true,true);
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
	const auto before = Multiplayer::Checksum(*battle);
	Checkpoint file;
	assert(file.Capture(*battle) && file.Verified() && file.info.size<file.info.rawSize);
	assert(file.info.tick==12000 && file.info.Valid(true) && !file.info.Valid(false));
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
