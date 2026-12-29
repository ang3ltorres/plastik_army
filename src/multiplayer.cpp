#include "game.hpp"

#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_log.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <random>
#include <stdexcept>

using Event = simplegl::NetworkEvent;
// Loading a large scene or translating shaders can pause ENet service for
// longer than its normal retry window, especially on a phone's first launch.
static constexpr unsigned loadTimeout = 60000;
static constexpr unsigned maxTick = std::numeric_limits<int>::max()-60*60;

// Same-build peers exchange fixed-width, padding-free records. Both
// transports preserve the order of reliable commands on each connection.
static_assert(std::endian::native==std::endian::little);
static_assert(sizeof(Command)==36 && sizeof(Record)==44 && std::is_trivially_copyable_v<Record>);
static constexpr auto batchSize = simplegl::NetworkHost::max_payload/sizeof(Record);

template<class T>
static void Send(simplegl::NetworkHost& transport, unsigned peer, const T& data)
{
	if (!transport.send(peer,std::as_bytes(std::span(&data,1)),true))
		throw std::runtime_error("LAN transport failed to queue a message");
}

Multiplayer::Multiplayer(const MultiplayerOptions& options) : mode(options.mode), seed(std::random_device{}())
{
	if (Client()) transport = std::make_unique<simplegl::NetworkHost>(options.address,options.port,protocol);
	else if (Online()) transport = std::make_unique<simplegl::NetworkHost>(options.port,capacity-1);
}

bool Game::Start(unsigned seed)
{
	session.difficulty = mission.difficulty;
	session.launch = true;
	random.seed(seed);
	map.rifle_random.seed(seed+1);
	map.debrisRandom.seed(seed+2);
	map.clumpRandom.seed(seed+4);
	sound_random.seed(seed+3);
	// Base layouts use a separate sequence. Considering another wall
	// must never advance the random stream for movement or combat.
	std::minstd_rand layouts(seed+5);
	for (unsigned side=0;side<mission.commanders.size();++side)
	{
		auto& bot = mission.commanders[side];
		bot.nextThink = int(side)+1;
		bot.doctrine = (seed+side)%4;
		bot.layout = unsigned(layouts());
	}
	mission.phase = Mission::Phase::Live;
	const auto forward = Front(map.Facing(mission.Side(),0));
	strategy.center = map.Home(mission.Side()) + forward*8;
	strategy.Orbit(std::atan2(forward.x,-forward.z)-strategy.yaw,0);
	strategy.zoom = strategy.targetZoom = 96;
	strategy.Clamp();
	multiplayer.started = true;
	if (!multiplayer.Online()) return true;
	SDL_Log("LAN slot %u starting Conquest",mission.localSlot+1);
	if (multiplayer.Client())
	{
		if (session.Rehosting() && !Restore()) { disconnect = true; return false; }
		multiplayer.Submit({Action::Ready});
		multiplayer.transport->flush();
		return true;
	}

	// The roster is sealed. Give the invited clients time to load the map.
	multiplayer.loading = multiplayer.connected & ~1u;
	multiplayer.Publish(session);
	loadDeadline = SDL_GetTicks()+(session.Rehosting() ? 45000 : 15000);
	return PollLoading();
}

bool Game::PollLoading()
{
	if (multiplayer.loading && SDL_GetTicks()<loadDeadline)
	{
		multiplayer.Poll(session,&mission);
		SDL_Event event;
		while (renderer.poll_event(event))
			if (!session.MenuEvent(event)) return false;
		if (multiplayer.loading) return true;
	}
	// A timed-out participant must not begin partway through a transfer.
	for (unsigned peer=0;peer<multiplayer.peers.size();++peer)
	{
		const auto bit = 2u<<peer;
		if (!(multiplayer.loading&bit)) continue;
		multiplayer.transport->disconnect(peer,1);
		multiplayer.peers[peer] = {};
		multiplayer.connected &= ~bit;
	}
	multiplayer.loading = 0;
	// Retain the host's payload until every guest has decoded the file.
	if (session.Rehosting() && !Restore()) { disconnect = true; return false; }
	return true;
}

