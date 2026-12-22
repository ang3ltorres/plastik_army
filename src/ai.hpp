#pragma once

#include <simplegl/physics.hpp>
#include <vector>
#include <unordered_map>

// Horizontal navigation for single-level maps. Sample terrain once, then
// share one distance field per fixed objective across all agents.
struct NavigationGrid
{
	using Point = simplegl::Vec3;
	NavigationGrid(const simplegl::PhysicsWorld& world, Point corner, int columns, int rows, float spacing);
	[[nodiscard]] Point Next(Point start, Point goal);

	bool ClearSegment(Point start, Point goal) const;
	Point Waypoint(Point start, Point goal);
	const std::vector<int>& Distances(int destination);
	int Index(Point p) const;
	Point Position(int index) const;

	Point origin;
	int width, height;
	float step;
	std::vector<float> elevation;
	std::vector<unsigned char> blocked;
	std::unordered_map<int, std::vector<int>> fields;
};

struct Agent
{
	simplegl::Vec3 velocity{};
	float cooldown = -1.f;
	simplegl::Vec3 last_position{};
	float stalled{};
	bool jump{};

	void Navigate(NavigationGrid& grid, simplegl::Vec3 start, simplegl::Vec3 goal, float speed);
};
