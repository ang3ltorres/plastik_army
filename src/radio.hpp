#pragma once

#include <simplegl/math3d.hpp>

#include <array>

// Each operator can prepare one request. Once launched, the aircraft and
// reinforcements finish their mission independently of the caller's slot.
enum class RadioPower { Paratroopers, Magnifier, BombingRun };

struct RadioSpec
{
	const char* name;
	int plastik, energy, seconds;
	int delay, spacing, count; // Simulation ticks before and between effects.
	float radius;
};

inline constexpr RadioSpec radioPowers[]{
	{"Paratroopers",     500,200,45, 180,30, 5, 8.f},
	{"Magnifying glass", 100,300,60, 120,60, 8, 4.f},
	{"Bombing run",      200,400,75, 120,12,18, 8.f}
};
constexpr const RadioSpec& Spec(RadioPower power) { return radioPowers[unsigned(power)]; }

struct RadioCall
{
	RadioPower power;
	int caller, ready;
	int launch = -1;
	int delivered{};
	simplegl::Vec3 target{}, forward{};
	std::array<simplegl::Vec3,5> drops{};

	bool Pending() const { return launch<0; }
	int Slots() const { return power==RadioPower::Paratroopers ? Spec(power).count-delivered : 0; }
	int Material() const
	{
		// Each landing transfers 60 P to a soldier and 40 P to the canopy.
		return power==RadioPower::Paratroopers ? Spec(power).plastik*Slots()/Spec(power).count : Spec(power).plastik;
	}
	int Impact(int index) const;
	simplegl::Vec3 Bomb(int index) const;
	void Aim(simplegl::Vec3 base, simplegl::Vec3 point);
};