void Multiplayer::Submit(Command command)
{
	if (Client())
	{
		if (welcomed && started) Send(*transport,0,command);
	}
	else pending.push_back({0,0,command});
}

// Send the small directory with lobby edits. Only a sealed roster gets
// the actual battle. Clients never need to create a file on disk.
struct LobbyState
{
	MatchSetup setup;
	unsigned level, difficulty, players, launch, seed;
	SaveInfo save;
};
static_assert(sizeof(LobbyState)==sizeof(MatchSetup)+5*4+sizeof(SaveInfo) &&
	sizeof(LobbyState)<=simplegl::NetworkHost::max_payload && std::is_trivially_copyable_v<LobbyState>);

struct Transfer
{
	unsigned tag, check, offset;
};
static constexpr unsigned chunkTag = 0x4b4e4843, requestTag = 0x5458454e;
static constexpr unsigned chunkBytes = simplegl::NetworkHost::max_payload-sizeof(Transfer);
// Bound outstanding reliable data per peer below ENet's 64 KiB receive
// queue, including when a guest is busy rendering the loading panel.
static constexpr unsigned windowBytes = 24*chunkBytes;

static void SendWindow(Multiplayer& lan, unsigned peer, const Checkpoint& data)
{
	auto& offset = lan.peers[peer].delivered;
	const auto end = std::min(data.info.size,offset+windowBytes);
	std::array<std::byte,simplegl::NetworkHost::max_payload> packet;
	while (offset<end)
	{
		const unsigned length = std::min(chunkBytes,end-offset);
		const Transfer chunk{chunkTag,data.info.check,offset};
		std::memcpy(packet.data(),&chunk,sizeof chunk);
		std::memcpy(packet.data()+sizeof chunk,data.packed.data()+offset,length);
		if (!lan.transport->send(peer,std::span(packet).first(sizeof chunk+length),true))
			throw std::runtime_error("Unable to transfer saved game");
		offset += length;
	}
}

static void ReceiveChunk(GameSession& session, std::span<const std::byte> packet)
{
	if (packet.size()<=sizeof(Transfer) || !session.Rehosting())
		throw std::runtime_error("Incomplete save transfer");
	Transfer chunk;
	std::memcpy(&chunk,packet.data(),sizeof chunk);
	auto& data = *session.save.pending;
	auto& lan = session.multiplayer;
	const auto bytes = packet.subspan(sizeof chunk);
	if (chunk.tag!=chunkTag || chunk.check!=data.info.check || chunk.offset!=data.packed.size() ||
		bytes.size()!=std::min(chunkBytes,data.info.size-chunk.offset))
		throw std::runtime_error("Invalid save transfer");
	data.packed.insert(data.packed.end(),bytes.begin(),bytes.end());
	const unsigned offset = unsigned(data.packed.size());
	if (offset==data.info.size)
	{
		if (!data.Verified()) throw std::runtime_error("Damaged saved game");
		lan.receiving = false;
		lan.through = data.info.tick;
		session.launch = true;
	}
	else if (offset%windowBytes==0)
		Send(*lan.transport,0,Transfer{requestTag,data.info.check,offset});
}

