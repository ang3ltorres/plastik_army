#include "game.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <memory>
#include <unistd.h>

using Header = Checkpoint::Header;
static constexpr unsigned signature = 0x53514150; // PAQS
static constexpr unsigned format = 5;
static constexpr unsigned maxEvents = 1u<<20;
static_assert(sizeof(Header)==sizeof(MatchSetup)+26*4+sizeof(UnitMask)+8*Mission::teamSize);
static_assert(sizeof(SoloEvent)==44 && sizeof(Command)==sizeof(SandboxEdit));

bool SoloEvent::Valid(bool debug) const
{
	if (kind==Order) return std::bit_cast<Command>(payload).Valid();
	if (kind==Selection)
	{
		const auto selection = std::bit_cast<SoloSelection>(payload);
		return selection.side<4 && selection.units.Count()<=Mission::squadLimit;
	}
	if (!debug || kind!=Edit) return false;
	const auto edit = std::bit_cast<SandboxEdit>(payload);
	if (edit.kind==SandboxEdit::Team) return edit.side<=4;
	if (edit.side>=4 || edit.turns>=4 || edit.drag>1 ||
		!(std::abs(edit.x)<=Yard::maxExtent && std::abs(edit.z)<=Yard::maxExtent &&
		  std::abs(edit.startX)<=Yard::maxExtent && std::abs(edit.startZ)<=Yard::maxExtent)) return false;
	switch (edit.kind)
	{
	case SandboxEdit::Grant: return edit.item<=1;
	case SandboxEdit::Soldier: return edit.item<std::size(infantry)-1;
	case SandboxEdit::Vehicle: return edit.item<std::size(fleet);
	case SandboxEdit::Building: return edit.item<std::size(DebugMenu::buildings);
	default: return false;
	}
}

void Game::Record(SoloEvent event)
{
	// Keep one extra event as an overflow marker. Very long games
	// continue to run, without recording an unbounded history.
	if (!restoring && journal.size()<=maxEvents) journal.push_back(event);
}

void Game::RecordSelection()
{
	if (multiplayer.Online() || restoring || mission.Observing()) return;
	const auto selected = Selection();
	if (mission.Side()==lastSelection.side && selected==lastSelection.units) return;
	lastSelection = {mission.Side(),selected};
	Record({unsigned(mission.ticks),SoloEvent::Selection,std::bit_cast<std::array<unsigned,9>>(lastSelection)});
}

void Game::RecordEdit(SandboxEdit edit)
{
	if (DebugAllowed() && !restoring)
		Record({unsigned(mission.ticks),SoloEvent::Edit,std::bit_cast<std::array<unsigned,9>>(edit)});
}

void Game::Grant(unsigned side, bool energy)
{
	RecordEdit({SandboxEdit::Grant,side,unsigned(energy)});
	auto& army = mission.armies[side];
	(energy ? army.energy : army.plastik) += 500;
	mission.Notify(energy ? "Team supplied   /   +500 energy" : "Team supplied   /   +500 PLASTIK");
}

void SoloEvent::Apply(Game& game) const
{
	if (kind==Order) game.Execute(0,std::bit_cast<Command>(payload));
	else if (kind==Edit) game.ApplyEdit(std::bit_cast<SandboxEdit>(payload));
	else
	{
		const auto selection = std::bit_cast<SoloSelection>(payload);
		if (selection.side!=game.mission.Side()) return;
		for (unsigned i=0;i<Mission::teamSize;++i)
			game.mission.roster[selection.side*Mission::teamSize+i].selected = selection.units.Contains(i);
	}
}

void Game::ApplyEdit(const SandboxEdit& edit)
{
	if (!restoring || !DebugAllowed()) return;
	if (edit.kind==SandboxEdit::Team) { SwitchTeam(edit.side); return; }
	if (edit.kind==SandboxEdit::Grant) { Grant(edit.side,edit.item!=0); return; }
	// Re-enter the palette's ordinary validation and deployment path.
	// A wall drag must still pass as a whole before placing any part.
	const auto previous = debug;
	debug.open = true;
	debug.side = edit.side;
	debug.index = edit.item;
	debug.tab = edit.kind==SandboxEdit::Building ? DebugMenu::Tab::Buildings :
		edit.kind==SandboxEdit::Soldier ? DebugMenu::Tab::Troops : DebugMenu::Tab::Fleet;
	rotation = edit.turns;
	if (edit.drag) wallStart = simplegl::Vec3{edit.startX,0,edit.startZ};
	DebugSpawn({edit.x,0,edit.z});
	debug = previous;
	wallStart.reset();
	rotation = 0;
}

// Same-build Linux saves use the same padding-free command representation
// as LAN. The file check catches accidental damage before any input runs.
// The independent simulation check catches a mismatched world after replay.
static unsigned FileCheck(Header header, std::span<const SoloEvent> events, std::span<const unsigned> factories)
{
	header.check = 0;
	unsigned sum = 2166136261u;
	const auto add = [&](auto values) {
		for (auto byte : std::as_bytes(values)) sum = (sum^unsigned(byte))*16777619u;
	};
	add(std::span(&header,1));
	add(events);
	add(factories);
	return sum;
}

