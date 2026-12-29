#include "sfx.hpp"
#include "game.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>

void SpatialEffect::Load(simplegl::AudioEngine& audio, const char* path, unsigned voices)
{
	clear.resize(std::max(1u, voices));
	muffled.resize(std::max(1u, voices / 2));
	gains.resize(clear.size()+muffled.size());
	for (auto& voice : clear) voice = audio.load_sound(path);
	for (auto& voice : muffled) voice = audio.load_sound(path, {.low_pass_hz = 950.f});
}

bool SpatialEffect::Play(const simplegl::PhysicsWorld& world, const PlayerView& listener,
	simplegl::Vec3 source, float reach)
{
	const auto offset = source - listener.eye;
	const float distance = std::sqrt(simplegl::dot(offset, offset));
	if (clear.empty() || distance >= reach) return false;

	// Sample once at emission. Trim the ray to avoid grazing the listener or muzzle.
	const bool blocked = distance > 2.f && world.cast_ray(
		listener.eye + offset*(0.15f/distance), offset*(1.f - 0.3f/distance));
	const auto index = blocked ? next_muffled++ % muffled.size() : next_clear++ % clear.size();
	auto& voice = blocked ? muffled[index] : clear[index];
	if (voice.is_playing()) voice.stop();

	// Keep nearby shots centered and roll off smoothly to silence at the audible limit.
	const auto forward = listener.direction;
	const simplegl::Vec3 right{-forward.z, 0, forward.x};
	const float width = std::max(0.001f, std::sqrt(simplegl::dot(right, right)));
	const float pan = simplegl::dot(offset, right) / (width * std::max(distance, 2.f));
	const float gain = (1.f - distance/reach) / (1.f + distance/12.f);
	voice.set_pan(0.8f * pan);
	auto& base = gains[blocked ? clear.size()+index : index];
	base = gain * (blocked ? 0.18f : 0.65f);
	voice.set_volume(base*volume);
	voice.play();
	return true;
}

// Preserve each playing sound's distance and obstruction when dragging the bar.
void SpatialEffect::SetVolume(float value)
{
	volume = value;
	unsigned i = 0;
	for (auto& voice : clear) voice.set_volume(gains[i++]*value);
	for (auto& voice : muffled) voice.set_volume(gains[i++]*value);
}

void Game::ApplyVolume()
{
	if (music) music.set_volume(float(session.volume.music)/100);
	const float gain = float(session.volume.sfx)/100;
	for (auto& clip : battlefield.clips) clip.SetVolume(gain);
	for (auto& clip : impacts) clip.SetVolume(gain);
	for (auto& clip : hurts) clip.SetVolume(gain);
	for (auto& voice : battlefield.voices) if (voice) voice.set_volume(.56f*gain);
	if (battlefield.openCase) battlefield.openCase.set_volume(.6f*gain);
}

// Two latch clicks and a rising electronic chirp. Generate one short
// mono voice when loading the sound bank. No file or live synth needed.
static simplegl::Sound Opening(simplegl::AudioEngine& mixer)
{
	constexpr unsigned rate = 24000;
	std::vector<float> pcm(rate/3);
	std::minstd_rand noise(1001);
	for (unsigned i=0;i<pcm.size();++i)
	{
		const float t = float(i)/rate;
		const float click = std::exp(-125*t)+(t>=.042f ? std::exp(-110*(t-.042f)) : 0);
		const float x = std::max(t-.06f,0.f);
		const float chirp = std::sin(2*std::numbers::pi_v<float>*x*(680+2450*x));
		pcm[i] = .55f*click*(2*float(noise())/float(noise.max())-1)
			+.32f*chirp*std::min(1.f,x*120)*std::exp(-20*x);
	}
	return mixer.create_sound(pcm,1,rate);
}

