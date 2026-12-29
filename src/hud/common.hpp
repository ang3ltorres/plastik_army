#pragma once

#include "../game.hpp"
#include "../platform.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <span>

using simplegl::Color;
using simplegl::Vec3;
using simplegl::Vec2;
using Phase = Mission::Phase;
constexpr Color ink = HudSkin::ink, paper = HudSkin::paper, lime = HudSkin::lime, gold = HudSkin::gold, amber{255,155,83};
