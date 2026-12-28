#include "ai.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

using simplegl::Vec3;

// The cache key combines an index with the door access bits.
static unsigned CellCount(int columns, int rows)
{
	constexpr int limit = std::numeric_limits<int>::max()/256;
	if (columns<3 || rows<3 || rows>limit/columns)
		throw std::invalid_argument("Invalid navigation grid size");
	return unsigned(columns*rows);
}

NavigationGrid::NavigationGrid(const simplegl::HeightField& field, Point corner, int columns, int rows, float spacing) :
	origin(corner), width(columns), height(rows), step(spacing),
	elevation(CellCount(width,height)), blocked(elevation.size()), queue(elevation.size())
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

Vec3 NavigationGrid::NearestOpen(Point point, unsigned pass) const
{
	return NearestOpen(point,pass,blocked);
}

Vec3 NavigationGrid::NearestOpen(Point point, unsigned pass, const std::vector<unsigned char>& mask) const
{
	const int center = Index(point);
	if (!(mask[unsigned(center)] & ~pass)) return Position(center);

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
					if (mask[unsigned(i)] & ~pass) continue;
					if (squared<bestSquared || i<best) { best = i; bestSquared = squared; }
					break;
				}
			}
		}
	}
	return Position(best);
}

const std::vector<NavigationGrid::Distance>& NavigationGrid::Distances(int destination, unsigned pass)
{
	// Flood out from the goal once. A whole squad can then follow the gradient.
	// Teams with no doors still share a single cached field.
	const int key = destination+int((pass&passes)*blocked.size());
	auto [it, fresh] = fields.try_emplace(key);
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
	Flood(destination,pass,distance,std::numeric_limits<Distance>::max());
	return distance;
}

bool NavigationGrid::Flood(int destination, unsigned pass, std::vector<Distance>& distance, unsigned limit)
{
	constexpr auto unreachable = std::numeric_limits<Distance>::max();
	distance.assign(blocked.size(),unreachable);
	distance[unsigned(destination)] = 0;
	if (!limit) return false;
	// Cell IDs can exceed 65535. Keep the many cached hop fields compact
	// and stop before the reserved unreachable value (over 131 km).
	limit = std::min(limit,unsigned(unreachable)-1);
	// Copy the obstacle mask into reusable scratch space.
	// Marking an enqueued cell solid folds both neighbour tests into one
	// byte load. A door pass can never bypass a solid or visited cell.
	visited = blocked;
	visited[unsigned(destination)] = 1;
	const unsigned stop = ~pass | 1u;
	unsigned tail = 0;
	const auto visit = [&](unsigned cell, Distance cost) {
		if (visited[cell]&stop) return;
		visited[cell] = 1;
		distance[cell] = cost;
		queue[tail++] = cell;
	};

	// The requested goal may itself be blocked or on the outer boundary.
	// Every subsequent cell is interior. The terrain mask already excludes
	// steep steps, so the hot loop needs no division or elevation lookups.
	const auto root = unsigned(destination), stride = unsigned(width);
	if (root%stride) visit(root-1,1);
	if (root%stride+1<stride) visit(root+1,1);
	if (root>=stride) visit(root-stride,1);
	if (root+stride<blocked.size()) visit(root+stride,1);
	for (unsigned head=0;head<tail;++head)
	{
		const unsigned cell = queue[head];
		if (distance[cell]>=limit) return false; // The queue visits cells in order of distance.
		const auto cost = Distance(distance[cell]+1);
		visit(cell-1,cost);
		visit(cell+1,cost);
		visit(cell-stride,cost);
		visit(cell+stride,cost);
	}
	return true;
}

// Walk the cells crossed by the segment. At an exact corner both flanks
// must be free, otherwise a vehicle could squeeze through a diagonal gap.
bool NavigationGrid::ClearSegment(Point start, Point goal, unsigned pass) const
{
	int cell = Index(start);
	const int last = Index(goal);
	const auto delta = goal-start;
	const int x = delta.x > 0 ? 1 : -1, z = delta.z > 0 ? 1 : -1;
	const auto offset = Position(cell)-start;
	float nextX = (offset.x*float(x)+step*.5f)*std::abs(delta.z);
	float nextZ = (offset.z*float(z)+step*.5f)*std::abs(delta.x);
	// Consume one crossing per axis, avoiding division at each step.
	int columns = std::abs(last%width-cell%width);
	int rows = std::abs(last/width-cell/width);
	while (columns || rows)
	{
		const bool crossX = columns && (!rows || nextX<=nextZ);
		const bool crossZ = rows && (!columns || nextZ<=nextX);
		if (crossX && crossZ && (Blocked(unsigned(cell+x),pass) || Blocked(unsigned(cell+z*width),pass)))
			return false;
		if (crossX) { --columns; cell += x; nextX += step*std::abs(delta.z); }
		if (crossZ) { --rows; cell += z*width; nextZ += step*std::abs(delta.x); }
		if (Blocked(unsigned(cell),pass)) return false;
	}
	return true;
}