void Soundscape::Load(simplegl::AudioEngine& mixer, const std::string& directory)
{
	constexpr std::array files{
		"dumptruck_collect","unload_plastic","barracks_finish","tank_death","mine-construct","mine_spotted",
		"largebuilding_death","smallbuilding_death","dumdum_explosion","019",
		"melee_swing","melee_thud","melee_clack","melee_knock",
		"tank_fire","bazooka_fire","mortar_fire","mortar_exp","chopper_fire","machinegun_fire",
		"sarge_fire","sniper_fire","flame_fire","gunshot"};
	constexpr std::array orders{"grunt_move-0","grunt_move-1","grunt_attack-0","grunt_attack-1",
		"sarge_move-0","sarge_attack-1","scorch_move-0","scorch_attack-0",
		"dumptruck_move-1","bulldozer_move-0","tank_move-1",
		"bulldozer_attacked-0","dumptruck_attacked-0","baseunderattack"};
	static_assert(files.size()==Count && orders.size()==Channels);
	for (unsigned i=0;i<Count;++i)
	{
		const auto path = directory+(i==Rifle || i==Refill ? "sfx_" : "rts_")+files[i]+".wav";
		clips[i].Load(mixer,path.c_str(),i==Rifle ? 18 : i<Cannon ? 3 : 6);
	}
	for (unsigned i=0;i<Channels;++i)
	{
		voices[i] = mixer.load_sound((directory+"rts_"+orders[i]+".wav").c_str());
		voices[i].set_volume(.56f);
	}
	openCase = Opening(mixer);
	enabled = true;
}

void Soundscape::Play(Cue cue, const simplegl::PhysicsWorld& world, const PlayerView& listener,
	simplegl::Vec3 point, int tick)
{
	if (!enabled) return;
	// Limit volleys and continuous flame loops. A distant event must never
	// silence a nearby gun or the weapon we are firing in first person.
	const auto delta = point-listener.eye;
	const bool personal = simplegl::dot(delta,delta)<4.f;
	if (tick<next[cue] && (!personal || cue==Flame)) return;
	const bool loud = cue==Cannon || cue==Explosion || cue==Blast ||
		cue==LargeCollapse || cue==SmallCollapse || cue==Demolition;
	const bool melee = cue>=Swish && cue<=Knock;
	const float reach = melee ? (cue==Swish ? 38.f : 50.f) : loud ? 270.f : cue>=Cannon ? 165.f : 95.f;
	if (clips[cue].Play(world,listener,point,reach))
		next[cue] = tick+(cue==Flame ? 35 : cue<Cannon ? 10 : 2);
}

void Game::PlayEvents()
{
	auto& alarm = mission.alarm;
	const auto call = alarm.call;
	alarm.call.reset();
	if (!battlefield.enabled || Replaying()) return;
	// A pickup is a team notification, independent of the camera. Never
	// announce a rival's collection or replay sounds for a late joiner.
	if (!mission.Observing() && mission.armies[mission.Side()].supplies.lastClaim==mission.ticks)
	{
		battlefield.openCase.stop();
		battlefield.openCase.play();
	}
	if (call)
	{
		battlefield.voices[*call==Alarm::Truck ? Soundscape::TruckHit :
			*call==Alarm::Dozer ? Soundscape::BuilderHit : Soundscape::BaseHit].play();
		battlefield.nextResponse = mission.ticks+120;
	}
	if (mission.sounds.empty()) return;
	static_assert(int(Soundscape::Knock)==int(Mission::SoundEvent::Knock));
	const auto listener = Listener();
	// One nearby magazine click per pulse, even for a whole platoon.
	const Mission::SoundEvent* refill = nullptr;
	float nearest = 95.f*95.f;
	for (const auto& event : mission.sounds)
	{
		if (!mission.InView(event.point)) continue;
		if (event.type==Mission::SoundEvent::Refill)
		{
			const auto offset = event.point-listener.eye;
			const float d = simplegl::dot(offset,offset);
			if (d<nearest) { nearest = d; refill = &event; }
			continue;
		}
		// Impacts already carry the exact contact point. Other events
		// originate at the ground position of the unit or building.
		auto source = event.point;
		if (event.type<Mission::SoundEvent::Thud) source.y += 1;
		battlefield.Play(Soundscape::Cue(event.type),map.Physics(),listener,source,mission.ticks);
	}
	if (refill) battlefield.Play(Soundscape::Refill,map.Physics(),listener,refill->point+simplegl::Vec3{0,1,0},mission.ticks);
}

