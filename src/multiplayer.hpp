#pragma once

#include "world.hpp"

#include <simplegl/network.hpp>

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

struct MultiplayerOptions
{
	enum class Mode { Offline, Host, Join };
	Mode mode = Mode::Offline;
	std::string address;
	std::uint16_t port = 24680;
};

class Multiplayer
{
public:
	static constexpr std::size_t capacity = 8;
	static constexpr std::size_t actor_capacity = 40;
	using Clock = std::chrono::steady_clock;

	struct Participant
	{
		std::uint32_t generation{};
		ActorPose pose;
	};

	struct Snapshot
	{
		std::array<Participant, capacity> players{};
		std::array<ActorPose, actor_capacity> actors{};
		std::size_t actor_count{};
	};

	enum class Status { Offline, Hosting, Connecting, Connected, Full, Incompatible, Disconnected };

	explicit Multiplayer(const MultiplayerOptions& options);
	void Update(const ActorPose& local, std::span<const ActorPose> actors = {});
	void SendImpact(const Impact& impact);
	void SendShot(const Shot& shot, std::optional<std::size_t> exclude = std::nullopt);
	[[nodiscard]] Snapshot Sample() const;
	[[nodiscard]] std::size_t PlayerCount() const;
	[[nodiscard]] bool IsClient() const;
	[[nodiscard]] const char* StatusText() const;

	struct Connection
	{
		std::size_t slot{};
		std::uint32_t generation{};
		Clock::time_point last_shot{};
	};

	void Process(const simplegl::NetworkEvent& event, Clock::time_point now);
	void Publish(std::span<const ActorPose> actors, Clock::time_point now);
	void PublishPlayers();
	void Apply(const Snapshot& snapshot, Clock::time_point now);

	BaseTeams base_teams = default_teams;
	MultiplayerOptions::Mode mode;
	Status status = Status::Offline;
	std::optional<simplegl::NetworkHost> transport;
	std::optional<std::size_t> local_slot;
	std::array<Connection, capacity> connections{};
	std::uint32_t next_generation = 2;
	Snapshot previous;
	Snapshot current;
	Clock::time_point last_snapshot{};
	Clock::time_point next_send{};
	Clock::time_point connect_deadline{};
	std::optional<ActorPose> last_sent;
	bool players_dirty{};
	static constexpr unsigned events_per_frame = 64;
	std::array<Impact, events_per_frame> received_impacts{};
	std::size_t received_impact_count{};
	std::array<Shot, 32> received_shots{};
	std::size_t received_shot_count{};
};