// Reverse A* from all usable work spots. Diagonal steps cost about sqrt(2)
// times a straight step. Integer priorities and cell IDs break ties on LAN.
std::optional<NavigationGrid::Trip> NavigationGrid::PlanRoad(Point start, std::span<const Stop> stops,
	unsigned pass, std::vector<Point>* bends)
{
	if (bends) bends->clear();
	if (Blocked(unsigned(Index(start)),pass)) start = NearestOpen(start,pass);
	const auto range = [](Point a, Point b) { return std::hypot(a.x-b.x,a.z-b.z); };
	const Stop* closest = nullptr;
	float best = std::numeric_limits<float>::max();
	for (const auto& stop : stops)
	{
		if (Blocked(unsigned(Index(stop.point)),pass)) continue;
		const float cost = range(start,stop.point)+stop.extra;
		if (cost<best) { closest = &stop; best = cost; }
	}
	if (!closest) return {};
	// An unobstructed straight line to the cheapest candidate is optimal.
	if (ClearSegment(start,closest->point,pass))
	{
		if (bends) bends->push_back(closest->point);
		return Trip{closest->point,best};
	}

	// Reuse the flood scratch buffers. During a road query queue holds
	// costs and visited holds the step back towards the chosen destination.
	const int originCell = Index(start);
	const int offset[]{1,-1,width,-width,1+width,-1+width,1-width,-1-width};
	constexpr unsigned char terminal = 9;
	visited.assign(blocked.size(),0);
	frontier.clear();
	const auto offer = [&](int cell, unsigned cost, unsigned char direction) {
		const auto i = unsigned(cell);
		if (visited[i] && cost>=queue[i]) return;
		queue[i] = cost;
		visited[i] = direction;
		const auto dx = unsigned(std::abs(cell%width-originCell%width));
		const auto dz = unsigned(std::abs(cell/width-originCell/width));
		const auto lower = 100*std::max(dx,dz)+41*std::min(dx,dz);
		frontier.push_back({cost+lower,lower,cell});
		std::push_heap(frontier.begin(),frontier.end(),std::greater{});
	};
	for (const auto& stop : stops)
	{
		const int cell = Index(stop.point);
		if (!Blocked(unsigned(cell),pass)) offer(cell,unsigned(std::round(stop.extra*100/step)),terminal);
	}
	for (;;)
	{
		if (frontier.empty()) return {};
		std::pop_heap(frontier.begin(),frontier.end(),std::greater{});
		const auto [estimate,remaining,cell] = frontier.back();
		frontier.pop_back();
		const auto cost = queue[unsigned(cell)];
		if (cost!=estimate-remaining) continue;
		if (cell==originCell) break;
		// The same solid border as Flood protects all eight neighbours.
		// Require both flanks on a diagonal, just like ClearSegment.
		for (unsigned i=0;i<std::size(offset);++i)
		{
			const int next = cell+offset[i];
			if (Blocked(unsigned(next),pass)) continue;
			if (i>=4 && (Blocked(unsigned(cell+offset[i%2]),pass) ||
				Blocked(unsigned(cell+offset[i/2]),pass))) continue;
			offer(next,cost+(i<4 ? 100u : 141u),static_cast<unsigned char>(i+1));
		}
	}

	// Keep only line-of-sight bends. Store the next one at the back so
	// the driver can consume it without shifting or replanning the route.
	float length = 0;
	auto anchor = start;
	const auto append = [&](Point point) {
		length += range(anchor,point);
		anchor = point;
		if (bends) bends->push_back(point);
	};
	int cell = originCell;
	while (visited[unsigned(cell)]!=terminal)
	{
		const int next = cell-offset[visited[unsigned(cell)]-1];
		if (!ClearSegment(anchor,Position(next),pass)) append(Position(cell));
		cell = next;
	}
	const Stop* end = nullptr;
	for (const auto& stop : stops)
		if (Index(stop.point)==cell && (!end || stop.extra<end->extra)) end = &stop;
	if (!ClearSegment(anchor,end->point,pass)) append(Position(cell));
	append(end->point);
	if (bends) std::ranges::reverse(*bends);
	return Trip{end->point,length+end->extra};
}

Vec3 NavigationGrid::RouteGoal(Point goal, int approach, unsigned pass) const
{
	// Construction can close the last stretch after a move order was issued.
	if (approach>=0 && !Blocked(unsigned(approach),pass) && ClearSegment(Position(approach),goal,pass))
		return Position(approach);
	return goal;
}

Vec3 NavigationGrid::Waypoint(Point start, Point goal, int approach, unsigned pass)
{
	if (ClearSegment(start,goal,pass)) return goal;
	const auto shared = RouteGoal(goal,approach,pass);
	if (shared!=goal && ClearSegment(start,shared,pass)) return shared;
	goal = shared;
	// Follow the gradient until the first blind turn. Reuse one lookup for
	// every hop and break ties by closeness to the actual destination.
	const int last = Index(goal);
	int cell = Index(start);
	const auto& field = Distances(last,pass);
	auto point = start;
	for (int hops=0;hops<24 && cell!=last;++hops)
	{
		int best = cell;
		float shortest = std::numeric_limits<float>::max();
		for (int next : {cell-1,cell+1,cell-width,cell+width})
		{
			if (next<0 || next>=width*height || std::abs(next%width-cell%width)>1) continue;
			if (field[unsigned(next)]>=field[unsigned(cell)]) continue;
			const auto delta = goal-Position(next);
			const float cost = simplegl::dot(delta,delta);
			if (cost<shortest) { best = next; shortest = cost; }
		}
		if (best==cell || !ClearSegment(start,Position(best),pass)) break;
		cell = best;
		point = Position(cell);
	}
	return point;
}

void Agent::Navigate(NavigationGrid& grid, Vec3 start, Vec3 destination, float speed, int approach, unsigned pass)
{
	// Walk straight chords across the field rather than turning every cell.
	// Invalidate the next corner on construction or a changed formation order.
	const auto offset = waypoint-start;
	if (goal!=destination || version!=grid.version || simplegl::dot(offset,offset)<.56f ||
		!grid.ClearSegment(start,waypoint,pass))
	{
		version = grid.version;
		goal = destination;
		waypoint = grid.Blocked(unsigned(grid.Index(start)),pass) ? grid.NearestOpen(start,pass) :
			grid.Waypoint(start,goal,approach,pass);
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
