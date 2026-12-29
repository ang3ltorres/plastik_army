#include "mission.hpp"

#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <stdexcept>

using simplegl::Vec3;

int WallGrid::Index(Point p) const
{
	if (std::abs(p.x)>extent-cellSize*.5f || std::abs(p.z)>extent-cellSize*.5f) return -1;
	return int(p.z+extent)/cellSize*width+int(p.x+extent)/cellSize;
}

bool WallGrid::Friendly(Point p, unsigned side) const
{
	const int i = Index(p);
	return i>=0 && cells[unsigned(i)].owner==side+1;
}

void WallGrid::Add(Point p, unsigned side)
{
	const int i = Index(p);
	if (i<0 || cells[unsigned(i)].owner) return;
	auto& center = cells[unsigned(i)];
	center.owner = Mask(side+1);
	const auto neighbor = [&](unsigned dir) -> Cell* {
		const int n = Index(p+step[dir%8]*cellSize);
		if (n<0 || cells[unsigned(n)].owner!=center.owner ||
			!(cells[unsigned(n)].permitted & (1u<<((dir+4)%8)))) return nullptr;
		return &cells[unsigned(n)];
	};
	for (unsigned d=0;d<8;++d)
	{
		if (d%2)
		{
			// An orthogonal corner takes precedence over a diagonal
			// shortcut, irrespective of which section was poured last.
			if (neighbor(d-1) || neighbor(d+1)) continue;
		}
		else if (auto* a = neighbor(d))
		{
			if (auto* b = neighbor(d+2))
			{
				a->links &= Mask(~(1u<<((d+3)%8)));
				b->links &= Mask(~(1u<<((d+7)%8)));
			}
		}
		if (auto* other = neighbor(d))
		{
			center.links |= Mask(1u<<d);
			other->links |= Mask(1u<<((d+4)%8));
		}
	}
}

void WallGrid::Remove(Point p)
{
	const int i = Index(p);
	if (i<0) return;
	auto& center = cells[unsigned(i)];
	// Only sever existing joins. Removing a corner must open a breach,
	// even when its surviving neighbours touch diagonally.
	for (unsigned d=0;d<8;++d)
		if (center.links & (1u<<d))
			cells[unsigned(Index(p+step[d]*cellSize))].links &= Mask(~(1u<<((d+4)%8)));
	center = {};
}

WallGrid::Mask WallGrid::Links(Point p) const
{
	const int i = Index(p);
	return i<0 ? 0 : cells[unsigned(i)].links;
}

WallGrid::Mask WallGrid::Shape(Point p, unsigned facing) const
{
	Mask links = Links(p);
	// The ends of a run have a back cap. R sets the axis of a lone wall.
	if (!links) links = Mask(1u<<((facing+1)%4*2));
	if (std::has_single_bit(links)) links |= std::rotl(links,4);
	return links;
}

WallLayout::WallLayout(const Yard& yard, Vec3 point, WallGrid::Mask shape)
{
	assert(std::popcount(shape)>=2 && std::popcount(shape)<=4);
	constexpr float h = height*.5f;
	parts[0] = {simplegl::translation({0,h,0}),{halfWidth,h,halfWidth}};
	// The long side of the middle sack must follow both opposing arms.
	const auto first = unsigned(std::countr_zero(shape));
	if (shape==(0x11u<<first))
	{
		const auto x = WallGrid::Direction(first);
		parts[0].pose = simplegl::Mat4{{x.x,0,x.z,0,0,1,0,0,-x.z,0,x.x,0,0,h,0,1}};
	}
	for (unsigned d=0;d<8;++d)
	{
		if (!(shape & (1u<<d))) continue;
		const auto edge = yard.Surface(point+WallGrid::step[d]*(cellSize*.5f))-point;
		const float length = std::sqrt(dot(edge,edge));
		const auto x = edge*(1/length);
		const auto z = simplegl::cross(WallGrid::Direction(d),{0,1,0});
		const auto y = simplegl::cross(z,x);
		// Both ends overlap slightly so a low shot cannot slip through a seam.
		const float end = length+overlap;
		const auto center = x*((inner+end)*.5f)+Vec3{0,h,0};
		parts[count++] = {simplegl::Mat4{{x.x,x.y,x.z,0,y.x,y.y,y.z,0,z.x,z.y,z.z,0,
			center.x,center.y,center.z,1}},{(end-inner)*.5f,h,halfWidth}};
	}
}

