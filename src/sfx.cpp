#include "sfx.hpp"
#include "armymen.hpp"

#include <algorithm>
#include <cmath>

void SpatialEffect::Load(simplegl::AudioEngine& audio, const char* path, unsigned voices)
{
	clear.resize(std::max(1u, voices));
	muffled.resize(std::max(1u, voices / 2));
	for (auto& voice : clear) voice = audio.load_sound(path);
	for (auto& voice : muffled) voice = audio.load_sound(path, {.low_pass_hz = 950.f});
}

void SpatialEffect::Play(const simplegl::PhysicsWorld& world, const PlayerView& listener,
	simplegl::Vec3 source, float reach)
{
	const auto offset = source - listener.eye;
	const float distance = std::sqrt(simplegl::dot(offset, offset));
	if (clear.empty() || distance >= reach) return;

	// Sample once at emission. Trim the ray to avoid grazing the listener or muzzle.
	const bool blocked = distance > 2.f && world.cast_ray(
		listener.eye + offset*(0.15f/distance), offset*(1.f - 0.3f/distance));
	auto& voice = blocked ? muffled[next_muffled++ % muffled.size()] : clear[next_clear++ % clear.size()];
	if (voice.is_playing()) voice.stop();

	// Keep nearby shots centered and roll off smoothly to silence at the audible limit.
	const auto forward = listener.direction;
	const simplegl::Vec3 right{-forward.z, 0, forward.x};
	const float width = std::max(0.001f, std::sqrt(simplegl::dot(right, right)));
	const float pan = simplegl::dot(offset, right) / (width * std::max(distance, 2.f));
	const float gain = (1.f - distance/reach) / (1.f + distance/12.f);
	voice.set_pan(0.8f * pan);
	voice.set_volume(gain * (blocked ? 0.18f : 0.65f));
	voice.play();
}
