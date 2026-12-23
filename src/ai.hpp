#pragma once

#include <simplegl/height_field.hpp>
#include <cstdint>
#include <vector>
#include <unordered_map>

// Horizontal navigation for single-level maps. Sample terrain once, then
// share one distance field per fixed objective across all agents.
struct NavigationGrid
{
	using Point = simplegl::Vec3;
	NavigationGrid(const simplegl::HeightField& field, Point corner, int columns, int rows, float spacing);
	using Distance = std::uint16_t;

	void Block(Point center, Point half, float margin);
	bool ClearSegment(Point start, Point goal) const;
	Point Waypoint(Point start, Point goal, int approach = -1);
	Point RouteGoal(Point goal, int approach) const;
	Point NearestOpen(Point point) const;
	const std::vector<Distance>& Distances(int destination);
	int Index(Point p) const;
	Point Position(int index) const;

	Point origin;
	int width, height;
	float step;
	std::vector<float> elevation;
	std::vector<unsigned char> blocked;
	struct Field
	{
		std::vector<Distance> distance;
		std::uint64_t used{};
	};
	std::unordered_map<int, Field> fields;
	std::vector<std::uint16_t> queue;
	std::uint64_t lookups{};
	unsigned version{};
};

struct Agent
{
	simplegl::Vec3 velocity{};
	float cooldown = -1.f;
	simplegl::Vec3 last_position{}, waypoint{}, goal{}, moving{};
	unsigned version{};
	float facing{};
	bool turning{};
	float stalled{};
	bool jump{};

	void Navigate(NavigationGrid& grid, simplegl::Vec3 start, simplegl::Vec3 goal, float speed, int approach);
};