simplegl::Mat4 WallLayout::Stretch(unsigned part) const
{
	return simplegl::scaling({parts[part].half_extent.x*2,1,1});
}

void Mission::UpdateWall(Building& wall, bool force)
{
	auto shape = walls.Shape(wall.point,wall.facing);
	// Keep the first section pointing along its run while the next
	// foundation is still a ghost, and retain its axis after a breach.
	if (!walls.Links(wall.point))
	{
		if (wall.wall==0x22 || wall.wall==0x88) shape = wall.wall;
		else if (wall.project)
		{
			const auto& job = projects.at(wall.project);
			if (job.sections>1)
			{
				const auto step = job.Section(map,1)-wall.point;
				if (std::abs(step.x)==cellSize && std::abs(step.z)==cellSize)
					shape = step.x*step.z>0 ? 0x22 : 0x88;
			}
		}
	}
	if (!force && shape==wall.wall) return;
	const WallLayout layout(map.yard,wall.point,shape);
	map.physics.set_kinematic_boxes(wall.body,std::span(layout.parts).first(layout.count));
	wall.wall = shape;
}

// The old straight prop is a freestanding emplacement. Its two loose
// bags shift the whole row sideways when it is repeated. Reuse the first
// intact sack, including its UVs, in staggered courses.
void Map::LoadWalls(simplegl::Renderer3D& renderer, const std::string& path)
{
	using namespace simplegl;
	auto source = load_gltf(path.c_str(),{.load_normals=true,.load_textures=true});
	const auto groups = MeshIslands(source);
	// Compact the original indices once. A sack has 22 vertices shared
	// by 66 triangle corners, repeated in every layer of every stack.
	constexpr unsigned missing = ~0u;
	std::vector<unsigned> compact(source.vertices.size(),missing), sack, corners;
	auto low = source.bounds.max, high = source.bounds.min;
	for (unsigned i=0;i<source.indices.size();++i)
	{
		if (groups[i/3]!=groups.front()) continue;
		const auto index = source.indices[i];
		if (compact[index]==missing)
		{
			compact[index] = unsigned(sack.size());
			sack.push_back(index);
			const auto p = source.vertices[index].position;
			low = {std::min(low.x,p.x),std::min(low.y,p.y),std::min(low.z,p.z)};
			high = {std::max(high.x,p.x),std::max(high.y,p.y),std::max(high.z,p.z)};
		}
		corners.push_back(compact[index]);
	}
	const auto extent = high-low;
	if (std::min({extent.x,extent.y,extent.z})<=0 || source.textures.empty() ||
		source.normals.size()!=source.vertices.size() || source.texture_coordinates.size()!=source.vertices.size())
		throw std::runtime_error("Missing sandbag in "+path);
	// One draw per cell, including T and X junctions. Each stack has a
	// joint so the same mesh can rise, follow slopes and break apart.
	auto& straight = structures[unsigned(Structure::Wall)];
	for (unsigned stacks=3;stacks<=5;++stacks)
	{
		auto& model = stacks==3 ? straight : junctions[stacks-4];
		model.structure = Structure::Wall;
		model.islands = stacks;
		MeshData data;
		constexpr float halfHeight = WallLayout::height*.5f;
		data.bounds = {{-.62f,-halfHeight-.03f,-.8f},{.62f,halfHeight+.03f,.8f}};
		for (unsigned stack=0;stack<stacks;++stack)
			for (unsigned layer=0;layer<WallLayout::layers;++layer)
			{
				const bool staggered = layer%2!=0;
				// The bevels are narrower than the belly of each bag. Keep
				// their ends overlapping even on the longer diagonal arms.
				const float width = staggered ? 1.09f : 1.15f;
				const float depth = std::lerp(1.52f,1.24f,float(layer)/(WallLayout::layers-1));
				const Vec3 scale{width/extent.x,(WallLayout::layerHeight+.01f)/extent.y,depth/extent.z};
				const float shift = stack ? (staggered ? .025f : -.01f) : 0.f;
				const float level = WallLayout::layerHeight*(float(layer)+.5f)-halfHeight+float(stack)*.004f;
				const auto offset = unsigned(data.vertices.size());
				for (unsigned corner : corners) data.indices.push_back(offset+corner);
				for (unsigned index : sack)
				{
					const auto p = source.vertices[index].position-(low+high)*.5f;
					const auto n = source.normals[index];
					data.vertices.push_back({{p.x*scale.x+shift,p.y*scale.y+level,p.z*scale.z}});
					data.normals.push_back({n.x/scale.x,n.y/scale.y,n.z/scale.z});
					data.texture_coordinates.push_back(source.texture_coordinates[index]);
					data.skin.push_back({{std::uint8_t(stack)},{1.f}});
				}
			}
		data.draw_ranges.push_back({0,data.indices.size(),0});
		if (stacks==3)
		{
			data.textures = std::move(source.textures);
			model.mesh = CreateTeamMesh(renderer,data);
		}
		else model.mesh = renderer.create_mesh(data,&straight.mesh);
	}
}