void Multiplayer::Receive(GameSession& session, const Mission* mission, const Event& event)
{
	if (!Client())
	{
		auto& peer = peers.at(event.peer);
		const auto slot = unsigned(event.peer)+1;
		if (event.kind==Event::Kind::connected)
		{
			if (event.data!=protocol || mission || session.launch || started ||
				unsigned(std::popcount(connected))>=session.setup.limit)
			{
				transport->disconnect(event.peer,1);
				return;
			}
			peer = {true};
			connected |= 1u<<slot;
			// Reused seats must not silently take back a promoted player's command.
			const auto settings = session.LobbySettings();
			const auto team = settings.teams[slot];
			const auto previous = settings.Leader(team,connected & ~(1u<<slot));
			session.setup.commanders[team] = previous<capacity ? previous : slot;
			Send(*transport,unsigned(event.peer),Record{0,slot,{Action::Welcome,int(protocol),0,seed}});
			SDL_Log("LAN joined lobby slot %u",slot+1);
		}
		else if (event.kind==Event::Kind::disconnected && peer.active)
		{
			peer = {};
			connected &= ~(1u<<slot);
			loading &= ~(1u<<slot);
			std::erase_if(pending,[slot](const Record& item){ return item.slot==slot; });
			SDL_Log("LAN left slot %u at tick %d",slot+1,mission ? mission->ticks : 0);
		}
		else if (event.kind==Event::Kind::packet && peer.launched && session.Rehosting() &&
			event.payload.size()==sizeof(Transfer))
		{
			Transfer request;
			std::memcpy(&request,event.payload.data(),sizeof request);
			const auto& data = *session.save.pending;
			if (request.tag==requestTag && request.check==data.info.check && request.offset==peer.delivered &&
				request.offset<data.info.size) SendWindow(*this,unsigned(event.peer),data);
		}
		else if (event.kind==Event::Kind::packet && started && peer.active &&
			event.payload.size()==sizeof(Command) && peer.requests<16)
		{
			Command command;
			std::memcpy(&command,event.payload.data(),sizeof command);
			if (command.action==Action::Ready)
			{
				transport->set_timeout(event.peer);
				loading &= ~(1u<<slot);
				return;
			}
			// Selection pages accompany the order and do not spend another
			// action. Poll still bounds the total packets processed per frame.
			if (command.action!=Action::FactoryMask) ++peer.requests;
			if (command.Valid(battlefields[unsigned(session.level)].Teams())) pending.push_back({0,slot,command});
		}
		return;
	}

	if (event.kind==Event::Kind::disconnected)
	{
		SDL_Log("Lost connection to LAN host at tick %d",mission ? mission->ticks : 0);
		hostLeft = true;
		return;
	}
	if (event.kind!=Event::Kind::packet) return;
	if (receiving)
	{
		ReceiveChunk(session,event.payload);
		return;
	}
	if (event.payload.size()==sizeof(LobbyState))
	{
		LobbyState lobby;
		std::memcpy(&lobby,event.payload.data(),sizeof lobby);
		if (!welcomed || session.launch || lobby.level>=std::size(battlefields) ||
			!lobby.setup.Valid(battlefields[lobby.level].padCount) ||
			lobby.difficulty>=std::size(difficulties) || lobby.players>=256 || !(lobby.players&1) ||
			!(lobby.players&(1u<<session.slot)) || unsigned(std::popcount(lobby.players))>lobby.setup.limit ||
			lobby.launch>1 || (lobby.launch && std::popcount(lobby.setup.Active(lobby.players))<2))
			throw std::runtime_error("Invalid LAN lobby");
		if (lobby.save.size && (lobby.level!=lobby.save.level || lobby.seed!=lobby.save.seed ||
			!lobby.save.Allows(lobby.setup,lobby.players))) throw std::runtime_error("Invalid saved game settings");
		if (lobby.launch)
		{
			transport->set_timeout(0,loadTimeout);
			awaitingClock = true;
		}
		seed = lobby.seed;
		session.save.pending.reset();
		if (lobby.save.size)
		{
			auto& data = session.save.pending.emplace();
			data.info = lobby.save;
			if (lobby.launch)
			{
				receiving = true;
				session.joinDeadline = SDL_GetTicks()+45000;
				data.packed.reserve(data.info.size);
			}
		}
		session.setup = lobby.setup;
		session.level = Battlefield(lobby.level);
		session.difficulty = Difficulty(lobby.difficulty);
		connected = lobby.players;
		session.launch = lobby.launch!=0 && !receiving;
		return;
	}
	if (event.payload.size()%sizeof(Record)) throw std::runtime_error("Invalid LAN packet size");
	for (std::size_t offset=0;offset<event.payload.size();offset+=sizeof(Record))
	{
		Record item;
		std::memcpy(&item,event.payload.data()+offset,sizeof item);
		const auto& cmd = item.command;
		if (item.slot>=capacity || item.tick>maxTick) throw std::runtime_error("Invalid LAN record");
		if (!welcomed)
		{
			if (cmd.action!=Action::Welcome || cmd.arg!=int(protocol) || !item.slot)
				throw std::runtime_error("Incompatible Conquest host");
			seed = cmd.selection.words[0];
			if (item.tick) throw std::runtime_error("Match already started");
			session.slot = item.slot;
			welcomed = true;
			continue;
		}
		if (cmd.action==Action::Advance)
		{
			if (item.tick<through) throw std::runtime_error("Invalid LAN clock");
			if (!session.launch) throw std::runtime_error("LAN clock before match setup");
			connected = cmd.selection.words[0];
			if (awaitingClock && item.tick>through)
			{
				transport->set_timeout(0);
				awaitingClock = false;
			}
			through = item.tick;
			continue;
		}
		const bool hostRecord = item.slot==0 && (cmd.action==Action::Participants || cmd.action==Action::Check ||
			(cmd.action==Action::Salvage && cmd.arg>=0 && std::isfinite(cmd.x) && std::isfinite(cmd.z)));
		if (item.tick<through || (!history.empty() && item.tick<history.back().tick) ||
			(!hostRecord && !cmd.Valid(battlefields[unsigned(session.level)].Teams())))
			throw std::runtime_error("Invalid LAN command stream");
		history.push_back(item);
	}
}

