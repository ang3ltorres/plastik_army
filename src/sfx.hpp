#pragma once

#include <simplegl/audio.hpp>
#include <simplegl/physics.hpp>

#include <array>
#include <string>
#include <vector>

struct PlayerView;

// One-shot world sounds. Each pool shares the decoded clip across overlapping voices.
struct SpatialEffect
{
	void Load(simplegl::AudioEngine& audio, const char* path, unsigned voices = 24);
	bool Play(const simplegl::PhysicsWorld& world, const PlayerView& listener,
		simplegl::Vec3 source, float reach = 180.f);

	void SetVolume(float value);
	float volume = 1;
	std::vector<float> gains;
	std::vector<simplegl::Sound> clear;
	std::vector<simplegl::Sound> muffled;
	unsigned next_clear{}, next_muffled{};
};

struct Soundscape
{
	enum Cue
	{
		Gather, Deposit, Complete, Explosion, Plant, Detect, LargeCollapse, SmallCollapse, Demolition, Refill,
		Swish, Thud, Clack, Knock, Cannon, Rocket, Mortar, Blast, Chopper, MachineGun, Pistol, Sniper, Flame, Rifle, Count
	};
	enum Radio { Move, MoveAlt, Attack, AttackAlt, Sarge, SargeAttack, Scorch, ScorchAttack, Haul, Build, Tank, BuilderHit, TruckHit, BaseHit, Channels };
	void Load(simplegl::AudioEngine& mixer, const std::string& directory);
	void Play(Cue cue, const simplegl::PhysicsWorld& world, const PlayerView& listener,
		simplegl::Vec3 point, int tick);
	std::array<SpatialEffect,Count> clips;
	std::array<int,Count> next{};
	std::array<simplegl::Sound,Channels> voices;
	simplegl::Sound openCase;
	int nextResponse{};
	bool alternate{};
	bool enabled{};
};
