#pragma once

#include "yard.hpp"
#include <simplegl/physics.hpp>

#include <array>
#include <cstdint>

inline constexpr int cellSize = 4;

// Clockwise from east. Each bit is a connection to the centre of a
// neighbouring cell. Opposite directions are always four bits apart.
struct WallGrid
{
	using Point = simplegl::Vec3;
	using Mask = std::uint8_t;
	static constexpr int width = int(Yard::extent*2)/cellSize;
	static constexpr std::array<Point,8> step{{
		{1,0,0},{1,0,1},{0,0,1},{-1,0,1},
		{-1,0,0},{-1,0,-1},{0,0,-1},{1,0,-1}
	}};
	struct Cell
	{
		Mask owner{}, links{};
	};
	std::array<Cell,width*width> cells{};

	static int Index(Point p);
	static constexpr Point Direction(unsigned d) { return step[d]*(d%2 ? .70710678f : 1.f); }
	void Add(Point p, unsigned side);
	void Remove(Point p);
	[[nodiscard]] bool Friendly(Point p, unsigned side) const;
	[[nodiscard]] Mask Links(Point p) const;
	[[nodiscard]] Mask Shape(Point p, unsigned facing) const;
};

// A central stack and at most four arms. Neighbours meet on exactly
// the same terrain sample at the midpoint of their shared edge.
struct WallLayout
{
	static constexpr unsigned layers = 4;
	static constexpr float layerHeight = .55f, height = layers*layerHeight;
	static constexpr float halfWidth = .67f, inner = .48f, overlap = .035f;
	std::array<simplegl::ColliderBox,5> parts{};
	unsigned count = 1;
	WallLayout(const Yard& yard, simplegl::Vec3 point, WallGrid::Mask shape);
	simplegl::Mat4 Stretch(unsigned part) const;
};
