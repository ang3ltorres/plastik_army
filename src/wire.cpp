#include "mission.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>

using simplegl::Vec3;

bool WireLink::Crosses(Vec3 start, Vec3 step, bool ground) const
{
	const auto normal = Vec3{axis.z,0,-axis.x};
	const float speed = dot(step,normal);
	if (std::abs(speed)<.0001f) return false;
	const auto offset = start-center;
	const float t = -dot(offset,normal)/speed;
	if (t<=0 || t>=1) return false;
	const auto p = offset+step*t;
	return std::abs(dot(p,axis))<=half && (ground || p.y<2.8f);
}

static float SpanSquared(Vec3 a, Vec3 b)
{
	const auto d = a-b;
	return d.x*d.x+d.z*d.z;
}

static bool Anchor(const Building& b)
{
	return b.Ready() && (b.type==Structure::WirePost || b.type==Structure::Tower);
}

Construction Mission::PlanWire(unsigned side, Vec3 start, Vec3 end) const
{
	start = Snap(start,Structure::WirePost);
	end = Snap(end,Structure::WirePost);
	Construction job{Structure::WirePost,map.yard.Surface(start),0,0,0,side};
	// Reuse an endpoint without paying for it twice, including a corner
	// whose post is still in the bulldozer queue.
	const auto add = [&](Vec3 p) {
		for (const auto& b : buildings)
			if (Anchor(b) && unsigned(b.side)==side && SpanSquared(p,b.point)<HalfFootprint(b.type)*HalfFootprint(b.type)) return;
		for (const auto& [id,queued] : projects)
			if (queued.side==side && queued.type==Structure::WirePost)
				for (unsigned i=0;i<queued.sections;++i)
					if (SpanSquared(p,queued.Section(map,i))<1) return;
		job.wallPath.push_back(map.yard.Surface(p));
	};
	// Distribute the posts over the whole run. Snapping the intermediate
	// points can put a diagonal over the limit, so check the actual cells.
	const bool reverse = end.x<start.x || (end.x==start.x && end.z<start.z);
	if (reverse) std::swap(start,end);
	const auto span = end-start;
	int count = int(std::ceil(sim::hypot(span.x,span.z)/WireLink::range));
	const auto at = [&](int i) { return Snap(start+span*(float(i)/float(count)),Structure::WirePost); };
	for (int i=1;i<=count;++i)
		if (SpanSquared(at(i-1),at(i))>WireLink::range*WireLink::range)
		{
			++count;
			i = 0;
		}
	add(start);
	for (int i=1;i<=count;++i) add(at(i));
	if (reverse) std::ranges::reverse(job.wallPath);
	job.sections = unsigned(job.wallPath.size());
	if (job.sections) job.point = job.wallPath.front();
	return job;
}

bool Mission::CanLink(Vec3 a, Vec3 b) const
{
	const float length2 = SpanSquared(a,b);
	if (length2<1 || length2>WireLink::range*WireLink::range || std::abs(a.y-b.y)>3) return false;
	const float length = std::sqrt(length2);
	// Sample between the two solid endpoints. Access masks belong to
	// passages through other fences and are independent of obstruction.
	for (float d=1;d<length;d+=1)
	{
		const auto p = a+(b-a)*(d/length);
		const auto cell = unsigned(map.navigation.Index(p));
		if (std::abs(map.yard.Surface(p).y-p.y)>.85f || terrainCells[cell]) return false;
		if (d>=4 && length-d>=4 && (map.navigation.blocked[cell]&1)) return false;
	}
	return true;
}