static std::string Description(const Header& h)
{
	char caption[120];
	std::snprintf(caption,sizeof caption,"%s  /  %s  /  %s  /  %u:%02u",
		battlefields[h.level].title,armyPaints[h.setup.colors[h.startingTeam]].name,difficulties[h.difficulty],h.tick/3600,h.tick/60%60);
	return caption;
}

SaveSlot::SaveSlot(bool sandbox) : debug(sandbox)
{
	if (char* root = SDL_GetPrefPath("PlastikArmy","Conquest"))
	{
		path = std::string(root)+(debug ? "debug.sav" : "quick.sav");
		SDL_free(root);
		Inspect();
	}
}

using File = std::unique_ptr<std::FILE,int (*)(std::FILE*)>;

static bool ReadHeader(const File& file, bool debug, Header& h)
{
	if (!file || std::fseek(file.get(),0,SEEK_END)!=0) return false;
	const auto size = std::ftell(file.get());
	if (size<long(sizeof(Header)) || std::fseek(file.get(),0,SEEK_SET)!=0 ||
		std::fread(&h,sizeof h,1,file.get())!=1) return false;
	// Older journals use the same events. Restore still verifies the
	// simulated state, which can differ after a death or aircraft order.
	const bool compatible = h.rules==Multiplayer::protocol ||
		(Multiplayer::protocol==0x434e5160 && h.rules>=0x434e515d && h.rules<=0x434e515f);
	return h.magic==signature && h.version==format && compatible && h.debug==unsigned(debug) &&
		h.setup.Valid() && h.startingTeam<teamNames.size() && h.level<std::size(battlefields) && h.difficulty<std::size(difficulties) &&
		h.speed<std::size(DebugMenu::rates) && h.minimap<=1 &&
		h.count<=maxEvents && h.sites<=WallGrid::maxWidth*WallGrid::maxWidth &&
		h.tick<=60*60*60*8 && h.selected.Count()<=Mission::squadLimit &&
		std::abs(h.x)<=Yard::maxExtent && std::abs(h.z)<=Yard::maxExtent &&
		std::isfinite(h.yaw) && h.pitch>=StrategyCamera::minPitch && h.pitch<=1.47f &&
		h.zoom>=1 && h.zoom<=4*Yard::maxExtent &&
		std::size_t(size)==sizeof(Header)+sizeof(SoloEvent)*h.count+sizeof(unsigned)*h.sites;
}

void SaveSlot::Inspect()
{
	Header h;
	File file(std::fopen(path.c_str(),"rb"),std::fclose);
	description = ReadHeader(file,debug,h) ? Description(h) : std::string{};
}

bool SaveSlot::Read()
{
	pending.reset();
	Checkpoint data;
	auto& h = data.info;
	File file(std::fopen(path.c_str(),"rb"),std::fclose);
	if (!ReadHeader(file,debug,h)) return false;
	data.events.resize(h.count);
	data.factories.resize(h.sites);
	if ((h.count && std::fread(data.events.data(),sizeof(SoloEvent),h.count,file.get())!=h.count) ||
		(h.sites && std::fread(data.factories.data(),sizeof(unsigned),h.sites,file.get())!=h.sites) ||
		h.check!=FileCheck(h,data.events,data.factories)) return false;
	for (const auto mask : h.savedGroups)
		if (mask & ~numberedGroups) return false;
	for (const auto mask : h.groups)
		if (mask & ~(numberedGroups | 128u)) return false;
	unsigned previous = 0;
	for (const auto& event : data.events)
	{
		if (event.tick<previous || event.tick>h.tick || !event.Valid(debug)) return false;
		previous = event.tick;
	}
	description = Description(h);
	pending.emplace(std::move(data));
	return true;
}

bool SaveSlot::Write(const Game& game)
{
	const auto& m = game.mission;
	if (path.empty() || game.multiplayer.Online() || game.restoring || m.Finished() || game.DebugAllowed()!=debug ||
		game.journal.size()>maxEvents || m.ticks>60*60*60*8) return false;
	const auto& camera = game.strategy;
	Header h{signature,format,Multiplayer::protocol,unsigned(debug),
		unsigned(game.session.level),unsigned(m.difficulty),unsigned(game.session.startingTeam),game.multiplayer.seed,unsigned(m.ticks),
		unsigned(game.journal.size()),unsigned(game.factories.size()),Multiplayer::Checksum(game),0,
		camera.center.x,camera.center.z,camera.yaw,camera.pitch,camera.zoom,game.debug.speed,unsigned(game.minimap.enabled),
		game.selectedBuilding ? int(*game.selectedBuilding) : -1,game.selectedProject,game.Selection(),m.savedGroups,{},m.setup};
	for (unsigned i=0;i<m.roster.size();++i) h.groups[i] = std::uint16_t(m.roster[i].groups);
	std::vector<unsigned> factories;
	for (const auto* site : game.factories) factories.push_back(unsigned(site->building));
	h.check = FileCheck(h,game.journal,factories);

	// Write beside the old save and replace it only after the complete
	// file reaches disk. An interrupted save leaves the previous slot intact.
	auto temp = path+".XXXXXX";
	const int fd = mkstemp(temp.data());
	if (fd<0) return false;
	auto* file = fdopen(fd,"wb");
	if (!file) { close(fd); std::remove(temp.c_str()); return false; }
	const bool written = std::fwrite(&h,sizeof h,1,file)==1 &&
		(!h.count || std::fwrite(game.journal.data(),sizeof(SoloEvent),h.count,file)==h.count) &&
		(!h.sites || std::fwrite(factories.data(),sizeof(unsigned),h.sites,file)==h.sites) &&
		std::fflush(file)==0 && fsync(fd)==0;
	if (std::fclose(file)!=0 || !written || std::rename(temp.c_str(),path.c_str())!=0)
	{
		std::remove(temp.c_str());
		return false;
	}
	description = Description(h);
	return true;
}

