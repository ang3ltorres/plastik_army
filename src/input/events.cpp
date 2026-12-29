#include "common.hpp"

bool Game::MissionEvent(const SDL_Event& event)
{
	auto& m = mission;
	const bool key = event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat;
	const auto code = key ? event.key.scancode : SDL_SCANCODE_UNKNOWN;
	if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED || code == SDL_SCANCODE_F11)
		return false;
	if (event.type==SDL_EVENT_WINDOW_MOVED || event.type==SDL_EVENT_WINDOW_RESIZED ||
		event.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
	{
		// A fullscreen change can move a stationary pointer across the HUD
		// without a motion event. SDL's cached X11 position can still be
		// relative to the old window until the pointer moves again.
		int w,h;
		if (!SDL_GetWindowRelativeMouseMode(window) && SDL_GetWindowSize(window,&w,&h) && h>0)
		{
			float x,y;
			int sx,sy;
			if (std::string_view(SDL_GetCurrentVideoDriver())=="x11" && SDL_GetWindowPosition(window,&sx,&sy))
			{
				SDL_GetGlobalMouseState(&x,&y);
				x -= float(sx);
				y -= float(sy);
			}
			else SDL_GetMouseState(&x,&y);
			mouse = {x*640/float(h),y*640/float(h)};
		}
		return true;
	}
	if (pauseOpen && session.browser.Visible())
	{
		session.browser.Event(session,event,this);
		return true;
	}
	if (DebugAllowed() && !m.Finished() && code>=SDL_SCANCODE_F1 && code<=SDL_SCANCODE_F5)
	{
		const bool all = code==SDL_SCANCODE_F5;
		const unsigned side = all ? unsigned(m.armies.size()) :
			unsigned(code-SDL_SCANCODE_F1)+(event.key.mod&SDL_KMOD_SHIFT ? 4u : 0u);
		if (!all && side>=m.armies.size()) return true;
		SwitchTeam(side);
		return true;
	}
	if (code==SDL_SCANCODE_F9 && !multiplayer.Client() && !m.Finished()) { Save(); return true; }
	if (code==SDL_SCANCODE_F10 && !multiplayer.Online()) { Load(); return true; }
	if (pauseOpen)
	{
		PauseEvent(event);
		return true;
	}
	if (event.type==SDL_EVENT_WINDOW_FOCUS_LOST)
	{
		wallStart.reset();
		strategy.Stop();
		minimap.dragging = dragging = false;
		if (!multiplayer.Online() && m.phase==Phase::Live) OpenPause();
		return true;
	}
	if (m.Finished())
	{
		debrief.Handle(*this,event);
		return true;
	}
	if (key) return MissionKey(code,event.key.mod);
	// Leave unconsumed direct-control events to the ordinary FPS bindings.
	if (!m.Strategic()) return false;
	if (!flight.Active()) StrategyMouse(event);
	return true;
}
