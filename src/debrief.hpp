#pragma once

#include "setup.hpp"
#include <array>
#include <vector>

class Game;
struct Mission;
union SDL_Event;

// A local account of the match. Every participant can reconstruct it
// from ordinary ticks during a late join or a solo checkpoint restore.
struct Debrief
{
	enum Metric : unsigned { Strength, Plastik, Energy };
	struct Sample
	{
		int tick;
		std::array<PerArmy<int>,3> values;
		bool operator==(const Sample&) const = default;
	};
	std::vector<Sample> samples;
	int interval = 300; // Start at one sample per five seconds.
	PerArmy<int> lostAt{};
	Metric metric = Strength;
	int inspected = -1;
	bool finalized{};

	void Record(const Mission& mission);
	void Handle(Game& game, const SDL_Event& event);
	void Draw(Game& game) const;
};
