#pragma once

#include "common.hpp"

// One mouse button or touch gesture, already in the same coordinates as
// the HUD. The Game owns drag state across events. No SDL event is retained.
struct CommandPointer
{
	Game& game;
	Vec2 cursor;
	Uint8 button;
	bool pressed;
	unsigned clicks;
	SDL_Keymod mods;
	bool mobile = platform::mobile;

	bool Left() const { return button==SDL_BUTTON_LEFT; }
	bool Right() const { return button==SDL_BUTTON_RIGHT; }
	bool AppendBuild() const { return game.touch.queue || (mods & SDL_KMOD_SHIFT); }

	void Handle() const;
	bool CameraGesture(bool canOrder) const;
	bool FinishLine() const;
	void TeamStrip() const;
	void Browse() const;
	bool Tray() const;
	void RequestSupport(int id) const;
	void TargetSupport() const;
	void Place() const;
	void Order() const;
	void Select() const;
};
