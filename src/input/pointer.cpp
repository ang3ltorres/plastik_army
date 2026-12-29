#include "pointer.hpp"

void Game::StrategyMouse(const SDL_Event& event)
{
	const bool click = event.type==SDL_EVENT_MOUSE_BUTTON_DOWN;
	if (!click && event.type!=SDL_EVENT_MOUSE_BUTTON_UP &&
		event.type!=SDL_EVENT_MOUSE_MOTION && event.type!=SDL_EVENT_MOUSE_WHEEL) return;
	int w,h;
	if (!SDL_GetWindowSize(window,&w,&h) || h<=0 || w<=0) return;
	using Drag = StrategyCamera::Drag;
	if (event.type == SDL_EVENT_MOUSE_MOTION)
	{
		if (strategy.drag==Drag::Orbit)
		{
			// Two-button steering splits the axes between yaw and travel.
			strategy.Orbit(event.motion.xrel*4.f/float(h),strategy.rightDown ? 0 : -event.motion.yrel*2.f/float(h));
			if (strategy.rightDown)
			{
				strategy.center = strategy.center-strategy.forward*(strategy.zoom*event.motion.yrel/float(h));
				strategy.Clamp();
			}
			return;
		}
		auto prior = mouse;
		mouse = {event.motion.x*Width()/float(w),event.motion.y*640/float(h)};
		if (minimap.dragging) { ChartPan(mouse); return; }
		if (strategy.rightDown && !strategy.rightDragged)
		{
			prior = strategy.rightStart;
			strategy.rightDragged = std::hypot(mouse.x-prior.x,mouse.y-prior.y)>5;
		}
		if (strategy.drag==Drag::Pan || strategy.rightDragged)
			strategy.Grab({prior.x-Width()/2,prior.y-320},{mouse.x-Width()/2,mouse.y-320});
		return;
	}
	if (event.type == SDL_EVENT_MOUSE_WHEEL && !dragging && strategy.drag==Drag::None)
	{
		mouse = {event.wheel.mouse_x*Width()/float(w),event.wheel.mouse_y*640/float(h)};
		const float steps = event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y;
		if (GroupAt(mouse)) return;
		if (ChartVisible() && minimap.Contains(mouse))
		{
			ChartPan(mouse);
			strategy.Wheel(steps,{});
			return;
		}
		strategy.Wheel(steps,mouse.y>=57 && mouse.y<FieldBottom() ? Vec2{mouse.x-Width()/2,mouse.y-320} : Vec2{});
		return;
	}
	if (!click && event.type != SDL_EVENT_MOUSE_BUTTON_UP) return;
	const Vec2 cursor{event.button.x*Width()/float(w),event.button.y*640/float(h)};
	CommandPointer{*this,cursor,event.button.button,click,event.button.clicks,SDL_GetModState()}.Handle();
}

// Camera gestures and HUD capture run first. Only an unclaimed release
// can issue a world order. A dragged right button is always a pan.
bool CommandPointer::CameraGesture(bool canOrder) const
{
	using Drag = StrategyCamera::Drag;
	auto& g = game;
	auto& camera = g.strategy;
	if (g.minimap.dragging)
	{
		if (!pressed && Left()) g.minimap.dragging = false;
		return true;
	}
	const bool start = pressed && !g.dragging && camera.drag==Drag::None && !camera.rightDown;
	if (start && canOrder && !g.debug.open && Left() && (mods & SDL_KMOD_ALT))
	{
		g.mouse = cursor;
		g.PlaceMarker();
		return true;
	}
	if (start && (Left() || Right()))
	{
		if (const auto group = g.GroupAt(cursor))
		{
			g.mouse = cursor;
			g.GroupShortcut(group,mods,Right());
			return true;
		}
	}
	if (pressed) g.recalledGroup = 0;
	if (start && Left())
	{
		if (const auto slot = g.AlertAt(cursor))
		{
			g.mouse = cursor;
			g.LocateAttack(*slot);
			return true;
		}
	}
	if (start && g.ChartVisible() && g.minimap.Contains(cursor))
	{
		g.mouse = cursor;
		if (Left())
		{
			g.minimap.dragging = true;
			g.ChartPan(cursor);
		}
		else if (Right() && canOrder)
		{
			if (g.placement) g.placement.reset();
			else g.ChartOrder(cursor);
		}
		return true;
	}
	if (button==SDL_BUTTON_MIDDLE)
	{
		if (g.dragging) return true;
		camera.velocity = {};
		camera.targetZoom = camera.zoom;
		camera.rightDragged = camera.rightDown;
		g.mouse = cursor;
		camera.drag = !pressed ? Drag::None : (mods & SDL_KMOD_SHIFT) ? Drag::Pan : Drag::Orbit;
		return true;
	}
	if (Right())
	{
		if (pressed)
		{
			if (g.dragging) return true;
			camera.rightDown = true;
			camera.rightDragged = camera.drag!=Drag::None;
			camera.rightStart = g.mouse = cursor;
			return true;
		}
		if (!camera.rightDown) return true;
		camera.rightDown = false;
		if (camera.rightDragged)
		{
			camera.rightDragged = false;
			return true;
		}
	}
	return camera.drag!=Drag::None || camera.rightDown;
}

void CommandPointer::Handle() const
{
	auto& g = game;
	auto& m = g.mission;
	// A double tap can start possession between the press and release.
	if (!m.Strategic() || g.flight.Active() || g.pauseOpen || m.Finished()) return;
	const bool soldier = m.PlayerRole(m.localSlot)==Role::Soldier;
	const bool spectator = m.Observing() || m.armies[m.Side()].eliminated;
	if (CameraGesture(!soldier && !spectator)) return;

	g.mouse = Right() ? g.strategy.rightStart : cursor;
	if (Left() && pressed && g.DebugAllowed() && cursor.y<57 &&
		cursor.x>=g.Width()-DebugMenu::HeaderWidth(g.Width()))
	{
		g.MissionKey(SDL_SCANCODE_F6,SDL_KMOD_NONE);
		return;
	}
	if (FinishLine()) return;
	if (g.debug.open)
	{
		if (Left() || Right()) g.DebugClick(pressed,Right());
		return;
	}
	if (soldier && Right()) return;
	if (spectator && (!pressed || !Left() || g.mouse.y>=57)) return;

	const bool activate = pressed || Right();
	if (activate && g.mouse.y<57) return TeamStrip();
	if (soldier) return Browse();
	if (activate)
	{
		if (Tray()) return;
		if (g.targetingCall>=0) return TargetSupport();
		if (g.placement) return Place();
		if (Right()) return Order();
	}
	if (Left()) Select();
}
