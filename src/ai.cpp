#include "ai.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

using simplegl::Vec3;

NavigationGrid::NavigationGrid(const simplegl::PhysicsWorld& world, Point corner, int columns, int rows, float spacing) :
	origin(corner), width(columns), height(rows), step(spacing),
	elevation(static_cast<std::size_t>(width * height)), blocked(elevation.size())
{
	for (int i = 0; i < width * height; ++i)
	{
		const auto p = Position(i);
		const auto hit = world.cast_ray(p + Point{0,32,0}, {0,-38,0});
		const auto index = static_cast<std::size_t>(i);
		// Reject roofs, holes and obstacles spanning adjacent sample points.
		const float y = p.y + 32 - 38*hit.value_or(1.f);
		elevation[index] = y;
		const Point chest{p.x, y+0.9f, p.z};
		blocked[index] = !hit || std::abs(y-origin.y) > 2.6f ||
			world.cast_ray(chest - Point{step,0,0}, {2*step,0,0}) ||
			world.cast_ray(chest - Point{0,0,step}, {0,0,2*step});
	}
}

int NavigationGrid::Index(Point p) const
{
	const auto local = (p - origin) * (1 / step);
	return std::clamp(int(std::round(local.x)), 0, width-1)
		+ width * std::clamp(int(std::round(local.z)), 0, height-1);
}

Vec3 NavigationGrid::Position(int index) const
{
	return origin + Point{float(index % width)*step, 0, float(index / width)*step};
}

const std::vector<int>& NavigationGrid::Distances(int destination)
{
	// Flood out from the goal once. A whole squad can then follow the gradient.
	if (const auto found = fields.find(destination); found != fields.end()) return found->second;
	constexpr int unreachable = std::numeric_limits<int>::max();
	if (fields.size() >= 128) fields.clear();
	auto& distance = fields[destination];
	distance.assign(blocked.size(), unreachable);
	std::vector<int> queue{destination};
	distance[static_cast<std::size_t>(destination)] = 0;
	for (std::size_t head = 0; head < queue.size(); ++head)
	{
		const int i = queue[head];
		const auto current = static_cast<std::size_t>(i);
		for (int next : {i-1,i+1,i-width,i+width})
		{
			if (next < 0 || next >= width*height || std::abs(next%width-i%width)>1) continue;
			const auto index = static_cast<std::size_t>(next);
			if (blocked[index] || distance[index] != unreachable ||
				std::abs(elevation[index]-elevation[current]) > step*0.45f) continue;
			distance[index] = distance[current]+1;
			queue.push_back(next);
		}
	}
	return distance;
}

Vec3 NavigationGrid::Next(Point start, Point goal)
{
	const int i = Index(start), last = Index(goal);
	if (i == last) return goal;
	const auto& field = Distances(last);
	int best = i;
	float shortest = std::numeric_limits<float>::max();
	for (int next : {i-1,i+1,i-width,i+width})
	{
		if (next < 0 || next >= width*height || std::abs(next%width-i%width)>1) continue;
		if (field[static_cast<std::size_t>(next)] >= field[static_cast<std::size_t>(i)]) continue;
		const auto delta = goal-Position(next);
		const float cost = simplegl::dot(delta,delta);
		if (cost < shortest) { best = next; shortest = cost; }
	}
	return best == i ? start : Position(best);
}

// Walk the cells crossed by the segment. At an exact corner both flanks
// must be free, otherwise a vehicle could squeeze through a diagonal gap.
bool NavigationGrid::ClearSegment(Point start, Point goal) const
{
	int cell = Index(start);
	const int last = Index(goal);
	const auto delta = goal-start;
	const int x = delta.x > 0 ? 1 : -1, z = delta.z > 0 ? 1 : -1;
	const auto offset = Position(cell)-start;
	float nextX = (offset.x*float(x)+step*.5f)*std::abs(delta.z);
	float nextZ = (offset.z*float(z)+step*.5f)*std::abs(delta.x);
	while (cell!=last)
	{
		const bool crossX = cell%width!=last%width && (cell/width==last/width || nextX<=nextZ);
		const bool crossZ = cell/width!=last/width && (cell%width==last%width || nextZ<=nextX);
		if (crossX && blocked[unsigned(cell+x)]) return false;
		if (crossZ && blocked[unsigned(cell+z*width)]) return false;
		if (crossX) { cell += x; nextX += step*std::abs(delta.z); }
		if (crossZ) { cell += z*width; nextZ += step*std::abs(delta.x); }
		if (blocked[unsigned(cell)]) return false;
	}
	return true;
}

Vec3 NavigationGrid::Waypoint(Point start, Point goal)
{
	if (ClearSegment(start,goal)) return goal;
	// Follow the shared distance field only until the first blind turn.
	auto point = start;
	while (Index(point)!=Index(goal))
	{
		const auto next = Next(point,goal);
		if (next==point || !ClearSegment(start,next)) break;
		point = next;
	}
	return point;
}

bool Agent::CanSee(const simplegl::PhysicsWorld& world, Vec3 eye, Vec3 forward, Vec3 target) const
{
	const auto delta = target - eye;
	const float squared = simplegl::dot(delta, delta);
	return squared > 0.01f && squared <= range*range &&
		simplegl::dot(delta, forward) >= half_fov_cos * std::sqrt(squared) && !world.cast_ray(eye, delta);
}

void Agent::Navigate(NavigationGrid& grid, Vec3 start, Vec3 goal, float speed)
{
	auto delta = grid.Next(start, goal) - start;
	delta.y = 0;
	const float length = std::sqrt(simplegl::dot(delta, delta));
	velocity = delta * (speed / std::max(length, 0.1f));
	// Low ledges may fall between grid samples. Hop if a move made no progress.
	const auto progress = start - last_position;
	stalled = length > 0.3f && simplegl::dot(progress,progress) < 0.01f ? stalled+0.1f : 0.f;
	last_position = start;
	if (stalled >= 0.3f) { jump = true; stalled = 0; }
}
