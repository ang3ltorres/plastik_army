#pragma once

#include "../game.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

using simplegl::Vec2;
using simplegl::Vec3;
using Phase = Mission::Phase;

inline bool Contains(simplegl::Rect box, Vec2 p)
{
	return box.width>0 && p.x>=box.x && p.x<=box.x+box.width && p.y>=box.y && p.y<=box.y+box.height;
}
