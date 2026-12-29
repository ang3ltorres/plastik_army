#include "game.hpp"
#include "save/journal.hpp"

#include <SDL3/SDL.h>
#include <bit>
#include <type_traits>
#include <cstdio>
#include <filesystem>
#include <algorithm>
#include <unistd.h>

static_assert(std::endian::native==std::endian::little && std::has_unique_object_representations_v<SaveInfo>);

bool SaveInfo::Valid() const
{
	if (magic!=signature || version!=revision || (rules!=Multiplayer::protocol && rules!=Multiplayer::markerProtocol && rules!=0x434e5163) ||
		size==0 || size>maxPacked || !rawSize || rawSize>maxRaw || legacyDebug>1 ||
		level>=std::size(battlefields) || difficulty>=std::size(difficulties) || lan>1 ||
		tick>1u<<30 || participants>=256 || (lan && !(participants&1u))) return false;
	const auto teams = battlefields[level].Teams();
	if (startingTeam>=teams || !setup.Valid(teams) || (alive>>teams) || std::popcount(alive)<2 ||
		(!lan && participants && participants!=(1u<<startingTeam))) return false;
	unsigned used = 0;
	for (unsigned i=0;i<teams;++i)
	{
		if (pads[i]>=teams || (used&(1u<<pads[i])) || plastik[i]<0 || energy[i]<0 ||
			(setup.starts[i]!=MatchSetup::random && setup.starts[i]!=pads[i])) return false;
		used |= 1u<<pads[i];
	}
	return true;
}

bool SaveInfo::Allows(const MatchSetup& lobby, unsigned players) const
{
	if (!Valid() || !lobby.Valid(battlefields[level].Teams()) ||
		lobby.Active(players)!=alive || lobby.plastik!=setup.plastik || lobby.energy!=setup.energy) return false;
	for (unsigned side=0;side<battlefields[level].Teams();++side)
		if (lobby.starts[side]!=pads[side] || Alive(side)==(lobby.bots[side]==MatchSetup::closed)) return false;
	for (auto team : lobby.teams) if (!Alive(team)) return false;
	return true;
}

std::string SaveInfo::Description() const
{
	char caption[120];
	std::snprintf(caption,sizeof caption,"%s  /  %s  /  %s  /  %u:%02u",
		battlefields[level].title,armyPaints[setup.colors[startingTeam]].name,
		lan ? "LAN" : difficulties[difficulty],tick/3600,tick/60%60);
	return caption;
}

SaveSlot::SaveSlot()
{
	if (char* root = SDL_GetPrefPath("PlastikArmy","Conquest"))
	{
		path = std::string(root)+"quick.sav";
		SDL_free(root);
		Inspect();
	}
}

using File = std::unique_ptr<std::FILE,int (*)(std::FILE*)>;

static bool Open(const std::string& path, Checkpoint& save, bool headerOnly)
{
	File file(std::fopen(path.c_str(),"rb"),std::fclose);
	auto& h = save.info;
	if (!file || std::fread(&h,sizeof h,1,file.get())!=1) return false;
	if (h.magic!=SaveInfo::signature)
	{
		if (h.magic!=0x53514150) return false;
		save.legacy = std::make_shared<Journal>();
		if (!Journal::Read(path,*save.legacy,headerOnly)) return false;
		const auto& old = save.legacy->info;
		h = {};
		h.level = old.level;
		h.difficulty = old.difficulty;
		h.startingTeam = old.startingTeam;
		h.seed = old.seed;
		h.tick = old.tick;
		h.legacyDebug = old.debug;
		h.setup = old.setup;
		return true;
	}
	if (!h.Valid() || std::fseek(file.get(),0,SEEK_END)!=0 ||
		std::ftell(file.get())!=long(sizeof h+h.size)) return false;
	if (headerOnly) return true;
	save.packed.resize(h.size);
	return std::fseek(file.get(),long(sizeof h),SEEK_SET)==0 &&
		std::fread(save.packed.data(),1,h.size,file.get())==h.size && save.Verified();
}

std::string SaveSlot::FileName(unsigned slot) const
{
	if (slot>=count || path.empty()) return {};
	if (!slot) return path;
	const auto name = "mission-"+std::to_string(slot)+".pasav";
	return (std::filesystem::path(path).parent_path()/name).string();
}

// Earlier solo builds used a second set of filenames. Read them only
// when the shared slot is empty. All writes use the canonical name.
std::string SaveSlot::ReadPath(unsigned slot) const
{
	const auto name = FileName(slot);
	if (name.empty() || access(name.c_str(),F_OK)==0) return name;
	const auto old = slot ? "debug-"+std::to_string(slot)+".pasav" : "debug.sav";
	return (std::filesystem::path(path).parent_path()/old).string();
}

std::optional<Checkpoint> SaveSlot::Get(unsigned slot, bool headerOnly) const
{
	Checkpoint data;
	if (!Open(ReadPath(slot),data,headerOnly)) return {};
	return data;
}

void SaveSlot::Inspect()
{
	const auto data = Get(0,true);
	description = data ? data->info.Description() : std::string{};
}

bool SaveSlot::Read(unsigned slot)
{
	pending = Get(slot);
	if (!slot && pending) description = pending->info.Description();
	return pending.has_value();
}

