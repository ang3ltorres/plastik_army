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
static constexpr std::uint32_t protocol = 0x50414e0c;
static constexpr std::uint32_t full_reason = 1;
static constexpr std::uint32_t incompatible_reason = 2;
static constexpr auto snapshot_interval = 50ms;
static constexpr auto pose_heartbeat = 100ms;
enum class Message : std::uint32_t { Welcome = 1, Pose, Snapshot, Players, Shot, Impact };

static_assert(std::numeric_limits<float>::is_iec559 && sizeof(float) == sizeof(std::uint32_t));
static_assert((2 + Multiplayer::capacity * 7 + Multiplayer::actor_capacity * 6) * sizeof(std::uint32_t)
	<= simplegl::NetworkHost::max_payload);

struct PacketWriter
{
	void Word(std::uint32_t value) { words[count++] = htonl(value); }
	void Point(simplegl::Vec3 point)
	{
		for (float value : {point.x, point.y, point.z}) Word(std::bit_cast<std::uint32_t>(value));
	}
	void Pose(const ActorPose& pose)
	{
		Point(pose.position);
		Word(std::bit_cast<std::uint32_t>(pose.heading));
		Word(std::bit_cast<std::uint32_t>(pose.phase));
		// Pack both enums into the existing word so snapshots stay the same size.
		Word(static_cast<std::uint32_t>(pose.equipped) | (static_cast<std::uint32_t>(pose.motion) << 1) |
			(pose.state << 4));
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
		ActorPose pose{Point(), Float(6.3f), Float(6.3f)};
		const auto flags = Word();
		const auto equipped = flags & 1u;
		const auto motion = (flags >> 1) & 7u;
		pose.state = flags >> 4;
		if (motion > static_cast<std::uint32_t>(Motion::Prone)) valid = false;
		else pose.motion = static_cast<Motion>(motion);
		if (equipped > static_cast<std::uint32_t>(Weapon::Rifle)) valid = false;
		else pose.equipped = static_cast<Weapon>(equipped);
		return pose;
	}
	simplegl::Vec3 Point() { return {Float(4096.0f), Float(4096.0f), Float(4096.0f)}; }
	Shot ReadShot()
	{
		Shot shot{Point(), Point()};
		const auto type = Word();
		shot.shell = (type & 256u) != 0;
		const auto team = type & ~256u;
		if (team >= team_colors.size()) valid = false;
		else shot.team = static_cast<Team>(team);
		const auto length_squared = simplegl::dot(shot.direction, shot.direction);
		valid = valid && std::abs(length_squared - 1.0f) <= 0.002f;
		return shot;
	}
	[[nodiscard]] bool Done() const { return valid && bytes.empty(); }
	std::span<const std::byte> bytes;
	bool valid = true;
};

static void write_players(PacketWriter& packet, std::span<const Multiplayer::Participant> players)
{
	for (const auto& player : players)
	{
		packet.Word(player.generation);
		if (player.generation) packet.Pose(player.pose);
	}
}

static void read_players(PacketReader& packet, std::span<Multiplayer::Participant> players)
{
	for (auto& player : players)
	{
		player.generation = packet.Word();
		if (player.generation) player.pose = packet.Pose();
	}
}

static ActorPose interpolate(const ActorPose& from, const ActorPose& to, float alpha)
{
	const auto delta = to.position - from.position;
	// Respawns and newly observed teleports should appear at their destination immediately.
	if (simplegl::dot(delta, delta) > 25.0f) return to;
	constexpr float turn = 2.0f * std::numbers::pi_v<float>;
	return {from.position + delta * alpha,
		from.heading + std::remainder(to.heading - from.heading, turn) * alpha,
		from.phase + std::remainder(to.phase - from.phase, turn) * alpha, to.equipped, to.motion, to.state};
}

Multiplayer::Multiplayer(const MultiplayerOptions& options) : mode(options.mode)
{
	if (!IsClient())
	{
		std::minstd_rand random{std::random_device{}()};
		std::shuffle(base_teams.begin(), base_teams.end(), random);
	}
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
	const bool was_connected = status == Status::Connected;
	if (connect_deadline == Clock::time_point{} && status == Status::Connecting)
		connect_deadline = now + 5s;

	simplegl::NetworkEvent event;
	// Bound the work done per frame if many packets arrive together.
	for (unsigned i = 0; i < events_per_frame && transport->poll(event); ++i) Process(event, now);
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
	if (status == Status::Hosting)
	{
		auto& host = current.players[0];
		if (host.generation == 0 || host.pose != local)
		{
			host = {1, local};
			players_dirty = true;
		}
		// Batch incoming movements once per host frame. The slower world snapshots
		// also carry the roster, so a lost movement or departure corrects itself.
		if (now >= next_send)
		{
			next_send = now + snapshot_interval;
			Publish(actors, now);
		}
		else if (players_dirty) PublishPlayers();
	}
	else if (was_connected && status == Status::Connected && (last_sent != local || now >= next_send))
	{
		PacketWriter packet;
		packet.Word(static_cast<std::uint32_t>(Message::Pose));
		packet.Pose(local);
		if (transport->send(0, packet.Bytes()))
		{
			last_sent = local;
			next_send = now + pose_heartbeat;
		}
	}
	transport->flush();
}

