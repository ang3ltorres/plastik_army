#pragma once

#include "setup.hpp"

#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

class Game;
struct Journal;

// Fixed-width little-endian directory shared with the LAN briefing.
// Inspect it without loading the map or decompressing the world.
struct SaveInfo
{
	static constexpr unsigned signature = 0x56415350; // PSAV
	static constexpr unsigned revision = 1;
	static constexpr unsigned maxPacked = 8u<<20, maxRaw = 32u<<20;

	unsigned magic = signature, version = revision, rules{}, size{}, rawSize{}, check{};
	// Keep this word for checksums of existing version 1 snapshots. New saves write zero.
	unsigned legacyDebug{}, level{}, difficulty{}, startingTeam{}, seed{}, tick{};
	unsigned lan{}, participants{}, alive{};
	PerArmy<unsigned> pads{};
	PerArmy<int> plastik{}, energy{};
	MatchSetup setup;

	bool Valid() const;
	bool Allows(const MatchSetup& lobby, unsigned players) const;
	std::string Description() const;
	bool Alive(unsigned side) const { return (alive & (1u<<side))!=0; }
	bool operator==(const SaveInfo&) const = default;
};
static_assert(sizeof(SaveInfo)==(15+3*maxArmies)*4+sizeof(MatchSetup));

struct Checkpoint
{
	SaveInfo info;
	std::vector<std::byte> packed;
	std::shared_ptr<Journal> legacy;
	bool Capture(Game& game);
	bool Verified() const;
	bool Restore(Game& game) const;
};

struct SaveSlot
{
	static constexpr unsigned count = 6;
	SaveSlot();
	std::string path, description;
	std::optional<Checkpoint> pending;
	bool Snapshot() const { return pending && !pending->legacy; }
	void Inspect();
	std::string FileName(unsigned slot) const;
	std::string ReadPath(unsigned slot) const;
	std::optional<Checkpoint> Get(unsigned slot, bool headerOnly = false) const;
	bool Write(Game& game, unsigned slot = 0);
	bool Read(unsigned slot = 0);
};
