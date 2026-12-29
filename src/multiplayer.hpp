#pragma once

#include "unit_mask.hpp"
#include "setup.hpp"

#include <simplegl/network.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct MultiplayerOptions
{
	enum class Mode { Offline, Host, Join };
	Mode mode = Mode::Offline;
	std::string address;
	std::uint16_t port = 24680;
};

// Only intentions travel from players to the host. The mission validates
// costs, ownership, range, occupancy and cooldowns on the assigned tick.
enum class FieldOrder { Follow, Advance, Hold };

enum class Action : std::uint32_t
{
	Move, AttackMove, QueueMove, QueueAttackMove, Patrol, Hold, Delete, Demolish, Melt, AutoRepair, Haul, Plant, Escort, FactoryMask, Train, TrainEach, Cancel,
	Reinforce, AttackRally, Rally, Build, Wall, Wire,
	QueueBuild, QueueWall, QueueWire, Assist, QueueAssist, CancelSite, FocusDefense, PrepareCall, LaunchCall, CancelCall,
	Take, TakeDefense, Release, Board, Equip, Jump, Crouch, Prone, Reload, Input, Melee, Shoot, Signal, Mark,
	// Client finished loading. Never recorded in the simulation history.
	Ready,
	// Host-only messages.
	Participants, Check, Welcome, Advance, Salvage
};

struct Command
{
	Action action{};
	int arg = -1, target = -1;
	UnitMask selection{};
	float x{}, z{};
	bool Valid(std::size_t armies = maxArmies) const;
};

struct Record
{
	unsigned tick{}, slot{};
	Command command;
};

class Game;
struct GameSession;
struct Mission;

struct Multiplayer
{
	static constexpr std::size_t capacity = 8;
	static constexpr unsigned markerProtocol = 0x434e5164;
	static constexpr unsigned selfBuildProtocol = 0x434e5168;
	static constexpr unsigned protocol = selfBuildProtocol;
	static unsigned Checksum(const Game& game, unsigned rules = protocol);
	using Mode = MultiplayerOptions::Mode;
	explicit Multiplayer(const MultiplayerOptions& options);
	bool Online() const { return mode!=Mode::Offline; }
	bool Client() const { return mode==Mode::Join; }
	void Submit(Command command);
	void Poll(GameSession& session, const Mission* mission = nullptr);
	void Publish(const GameSession& session, unsigned tick = 0);
	void Step(Game& game);
	void Receive(GameSession& session, const Mission* mission, const simplegl::NetworkEvent& event);

	Mode mode;
	std::unique_ptr<simplegl::NetworkHost> transport;
	unsigned seed{}, connected = 1, through{}, loading{};
	bool welcomed{}, started{}, hostLeft{}, receiving{}, awaitingClock{};
	struct Peer
	{
		bool active{}, launched{};
		std::size_t sent{};
		unsigned requests{}, delivered{};
	};
	std::array<Peer,capacity-1> peers{};
	std::vector<Record> history;
	std::vector<Record> pending;
	std::size_t cursor{};
};
