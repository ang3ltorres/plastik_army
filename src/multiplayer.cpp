#include "multiplayer.hpp"

#include <arpa/inet.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>
#include <stdexcept>

using namespace std::chrono_literals;

// The connection tag identifies the game and protocol version before assigning a slot.
static constexpr std::uint32_t protocol = 0x50414e01;
static constexpr std::uint32_t full_reason = 1;
static constexpr std::uint32_t incompatible_reason = 2;
static constexpr auto snapshot_interval = 50ms;
enum class Message : std::uint32_t { Welcome = 1, Pose, Snapshot };

static_assert(std::numeric_limits<float>::is_iec559 && sizeof(float) == sizeof(std::uint32_t));
static_assert((2 + Multiplayer::capacity * 6 + Multiplayer::actor_capacity * 5) * sizeof(std::uint32_t)
	<= simplegl::NetworkHost::max_payload);

struct PacketWriter
{
	void Word(std::uint32_t value) { words[count++] = htonl(value); }
	void Pose(const ActorPose& pose)
	{
		for (float value : {pose.position.x, pose.position.y, pose.position.z, pose.heading, pose.phase})
			Word(std::bit_cast<std::uint32_t>(value));
	}
	[[nodiscard]] std::span<const std::byte> Bytes() const { return std::as_bytes(std::span(words).first(count)); }
	std::array<std::uint32_t, simplegl::NetworkHost::max_payload / sizeof(std::uint32_t)> words;
	std::size_t count{};
};

struct PacketReader
{
	std::uint32_t Word()
	{
		if (bytes.size() < sizeof(std::uint32_t))
		{
			valid = false;
			return 0;
		}
		std::uint32_t word;
		std::memcpy(&word, bytes.data(), sizeof(word));
		bytes = bytes.subspan(sizeof(word));
		return ntohl(word);
	}
	float Float(float limit)
	{
		const float value = std::bit_cast<float>(Word());
		valid = valid && std::abs(value) <= limit;
		return value;
	}
	ActorPose Pose()
	{
		return {{Float(4096.0f), Float(4096.0f), Float(4096.0f)}, Float(6.3f), Float(6.3f)};
	}
	[[nodiscard]] bool Done() const { return valid && bytes.empty(); }
	std::span<const std::byte> bytes;
	bool valid = true;
};

static ActorPose interpolate(const ActorPose& from, const ActorPose& to, float alpha)
{
	const auto delta = to.position - from.position;
	// Respawns and newly observed teleports should appear at their destination immediately.
	if (simplegl::dot(delta, delta) > 25.0f) return to;
	constexpr float turn = 2.0f * std::numbers::pi_v<float>;
	return {from.position + delta * alpha,
		from.heading + std::remainder(to.heading - from.heading, turn) * alpha,
		from.phase + std::remainder(to.phase - from.phase, turn) * alpha};
}

Multiplayer::Multiplayer(const MultiplayerOptions& options) : mode(options.mode)
{
	if (mode == MultiplayerOptions::Mode::Host)
	{
		// Keep one extra transport peer available to return a clear "full" response.
		transport.emplace(options.port, capacity);
		local_slot = 0;
		status = Status::Hosting;
	}
	else if (IsClient())
	{
		transport.emplace(options.address, options.port, protocol);
		status = Status::Connecting;
	}
}

bool Multiplayer::IsClient() const { return mode == MultiplayerOptions::Mode::Join; }

void Multiplayer::Update(const ActorPose& local, std::span<const ActorPose> actors)
{
	if (!transport) return;
	const auto now = Clock::now();
	if (connect_deadline == Clock::time_point{} && status == Status::Connecting)
		connect_deadline = now + 5s;

	simplegl::NetworkEvent event;
	// Bound the work done per frame if many packets arrive together.
	for (unsigned i = 0; i < 64 && transport->poll(event); ++i) Process(event, now);
	if (IsClient() && status != Status::Connecting && status != Status::Connected)
	{
		transport.reset();
		return;
	}
	if (status == Status::Connecting && now >= connect_deadline)
	{
		transport.reset();
		status = Status::Disconnected;
		return;
	}
	if (now >= next_send)
	{
		next_send = now + snapshot_interval;
		if (status == Status::Hosting) Publish(local, actors, now);
		else if (status == Status::Connected)
		{
			PacketWriter packet;
			packet.Word(static_cast<std::uint32_t>(Message::Pose));
			packet.Pose(local);
			transport->send(0, packet.Bytes());
		}
	}
	transport->flush();
}

