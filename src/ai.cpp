#include "ai.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

using simplegl::Vec3;

NavigationGrid::NavigationGrid(const simplegl::HeightField& field, Point corner, int columns, int rows, float spacing) :
	origin(corner), width(columns), height(rows), step(spacing),
	elevation(static_cast<std::size_t>(width * height)), blocked(elevation.size())
{
	for (int i = 0; i < width * height; ++i)
	{
		const auto p = Position(i);
		const unsigned id = unsigned(i);
		const float y = field.height(p.x,p.z);
		elevation[id] = y;
		// Impassable terrain has an explicit cell mask. Route shortcuts and
		// flood fills must agree on the steep banks beside the wooden ramps.
		blocked[id] = i%width==0 || i%width==width-1 || i<width || i>=width*(height-1);
		for (Point d : {Point{step,0,0},{-step,0,0},{0,0,step},{0,0,-step}})
			if (std::abs(y-field.height(p.x+d.x,p.z+d.z))>step*.5f) blocked[id] = 1;
	}
}

void NavigationGrid::Block(Point center, Point half, float margin)
{
	const auto radius = half+Point{margin,0,margin};
	const int first = Index(center-radius), last = Index(center+radius);
	for (int row=first/width;row<=last/width;++row)
		for (int x=first%width;x<=last%width;++x)
		{
			const int cell = row*width+x;
			const auto d = Position(cell)-center;
			if (std::abs(d.x)<radius.x && std::abs(d.z)<radius.z) blocked[unsigned(cell)] = 1;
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
	return origin + Point{float(index % width)*step, elevation[unsigned(index)], float(index / width)*step};
}

Vec3 NavigationGrid::NearestOpen(Point point) const
{
	const int center = Index(point);
	if (!blocked[unsigned(center)]) return Position(center);

	// Search outward on each axis, stopping as soon as even the nearest
	// cell on the next row is too far away. Break ties in map order.
	int best = center;
	float bestSquared = std::numeric_limits<float>::max();
	const int column = center%width;
	for (int dz : {width,-width})
	{
		for (int row = center-column+(dz<0 ? dz : 0); row>=0 && row<width*height; row+=dz)
		{
			const float z = Position(row).z-point.z;
			if (z*z>bestSquared) break;
			for (int dx : {1,-1})
			{
				for (int x=column+(dx<0 ? -1 : 0); x>=0 && x<width; x+=dx)
				{
					const int i = row+x;
					const float d = Position(i).x-point.x;
					const float squared = d*d+z*z;
					if (squared>bestSquared) break;
					if (blocked[unsigned(i)]) continue;
					if (squared<bestSquared || i<best) { best = i; bestSquared = squared; }
					break;
				}
			}
		}
	}
	return Position(best);
}

const std::vector<int>& NavigationGrid::Distances(int destination)
{
	// Flood out from the goal once. A whole squad can then follow the gradient.
	auto [it, fresh] = fields.try_emplace(destination);
	it->second.used = ++lookups;
	auto& distance = it->second.distance;
	if (!fresh) return distance;
	// Recycle one cold buffer. A full cache must not invalidate every
	// active order and cause another burst of floods on the following tick.
	if (fields.size()>128)
	{
		auto oldest = std::ranges::min_element(fields,{},[](const auto& item){ return item.second.used; });
		distance.swap(oldest->second.distance);
		fields.erase(oldest);
	}
	constexpr int unreachable = std::numeric_limits<int>::max();
	distance.assign(blocked.size(), unreachable);
	queue.clear();
	queue.reserve(blocked.size());
	queue.push_back(destination);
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
				std::abs(elevation[index]-elevation[current]) > step*.5f) continue;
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

Vec3 NavigationGrid::RouteGoal(Point goal, int approach) const
{
	// Construction can close the last stretch after a move order was issued.
	if (approach>=0 && !blocked[unsigned(approach)] && ClearSegment(Position(approach),goal))
		return Position(approach);
	return goal;
}

Vec3 NavigationGrid::Waypoint(Point start, Point goal, int approach)
{
	if (ClearSegment(start,goal)) return goal;
	const auto shared = RouteGoal(goal,approach);
	if (shared!=goal && ClearSegment(start,shared)) return shared;
	goal = shared;
	// Follow the shared distance field only until the first blind turn.
	auto point = start;
	// Bound the work at long detours. Once the waypoint is reached the
	// shared field is still cached, and another straight segment is cheap.
	for (int hops=0;hops<24 && Index(point)!=Index(goal);++hops)
	{
		const auto next = Next(point,goal);
		if (next==point || !ClearSegment(start,next)) break;
		point = next;
	}
	return point;
}

void Agent::Navigate(NavigationGrid& grid, Vec3 start, Vec3 destination, float speed, int approach)
{
	// Walk straight chords across the field rather than turning every cell.
	// Invalidate the next corner on construction or a changed formation order.
	const auto offset = waypoint-start;
	if (goal!=destination || version!=grid.version || simplegl::dot(offset,offset)<.56f ||
		!grid.ClearSegment(start,waypoint))
	{
		version = grid.version;
		goal = destination;
		waypoint = grid.blocked[unsigned(grid.Index(start))] ? grid.NearestOpen(start) :
			grid.Waypoint(start,goal,approach);
	}
	auto delta = waypoint-start;
	delta.y = 0;
	const float length = std::sqrt(simplegl::dot(delta,delta));
	velocity = delta * (speed/std::max(length,.55f));
	// Low ledges may fall between grid samples. Hop if a move made no progress.
	const auto progress = start - last_position;
	stalled = length > 0.3f && simplegl::dot(progress,progress) < 0.01f ? stalled+0.1f : 0.f;
	last_position = start;
	if (stalled >= 0.3f) { jump = true; stalled = 0; }
}