void Mission::RefreshWire()
{
	if (wires.empty() && std::ranges::none_of(buildings,[](const auto& b){ return b.Ready() && b.type==Structure::WirePost; })) return;

	// The graph is ordered by its endpoints. Merge with the previous
	// graph so unrelated terrain edits never recreate live Jolt bodies.
	auto previous = std::move(wires);
	wires.clear();
	wires.reserve(previous.size());
	auto old = previous.begin();
	const auto key = [](Vec3 a, Vec3 b, unsigned side) { return std::tuple{a.x,a.z,b.x,b.z,side}; };
	const auto remove = [&] {
		map.physics.remove_kinematic_box(old->body);
		++old;
	};

	// Only compare nearby anchors when the building layout changes. Avoid
	// drawing a diagonal across the corner of a shorter two-strand path.
	std::vector<const Building*> nodes;
	for (const auto& b : buildings) if (Anchor(b)) nodes.push_back(&b);
	std::ranges::sort(nodes,{},[](const Building* b){ return std::pair{b->point.x,b->point.z}; });
	for (unsigned i=0,first=0;i<nodes.size();++i)
	{
		const auto& a = *nodes[i];
		while (nodes[first]->point.x<a.point.x-WireLink::range) ++first;
		for (unsigned j=i+1;j<nodes.size();++j)
		{
			const auto& b = *nodes[j];
			const auto d = b.point-a.point;
			if (d.x>WireLink::range) break;
			if (a.side!=b.side || (a.type==Structure::Tower && b.type==Structure::Tower) || !CanLink(a.point,b.point)) continue;
			const float d2 = SpanSquared(a.point,b.point);
			bool redundant = false;
			for (unsigned k=first;k<nodes.size() && nodes[k]->point.x<=a.point.x+WireLink::range;++k)
			{
				const auto& c = *nodes[k];
				if (a.side==c.side && SpanSquared(c.point,a.point)<d2 && SpanSquared(c.point,b.point)<d2)
				{
					redundant = true;
					break;
				}
			}
			if (redundant) continue;
			const auto next = key(a.point,b.point,unsigned(a.side));
			while (old!=previous.end() && key(old->from,old->to,old->side)<next) remove();
			if (old!=previous.end() && a.point==old->from && b.point==old->to && unsigned(a.side)==old->side)
			{
				wires.push_back(*old++);
				continue;
			}
			const float length = std::sqrt(d2);
			const auto center = (a.point+b.point)*.5f;
			const Vec3 axis{d.x/length,0,d.z/length};
			const float height = 1.28f+.5f*std::abs(d.y);
			const auto p = center+Vec3{0,1.28f,0};
			const auto body = map.physics.add_kinematic_box(p,{length*.5f,height,.18f},false,Access(Team(a.side)));
			map.physics.set_kinematic_pose(body,p,-sim::atan2(d.z,d.x));
			wires.push_back({a.point,b.point,center,axis,length*.5f,unsigned(a.side),body});
		}
	}
	while (old!=previous.end()) remove();
	// Mark after choosing all links, so no strand can occlude a later one.
	for (const auto& link : wires)
	{
		const auto access = Access(Team(link.side));
		map.navigation.passes |= access;
		tracks.passes |= access;
		const float reach = link.half+5;
		const Vec3 size{reach,0,reach};
		const int first = tracks.Index(link.center-size), last = tracks.Index(link.center+size);
		for (int row=first/tracks.width;row<=last/tracks.width;++row)
			for (int col=first%tracks.width;col<=last%tracks.width;++col)
			{
				const auto cell = unsigned(row*tracks.width+col);
				const auto offset = tracks.Position(int(cell))-link.center;
				const float x = std::abs(dot(offset,link.axis));
				const float z = std::abs(offset.x*link.axis.z-offset.z*link.axis.x);
				if (x<link.half+1 && z<1.5f) map.navigation.blocked[cell] |= std::uint8_t(access);
				if (x<link.half+4 && z<4.5f) tracks.blocked[cell] |= std::uint8_t(access);
			}
	}
}

void Map::DrawWire(const DrawContext& context, Vec3 a, Vec3 b, simplegl::Color color) const
{
	if (!context.Seen(a) || !context.Seen(b)) return;
	const auto p = (a+b)*.5f, d = b-a;
	if (!context.bounds.Visible(p,WireLink::range/2+3)) return;
	const float length = sim::hypot(d.x,d.z);
	if (length<1) return;
	const simplegl::Mat4 world{{d.x,d.y,d.z,0, 0,1,0,0, -d.z/length,0,d.x/length,0, p.x,p.y,p.z,1}};
	context.DrawMesh(wire,world,color,false);
}
