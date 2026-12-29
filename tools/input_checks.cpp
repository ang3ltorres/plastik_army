#include "game.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>

using simplegl::Vec2;

// Supply SDL's normalized finger coordinates. Run the real gesture code even
// in the Linux test suite, which normally receives mouse and keyboard input.
struct Fingers
{
	Game& game;
	Uint64 now = 1000;

	void Send(SDL_EventType action, SDL_FingerID id, Vec2 point, unsigned delay = 20)
	{
		now += delay;
		SDL_Event event{};
		auto& f = event.tfinger;
		f.type = action;
		f.timestamp = now*1'000'000;
		f.touchID = 1;
		f.fingerID = id;
		f.x = point.x/game.Width();
		f.y = point.y/640;
		assert(game.touch.Event(game,event));
	}

	void Tap(Vec2 point, unsigned duration = 60)
	{
		Send(SDL_EVENT_FINGER_DOWN,1,point);
		Send(SDL_EVENT_FINGER_UP,1,point,duration);
	}
};

// SDL puts the menu click and its underlying finger in the same queue.
// Start or Resume can enter play after reading just the first event.
static void CheckMenuHandoff(GameSession& session)
{
	SDL_Event event{};
	while (session.PollEvent(event)) {}
	SDL_Event click{}, finger{}, key{};
	click.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
	click.button.which = SDL_TOUCH_MOUSEID;
	click.button.button = SDL_BUTTON_LEFT;
	finger.type = SDL_EVENT_FINGER_DOWN;
	finger.tfinger.fingerID = 1;
	key.type = SDL_EVENT_KEY_DOWN;
	key.key.scancode = SDL_SCANCODE_AC_BACK;
	assert(SDL_PushEvent(&click) && SDL_PushEvent(&finger));
	finger.tfinger.fingerID = 2;
	assert(SDL_PushEvent(&finger) && SDL_PushEvent(&key));

	assert(session.PollEvent(event) && event.type==SDL_EVENT_MOUSE_BUTTON_DOWN);
	assert(session.PollEvent(event,true) && event.type==SDL_EVENT_FINGER_DOWN && event.tfinger.fingerID==2);
	assert(session.PollEvent(event,true) && event.type==SDL_EVENT_KEY_DOWN && event.key.scancode==SDL_SCANCODE_ESCAPE);

	// A press that starts during play must reach the multi-touch handler.
	while (session.PollEvent(event,true)) {}
	assert(SDL_PushEvent(&click) && SDL_PushEvent(&finger));
	assert(session.PollEvent(event,true) && event.type==SDL_EVENT_MOUSE_BUTTON_DOWN);
	assert(session.PollEvent(event,true) && event.type==SDL_EVENT_FINGER_DOWN);
}