bool SaveSlot::Write(Game& game, unsigned slot)
{
	const auto name = FileName(slot);
	if (name.empty() || game.multiplayer.Client() || !game.multiplayer.started ||
		game.restoring || game.mission.Finished()) return false;
	Checkpoint data;
	if (!data.Capture(game)) return false;
	// A failed or interrupted write must leave the previous slot usable.
	auto temp = name+".XXXXXX";
	const int fd = mkstemp(temp.data());
	if (fd<0) return false;
	auto* file = fdopen(fd,"wb");
	if (!file) { close(fd); std::remove(temp.c_str()); return false; }
	const bool written = std::fwrite(&data.info,sizeof data.info,1,file)==1 &&
		std::fwrite(data.packed.data(),1,data.packed.size(),file)==data.packed.size() &&
		std::fflush(file)==0 && fsync(fd)==0;
	if (std::fclose(file)!=0 || !written || std::rename(temp.c_str(),name.c_str())!=0)
	{
		std::remove(temp.c_str());
		return false;
	}
	if (!slot) description = data.info.Description();
	return true;
}

// Changing a save is a lobby edit. Keep the socket and every joined seat.
// The old file and its original directory stay untouched until Start.
bool GameSession::HostCheckpoint(unsigned index)
{
	if (multiplayer.Client() || launch || (!multiplayer.Online() && page!=Page::Network)) return false;
	auto data = save.Get(index);
	if (!data || data->legacy)
	{
		error = data && data->legacy ? "Load in solo and save again first" : "No compatible save";
		return false;
	}
	if (!multiplayer.Online())
	{
		choice = 0;
		Choose();
		if (!multiplayer.Online()) return false;
	}
	if (!fresh) fresh = NewMatch{setup,level,difficulty,multiplayer.seed};
	const auto& info = data->info;
	level = Battlefield(info.level);
	difficulty = Difficulty(info.difficulty);
	multiplayer.seed = info.seed;
	setup = info.setup;
	setup.limit = std::max({2u,setup.limit,unsigned(std::popcount(multiplayer.connected))});
	const unsigned sides = battlefields[info.level].Teams();
	for (unsigned side=0;side<sides;++side)
	{
		setup.starts[side] = info.pads[side];
		if (!info.Alive(side)) setup.bots[side] = MatchSetup::closed;
		else if (setup.bots[side]==MatchSetup::closed) setup.bots[side] = MatchSetup::preset;
	}
	// Reuse surviving LAN seats. For a solo file offer each guest a
	// different live army first. The host can freely regroup everyone.
	unsigned next = info.startingTeam;
	for (auto& side : setup.teams)
	{
		while (!info.Alive(next)) next = (next+1)%sides;
		if (!info.lan || !info.Alive(side)) side = next;
		next = (next+1)%sides;
	}
	save.pending = std::move(data);
	mapPicker = colorPicker = -1;
	error.clear();
	return true;
}

void GameSession::FreshMatch()
{
	if (!fresh || !Rehosting() || multiplayer.Client() || launch) return;
	setup = fresh->setup;
	setup.limit = std::max(setup.limit,unsigned(std::popcount(multiplayer.connected)));
	level = fresh->level;
	difficulty = fresh->difficulty;
	multiplayer.seed = fresh->seed;
	save.pending.reset();
	fresh.reset();
	error.clear();
	mapPicker = colorPicker = -1;
}

bool GameSession::LoadCheckpoint(unsigned index)
{
	if (multiplayer.Online()) return false;
	if (!save.Read(index))
	{
		error = "No compatible save";
		return false;
	}
	error.clear();
	launch = true;
	return true;
}

bool Game::Save(unsigned index)
{
	if (multiplayer.Client() || mission.Finished() || restoring) return false;
	const bool saved = session.save.Write(*this,index);
	saveNotice = !saved ? "Unable to save" : index ? "Saved to slot "+std::to_string(index) : "Mission saved";
	mission.Notify(saveNotice);
	return saved;
}

bool Game::Load(unsigned index)
{
	if (multiplayer.Online() || restoring) return false;
	if (!session.LoadCheckpoint(index))
	{
		saveNotice = session.error;
		mission.Notify(saveNotice);
		return false;
	}
	disconnect = true;
	return true;
}

void Game::Grant(unsigned side, bool energy)
{
	if (!DebugAllowed()) return;
	auto& army = mission.armies[side];
	(energy ? army.energy : army.plastik) += 500;
	mission.Notify(energy ? "Team supplied   /   +500 energy" : "Team supplied   /   +500 PLASTIK");
}

bool Game::Restore()
{
	if (!session.save.pending || mission.ticks) return false;
	auto data = std::move(*session.save.pending);
	session.save.pending.reset();
	const auto& h = data.info;
	saveNotice = "Save does not match this build";
	if (unsigned(session.level)!=h.level || multiplayer.seed!=h.seed)
		return false;
	if (!multiplayer.Online() && !data.legacy)
	{
		// Escape while the map was loading cancels the pending restore.
		SDL_Event event;
		while (renderer.poll_event(event))
		{
			exitRequested = event.type==SDL_EVENT_QUIT || event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED;
			if (exitRequested || (event.type==SDL_EVENT_KEY_DOWN && event.key.scancode==SDL_SCANCODE_ESCAPE))
			{
				saveNotice.clear();
				return false;
			}
		}
	}
	if (!(data.legacy ? data.legacy->Replay(*this) : data.Restore(*this))) return false;
	flight = {};
	blockFire = true;
	if (!multiplayer.Online()) OpenPause();
	saveNotice = "Mission restored";
	mission.Notify(saveNotice);
	return true;
}
