#pragma once

#include <simplegl/simplegl.hpp>

class Game;

// Optional coaching in an ordinary solo mission. Everything except the two
// completed orders can be read directly from the current army and its queues.
struct BootCamp
{
	enum Step { Dozer, Barracks, Recruit, Upgrade, Advance, Lead, Complete };
	struct Tip
	{
		Step step;
		const char* action;
		const char* detail;
		simplegl::Rect highlight{};
	};

	bool advanced{}, led{};
	int finished = -1;
	[[nodiscard]] Tip Next(const Game& game) const;
	void Draw(Game& game);
};