void Multiplayer::SendImpact(const Impact& impact)
{
	if (status != Status::Hosting) return;
	PacketWriter packet;
	packet.Word(static_cast<std::uint32_t>(Message::Impact));
	packet.Point(impact.position);
	packet.Word(impact.variant);
	packet.Word((impact.hurt ? 1u : 0u) | (impact.shell ? 2u : 0u));
	packet.Word(static_cast<std::uint32_t>(impact.remote_slot));
	// Include the shooter. Clients only predict the visual spark.
	for (std::size_t peer = 0; peer < connections.size(); ++peer)
		if (connections[peer].slot) transport->send(peer, packet.Bytes(), true);
}

void Multiplayer::SendShot(const Shot& shot, std::optional<std::size_t> exclude)
{
	if (!transport || (status != Status::Hosting && status != Status::Connected)) return;
	PacketWriter packet;
	packet.Word(static_cast<std::uint32_t>(Message::Shot));
	packet.Point(shot.origin);
	packet.Point(shot.direction);
	packet.Word(static_cast<std::uint32_t>(shot.team) | (shot.shell ? 256u : 0u));
	if (status == Status::Connected) transport->send(0, packet.Bytes(), true);
	else
	{
		for (std::size_t peer = 0; peer < connections.size(); ++peer)
		{
			if (connections[peer].slot && exclude != peer) transport->send(peer, packet.Bytes());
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
			for (Team team : base_teams) reply.Word(static_cast<std::uint32_t>(team));
			if (!transport->send(event.peer, reply.Bytes(), true)) transport->disconnect(event.peer);
			return;
		}
		if (event.kind == Kind::disconnected)
		{
			if (connection.slot != 0)
			{
				current.players[connection.slot] = {};
				players_dirty = true;
			}
			connection = {};
			return;
		}
		if (connection.slot == 0) return;
		const auto message = static_cast<Message>(packet.Word());
		auto& player = current.players[connection.slot];
		if (message == Message::Shot)
		{
			auto shot = packet.ReadShot();
			shot.team = PlayerTeam(connection.slot);
			const auto offset = shot.origin - player.pose.position;
			if (packet.Done() && !shot.shell && player.pose.equipped == Weapon::Rifle && simplegl::dot(offset, offset) <= 25.0f &&
				now - connection.last_shot >= 75ms)
			{
				connection.last_shot = now;
				if (received_shot_count < received_shots.size()) received_shots[received_shot_count++] = shot;
				SendShot(shot, event.peer);
			}
			return;
		}
		if (message != Message::Pose) return;
		const auto pose = packet.Pose();
		if (packet.Done() && (player.generation != connection.generation || player.pose != pose))
		{
			player = {connection.generation, pose};
			players_dirty = true;
		}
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
		BaseTeams teams;
		for (auto& team : teams) team = static_cast<Team>(packet.Word());
		if (!packet.Done() || slot == 0 || slot >= capacity ||
			!std::ranges::is_permutation(teams, default_teams)) return;
		base_teams = teams;
		local_slot = slot;
		status = Status::Connected;
		// Wait until the next update, after the game has placed the player at their spawn.
	}
	else if (message == Message::Snapshot && status == Status::Connected)
	{
		Snapshot snapshot;
		snapshot.actor_count = packet.Word();
		if (snapshot.actor_count > snapshot.actors.size()) return;
		read_players(packet, snapshot.players);
		for (auto& actor : std::span(snapshot.actors).first(snapshot.actor_count)) actor = packet.Pose();
		if (packet.Done() && snapshot.players[0].generation == 1) Apply(snapshot, now);
	}
	else if (message == Message::Players && status == Status::Connected)
	{
		decltype(current.players) players{};
		read_players(packet, players);
		if (packet.Done() && players[0].generation == 1) current.players = players;
	}
	else if (message == Message::Impact && status == Status::Connected)
	{
		const auto position = packet.Point();
		const auto variant = packet.Word();
		const auto flags = packet.Word();
		const auto slot = packet.Word();
		if (!packet.Done() || variant >= Impact::variants || flags > 3 || slot >= capacity ||
			(slot && !(flags & 1u)) || received_impact_count == received_impacts.size()) return;
		received_impacts[received_impact_count++] = {position, bool(flags & 1u), bool(flags & 2u), slot, variant};
	}
	else if (message == Message::Shot && status == Status::Connected)
	{
		const auto shot = packet.ReadShot();
		if (packet.Done() && received_shot_count < received_shots.size()) received_shots[received_shot_count++] = shot;
	}
}

void Multiplayer::Publish(std::span<const ActorPose> actors, Clock::time_point now)
{
	if (actors.size() > actor_capacity) throw std::logic_error("too many replicated map actors");
	Snapshot snapshot = current;
	snapshot.actor_count = actors.size();
	std::ranges::copy(actors, snapshot.actors.begin());

	PacketWriter packet;
	packet.Word(static_cast<std::uint32_t>(Message::Snapshot));
	packet.Word(static_cast<std::uint32_t>(snapshot.actor_count));
	write_players(packet, snapshot.players);
	for (const auto& actor : actors) packet.Pose(actor);
	for (std::size_t peer = 0; peer < connections.size(); ++peer)
	{
		if (connections[peer].slot) transport->send(peer, packet.Bytes());
	}
	players_dirty = false;
	Apply(snapshot, now);
}

void Multiplayer::PublishPlayers()
{
	PacketWriter packet;
	packet.Word(static_cast<std::uint32_t>(Message::Players));
	write_players(packet, current.players);
	for (std::size_t peer = 0; peer < connections.size(); ++peer)
	{
		if (connections[peer].slot) transport->send(peer, packet.Bytes());
	}
	players_dirty = false;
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
	// Player avatars use the latest pose immediately. Only AI patrols interpolate.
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
