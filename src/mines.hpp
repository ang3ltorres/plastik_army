#pragma once

#include <simplegl/math3d.hpp>

// A normal blast and a glue bottle are consumed. A patch of tacks stays
// dangerous to ground vehicles until a sweeper clears it.
enum class Trap { Mine, Glue, Tacks };

struct TrapSpec
{
	const char* name;
	const char* asset;
	int plastik, energy;
};

inline constexpr TrapSpec traps[]{
	{"Mine",       "mine",     50,  0},
	{"Glue bomb",  "gluemine",100,  0},
	{"Thumbtacks", "tackmine",100,200}
};
constexpr const TrapSpec& Spec(Trap kind) { return traps[unsigned(kind)]; }

struct Mine
{
	static constexpr int armTicks = 120;
	static constexpr int sight = 24;
	static constexpr float detection = 21.f, sweep = 7.f, trigger = 6.f;
	simplegl::Vec3 point;
	unsigned side, seen;
	int armed;
	Trap kind = Trap::Mine;
	bool Visible(unsigned viewer) const { return seen & (1u<<viewer); }
};

// Elapsed gameplay time, shared by the two control modes. Keep orders
// intact while immobilized and restore movement over the last 3 seconds.
struct Glue
{
	static constexpr int duration = 15*60, release = 3*60;
	int ticks{};
	bool Stuck() const { return ticks>=release; }
	float Speed() const { return Stuck() ? 0.f : 1.f-float(ticks)/float(release); }
	void Step() { if (ticks) --ticks; }
};
