#pragma once
#include "setup.hpp"

#include "multiplayer.hpp"

#include <optional>
#include <string>
#include <vector>

class Game;

// Debug changes stay local. They are never valid LAN commands. Store the
// resolved cell or unit position so replay needs no cursor or open palette.
struct SandboxEdit
{
	enum Kind : unsigned { Team, Grant, Soldier, Vehicle, Building };
	Kind kind;
	unsigned side{}, item{}, turns{}, drag{};
	float x{}, z{}, startX{}, startZ{};
};

// Selection matters even without an order. An idle selected ally keeps
// its place when a marching neighbor asks to pass in a solo mission.
struct SoloSelection
{
	unsigned side = maxArmies;
	UnitMask units{};
	unsigned reserved[4]{};
};

struct SoloEvent
{
	enum Kind : unsigned { Order, Edit, Selection };
	unsigned tick{};
	Kind kind{};
	std::array<unsigned,9> payload;

	[[nodiscard]] bool Valid(bool debug) const;
	void Apply(Game& game) const;
};

// A save contains the map seed and local orders. The ordinary 60 Hz mission
// reconstructs entities, physics, fog and in-flight projectiles together.
struct Checkpoint
{
	struct Header
	{
		unsigned magic{}, version{}, rules{}, debug{};
		unsigned level{}, difficulty{}, startingTeam{}, seed{}, tick{};
		unsigned count{}, sites{}, state{}, check{};
		float x{}, z{}, yaw{}, pitch{}, zoom{};
		unsigned speed{}, minimap{};
		int building = -1, project{};
		UnitMask selected;
		PerArmy<unsigned> savedGroups{};
		std::array<std::uint16_t,maxArmies*UnitMask::capacity> groups{};
		MatchSetup setup;
	};
	Header info;
	std::vector<SoloEvent> events;
	std::vector<unsigned> factories;
};

// The lobby reads the header only. Load the order history on request and
// validate it before leaving a live game.
struct SaveSlot
{
	explicit SaveSlot(bool sandbox);
	bool debug;
	std::string path, description;
	std::optional<Checkpoint> pending;
	void Inspect();
	bool Write(const Game& game);
	bool Read();
};
