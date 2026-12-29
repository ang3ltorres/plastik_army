#pragma once

#include "../unit_mask.hpp"
#include <simplegl/simplegl.hpp>
#include <SDL3/SDL_events.h>

class Game;

// SDL supplies ordinary mouse clicks in menus. In a live match, keep
// fingers separate so walking, looking and shooting can happen together.
struct TouchControls
{
	bool Event(Game& game, const SDL_Event& event);
	void Update(Game& game, Uint64 now);
	void Draw(Game& game) const;
	unsigned Buttons(bool mounted = false) const;

	using Vec2 = simplegl::Vec2;
	enum class Gesture { Tap, Pan, Box, Place, Map, Pinch, Move, Look, Fire, Nitro, Up, Down, Hit, Button, Popup };
	struct Finger
	{
		SDL_FingerID id{};
		Gesture gesture{};
		Vec2 start, position;
		Uint64 began{}, lastMotion{};
		bool checkedHold{};
	};

	// A menu belongs to the selection that opened it. A casualty, team
	// switch or completed foundation must never retarget a confirmation.
	struct Selection
	{
		unsigned side{};
		UnitMask units;
		int building = -1, project{};
		bool operator==(const Selection&) const = default;
	};
	enum class Menu { None, Orders, Delete };
	struct Popup
	{
		Menu menu{};
		Selection owner;
		Vec2 anchor;
		simplegl::Vec3 destination;
		int escort = -1;
		bool haul{};
	};
	enum class Shortcut { Unit, Defense, Melt };
	struct TapTarget
	{
		Shortcut kind{};
		std::size_t id{};
		Vec2 point;
		Uint64 time{};
	};

	static constexpr Uint64 holdDelay = 400;
	static constexpr float tapSlop = 12;
	static constexpr float stickRadius = 72;
	static float Distance(Vec2 a, Vec2 b);
	static Selection CurrentSelection(const Game& game);
	bool PressButton(Game& game, Finger& finger);
	void Begin(Game& game, Finger& finger);
	void Pinch(Game& game, const Finger& finger, Vec2 previous, bool released);
	void Tap(Game& game, const Finger& finger, Uint64 now);
	void Drag(Game& game, Finger& finger, Vec2 previous, Uint64 now, bool released);
	bool OpenOrders(Game& game, Vec2 point);
	bool ClosePopup();
	void Choose(Game& game, const Finger& finger);
	void DrawPopup(Game& game) const;

	Finger fingers[5]{};
	TapTarget lastTap;
	Popup popup;
	bool aim{}, queue{}, squads{}, mouseFire{};
};
