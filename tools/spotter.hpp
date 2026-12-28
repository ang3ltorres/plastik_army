#pragma once

#include "mission.hpp"

#include <cassert>

// For fixtures that issue orders between simulation ticks. Move an actual
// rifleman, then return him so the test retains only what he explored.
struct Spotter
{
	Mission& mission;
	ArmyMen& unit;
	simplegl::Vec3 home;

	Spotter(Mission& m, unsigned side, simplegl::Vec3 point) :
		mission(m), unit(m.roster[side*Mission::teamSize+2].Actor()), home(unit.character.feet())
	{
		assert(m.roster[side*Mission::teamSize+2].Alive());
		unit.character.respawn(point);
		m.UpdateVision();
		assert(m.vision[side].Visible(point));
	}
	~Spotter()
	{
		unit.character.respawn(home);
		mission.UpdateVision();
	}
};
