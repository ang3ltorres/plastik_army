#pragma once

#include <simplegl/simplegl.hpp>
#include <SDL3/SDL_events.h>

class Game;

// SDL supplies ordinary mouse clicks in menus. In a live match, keep
// fingers separate so walking, looking and shooting can happen together.
struct TouchControls
{
	bool Event(Game& game, const SDL_Event& event);
	void Draw(Game& game) const;
	unsigned Buttons() const;

	using Vec2 = simplegl::Vec2;
	enum class Gesture { Tap, Pan, Box, Place, Map, Pinch, Move, Look, Fire, Up, Down, Hit, Button };
	struct Finger
	{
		SDL_FingerID id{};
		Gesture gesture{};
		Vec2 start, position;
		Uint64 began{};
	};

	Finger fingers[5]{};
	Vec2 lastTap{};
	Uint64 lastTapTime{};
	bool aim{}, order{}, queue{}, squads{}, mouseFire{};
};