void Game::PlayImpact(const Impact& impact)
{
	if (Replaying() || !battlefield.enabled || !mission.InView(impact.position)) return;
	const auto listener = Listener();
	if (impact.blast!=0)
		battlefield.Play(Soundscape::Blast,map.Physics(),listener,impact.position,mission.ticks);
	if (impact.hurt || (impact.blast==0 && !impact.flame))
	{
		auto& sounds = impact.hurt ? hurts : impacts;
		sounds[impact.variant].Play(map.Physics(),listener,impact.position,impact.hurt ? 65.f : 90.f);
	}
}

void Game::AddShot(Shot shot)
{
	// A scout arriving after launch cannot identify the gun retroactively.
	// This must run on all peers, including muted clients and late joins.
	for (unsigned side=0;side<mission.vision.size();++side)
		if (mission.vision[side].Visible(shot.origin)) shot.witnesses |= std::uint8_t(1u<<side);
	shot_effects.Add(shot);
	if (Replaying() || !battlefield.enabled || shot.weapon==Weapon::Frag || !mission.InView(shot.origin)) return;
	using Bank = Soundscape;
	const auto cue = shot.shell ? Bank::Cannon :
		shot.weapon==Weapon::Bazooka || shot.weapon==Weapon::Missile ? Bank::Rocket : shot.weapon==Weapon::Mortar ? Bank::Mortar :
		shot.weapon==Weapon::Flame ? Bank::Flame : shot.weapon==Weapon::Sidearm ? Bank::Pistol :
		shot.weapon==Weapon::Sniper ? Bank::Sniper : shot.weapon==Weapon::M60 ? Bank::MachineGun :
		shot.weapon==Weapon::Auto || shot.weapon==Weapon::AntiAir ? Bank::Chopper : Bank::Rifle;
	battlefield.Play(cue,map.Physics(),Listener(),shot.origin,mission.ticks);
}

// One local response per order, regardless of army size or network latency.
// Never advance the shared sound-variant RNG on a local selection.
void Game::Acknowledge(const Command& command)
{
	using Bank = Soundscape;
	if (!battlefield.enabled || !command.selection || mission.ticks<battlefield.nextResponse || Replaying()) return;
	const bool build = command.action>=Action::Build && command.action<=Action::QueueAssist;
	const bool haul = command.action==Action::Haul;
	const bool signal = command.action==Action::Signal;
	if (!signal && command.action!=Action::Move && command.action!=Action::AttackMove && command.action!=Action::QueueMove &&
		command.action!=Action::QueueAttackMove && command.action!=Action::Patrol && !build && !haul) return;
	const bool attack = signal ? command.arg==int(FieldOrder::Advance) : command.arg>=0 || command.target>=0;
	for (int i=0;i<Mission::teamSize;++i)
	{
		const auto& unit = mission.roster[unsigned(First()+i)];
		if (!command.selection.Contains(unsigned(i)) || !unit.Alive() || unit.pilot || unit.Passenger()) continue;
		if (build && (!unit.tank || !unit.tank->Builder())) continue;
		if (haul && (!unit.tank || !unit.tank->Collector())) continue;
		const auto voice = unit.tank ? (unit.tank->Builder() ? Bank::Build : unit.tank->Collector() ? Bank::Haul : Bank::Tank) :
			unit.soldier->rank==Rank::Sarge ? (attack ? Bank::SargeAttack : Bank::Sarge) :
			unit.soldier->rank==Rank::Scorch ? (attack ? Bank::ScorchAttack : Bank::Scorch) :
			attack ? (battlefield.alternate ? Bank::AttackAlt : Bank::Attack) :
			(battlefield.alternate ? Bank::MoveAlt : Bank::Move);
		battlefield.voices[voice].play();
		battlefield.alternate = !battlefield.alternate;
		battlefield.nextResponse = mission.ticks+115;
		return;
	}
}
