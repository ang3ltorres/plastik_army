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

	static float Distance(Vec2 a, Vec2 b);
	bool PressButton(Game& game, Finger& finger);
	void Begin(Game& game, Finger& finger);
	void Pinch(Game& game, const Finger& finger, Vec2 previous, bool released);
	void Tap(Game& game, const Finger& finger, Uint64 now);
	void Drag(Game& game, Finger& finger, Vec2 previous, Uint64 now, bool released);

	Finger fingers[5]{};
	Vec2 lastTap{};
	Uint64 lastTapTime{};
	bool aim{}, order{}, queue{}, squads{}, mouseFire{};
};
