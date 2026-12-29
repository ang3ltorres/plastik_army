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

// Called after leaving first person in the two-seat LAN exercise.
void CheckTouchSoldier(Game& game)
{
	auto& m = game.mission;
	auto& lan = game.multiplayer;
	Fingers finger{game};
	assert(m.Strategic() && m.PlayerRole(m.localSlot)==Role::Soldier);
	const auto ally = game.Project(m.Position(1));
	finger.Tap(ally);
	assert(game.Selection()==UnitMask::One(1));
	finger.Tap({game.Width()/2+120,600},510);
	assert(game.touch.popup.menu==TouchControls::Menu::None);
	finger.Tap(ally);
	finger.Tap({165,150}); // Where Delete would be for the commander.
	assert(game.touch.popup.menu==TouchControls::Menu::None && lan.pending.empty());
	finger.Tap(ally);
	finger.Tap(ally);
	assert(lan.pending.size()==1 && lan.pending.front().command.action==Action::Take);
}

static void CheckTouchTargets(Game& game, Fingers& finger)
{
	using Menu = TouchControls::Menu;
	auto& m = game.mission;
	const Vec2 center{game.Width()/2,320};
	const Vec2 clear{62,151}, remove{165,151};
	const Vec2 cancel{center.x-90,346}, confirm{center.x+90,346};
	// Two quick taps on adjacent soldiers must switch selection. Only
	// two taps on the same soldier can start possession.
	const auto at = game.map.yard.Surface({-32,0,73});
	game.strategy.center = at;
	game.strategy.zoom = game.strategy.targetZoom = 52;
	auto& a = m.roster[1];
	auto& b = m.roster[2];
	a.Actor().character.respawn(at);
	b.Actor().character.respawn(at+game.strategy.right*2);
	const auto beside = game.Project(b.Position());
	assert(TouchControls::Distance(center,beside)<36);
	finger.Tap(center);
	finger.Tap(beside);
	assert(m.Strategic() && game.Selection()==UnitMask::One(2));

	// Dragging away, cancelling, or losing the original selection must
	// not turn an old permission into a kill on another unit.
	finger.Tap(remove);
	assert(game.touch.popup.menu==Menu::Delete && b.Alive());
	finger.Tap(cancel);
	assert(game.touch.popup.menu==Menu::None && b.Alive());
	finger.Tap(remove);
	finger.Send(SDL_EVENT_FINGER_DOWN,1,confirm);
	finger.Send(SDL_EVENT_FINGER_UP,1,cancel);
	assert(game.touch.popup.menu==Menu::None && b.Alive());
	finger.Tap(remove);
	game.SelectUnit(1);
	finger.Tap(confirm);
	assert(a.Alive() && b.Alive());
	finger.Tap(remove);
	finger.Tap(confirm);
	assert(!a.Alive() && b.Alive() && !game.Selection());

	// A truck passing beneath the depot roof must not steal the tap.
	const auto depot = std::ranges::find(m.buildings,Structure::Depot,&Building::type);
	assert(depot!=m.buildings.end() && depot->side==0);
	const auto id = std::size_t(depot-m.buildings.begin());
	auto truck = std::ranges::find_if(m.roster,[](const SquadMember& u) {
		return u.Alive() && u.tank && u.tank->Collector();
	});
	assert(truck!=m.roster.end() && truck-m.roster.begin()<Mission::teamSize);
	auto& path = truck->tank->patrol;
	const auto old = path.position;
	game.strategy.center = path.position = path.previous = depot->point;
	assert(game.Pick(center,0)==int(truck-m.roster.begin()));
	finger.Tap(center);
	assert(game.selectedBuilding==id && !game.Selection() && game.FieldBottom(true)==640);
	const auto tag = game.BuildingLabel(game.BuildingBox(*depot),StructureName(depot->type));
	finger.Tap({tag.x+tag.width/2,tag.y+tag.height/2});
	assert(game.selectedBuilding==id);
	finger.Tap(clear);
	assert(!game.selectedBuilding);
	game.SelectUnit(int(truck-m.roster.begin()));
	finger.Tap(center);
	assert(truck->tank->haul.stop==int(id) && truck->selected);
	path.position = path.previous = old;
	finger.Tap(clear);

	auto& hq = m.armies[0].Site(Facility::HQ);
	game.strategy.center = hq.point;
	finger.Tap(center);
	assert(game.Selected(hq) && game.FieldBottom(true)==536);
	const auto price = m.armies[0].plastik;
	const ProductionMenu menu(game.factories);
	const auto card = menu.Box(0,game.Width());
	const Vec2 button{card.x+card.width/2,card.y+card.height/2};
	finger.Send(SDL_EVENT_FINGER_DOWN,1,button);
	finger.Send(SDL_EVENT_FINGER_MOTION,1,center,475);
	finger.Send(SDL_EVENT_FINGER_UP,1,center);
	assert(hq.queue.empty() && game.Selected(hq));
	finger.Tap(button);
	assert(hq.queue.size()==1 && m.armies[0].plastik<price);
	finger.Tap(button,500);
	assert(hq.queue.empty() && m.armies[0].plastik==price);
	finger.Tap(remove);
	finger.Tap(cancel);
	assert(hq.built && game.Selected(hq));
	finger.Tap(clear);
	assert(game.factories.empty() && game.FieldBottom(true)==640);
}

