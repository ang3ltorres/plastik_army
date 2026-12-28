#pragma once

#include "team.hpp"

#include <simplegl/math3d.hpp>

#include <iterator>

enum class Kit { DoubleTime, RapidFire, FirstAid };

struct KitInfo
{
	const char* name;
	const char* effect;
	simplegl::Color color;
};

inline constexpr KitInfo fieldKits[]{
	{"Double time","Move 30% faster",  {255,211, 70}},
	{"Rapid fire", "Fire 35% faster",  {255,125, 67}},
	{"First aid",  "Heal every unit",  { 94,247,200}}
};

constexpr const KitInfo& Spec(Kit kit) { return fieldKits[unsigned(kit)]; }

struct FieldDrop
{
	static constexpr int first = 90*60, interval = 75*60, lifetime = 120*60;
	static constexpr int fall = 3*60, pulse = 45;
	static constexpr float reach = 3.5f;
	simplegl::Vec3 point{};
	Kit kind{};
	int arrival{}, taken{};
	bool contested{};
	bool Present(int tick) const { return arrival && !taken && tick<arrival+lifetime; }
	bool Available(int tick) const { return Present(tick) && tick>=arrival; }
};

struct FieldSupplies
{
	static constexpr int duration = 30*60;
	int speedUntil{}, rapidUntil{}, lastClaim = -1;
	int collected{};
	// AI detours expire independently of the underlying move or patrol.
	int runner = -1, destination = -1, deadline{};
	UnitRates Rates(int tick) const
	{
		return {tick<speedUntil ? 1.3f : 1.f,tick<rapidUntil ? 1.35f : 1.f};
	}
};
