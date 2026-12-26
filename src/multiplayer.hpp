#pragma once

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
	bool coop{};
	std::uint16_t port = 24680;
};

// Only intentions travel from players to the host. The mission validates
// costs, ownership, range, occupancy and cooldowns on the assigned tick.
enum class Action : std::uint32_t
{
	Move, Patrol, Hold, Delete, Demolish, AutoRepair, Haul, Plant, Escort, FactoryMask, Train, TrainEach, Cancel, Rally, Build, Wall,
	QueueBuild, QueueWall, Assist, QueueAssist, CancelSite, FocusDefense,
	Take, TakeDefense, Release, Board, Equip, Jump, Crouch, Prone, Reload, Input, Shoot,
	// Client finished loading. Never recorded in the simulation history.
	Ready,
	// Host-only messages.
	Participants, Check, Welcome, Advance
};

struct Command
{
	Action action{};
	int arg = -1, target = -1;
	unsigned selection{};
	float x{}, z{};
	// Keep the two halves separate so the LAN record has no alignment padding.
	unsigned upper{};
	std::uint64_t Mask() const { return selection | (std::uint64_t(upper)<<32); }
	bool Valid() const;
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
	unsigned seed{}, connected = 1, through{}, joinTick{}, loading{};
	bool welcomed{}, started{}, hostLeft{};
	struct Peer
	{
		bool active{};
		std::size_t sent{};
		unsigned requests{};
	};
	std::array<Peer,capacity-1> peers{};
	std::vector<Record> history;
	std::vector<Record> pending;
	std::size_t cursor{};
};