void Multiplayer::Process(const simplegl::NetworkEvent& event, Clock::time_point now)
{
	using Kind = simplegl::NetworkEvent::Kind;
	PacketReader packet{event.payload};
	if (status == Status::Hosting)
	{
		auto& connection = connections.at(event.peer);
		if (event.kind == Kind::connected)
		{
			if (event.data != protocol)
			{
				transport->disconnect(event.peer, incompatible_reason);
				return;
			}
			std::array<bool, capacity> used{};
			used[0] = true;
			for (const auto& peer : connections) used[peer.slot] = true;
			const auto slot = std::ranges::find(used, false);
			if (slot == used.end())
			{
				transport->disconnect(event.peer, full_reason);
				return;
			}
			connection.slot = static_cast<std::size_t>(slot - used.begin());
			if (next_generation == 0) next_generation = 2;
			connection.generation = next_generation++;
			PacketWriter reply;
			reply.Word(static_cast<std::uint32_t>(Message::Welcome));
			reply.Word(static_cast<std::uint32_t>(connection.slot));
			if (!transport->send(event.peer, reply.Bytes(), true)) transport->disconnect(event.peer);
			return;
		}
		if (event.kind == Kind::disconnected)
		{
			if (connection.slot != 0) current.players[connection.slot] = {};
			connection = {};
			return;
		}
		if (connection.slot == 0 || packet.Word() != static_cast<std::uint32_t>(Message::Pose)) return;
		const auto pose = packet.Pose();
		if (packet.Done()) connection.participant = {connection.generation, pose};
		return;
	}

	if (event.kind == Kind::disconnected)
	{
		current = previous = {};
		local_slot.reset();
		status = event.data == full_reason ? Status::Full :
			(event.data == incompatible_reason ? Status::Incompatible : Status::Disconnected);
	}
	if (event.kind != Kind::packet) return;
	const auto message = static_cast<Message>(packet.Word());
	if (message == Message::Welcome && status == Status::Connecting)
	{
		const auto slot = packet.Word();
		if (!packet.Done() || slot == 0 || slot >= capacity) return;
		local_slot = slot;
		status = Status::Connected;
		next_send = now + snapshot_interval;
	}
	else if (message == Message::Snapshot && status == Status::Connected)
	{
		Snapshot snapshot;
		snapshot.actor_count = packet.Word();
		if (snapshot.actor_count > snapshot.actors.size()) return;
		for (auto& player : snapshot.players)
		{
			player.generation = packet.Word();
			if (player.generation) player.pose = packet.Pose();
		}
		for (auto& actor : std::span(snapshot.actors).first(snapshot.actor_count)) actor = packet.Pose();
		if (packet.Done() && snapshot.players[0].generation == 1) Apply(snapshot, now);
	}
}

void Multiplayer::Publish(const ActorPose& local, std::span<const ActorPose> actors, Clock::time_point now)
{
	if (actors.size() > actor_capacity) throw std::logic_error("too many replicated map actors");
	Snapshot snapshot;
	snapshot.players[0] = {1, local};
	for (const auto& peer : connections)
	{
		if (peer.slot != 0) snapshot.players[peer.slot] = peer.participant;
	}
	snapshot.actor_count = actors.size();
	std::ranges::copy(actors, snapshot.actors.begin());

	PacketWriter packet;
	packet.Word(static_cast<std::uint32_t>(Message::Snapshot));
	packet.Word(static_cast<std::uint32_t>(snapshot.actor_count));
	for (const auto& player : snapshot.players)
	{
		packet.Word(player.generation);
		if (player.generation) packet.Pose(player.pose);
	}
	for (const auto& actor : actors) packet.Pose(actor);
	for (std::size_t peer = 0; peer < connections.size(); ++peer)
	{
		if (connections[peer].slot) transport->send(peer, packet.Bytes());
	}
	Apply(snapshot, now);
}

void Multiplayer::Apply(const Snapshot& snapshot, Clock::time_point now)
{
	previous = current;
	current = snapshot;
	last_snapshot = now;
}

Multiplayer::Snapshot Multiplayer::Sample() const
{
	auto sample = current;
	if (last_snapshot == Clock::time_point{}) return sample;
	const float alpha = std::clamp(std::chrono::duration<float>(Clock::now() - last_snapshot) /
		std::chrono::duration<float>(snapshot_interval), 0.0f, 1.0f);
	for (std::size_t i = 0; i < sample.players.size(); ++i)
	{
		const auto& old = previous.players[i];
		auto& player = sample.players[i];
		if (old.generation == player.generation && player.generation != 0)
			player.pose = interpolate(old.pose, player.pose, alpha);
	}
	if (previous.actor_count == sample.actor_count)
	{
		for (std::size_t i = 0; i < sample.actor_count; ++i)
			sample.actors[i] = interpolate(previous.actors[i], sample.actors[i], alpha);
	}
	return sample;
}

std::size_t Multiplayer::PlayerCount() const
{
	return static_cast<std::size_t>(std::ranges::count_if(current.players, [](const Participant& player) {
		return player.generation != 0;
	}));
}

const char* Multiplayer::StatusText() const
{
	switch (status)
	{
	case Status::Offline: return "";
	case Status::Hosting: return "LAN HOST";
	case Status::Connecting: return "LAN CONNECTING";
	case Status::Connected: return "LAN CONNECTED";
	case Status::Full: return "LAN FULL";
	case Status::Incompatible: return "LAN VERSION MISMATCH";
	case Status::Disconnected: return "LAN DISCONNECTED";
	}
	return "";
}
