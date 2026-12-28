#pragma once

#include "yard.hpp"

#include <array>
#include <span>
#include <vector>

struct Building;
struct Mission;
class Tank;

// Index local contacts for both manual and automatic drivers. The
// navigation grid handles longer routes at a coarser resolution.
struct DrivingGrid
{
	static constexpr int tile = 16;
	float extent;
	unsigned width;
	std::vector<std::vector<unsigned>> cells;
	std::vector<std::vector<Obstacle>> props;
	explicit DrivingGrid(float half) : extent(half), width(unsigned(half)*2/tile), cells(width*width), props(width*width) {}
	unsigned Tile(float p) const;

	void Clear();
	void Add(unsigned index, const Building& building);
	void Add(const Obstacle& box);
	[[nodiscard]] std::span<const unsigned> Nearby(simplegl::Vec3 point) const;
	void Drive(const Mission& mission, Tank& tank, unsigned keys, float seconds) const;
	void MoveVehicle(const Mission& mission, Tank& tank, float seconds, float cruise) const;
};