static void CheckTouchDrive(Game& game, Fingers& finger)
{
	game.ToggleControl(3);
	game.flight.progress = 1;
	assert(game.vehicle && game.vehicle->Collector());
	const auto buttons = [&] { return game.touch.Buttons(true); };
	finger.Send(SDL_EVENT_FINGER_DOWN,1,{110,415});
	finger.Send(SDL_EVENT_FINGER_MOTION,1,{112,411});
	assert(!buttons());
	finger.Send(SDL_EVENT_FINGER_MOTION,1,{130,383});
	assert(Player::ValidButtons(buttons()));
	const auto partial = Player::Movement(buttons());
	assert(partial.x>.1f && partial.x<partial.y && partial.y<.6f);
	// A second drag cannot replace the driving thumb. Full throttle on
	// its own should never use the charge reserved for a deliberate boost.
	finger.Send(SDL_EVENT_FINGER_DOWN,2,{132,408});
	finger.Send(SDL_EVENT_FINGER_MOTION,2,{88,511});
	assert(Player::Movement(buttons())==partial);
	finger.Send(SDL_EVENT_FINGER_UP,2,{88,511});
	finger.Send(SDL_EVENT_FINGER_MOTION,1,{110,215});
	assert(buttons()==Player::ForwardKey);
	const Vec2 nitro{game.Width()-197,427};
	finger.Send(SDL_EVENT_FINGER_DOWN,2,nitro);
	assert(buttons()==(Player::ForwardKey|Player::Sprint));
	finger.Send(SDL_EVENT_FINGER_MOTION,1,{110,312});
	assert(Player::Movement(buttons()).y<0 && !(buttons()&Player::ForwardKey));
	finger.Send(SDL_EVENT_FINGER_UP,1,{110,312});
	assert(buttons()==(Player::ForwardKey|Player::Sprint));
	finger.Send(SDL_EVENT_FINGER_CANCELED,2,nitro);
	assert(!buttons());
	game.ToggleControl();
	game.flight = {};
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
	// One tap, including in the space reclaimed from the desktop cards.
	assert(game.FieldBottom(true)==640 && game.FieldBottom(false)==536);
	const Vec2 lower{center.x+30,600}, target{center.x+65,center.y+60};
	finger.Tap(lower);
	const auto first = soldier.order.goal;
	assert(first!=post && !game.strategy.rightDown && !game.dragging && m.Strategic());
	finger.Tap(target);
	const auto move = soldier.order.goal;
	assert(move!=first && game.Selection()==UnitMask(2));

	// A stationary finger gets a menu even without motion events. Releasing
	// leaves it open. The cards refer to the original ground position.
	using Menu = TouchControls::Menu;
	finger.Send(SDL_EVENT_FINGER_DOWN,1,target);
	game.touch.Update(game,finger.now+399);
	assert(game.touch.popup.menu==Menu::None);
	game.touch.Update(game,finger.now+400);
	assert(game.touch.popup.menu==Menu::Orders);
	finger.Send(SDL_EVENT_FINGER_UP,1,target,445);
	assert(game.touch.popup.menu==Menu::Orders && soldier.order.goal==move);
	finger.Tap({target.x,target.y-80});
	assert(game.touch.popup.menu==Menu::None && soldier.order.patrol && soldier.order.goal==move);
	finger.Tap(lower,460);
	finger.Tap({lower.x-116,lower.y-80});
	assert(soldier.order.attackMove && !soldier.order.patrol && soldier.order.goal==first);
	finger.Tap(target,410);
	finger.Tap({target.x+116,target.y-80});
	assert(soldier.order.hold && !soldier.order.attackMove);

	finger.Tap(target,420);
	finger.Tap(lower); // tap outside dismisses without moving
	assert(game.touch.popup.menu==Menu::None && soldier.order.hold);
	finger.Tap(target,420);
	assert(game.MissionKey(SDL_SCANCODE_ESCAPE,SDL_KMOD_NONE));
	assert(game.touch.popup.menu==Menu::None && !game.pauseOpen);
	finger.Tap({60,150}); // Unselect leaves the previous order intact.
	assert(!game.Selection() && soldier.order.hold);
	finger.Tap(target,420);
	assert(game.touch.popup.menu==Menu::None && !game.Selection());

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

	// If the second finger arrives *after* the hold threshold, pinch
	// still owns the gesture. Neither release should send a command.
	finger.Send(SDL_EVENT_FINGER_DOWN,1,target);
	game.touch.Update(game,finger.now+440);
	assert(game.touch.popup.menu==Menu::Orders);
	finger.Send(SDL_EVENT_FINGER_DOWN,2,start,460);
	finger.Send(SDL_EVENT_FINGER_UP,2,start);
	finger.Send(SDL_EVENT_FINGER_UP,1,target);
	assert(game.touch.popup.menu==Menu::None && soldier.order.goal==goal);

	// A drag, including one begun over the old card row, pans freely.
	const auto camera = game.strategy.center;
	finger.Send(SDL_EVENT_FINGER_DOWN,1,lower);
	finger.Send(SDL_EVENT_FINGER_MOTION,1,{lower.x+46,lower.y-40});
	finger.Send(SDL_EVENT_FINGER_UP,1,{lower.x+46,lower.y-40});
	assert(game.strategy.center!=camera && soldier.order.goal==goal);
	game.strategy.center = camera;

	// Long-drag box selection and cancellation are distinct from the
	// stationary press. The first hint of a menu must not take the box.
	finger.Send(SDL_EVENT_FINGER_DOWN,1,start);
	game.touch.Update(game,finger.now+420);
	assert(game.touch.popup.menu==Menu::Orders);
	finger.Send(SDL_EVENT_FINGER_MOTION,1,end,455);
	assert(game.touch.popup.menu==Menu::None && game.dragging);
	finger.Send(SDL_EVENT_FINGER_UP,1,end);
	assert(!game.dragging && game.Selection()==UnitMask(2) && soldier.order.goal==goal);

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
	CheckTouchTargets(game,finger);
	CheckTouchDrive(game,finger);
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
