#pragma once

#include "yard.hpp"
#include <simplegl/physics.hpp>

#include <array>
#include <cstdint>

inline constexpr int cellSize = 4;

// A wire run is derived from two standing structures. Only posts have
// a price and health. The strands are rebuilt with the navigation masks.
struct WireLink
{
	static constexpr float range = 4*cellSize;
	simplegl::Vec3 from, to, center, axis;
	float half;
	unsigned side;
	std::size_t body;
	// Check the finite strand. Melee tests height too, while a ground
	// march intersects the wire in the horizontal plane.
	[[nodiscard]] bool Crosses(simplegl::Vec3 start, simplegl::Vec3 step, bool ground) const;
};

// Clockwise from east. Each bit is a connection to the centre of a
// neighbouring cell. Opposite directions are always four bits apart.
struct WallGrid
{
	using Point = simplegl::Vec3;
	using Mask = std::uint8_t;
	static constexpr int maxWidth = 2*Yard::maxExtent/cellSize;
	float extent;
	int width;
	explicit WallGrid(float half) : extent(half), width(int(half)*2/cellSize), cells(unsigned(width*width)) {}
	static constexpr std::array<Point,8> step{{
		{1,0,0},{1,0,1},{0,0,1},{-1,0,1},
		{-1,0,0},{-1,0,-1},{0,0,-1},{1,0,-1}
	}};
	struct Cell
	{
		Mask owner{}, links{}, permitted{0xff};
	};
	std::vector<Cell> cells;

	int Index(Point p) const;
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
	static constexpr unsigned layers = 5;
	static constexpr float layerHeight = .55f, height = layers*layerHeight;
	static constexpr float halfWidth = .67f, inner = .48f, overlap = .035f;
	std::array<simplegl::ColliderBox,5> parts{};
	unsigned count = 1;
	WallLayout(const Yard& yard, simplegl::Vec3 point, WallGrid::Mask shape);
	simplegl::Mat4 Stretch(unsigned part) const;
};

struct DoorSite
{
	unsigned axis{};
	std::array<unsigned,3> sections{};
};

// The artwork slides independently of the binary passage state.
// Rebuild one compound shape only when the lock changes state.
struct Door
{
	static constexpr float span = 6.f, opening = 4.4f, height = WallLayout::height;
	static constexpr float panelDepth = .44f, postDepth = .84f, postHeight = 3.37f;
	static constexpr int duration = 36;
	static constexpr unsigned parts = 4;
	static constexpr float Stretch(unsigned axis) { return axis%2 ? 1.41421356f : 1.f; }
	static simplegl::Mat4 Frame(simplegl::Vec3 point, unsigned axis);
	[[nodiscard]] simplegl::Vec3 Nearest(simplegl::Vec3 offset, unsigned axis) const;
	void SetPassage(simplegl::PhysicsWorld& world, std::size_t body, unsigned axis) const;

	std::size_t access{};
	int previous{}, tick{}, hold{};
	bool Open() const { return hold>0; }
};
