#pragma once

#include <simplegl/height_field.hpp>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>
#include <unordered_map>

// Horizontal navigation for single-level maps. Sample terrain once, then
// share one distance field per fixed objective across all agents.
struct NavigationGrid
{
	using Point = simplegl::Vec3;
	NavigationGrid(const simplegl::HeightField& field, Point corner, int columns, int rows, float spacing);
	using Distance = std::uint16_t;
	using Mask = std::uint32_t;

	void Block(Point center, Point half, float margin, Mask mask = 1);
	// Bit zero always blocks movement. The next eight bits restrict access
	// by team. Higher bits block individual chassis sizes on vehicle roads.
	unsigned passes{};
	bool Blocked(unsigned cell, unsigned pass = 0) const { return blocked[cell] & ~pass; }
	bool ClearSegment(Point start, Point goal, unsigned pass = 0) const;
	Point Waypoint(Point start, Point goal, int approach = -1, unsigned pass = 0);
	Point RouteGoal(Point goal, int approach, unsigned pass = 0) const;
	Point NearestOpen(Point point, unsigned pass = 0) const;
	Point NearestOpen(Point point, unsigned pass, const std::vector<Mask>& mask) const;
	// A vehicle can use several sides of a site. Costs include any extra
	// distance for lining up on a ramp or avoiding an occupied work spot.
	struct Stop { Point point; float extra{}; };
	struct Trip { Point goal; float length; };
	std::optional<Trip> PlanRoad(Point start, std::span<const Stop> stops, unsigned pass,
		std::vector<Point>* bends = nullptr);
	const std::vector<Distance>& Distances(int destination, unsigned pass = 0);
	// Short probes leave shared orders cached. True means the entire
	// connected area was visited before reaching the search limit.
	bool Flood(int start, unsigned pass, std::vector<Distance>& distance, unsigned limit);
	bool Contains(Point p) const
	{
		return p.x>=origin.x && p.z>=origin.z &&
			p.x<=origin.x+float(width-1)*step && p.z<=origin.z+float(height-1)*step;
	}
	int Index(Point p) const;
	Point Position(int index) const;

	Point origin;
	int width, height;
	float step;
	std::vector<float> elevation;
	std::vector<Mask> blocked;
	struct Field
	{
		std::vector<Distance> distance;
		std::uint64_t used{};
	};
	std::unordered_map<std::uint64_t, Field> fields;
	std::vector<Mask> visited;
	std::vector<unsigned> queue;
	struct RoadCell
	{
		unsigned estimate, remaining;
		int cell, parent;
		auto operator<=>(const RoadCell&) const = default;
	};
	std::vector<RoadCell> frontier;
	std::uint64_t lookups{};
	unsigned version{};
};

struct Agent
{
	simplegl::Vec3 velocity{};
	float cooldown = -1.f;
	simplegl::Vec3 last_position{}, waypoint{}, goal{}, moving{};
	std::optional<simplegl::Vec3> sidestep;
	unsigned version{};
	float facing{};
	bool turning{};
	bool aiming{}; // Keep the firing stance between bursts while a target is visible.
	float stalled{};
	bool jump{};

	void Navigate(NavigationGrid& grid, simplegl::Vec3 start, simplegl::Vec3 goal, float speed, int approach, unsigned pass = 0);
};
