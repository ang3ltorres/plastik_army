#include "archive.hpp"
#include "../simulation.hpp"
#include <simplegl/compression.hpp>

#include <algorithm>
#include <cstdio>
#include <sstream>

namespace savegame
{
void Archive::Field(std::minstd_rand& engine)
{
	// The standard stream representation is the single current state
	// integer. Save that value without depending on libstdc++ object layout.
	unsigned state{};
	if (!reading)
	{
		std::stringstream text;
		text.imbue(std::locale::classic());
		text << engine;
		text >> state;
	}
	Field(state);
	Require(state && state<std::minstd_rand::modulus);
	if (reading) engine.seed(state);
}

static unsigned Check(SaveInfo info, std::span<const std::byte> packed)
{
	// Guard the lobby choices as well as the payload against accidental
	// corruption. Deliberately independent of in-game desync detection.
	info.check = 0;
	unsigned sum = 2166136261u;
	for (auto byte : std::as_bytes(std::span(&info,1))) sum = (sum^unsigned(byte))*16777619u;
	for (auto byte : packed) sum = (sum^unsigned(byte))*16777619u;
	return sum;
}

static void LocalView(Archive& a, Game& g)
{
	auto& m = g.mission;
	auto& camera = g.strategy;
	a(g.session.training,g.minimap.enabled,g.debug.speed,camera.center,camera.zoom,camera.yaw,camera.pitch);
	Require(g.debug.speed<std::size(DebugMenu::rates) && camera.zoom>=1 && camera.zoom<=4*Yard::maxExtent &&
		camera.pitch>=StrategyCamera::minPitch && camera.pitch<=1.47f);
	if (a.reading)
	{
		camera.targetZoom = camera.zoom;
		camera.Clamp();
		camera.Orbit(0,0);
	}
	a(m.savedGroups,g.selectedProject,g.selectedBuilding,g.advancePoint,g.advanceUntil);
	for (auto group : m.savedGroups) Require(!(group&~numberedGroups));
	Require(!g.selectedBuilding || *g.selectedBuilding<m.buildings.size());
	for (auto& lesson : g.lessons) a(lesson.advanced,lesson.led,lesson.finished);
	for (auto& report : m.alarm.reports) a(report.kind,report.point,report.opened,report.until);
	a(m.alarm.call,m.alarm.nextRadio);
	const auto count = a.Count(g.factories.size(),65536);
	for (unsigned i=0;i<count;++i)
	{
		unsigned id = a.reading ? 0 : unsigned(g.factories[i]->building);
		a(id);
		if (!a.reading) continue;
		auto* site = m.armies[m.Side()].FindSite(id);
		if (site && site->built) g.factories.push_back(site);
	}
}

// The battlefield belongs to armies, not connections. A resumed LAN game
// may have entirely different people, even if a slot number is reused.
static void AssignSeats(Game& g, const SaveInfo& info)
{
	auto& m = g.mission;
	for (auto& pilot : m.pilots) m.Release(*pilot);
	m.pilots.clear();
	m.CreatePilots(g.multiplayer.Online() ? Multiplayer::capacity : 1);
	m.ConfigureTeams(g.session.startingTeam);
	const auto joined = g.multiplayer.Online() ? m.participants : 1u<<m.Side();
	m.participants = 0;
	// Preserve current orders when the army stays human. Let the AI plan
	// immediately for a departing commander. Newly occupied armies use the
	// same handover as a live controller change.
	for (unsigned side=0;side<m.armies.size();++side)
	{
		const auto oldSlots = info.lan ? info.setup.Slots(side) : 1u<<side;
		if (!(info.participants&oldSlots)) continue;
		if (m.Slots(side)&joined) m.participants |= m.Slots(side)&joined;
		else m.commanders[side].nextThink = m.ticks;
	}
	m.SetParticipants(joined);
	for (auto& u : m.roster) u.selected = false;
	m.savedGroups = {};
	for (auto& targets : g.productionTargets) targets.clear();
	g.selectedBuilding.reset();
	g.selectedProject = 0;
	g.factories.clear();
	m.alarm = {};
	g.lessons = {};
	g.session.training = false;
	g.debug.speed = DebugMenu{}.speed;
	m.AssignSoldiers(true);
	g.SyncControl();
	const auto forward = Front(g.map.Facing(m.Side(),0));
	g.strategy.center = g.map.Home(m.Side())+forward*8;
	g.strategy.zoom = g.strategy.targetZoom = 96;
	g.strategy.Orbit(std::atan2(forward.x,-forward.z)-g.strategy.yaw,1.065f-g.strategy.pitch);
	g.strategy.Clamp();
	if (m.Strategic()) g.SelectGroup(1);
}

static void RestoreSites(Mission& m, unsigned rules)
{
	// Older saves counted workers in the word now used for setup ticks.
	// Release them from active sites without advancing time or paying again.
	const int end = m.nextProject;
	for (auto& [id,site] : m.projects)
	{
		if (id>=end) break; // HandOffSite may split an active wall run.
		if (rules<Multiplayer::selfBuildProtocol)
		{
			site.setup = 0;
			if (site.Started()) m.HandOffSite(id);
		}
		else
		{
			Require(site.setup<site.SetupTicks());
			if (site.Started()) Require(!site.setup && site.sections==1);
		}
	}

	// Recreate the paused pose from the saved order. The next simulation
	// tick will recheck the footprint and pick the first available dozer.
	for (unsigned i=0;i<m.roster.size();++i)
	{
		auto& unit = m.roster[i];
		if (!unit.work) continue;
		Require(unit.tank && unit.tank->Builder() && m.projects.contains(unit.work));
		auto& site = m.projects.at(unit.work);
		Require(!site.Started() && site.side==i/Mission::teamSize);
		if (!site.setup || site.installer>=0 || !unit.Alive() || unit.order.Yielding() || unit.clinicGoal ||
			unit.pilot || GroundDistance(unit.Position(),unit.order.goal)>1.1f) continue;
		site.installer = int(i);
		unit.tank->bladeCycle = site.SetupFraction();
	}
}

static void World(Archive& a, Game& g, const SaveInfo& info)
{
	auto& m = g.mission;
	const auto& map = g.map;
	for (unsigned side=0;side<m.armies.size();++side) Require(map.starts[side]==info.pads[side]);
	if (a.reading) m.ticks = int(info.tick);
	a(g.random,g.map.rifle_random,g.map.debrisRandom,g.map.clumpRandom,g.sound_random);
	Colliders bodies(a,g.map.physics);
	Structures(a,m,bodies);
	Vehicles(a,m,bodies);
	if (a.reading) bodies.Finish();
	Actors(a,m,info);
	Battle(a,g);
	for (unsigned i=0;i<m.armies.size();++i)
	{
		const auto& f = m.armies[i];
		Require(f.eliminated!=info.Alive(i) && f.plastik==info.plastik[i] && f.energy==info.energy[i]);
	}
	for (auto& targets : g.productionTargets) a.Vector(targets,65536);
	if (a.reading)
	{
		// Only a solo continuation keeps the original operator and inputs.
		if (!info.lan && !g.multiplayer.Online())
		{
			m.participants = info.participants;
			g.debug.side = m.Side();
			g.SyncControl();
		}
	}
	LocalView(a,g);
	// Earlier snapshots end after LocalView. Markers belong to the army
	// even if a different player takes command on a LAN continuation.
	if (info.rules>=Multiplayer::markerProtocol)
		for (auto& army : m.armies)
		{
			a(army.marker);
			if (!army.marker) continue;
			Require(map.yard.Contains(*army.marker));
			if (a.reading) army.marker = map.yard.Surface(*army.marker);
		}
	if (a.reading)
	{
		Require(a.input.empty());
		if (info.lan || g.multiplayer.Online()) AssignSeats(g,info);
		RestoreSites(m,info.rules);
	}
}
}