const BuildingModel& Map::WallModel(unsigned count) const
{
	return count==3 ? structures[unsigned(Structure::Wall)] : junctions[count-4];
}

void Map::DrawWall(const DrawContext& context, Vec3 point, simplegl::Color tint, WallGrid::Mask shape,
	bool ghost, float rise) const
{
	if (!context.bounds.Visible(point,7)) return;
	const WallLayout layout(yard,point,shape);
	std::array<simplegl::Mat4,5> pose;
	// Stretch only the local X axis of each sack. Its slope, end position
	// and width still come from the same layout as the collision shape.
	for (unsigned i=0;i<layout.count;++i)
	{
		const auto& part = layout.parts[i];
		pose[i] = part.pose;
		for (unsigned row=0;row<3;++row) pose[i].values[row] *= part.half_extent.x*2;
	}
	auto root = simplegl::translation(point);
	root.values[13] -= (1-rise)*WallLayout::height;
	context.DrawMesh(WallModel(layout.count).mesh,root,tint,true,std::span(pose).first(layout.count),{},ghost ? .375f : 0.f);
}

WallGrid Mission::PlannedWalls() const
{
	auto plan = walls;
	for (const auto& [id,job] : projects)
		if (job.type==Structure::Wall)
			for (unsigned i=0;i<job.sections;++i) plan.Add(job.Section(map,i),job.side);
	return plan;
}

Construction Mission::PlanWall(unsigned side, Vec3 start, Vec3 end, unsigned rotation) const
{
	start = Snap(start,Structure::Wall);
	end = Snap(end,Structure::Wall);
	Construction job{Structure::Wall,map.yard.Surface(start),rotation,0,1,side};
	const auto occupied = PlannedWalls();
	if (start==end)
	{
		if (occupied.Friendly(start,side)) job.sections = 0;
		return job;
	}
	const auto span = end-start;
	const int dx = int(span.x)/cellSize, dz = int(span.z)/cellSize;
	const int steps = std::max(std::abs(dx),std::abs(dz));
	job.sections = 0;
	if (steps>=walls.width) return job;
	const unsigned along = std::abs(dx)>=std::abs(dz) ? (dx>0 ? 0u : 2u) : (dz>0 ? 1u : 3u);
	job.turns = (along+4-map.Facing(side,1))%4;
	job.wallPath.reserve(unsigned(steps)+1);
	// Interpolate in integer grid coordinates. Round half cells toward
	// the positive axis so dragging backwards visits exactly the same cells.
	const auto offset = [steps](int delta,int i) {
		const int n = delta*i+steps/2;
		return float(cellSize*(n<0 ? (n-steps+1)/steps : n/steps));
	};
	for (int i=0;i<=steps;++i)
	{
		const auto cell = start+Vec3{offset(dx,i),0,offset(dz,i)};
		// Dragging over friendly sections extends or repairs a line. Never
		// reserve a paid cell twice, even when the other job is paused.
		if (!occupied.Friendly(cell,side)) job.wallPath.push_back(map.yard.Surface(cell));
	}
	job.sections = unsigned(job.wallPath.size());
	if (job.sections) job.point = job.wallPath.front();
	return job;
}
