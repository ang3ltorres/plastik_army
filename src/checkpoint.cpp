#include "game.hpp"
#include "save/journal.hpp"

#include <SDL3/SDL.h>
#include <bit>
#include <cstdio>
#include <unistd.h>

static_assert(std::endian::native==std::endian::little && std::has_unique_object_representations_v<SaveInfo>);

bool SaveInfo::Valid(bool sandbox) const
{
	if (magic!=signature || version!=revision || rules!=Multiplayer::protocol ||
		size==0 || size>maxPacked || !rawSize || rawSize>maxRaw || debug!=unsigned(sandbox) ||
		level>=std::size(battlefields) || difficulty>=std::size(difficulties) || lan>1 ||
		tick>1u<<30 || participants>=256 || (lan && (debug || !(participants&1u)))) return false;
	const auto teams = battlefields[level].Teams();
	if (startingTeam>=teams || !setup.Valid(teams) || (alive>>teams) || std::popcount(alive)<2 ||
		(!lan && participants!=(1u<<startingTeam) && !(debug && !participants))) return false;
	unsigned used = 0;
	for (unsigned i=0;i<teams;++i)
	{
		if (pads[i]>=teams || (used&(1u<<pads[i])) || plastik[i]<0 || energy[i]<0 ||
			(setup.starts[i]!=MatchSetup::random && setup.starts[i]!=pads[i])) return false;
		used |= 1u<<pads[i];
	}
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

static bool Open(const std::string& path, bool debug, Checkpoint& save, bool headerOnly)
{
	File file(std::fopen(path.c_str(),"rb"),std::fclose);
	auto& h = save.info;
	if (!file || std::fread(&h,sizeof h,1,file.get())!=1) return false;
	if (h.magic!=SaveInfo::signature)
	{
		if (h.magic!=0x53514150) return false;
		save.legacy = std::make_shared<Journal>();
		if (!Journal::Read(path,debug,*save.legacy,headerOnly)) return false;
		const auto& old = save.legacy->info;
		h = {};
		h.level = old.level;
		h.difficulty = old.difficulty;
		h.startingTeam = old.startingTeam;
		h.seed = old.seed;
		h.tick = old.tick;
		h.debug = old.debug;
		h.setup = old.setup;
		return true;
	}
	if (!h.Valid(debug) || std::fseek(file.get(),0,SEEK_END)!=0 ||
		std::ftell(file.get())!=long(sizeof h+h.size)) return false;
	if (headerOnly) return true;
	save.packed.resize(h.size);
	return std::fseek(file.get(),long(sizeof h),SEEK_SET)==0 &&
		std::fread(save.packed.data(),1,h.size,file.get())==h.size && save.Verified();
}

void SaveSlot::Inspect()
{
	Checkpoint data;
	description = Open(path,debug,data,true) ? data.info.Description() : std::string{};
}

bool SaveSlot::Read()
{
	pending.reset();
	Checkpoint data;
	if (!Open(path,debug,data,false)) return false;
	description = data.info.Description();
	pending.emplace(std::move(data));
	return true;
}

bool SaveSlot::Write(Game& game)
{
	if (path.empty() || game.multiplayer.Client() || !game.multiplayer.started ||
		game.restoring || game.mission.Finished() || game.DebugAllowed()!=debug) return false;
	Checkpoint data;
	if (!data.Capture(game)) return false;
	// A failed or interrupted write must leave the previous slot usable.
	auto temp = path+".XXXXXX";
	const int fd = mkstemp(temp.data());
	if (fd<0) return false;
	auto* file = fdopen(fd,"wb");
	if (!file) { close(fd); std::remove(temp.c_str()); return false; }
	const bool written = std::fwrite(&data.info,sizeof data.info,1,file)==1 &&
		std::fwrite(data.packed.data(),1,data.packed.size(),file)==data.packed.size() &&
		std::fflush(file)==0 && fsync(fd)==0;
	if (std::fclose(file)!=0 || !written || std::rename(temp.c_str(),path.c_str())!=0)
	{
		std::remove(temp.c_str());
		return false;
	}
	description = data.info.Description();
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
	if (multiplayer.Client() || mission.Finished() || restoring) return false;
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

void Game::Grant(unsigned side, bool energy)
{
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
	if (unsigned(DebugAllowed())!=h.debug || unsigned(session.level)!=h.level || multiplayer.seed!=h.seed)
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