void Multiplayer::Poll(GameSession& session, const Mission* mission)
{
	if (!transport) return;
	for (auto& peer : peers) peer.requests = 0;
	Event event;
	for (int count=0;count<512 && transport->poll(event);++count) Receive(session,mission,event);
}

void Multiplayer::Publish(const GameSession& session, unsigned cursorTick)
{
	if (!transport) return;
	if (Client())
	{
		// Send this frame's controls before rendering and waiting for vsync.
		transport->flush();
		return;
	}
	for (unsigned i=0;i<peers.size();++i)
	{
		auto& peer = peers[i];
		if (!peer.active) continue;
		if (!peer.launched)
		{
			Send(*transport,i,LobbyState{session.LobbySettings(),unsigned(session.level),unsigned(session.difficulty),
				connected,unsigned(session.launch),seed,session.Rehosting() ? session.save.pending->info : SaveInfo{}});
			peer.launched = session.launch;
			if (peer.launched) transport->set_timeout(i,loadTimeout);
			if (peer.launched && session.Rehosting()) SendWindow(*this,i,*session.save.pending);
			continue;
		}
		if (session.Rehosting()) continue;
		// Never advance beyond the first unsent command.
		for (int n=0;n<6 && peer.sent<history.size();++n)
		{
			const auto batch = std::span(history).subspan(peer.sent,std::min(batchSize,history.size()-peer.sent));
			if (!transport->send(i,std::as_bytes(batch),true)) throw std::runtime_error("LAN replay send failed");
			peer.sent += batch.size();
		}
		const auto limit = peer.sent<history.size() ? history[peer.sent].tick : cursorTick;
		Send(*transport,i,Record{limit,0,{Action::Advance,0,0,connected}});
	}
	transport->flush();
	// No one can join a running game. Once every recipient has queued a
	// batch on ENet's reliable channel we can retire it on the host.
	if (started && cursor>=512)
	{
		auto sent = cursor;
		for (const auto& peer : peers) if (peer.active) sent = std::min(sent,peer.sent);
		history.erase(history.begin(),history.begin()+std::ptrdiff_t(sent));
		cursor -= sent;
		for (auto& peer : peers) if (peer.active) peer.sent -= sent;
	}
}