bool Checkpoint::Capture(Game& game)
{
	const auto& m = game.mission;
	info = {};
	info.rules = Multiplayer::protocol;
	info.level = unsigned(game.session.level);
	info.difficulty = unsigned(m.difficulty);
	info.startingTeam = m.Side();
	info.seed = game.multiplayer.seed;
	info.tick = unsigned(m.ticks);
	info.lan = unsigned(game.multiplayer.Online());
	info.participants = m.participants;
	info.setup = m.setup;
	for (unsigned i=0;i<m.armies.size();++i)
	{
		if (!m.armies[i].eliminated) info.alive |= 1u<<i;
		info.pads[i] = m.map.starts[i];
		info.plastik[i] = m.armies[i].plastik;
		info.energy[i] = m.armies[i].energy;
	}
	try
	{
		savegame::Archive a(false);
		savegame::World(a,game,info);
		info.rawSize = unsigned(a.output.size());
		packed = simplegl::compress_block(a.output);
		info.size = unsigned(packed.size());
		info.check = savegame::Check(info,packed);
		return info.Valid();
	}
	catch (const std::exception& e)
	{
		std::fprintf(stderr,"Save failed: %s\n",e.what());
		return false;
	}
}

bool Checkpoint::Verified() const
{
	return packed.size()==info.size && info.check==savegame::Check(info,packed);
}

bool Checkpoint::Restore(Game& game) const
{
	if (!info.Valid() || !Verified()) return false;
	try
	{
		std::vector<std::byte> raw(info.rawSize);
		if (!simplegl::decompress_block(packed,raw)) return false;
		savegame::Archive a(true,raw);
		savegame::World(a,game,info);
		return true;
	}
	catch (const std::exception& e)
	{
		std::fprintf(stderr,"Load failed: %s\n",e.what());
		return false;
	}
}
