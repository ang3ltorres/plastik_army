#pragma once

#include <simplegl/audio.hpp>
#include <simplegl/physics.hpp>

#include <array>

struct PlayerView;

// One-shot world sounds. Each pool shares the decoded clip across overlapping voices.
struct SpatialEffect
{
	void Load(simplegl::AudioEngine& audio, const char* path);
	void Play(const simplegl::PhysicsWorld& world, const PlayerView& listener,
		simplegl::Vec3 source, float reach = 180.f);

	std::array<simplegl::Sound, 24> clear;
	std::array<simplegl::Sound, 12> muffled;
	unsigned next_clear{}, next_muffled{};
};