// Check simulation state periodically so incompatible physics builds fail
// visibly instead of silently playing two different matches.
unsigned Multiplayer::Checksum(const Game& game, unsigned rules)
{
	const auto& m = game.mission;
	unsigned sum = 2166136261u;
	const auto add = [&](unsigned v) { sum = (sum^v)*16777619u; };
	const auto point = [&](simplegl::Vec3 p) {
		add(std::bit_cast<unsigned>(p.x)); add(std::bit_cast<unsigned>(p.y)); add(std::bit_cast<unsigned>(p.z));
	};
	const auto mask = [&](UnitMask slots) { for (auto word : slots.words) add(word); };
	add(m.participants);
	add(unsigned(m.difficulty));
	const auto& settings = m.setup;
	if (rules<0x434e5161)
	{
		// Four-army journal format before the map catalog.
		for (unsigned i=0;i<4;++i) add(settings.colors[i]);
		for (unsigned i=0;i<4;++i) add(std::min(settings.starts[i],4u));
		for (unsigned i=0;i<4;++i) add(settings.bots[i]);
		for (auto team : settings.teams) add(team);
		for (unsigned i=0;i<4;++i) add(settings.commanders[i]);
		add(settings.limit); add(unsigned(settings.plastik)); add(unsigned(settings.energy));
	}
	else for (auto word : std::bit_cast<std::array<unsigned,sizeof(MatchSetup)/4>>(settings)) add(word);
	add(unsigned(game.session.level));
	for (auto start : game.map.starts) add(start);
	// Fog is reconstructed during replay, never transmitted per frame.
	// Check knowledge as well as the world before a stale report can
	// change a squad order or send a truck to a different deposit.
	for (const auto& sight : m.vision)
	{
		for (const auto bits : sight.current) { add(unsigned(bits)); add(unsigned(bits>>32)); }
		add(unsigned(sight.scoutStops.size()));
		for (auto stop : sight.scoutStops) point(stop);
		for (const auto& base : sight.bases)
		{
			add(unsigned(base.team)); add(unsigned(base.health)); add(unsigned(base.tower));
		}
		for (int amount : sight.stock) add(unsigned(amount));
		add(unsigned(sight.salvage.size()));
		for (const auto& pile : sight.salvage)
		{
			add(unsigned(pile.scrapId)); add(unsigned(pile.worth)); add(unsigned(pile.kind)); point(pile.origin);
		}
	}
	// A stray can remain live across several checksum intervals. Catch
	// divergent rounds before an impact changes a commander's decisions.
	add(unsigned(game.shot_effects.projectiles.size()));
	for (const auto& p : game.shot_effects.projectiles)
	{
		add(unsigned(p.control)); add(unsigned(p.weapon)); add(unsigned(p.team)); add(p.shell); add(p.witnesses);
		point(p.origin); point(p.position); point(p.direction);
		add(std::bit_cast<unsigned>(p.remaining));
		add(std::bit_cast<unsigned>(p.targetDistance));
		add(p.source.count);
		for (auto body : p.source.Excluded()) add(unsigned(body));
	}
	for (const auto& bot : m.commanders)
	{
		mask(bot.raid.units); add(unsigned(bot.raid.start));
		mask(bot.raid.strikers); add(unsigned(bot.raid.depot)); add(unsigned(bot.raid.rejoin));
		add(unsigned(bot.raid.gather)); add(unsigned(bot.raid.end)); add(unsigned(bot.raid.next));
		add(unsigned(bot.raid.strength)); add(unsigned(bot.raid.initialHealth));
		for (const auto& post : bot.posts)
		{
			add(unsigned(post.depot)); mask(post.units);
		}
		add(unsigned(bot.rally.minimum)); add(unsigned(bot.rally.until));
		add(unsigned(bot.rally.failures)); add(unsigned(bot.rally.start)); add(unsigned(bot.rally.road));
		add(unsigned(bot.watch.holdUntil)); add(unsigned(bot.watch.coverUntil));
		add(bot.watch.flank); add(bot.watch.air);
		const auto& report = bot.contact;
		add(rules<0x434e5161 && report.enemy==Commander::Contact::unknown ? 4u : unsigned(report.enemy));
		if (report.enemy>=0)
		{
			point(report.origin); point(report.impact);
			add(unsigned(report.last)); add(unsigned(report.seen)); add(unsigned(report.hits));
			add(unsigned(report.ready)); add(unsigned(report.until)); add(unsigned(report.next));
			add(report.home); add(report.building); add(unsigned(report.source));
			add(report.heavy); add(report.direct); add(report.confirmed);
			add(report.directLine); add(report.screened);
			mask(report.units);
			for (const auto& guard : report.guards)
			{
				add(unsigned(guard.slot)); point(guard.goal); point(guard.post);
				add(std::bit_cast<unsigned>(guard.sight)); add(guard.vantage);
			}
		}
		add(unsigned(bot.nextThink)); add(unsigned(bot.nextSquads)); add(unsigned(bot.nextBuild));
		add(unsigned(bot.nextRecruit)); add(unsigned(bot.nextVehicle)); add(unsigned(bot.nextTrap));
		add(unsigned(bot.nextSurvey)); add(unsigned(bot.nextOutpost)); add(unsigned(bot.supplyReserve));
		add(bot.infantryOrders); add(bot.vehicleOrders); add(bot.doctrine); add(bot.layout);
	}
	for (const auto& drop : m.drops)
	{
		point(drop.point); add(unsigned(drop.kind)); add(unsigned(drop.arrival)); add(unsigned(drop.taken));
	}
	for (const auto& army : m.armies)
	{
		if (rules>=markerProtocol)
		{
			add(army.marker.has_value());
			if (army.marker) point(*army.marker);
		}
		const auto& kits = army.supplies;
		add(unsigned(kits.speedUntil)); add(unsigned(kits.rapidUntil)); add(unsigned(kits.lastClaim));
		add(unsigned(kits.collected)); add(unsigned(kits.runner)); add(unsigned(kits.destination)); add(unsigned(kits.deadline));
		add(army.eliminated); add(unsigned(army.sargeWait*60));
		add(unsigned(army.energy)); add(unsigned(army.spentEnergy)); add(unsigned(army.deliveredEnergy));
		add(unsigned(army.plastik)); add(unsigned(army.lastPlastikDelivery)); add(unsigned(army.strength));
		add(army.deployments); add(unsigned(army.trained));
		add(unsigned(army.calls.size()));
		for (const auto& call : army.calls)
		{
			add(unsigned(call.power)); add(unsigned(call.caller)); add(unsigned(call.ready));
			add(unsigned(call.launch)); add(unsigned(call.delivered));
			point(call.target);
			if (call.power==RadioPower::Paratroopers)
				for (const auto at : call.drops) point(at);
		}
		for (const auto& site : army.sites)
		{
			add(site.built); add(unsigned(site.building)); add(unsigned(site.type));
			point(site.rally); add(unsigned(site.rallyLeader)); add(site.attackRally);
			add(unsigned(site.level)); add(unsigned(site.queue.size())); add(unsigned(site.production*60));
			for (const auto& order : site.queue) add(unsigned(order.Code()));
		}
	}
	add(unsigned(m.nextProject));
	for (const auto& [id,job] : m.projects)
	{
		add(unsigned(id)); add(job.side); add(unsigned(job.type)); add(job.sections); add(job.turns);
		if (job.type==Structure::Wall || job.type==Structure::WirePost)
			for (unsigned i=0;i<job.sections;++i) add(unsigned(m.walls.Index(job.Section(game.map,i))));
		point(job.point); add(unsigned(job.progress));
		if (rules>=selfBuildProtocol) add(job.setup);
		add(unsigned(job.missing)); add(unsigned(job.wear));
	}
	for (unsigned side=0;side<m.armies.size();++side) mask(m.swinging[side]);
	for (const auto& unit : m.roster)
	{
		add(unit.enlisted);
		if (!unit.enlisted) continue;
		const auto at = unit.Position();
		add(unsigned(std::lround(at.x*100))); add(unsigned(std::lround(at.z*100)));
		add(std::bit_cast<unsigned>(unit.order.throttle));
		add(unsigned(unit.order.waypoints.size()));
		for (const auto& stop : unit.order.waypoints)
		{
			point(stop.goal); add(unsigned(stop.approach)); add(stop.attackMove);
		}
		add(unit.autoRepair); add(unit.order.hold); add(unit.order.attackMove); add(unsigned(unit.order.repair));
		add(unsigned(unit.work)); add(unsigned(unit.buildQueue.size()));
		for (int id : unit.buildQueue) add(unsigned(id));
		add(unsigned(unit.order.escort)); add(unit.order.escortSlot); add(unsigned(unit.order.clearing));
		add(unsigned(unit.order.yieldUntil));
		if (unit.order.Yielding()) point(unit.order.yieldPoint);
		add(unsigned(unit.Actor().glue.ticks)); add(unsigned(unit.Actor().swing.age));
		add(unsigned(unit.breach.barrier)); add(unsigned(unit.breach.approach));
		add(unsigned(unit.Actor().equipped_weapon)); add(unsigned(unit.Actor().rank)); add(unsigned(unit.Actor().health)); add(unsigned(unit.Actor().rounds));
		add(unsigned(unit.Actor().magazines)); add(unsigned(unit.Actor().material));
		if (unit.Actor().rank==Rank::Sarge)
			for (const auto& ammo : unit.Actor().inventory) { add(unsigned(ammo.rounds)); add(unsigned(ammo.magazines)); }
		add(unit.clinicGoal.has_value());
		if (unit.clinicGoal)
		{
			point(*unit.clinicGoal);
		}
		add(unit.boardGoal.has_value());
		if (unit.boardGoal)
		{
			point(*unit.boardGoal);
		}
		add(unit.ammoGoal.has_value());
		if (unit.ammoGoal)
		{
			point(*unit.ammoGoal);
		}
		if (unit.tank)
		{
			add(unsigned(unit.tank->kind)); add(unsigned(unit.tank->armor));
			add(unit.Seat());
			add(unsigned(unit.tank->shells)); add(unsigned(unit.tank->magazines));
			add(unsigned(unit.tank->cargo)); add(unsigned(unit.tank->cargoKind));
			add(unsigned(unit.tank->nextMine)); add(unsigned(unit.tank->glue.ticks));
			add(unsigned(unit.tank->fuse));
			add(unsigned(unit.tank->haul.source));
			if (!unit.tank->Airborne())
			{
				add(unit.tank->roadVersion);
				add(std::bit_cast<unsigned>(unit.tank->patrol.heading));
				point(unit.tank->patrol.target);
				point(unit.tank->patrol.routeGoal);
				add(unsigned(unit.tank->bends.size()));
				for (auto p : unit.tank->bends) point(p);
			}
			if (unit.tank->Collector())
			{
				const auto& haul = unit.tank->haul;
				add(haul.returning); add(unsigned(haul.stop)); add(unsigned(haul.progress));
				add(unsigned(haul.escort)); add(unsigned(haul.avoid)); add(unsigned(haul.avoidUntil));
				add(unsigned(haul.lastArmor)); add(unsigned(haul.retry));
				point(haul.entry);
				point(haul.exit);
				add(unsigned(haul.salvageBase)); add(haul.outpost); add(unsigned(haul.course.size()));
				for (auto p : haul.course) add(unsigned(m.tracks.Index(p)));
			}
		}
	}
	for (const auto& b : m.buildings)
	{
		add(unsigned(b.installedEnergy)); add(unsigned(b.meltUntil)); add(b.meltUpgrade);
		add(unsigned(b.passage.slot)); add(unsigned(b.passage.tick));
		add(unsigned(b.project)); add(unsigned(b.side)); add(unsigned(b.health)); add(b.facing); add(unsigned(b.type)); add(unsigned(b.nextShot)); add(unsigned(b.fireTarget));
		point(b.point);
		if (b.type==Structure::Depot)
		{
			add(unsigned(b.delivered)); add(unsigned(b.deliveredEnergy));
			for (unsigned side=0;side<m.armies.size();++side) add(unsigned(b.lastDelivery[side]));
		}
		if (b.type==Structure::Wall && b.health)
		{
			add(b.wall);
			add(unsigned(b.retrofit));
			add(m.walls.Links(b.point));
		}
		if (b.door)
		{
			add(unsigned(b.door->hold));
			add(unsigned(b.door->tick));
		}
	}
	for (const auto& link : m.wires)
	{
		add(link.side);
		point(link.from);
		point(link.to);
	}
	for (const auto& pilot : m.pilots)
	{
		add(unsigned(pilot->defense.value_or(m.buildings.size())));
		if (m.pilots.size()==1) continue; // Preserve the solo replay checksum.
		add(unsigned(pilot->controlled));
		add(pilot->redeployFrom.has_value());
		if (pilot->redeployFrom) point(*pilot->redeployFrom);
	}
	for (const auto& mine : m.mines)
	{
		add(unsigned(mine.kind)); add(mine.side); add(mine.seen); add(unsigned(mine.armed));
		add(unsigned(std::lround(mine.point.x*100))); add(unsigned(std::lround(mine.point.z*100)));
	}
	for (const auto& model : m.map.yard.resourceModels)
		for (char c : model.name) add(unsigned(c));
	for (const auto& resource : m.map.yard.resources)
	{
		add(resource.model); add(unsigned(resource.kind)); add(unsigned(resource.remaining));
		point(resource.point); point(resource.shape.half);
		add(std::bit_cast<unsigned>(resource.heading));
	}
	for (const auto& chip : m.map.clumps)
	{
		add(unsigned(chip.worth)); add(unsigned(chip.age)); add(chip.bounced);
		add(unsigned(std::lround(chip.position.x*100))); add(unsigned(std::lround(chip.position.z*100)));
	}
	for (const auto& remains : m.map.remains) add(unsigned(remains.energyCargo));
	for (const auto& deposit : m.map.deposits)
	{
		add(unsigned(deposit.scrapId)); add(unsigned(deposit.worth)); add(unsigned(deposit.kind));
	}
	return sum;
}

