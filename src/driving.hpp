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
	float extent;
	unsigned width;
	std::vector<std::vector<unsigned>> cells;
	explicit DrivingGrid(float half) : extent(half), width(unsigned(half)*2/tile), cells(width*width) {}
	unsigned Tile(float p) const;

	void Clear();
	void Add(unsigned index, const Building& building);
	[[nodiscard]] std::span<const unsigned> Nearby(simplegl::Vec3 point) const;
	void Drive(const Mission& mission, Tank& tank, unsigned keys, float seconds) const;
	void MoveWorker(const Mission& mission, Tank& tank, float seconds, float cruise) const;
};
