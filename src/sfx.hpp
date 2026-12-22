#pragma once

#include <simplegl/audio.hpp>
#include <simplegl/physics.hpp>

#include <vector>

struct PlayerView;

// One-shot world sounds. Each pool shares the decoded clip across overlapping voices.
struct SpatialEffect
{
	void Load(simplegl::AudioEngine& audio, const char* path, unsigned voices = 24);
	void Play(const simplegl::PhysicsWorld& world, const PlayerView& listener,
		simplegl::Vec3 source, float reach = 180.f);

	std::vector<simplegl::Sound> clear;
	std::vector<simplegl::Sound> muffled;
	unsigned next_clear{}, next_muffled{};
};
