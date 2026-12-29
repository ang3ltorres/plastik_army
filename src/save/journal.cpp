#include "journal.hpp"
#include "../game.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <unistd.h>

using Header = Journal::Header;
static constexpr unsigned signature = 0x53514150; // PAQS
static constexpr unsigned format = 6;
static constexpr unsigned maxEvents = 1u<<20;
static_assert(sizeof(Header)==sizeof(MatchSetup)+30*4+sizeof(UnitMask)+16*Mission::teamSize);
static_assert(sizeof(SoloEvent)==44 && sizeof(Command)==sizeof(SandboxEdit));

bool SoloEvent::Valid(bool debug) const
{
	if (kind==Order) return std::bit_cast<Command>(payload).Valid();
	if (kind==Selection)
	{
		const auto selection = std::bit_cast<SoloSelection>(payload);
		return selection.side<maxArmies && selection.units.Count()<=Mission::squadLimit;
	}
	if (!debug || kind!=Edit) return false;
	const auto edit = std::bit_cast<SandboxEdit>(payload);
	if (edit.kind==SandboxEdit::Team) return edit.side<=maxArmies;
	if (edit.side>=maxArmies || edit.turns>=4 || edit.drag>1 ||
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
	if (edit.kind!=SandboxEdit::Team && edit.side>=mission.armies.size()) return;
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
static unsigned Hash(std::span<const std::byte> bytes, unsigned sum = 2166136261u)
{
	for (auto byte : bytes) sum = (sum^unsigned(byte))*16777619u;
	return sum;
}

static unsigned FileCheck(unsigned sum, std::span<const SoloEvent> events, std::span<const unsigned> factories)
{
	return Hash(std::as_bytes(factories),Hash(std::as_bytes(events),sum));
}

// The original journal ended with four sets of squad bindings and a
// four-army lobby. Verify its bytes before expanding those arrays.
struct LegacyHeader
{
	std::array<std::byte,offsetof(Header,savedGroups)> common;
	std::array<unsigned,4> savedGroups;
	std::array<std::uint16_t,4*Mission::teamSize> groups;
	std::array<unsigned,4> colors, starts, bots;
	std::array<unsigned,8> teams;
	std::array<unsigned,4> commanders;
	unsigned limit;
	int plastik, energy;

	void Expand(Header& h) const
	{
		std::ranges::copy(common,std::as_writable_bytes(std::span(&h,1)).begin());
		std::ranges::copy(savedGroups,h.savedGroups.begin());
		std::ranges::copy(groups,h.groups.begin());
		auto& setup = h.setup;
		std::ranges::copy(colors,setup.colors.begin());
		std::ranges::copy(starts,setup.starts.begin());
		std::ranges::copy(bots,setup.bots.begin());
		std::ranges::copy(commanders,setup.commanders.begin());
		std::ranges::replace(setup.starts,4u,MatchSetup::random);
		setup.teams = teams;
		setup.limit = limit;
		setup.plastik = plastik;
		setup.energy = energy;
		// A saved uniform can use any lamp, even on a four-army map.
		unsigned color = 0;
		for (unsigned i=4;i<maxArmies;++i)
		{
			while (std::ranges::find(colors,color)!=colors.end()) ++color;
			setup.colors[i] = color++;
			setup.bots[i] = MatchSetup::closed;
		}
	}
};
static_assert(sizeof(LegacyHeader)==1252);

using File = std::unique_ptr<std::FILE,int (*)(std::FILE*)>;

static bool ReadHeader(const File& file, bool debug, Header& h, unsigned* hash = nullptr)
{
	if (!file || std::fseek(file.get(),0,SEEK_END)!=0) return false;
	const auto size = std::ftell(file.get());
	unsigned prefix[2];
	if (size<long(sizeof(LegacyHeader)) || std::fseek(file.get(),0,SEEK_SET)!=0 ||
		std::fread(prefix,sizeof prefix,1,file.get())!=1 || prefix[0]!=signature ||
		std::fseek(file.get(),0,SEEK_SET)!=0) return false;
	const bool legacy = prefix[1]==5;
	if (legacy)
	{
		LegacyHeader old;
		if (std::fread(&old,sizeof old,1,file.get())!=1) return false;
		old.Expand(h);
		if (h.rules<0x434e515d || h.rules>0x434e5160 || h.level>unsigned(Battlefield::Range)) return false;
		if (hash)
		{
			std::fill_n(old.common.begin()+offsetof(Header,check),sizeof(unsigned),std::byte{});
			*hash = Hash(std::as_bytes(std::span(&old,1)));
		}
	}
	else
	{
		if (prefix[1]!=format || std::fread(&h,sizeof h,1,file.get())!=1 ||
			h.rules!=0x434e5162 || h.level>=std::size(battlefields)) return false;
		if (hash)
		{
			auto copy = h;
			copy.check = 0;
			*hash = Hash(std::as_bytes(std::span(&copy,1)));
		}
	}
	const auto& field = battlefields[h.level];
	const auto& settings = h.setup;
	return h.debug==unsigned(debug) &&
		settings.Valid(field.padCount) && h.startingTeam<field.Teams() && h.difficulty<std::size(difficulties) &&
		h.speed<std::size(DebugMenu::rates) && h.minimap<=1 &&
		h.count<=maxEvents && h.sites<=WallGrid::maxWidth*WallGrid::maxWidth &&
		h.tick<=60*60*60*8 && h.selected.Count()<=Mission::squadLimit &&
		std::abs(h.x)<=Yard::maxExtent && std::abs(h.z)<=Yard::maxExtent &&
		std::isfinite(h.yaw) && h.pitch>=StrategyCamera::minPitch && h.pitch<=1.47f &&
		h.zoom>=1 && h.zoom<=4*Yard::maxExtent &&
		std::size_t(size)==(legacy ? sizeof(LegacyHeader) : sizeof(Header))+sizeof(SoloEvent)*h.count+sizeof(unsigned)*h.sites;
}

bool Journal::Read(const std::string& path, bool debug, Journal& data, bool headerOnly)
{
	auto& h = data.info;
	File file(std::fopen(path.c_str(),"rb"),std::fclose);
	unsigned hash{};
	if (!ReadHeader(file,debug,h,&hash)) return false;
	if (headerOnly) return true;
	data.events.resize(h.count);
	data.factories.resize(h.sites);
	if ((h.count && std::fread(data.events.data(),sizeof(SoloEvent),h.count,file.get())!=h.count) ||
		(h.sites && std::fread(data.factories.data(),sizeof(unsigned),h.sites,file.get())!=h.sites) ||
		h.check!=FileCheck(hash,data.events,data.factories)) return false;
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
	return true;
}

bool Journal::Replay(Game& game) const
{
	auto& mission = game.mission;
	auto& session = game.session;
	auto& restoring = game.restoring;
	auto& saveNotice = game.saveNotice;
	auto& exitRequested = game.exitRequested;
	const auto& h = info;
	if (game.multiplayer.Online() || mission.Side()!=h.startingTeam || unsigned(mission.difficulty)!=h.difficulty) return false;
	// A command issued immediately before F9 is already effective even
	// though no physics tick has elapsed. Apply the final tick's inputs
	// too, without advancing past that exact point.
	restoring = true;
	std::size_t cursor = 0;
	Uint64 nextFrame = 0;
	for (;;)
	{
		const auto tick = unsigned(mission.ticks);
		while (cursor<events.size() && events[cursor].tick==tick) events[cursor++].Apply(game);
		if (tick==h.tick || mission.Finished()) break;
		if (tick%30==0 && SDL_GetTicks()>=nextFrame)
		{
			SDL_Event event;
			while (game.renderer.poll_event(event))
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
		game.MissionStep(1.f/60);
	}
	restoring = false;
	if (unsigned(mission.ticks)!=h.tick || cursor!=events.size() || Multiplayer::Checksum(game,h.rules)!=h.state) return false;

	// UI state is local, never part of the simulated command stream.
	// Rebind building selections by stable ID after the replay.
	game.SyncControl();
	mission.savedGroups = h.savedGroups;
	for (unsigned i=0;i<mission.roster.size();++i)
	{
		auto& member = mission.roster[i];
		member.groups = h.groups[i];
		member.selected = i/Mission::teamSize==mission.Side() && member.Alive() && h.selected.Contains(i%Mission::teamSize);
	}
	for (auto id : factories)
		if (auto* site = mission.armies[mission.Side()].FindSite(id); site && site->built) game.factories.push_back(site);
	if (unsigned(h.building)<mission.buildings.size() && mission.buildings[unsigned(h.building)].side==int(mission.Side()))
		game.selectedBuilding = unsigned(h.building);
	if (mission.projects.contains(h.project)) game.selectedProject = h.project;
	auto& strategy = game.strategy;
	strategy.Stop();
	strategy.center = {h.x,0,h.z};
	strategy.zoom = strategy.targetZoom = h.zoom;
	strategy.yaw = h.yaw;
	strategy.pitch = h.pitch;
	strategy.Clamp();
	strategy.Orbit(0,0);
	game.debug.speed = h.speed;
	game.minimap.enabled = h.minimap;
	return true;
}