void Multiplayer::Step(Game& game)
{
	if (!Online()) return;
	auto& m = game.mission;
	const auto tick = unsigned(m.ticks);
	if (Client() && cursor>=512)
	{
		history.erase(history.begin(),history.begin()+std::ptrdiff_t(cursor));
		cursor = 0;
	}
	if (!Client())
	{
		if (tick%120==0) history.push_back({tick,0,{Action::Check,0,0,Checksum(game)}});
		if (connected!=m.participants) history.push_back({tick,0,{Action::Participants,0,0,connected}});
		// A glancing collision can leave a loose piece centimetres apart on
		// different CPUs. Share just the final pickup, before anyone routes
		// a truck to it. Foundations already have a fixed location.
		for (unsigned i=0;i<game.map.remains.size();++i)
		{
			const auto& wreck = game.map.remains[i];
			if (wreck.age!=Remains::freeze-1 || wreck.building || !(wreck.worth || wreck.energyCargo)) continue;
			const auto p = wreck.bodies->center(0);
			history.push_back({tick,0,{Action::Salvage,int(i),-1,{},p.x,p.z}});
		}
		for (auto item : pending)
		{
			item.tick = tick;
			history.push_back(item);
		}
		pending.clear();
	}
	while (cursor<history.size() && history[cursor].tick==tick)
	{
		const auto& item = history[cursor++];
		const auto& cmd = item.command;
		if (cmd.action==Action::Check)
		{
			if (Client() && Checksum(game)!=cmd.selection.words[0])
				throw std::runtime_error("LAN simulation mismatch at tick "+std::to_string(tick));
		}
		else if (cmd.action==Action::Salvage)
		{
			const auto index = unsigned(cmd.arg);
			if (index>=game.map.remains.size() || game.map.remains[index].age!=Remains::freeze-1)
				throw std::runtime_error("LAN wreck mismatch at tick "+std::to_string(tick));
			game.map.remains[index].landing = {cmd.x,cmd.z};
		}
		else if (cmd.action==Action::Participants)
		{
			const bool direct = !m.Strategic();
			m.SetParticipants(cmd.selection.words[0]);
			if (direct && m.Strategic()) game.SyncControl();
		}
		else if (item.slot==m.localSlot || cmd.action==Action::Mark) game.Execute(item.slot,cmd);
		else
		{
			// A remote order must not replace this commander's feedback.
			const float time = m.noticeTime;
			auto notice = std::move(m.notice);
			const bool direct = !m.Strategic();
			game.Execute(item.slot,cmd);
			if (direct && m.Strategic())
			{
				game.SyncControl();
				if (cmd.action==Action::Take || cmd.action==Action::TakeDefense)
				{
					game.strategy.center = cmd.action==Action::Take ? m.Position(cmd.arg) : m.buildings[unsigned(cmd.arg)].point;
					game.strategy.Clamp();
					m.Notify("Commander took control   /   Choose another unit");
					continue;
				}
			}
			m.noticeTime = time;
			m.notice = std::move(notice);
		}
	}
}
