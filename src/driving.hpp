#pragma once

#include "yard.hpp"

#include <array>
#include <span>
#include <vector>

struct Building;
struct Mission;
class Tank;

// A manual driver needs clearance at the bumper. The wider navigation
// grid remains available to route whole columns around buildings.
struct DrivingGrid
{
	static constexpr int tile = 16;
	static constexpr int width = int(2*Yard::extent)/tile;
	std::array<std::vector<unsigned>,width*width> cells;

	void Clear();
	void Add(unsigned index, const Building& building);
	[[nodiscard]] std::span<const unsigned> Nearby(simplegl::Vec3 point) const;
	void Drive(const Mission& mission, Tank& tank, unsigned keys, float seconds) const;
};