bool GameSession::LoadCheckpoint()
{
	if (multiplayer.Online()) return false;
	if (!save.Read())
	{
		error = "No compatible save";
		return false;
	}
	error.clear();
	launch = true;
	return true;
}

bool Game::Save()
{
	if (multiplayer.Online() || mission.Finished() || restoring) return false;
	const bool saved = session.save.Write(*this);
	saveNotice = saved ? "Mission saved" : "Unable to save";
	mission.Notify(saveNotice);
	return saved;
}

bool Game::Load()
{
	if (multiplayer.Online() || restoring) return false;
	if (!session.LoadCheckpoint())
	{
		saveNotice = session.error;
		mission.Notify(saveNotice);
		return false;
	}
	disconnect = true;
	return true;
}

bool Game::Restore()
{
	if (!session.save.pending || multiplayer.Online() || mission.ticks) return false;
	auto data = std::move(*session.save.pending);
	session.save.pending.reset();
	const auto& h = data.info;
	journal = std::move(data.events);
	saveNotice = "Save does not match this build";
	if (unsigned(DebugAllowed())!=h.debug || unsigned(session.level)!=h.level ||
		mission.Side()!=h.startingTeam || unsigned(mission.difficulty)!=h.difficulty || multiplayer.seed!=h.seed) return false;

	// A command issued immediately before F9 is already effective even
	// though no physics tick has elapsed. Apply the final tick's inputs
	// too, without advancing past that exact point.
	restoring = true;
	std::size_t cursor = 0;
	Uint64 nextFrame = 0;
	for (;;)
	{
		const auto tick = unsigned(mission.ticks);
		while (cursor<journal.size() && journal[cursor].tick==tick) journal[cursor++].Apply(*this);
		if (tick==h.tick || mission.Finished()) break;
		if (tick%30==0 && SDL_GetTicks()>=nextFrame)
		{
			SDL_Event event;
			while (renderer.poll_event(event))
			{
				exitRequested = event.type==SDL_EVENT_QUIT || event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED;
				if (exitRequested || (event.type==SDL_EVENT_KEY_DOWN && event.key.scancode==SDL_SCANCODE_ESCAPE))
				{
					saveNotice.clear();
					restoring = false;
					return false;
				}
			}
			session.DrawMenu(tick);
			nextFrame = SDL_GetTicks()+40;
		}
		MissionStep(1.f/60);
	}
	restoring = false;
	if (unsigned(mission.ticks)!=h.tick || cursor!=journal.size() || Multiplayer::Checksum(*this)!=h.state) return false;

	// UI state is local, never part of the simulated command stream.
	// Rebind building selections by stable ID after the replay.
	SyncControl();
	mission.savedGroups = h.savedGroups;
	for (unsigned i=0;i<mission.roster.size();++i)
	{
		auto& member = mission.roster[i];
		member.groups = h.groups[i];
		member.selected = i/Mission::teamSize==mission.Side() && member.Alive() && h.selected.Contains(i%Mission::teamSize);
	}
	for (auto id : data.factories)
		if (auto* site = mission.armies[mission.Side()].FindSite(id); site && site->built) factories.push_back(site);
	if (unsigned(h.building)<mission.buildings.size() && mission.buildings[unsigned(h.building)].side==int(mission.Side()))
		selectedBuilding = unsigned(h.building);
	if (mission.projects.contains(h.project)) selectedProject = h.project;
	strategy.Stop();
	strategy.center = {h.x,0,h.z};
	strategy.zoom = strategy.targetZoom = h.zoom;
	strategy.yaw = h.yaw;
	strategy.pitch = h.pitch;
	strategy.Clamp();
	strategy.Orbit(0,0);
	debug.speed = h.speed;
	minimap.enabled = h.minimap;
	flight = {};
	blockFire = true;
	OpenPause();
	saveNotice = "Mission restored";
	mission.Notify(saveNotice);
	return true;
}
