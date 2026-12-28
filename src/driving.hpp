#pragma once

#include "yard.hpp"

#include <array>
#include <span>
#include <vector>

struct Building;
struct Mission;
class Map;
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
	struct Opening
	{
		simplegl::Vec3 center;
		unsigned alongX, alongZ;
	};
	std::vector<std::vector<Opening>> openings;
	std::vector<std::vector<unsigned>> traffic;
	std::vector<unsigned> active;
	std::size_t indexed{};
	explicit DrivingGrid(float half) : extent(half), width(unsigned(half)*2/tile), cells(width*width),
		props(width*width), openings(width*width), traffic(width*width) {}
	unsigned Tile(float p) const;

	void Clear();
	void Add(unsigned index, const Building& building);
	void Add(const Obstacle& box);
	[[nodiscard]] std::span<const unsigned> Nearby(simplegl::Vec3 point) const;
	void Add(Opening opening);
	void IndexVehicles(const Map& map);
	bool Occupied(const Map& map, const Tank& driver, simplegl::Vec3 point, float heading) const;
	void Steer(const Mission& mission, Tank& tank, simplegl::Vec3 previousTarget) const;
	void Drive(const Mission& mission, Tank& tank, unsigned keys, float seconds) const;
	void MoveVehicle(const Mission& mission, Tank& tank, float seconds, float cruise, bool pullingOff = false) const;
};