void CheckTouch(Game& game)
{
	CheckMenuHandoff(game.session);
	auto& m = game.mission;
	auto& soldier = m.roster[1];
	const auto post = game.map.yard.Surface({-32,0,73});
	soldier.Actor().character.respawn(post);
	soldier.order = {post};
	game.strategy.center = post;
	game.strategy.zoom = game.strategy.targetZoom = 52;
	game.strategy.Clamp();
	m.UpdateVision();
	const Vec2 center{game.Width()/2,320};
	assert(game.Pick(center,0)==1);
	Fingers finger{game};
	finger.Tap(center);
	assert(game.Selection()==UnitMask(2));
	// Long press gives a contextual order. The Order button makes a
	// short tap perform the same action once without losing selection.
	finger.Tap({center.x+65,center.y+60},450);
	const auto first = soldier.order.goal;
	assert(first!=post && !game.strategy.rightDown && !game.dragging);
	finger.Tap({145,90});
	assert(game.touch.order);
	finger.Tap({center.x-85,center.y-62});
	assert(!game.touch.order && soldier.order.goal!=first && game.Selection()==UnitMask(2));

	// A held drag should select a rectangle. A pinch should move the
	// camera without an order or selection on the last finger release.
	soldier.selected = false;
	const Vec2 start{center.x-40,center.y-40}, end{center.x+40,center.y+40};
	finger.Send(SDL_EVENT_FINGER_DOWN,1,start);
	finger.Send(SDL_EVENT_FINGER_MOTION,1,end,320);
	assert(game.dragging);
	finger.Send(SDL_EVENT_FINGER_UP,1,end);
	assert(!game.dragging && game.Selection()==UnitMask(2));
	const auto before = game.strategy.targetZoom;
	const auto goal = soldier.order.goal;
	finger.Send(SDL_EVENT_FINGER_DOWN,1,start);
	finger.Send(SDL_EVENT_FINGER_DOWN,2,end);
	finger.Send(SDL_EVENT_FINGER_MOTION,2,{end.x+45,end.y});
	// A third contact during the pinch must not be read as a command.
	finger.Send(SDL_EVENT_FINGER_DOWN,3,{center.x-95,center.y+10});
	finger.Send(SDL_EVENT_FINGER_UP,3,{center.x-95,center.y+10},460);
	assert(soldier.order.goal==goal);
	finger.Send(SDL_EVENT_FINGER_UP,2,end);
	finger.Send(SDL_EVENT_FINGER_UP,1,start);
	assert(game.strategy.targetZoom<before && soldier.order.goal==goal && game.Selection()==UnitMask(2));

	// A touch-generated mouse event is a duplicate inside a live game.
	SDL_Event mouse{};
	mouse.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
	mouse.button.which = SDL_TOUCH_MOUSEID;
	mouse.button.button = SDL_BUTTON_LEFT;
	assert(game.touch.Event(game,mouse) && !game.dragging);

	finger.Tap(center);
	finger.Tap(center);
	assert(!m.Strategic() && m.Local().controlled==1 && !game.dragging);
	game.flight.progress = 1;
	const float yaw = game.lookYaw;
	finger.Send(SDL_EVENT_FINGER_DOWN,1,{110,415});
	finger.Send(SDL_EVENT_FINGER_MOTION,1,{110,330});
	finger.Send(SDL_EVENT_FINGER_DOWN,2,{game.Width()-80,410});
	finger.Send(SDL_EVENT_FINGER_MOTION,2,{game.Width()-55,425});
	const auto held = game.touch.Buttons();
	assert((held&Player::Fire) && (held&Player::ForwardKey) && (held&Player::Sprint));
	assert(game.lookYaw!=yaw && game.shotRequested);
	finger.Send(SDL_EVENT_FINGER_UP,2,{game.Width()-55,425});
	assert(!(game.touch.Buttons()&Player::Fire) && (game.touch.Buttons()&Player::ForwardKey));
	// A normal tap must reach the next game tick even after release.
	assert(game.shotRequested);
	game.shotRequested = false;
	finger.Send(SDL_EVENT_FINGER_DOWN,2,{game.Width()-80,410});
	assert(game.shotRequested);
	finger.Send(SDL_EVENT_FINGER_CANCELED,2,{game.Width()-80,410});
	assert(!game.touch.Buttons() && !game.shotRequested);
	// Android may still send the remaining finger-up events after cancellation.
	finger.Send(SDL_EVENT_FINGER_UP,1,{110,330});
	finger.Send(SDL_EVENT_FINGER_UP,2,{game.Width()-80,410});
	assert(!game.touch.Buttons() && !game.shotRequested);
	finger.Tap({146,36});
	assert(m.Strategic() && !game.touch.Buttons());
	game.flight = {};
	const Vec2 debugButton{game.Width()-55,28};
	finger.Tap(debugButton);
	assert(game.debug.open);
	finger.Tap({100,155});
	assert(game.debug.side==1);
	const int bank = m.armies[1].plastik;
	finger.Tap({66,477});
	assert(m.armies[1].plastik==bank+500);
	finger.Tap({center.x-200,600});
	assert(!game.debug.open && m.Side()==1);
	finger.Tap(debugButton);
	finger.Tap({center.x-60,600});
	assert(!game.debug.open && m.Observing());
	finger.Tap(debugButton);
	finger.Tap({center.x+205,600});
	assert(!game.debug.open);
	game.multiplayer.mode = Multiplayer::Mode::Join;
	finger.Tap(debugButton);
	assert(!game.debug.open);
	game.multiplayer.mode = Multiplayer::Mode::Offline;
	std::puts("Touch selection, order, box, pinch, possession, steering, firing and cancellation passed");
}
