#include "mission.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

using simplegl::Vec3;

simplegl::Mat4 Door::Frame(Vec3 point, unsigned axis)
{
	return simplegl::translation(point)*simplegl::rotation_y(-float(axis)*std::numbers::pi_v<float>*.25f);
}

void Door::SetPassage(simplegl::PhysicsWorld& world, std::size_t body, unsigned axis) const
{
	const float scale = Stretch(axis);
	const float pocket = (span+opening)*.5f*scale;
	const Vec3 post{(span-opening)*.5f*scale,postHeight*.5f,postDepth};
	const std::array<simplegl::ColliderBox,3> boxes{{
		{simplegl::translation({-pocket,post.y,0}),post},
		{simplegl::translation({pocket,post.y,0}),post},
		{simplegl::translation({0,height*.5f,0}),{opening*scale,height*.5f,panelDepth}}
	}};
	world.set_kinematic_boxes(body,std::span(boxes).first(Open() ? 2u : 3u));
}

// Measure splash and proximity fuses against the solid parts. The access
// filter blocks opposing drivers and infantry, but it isn't a blast shield.
Vec3 Door::Nearest(Vec3 offset, unsigned facing) const
{
	const auto axis = WallGrid::Direction(facing), normal = cross(axis,{0,1,0});
	const float x = dot(offset,axis), z = dot(offset,normal), scale = Stretch(facing);
	const float edge = opening*scale;
	const auto point = [&](float along, float top, float depth) {
		return axis*along + Vec3{0,std::clamp(offset.y,0.f,top),0} + normal*std::clamp(z,-depth,depth);
	};
	const float end = std::copysign(std::clamp(std::abs(x),edge,span*scale),x);
	const auto post = point(end,postHeight,postDepth);
	if (Open()) return post;
	const auto panel = point(std::clamp(x,-edge,edge),height,panelDepth);
	return dot(panel-offset,panel-offset)<dot(post-offset,post-offset) ? panel : post;
}

// Retrofit only three finished, collinear sections. Keep elbows and branches
// intact, and never let overlapping reservations spend the same wall twice.
std::optional<DoorSite> Mission::FindDoorSite(unsigned side, Vec3 p, const Construction* paid) const
{
	if (!walls.Friendly(p,side)) return {};
	const auto links = walls.Links(p);
	const auto axis = unsigned(std::countr_zero(links));
	if (axis>=4 || links!=(0x11u<<axis)) return {};
	const auto step = WallGrid::step[axis]*cellSize;
	DoorSite site{axis};
	for (int i=-1;i<=1;++i)
	{
		const auto at = p+step*float(i);
		const auto section = std::ranges::find_if(buildings,[&](const Building& b) {
			return b.type==Structure::Wall && b.Ready() && unsigned(b.side)==side &&
				b.point.x==at.x && b.point.z==at.z;
		});
		if (section==buildings.end() || section->wall!=links || std::abs(section->point.y-p.y)>.6f ||
			(section->retrofit && &projects.at(section->retrofit)!=paid)) return {};
		site.sections[unsigned(i+1)] = unsigned(section-buildings.begin());
	}
	return site;
}

Construction Mission::PlanDoor(unsigned side, Vec3 point) const
{
	const auto p = map.yard.Surface(Snap(point,Structure::Wall));
	Construction job{Structure::Door,p,0,0,1,side};
	// Aim at the middle by default. Clicking an end cap also works.
	if (!walls.Friendly(p,side)) return job;
	const auto links = walls.Links(p);
	if (!links) return job;
	job.turns = unsigned(std::countr_zero(links))%4;
	for (float delta : {0.f,-1.f,1.f})
	{
		const auto at = map.yard.Surface(p+WallGrid::step[job.turns]*(cellSize*delta));
		if (const auto site = FindDoorSite(side,at))
		{
			job.point = at;
			job.turns = site->axis;
			break;
		}
	}
	return job;
}

void Mission::InstallDoor(const DoorSite& site)
{
	const unsigned index = site.sections[1];
	auto& center = buildings[index];
	int value = Cost(Structure::Door);
	for (auto section : site.sections)
	{
		auto& b = buildings[section];
		value += b.Salvage();
		map.physics.remove_kinematic_box(b.body);
		b.health = 0;
		// A later wall extension can join the ends but never branch into the opening.
		walls.cells[unsigned(walls.Index(b.point))].permitted = WallGrid::Mask(0x11u<<site.axis);
	}
	center = Building{center.point,center.side,Structure::Door,site.axis};
	// One HP per PLASTIK preserves even the last intact unit of each
	// damaged section when all three become a single door.
	center.health = value;
	auto& door = doors[index];
	center.door = &door;
	AddDoorCollider(center);
}

void Mission::AddDoorCollider(Building& center)
{
	auto& door = *center.door;
	const auto p = center.point;
	const float stretch = Door::Stretch(center.facing);
	const float angle = -float(center.facing)*std::numbers::pi_v<float>*.25f;
	center.body = map.physics.add_kinematic_box(p,{1,1,1});
	door.SetPassage(map.physics,center.body,center.facing);
	map.physics.set_kinematic_pose(center.body,p,angle);
	// A hostile infantryman cannot follow a friendly tank through an open
	// gate. Only the visible posts and panels stop bullets.
	const auto middle = p+Vec3{0,Door::height*.5f,0};
	door.access = map.physics.add_kinematic_box(middle,{Door::opening*stretch,Door::height*.5f,.35f},
		false,Access(Team(center.side)));
	map.physics.set_kinematic_pose(door.access,middle,angle);
}

void Mission::RemoveDoor(Building& b)
{
	map.physics.remove_kinematic_box(b.door->access);
	for (int i=-1;i<=1;++i) walls.Remove(b.point+WallGrid::step[b.facing]*float(i*cellSize));
	doors.erase(unsigned(&b-buildings.data()));
	b.door = nullptr;
}

void Mission::UpdateDoors()
{
	for (auto& [index,door] : doors)
	{
		const auto& gate = buildings[index];
		const auto axis = WallGrid::Direction(gate.facing), normal = cross(axis,{0,1,0});
		const float gap = Door::opening*Door::Stretch(gate.facing);
		// Check only this army, never an opposing unit or an aircraft overhead.
		// A parked builder at its work point must leave the doorway closed.
		const auto near = [&](Vec3 at, Vec3 previous, bool vehicle) {
			const auto d = at-gate.point;
			if (std::abs(d.y)>4 || std::abs(dot(d,axis))>gap+(vehicle ? 2.5f : .4f)) return false;
			const float z = dot(d,normal);
			if (std::abs(z)<(vehicle ? 5.4f : 1.9f)) return true;
			return std::abs(z)<(vehicle ? 14.f : 8.f) && z*dot(at-previous,normal)<-.0001f;
		};
		bool active = false;
		for (const auto& u : std::span(roster).subspan(unsigned(gate.side)*teamSize,teamSize))
		{
			if (!u.Alive() || u.Passenger()) continue;
			if (u.tank && u.tank->Airborne()) continue;
			const auto last = u.tank ? u.tank->patrol.previous : u.Actor().character.feet(0);
			if (near(u.Position(),last,u.tank!=nullptr)) { active = true; break; }
		}
		// Empty vehicles cannot request entry but must not be crushed on exit.
		if (!active && door.tick)
			for (const auto& body : map.tanks)
			{
				const auto& v = *body.actor;
				if (int(v.team)!=gate.side || !v.armor || v.crew[0] || v.Remote() || v.Airborne()) continue;
				if (near(v.patrol.position,v.patrol.position,true)) { active = true; break; }
			}
		const bool opened = door.Open();
		if (active) door.hold = 54;
		else if (door.hold) --door.hold;
		door.previous = door.tick;
		door.tick = std::clamp(door.tick+(door.hold ? 1 : -1),0,Door::duration);
		if (opened!=door.Open()) door.SetPassage(map.physics,gate.body,gate.facing);
	}
}

// A route may plan through its own closed door, so approaching the door
// can trigger it. Opening never rebuilds a flood field or edits terrain.
void Mission::RouteDoor(const Building& b)
{
	const auto access = Access(Team(b.side));
	auto& foot = map.navigation;
	foot.passes |= access;
	tracks.passes |= access;
	const auto axis = WallGrid::Direction(b.facing), normal = cross(axis,{0,1,0});
	const float stretch = Door::Stretch(b.facing);
	const auto first = tracks.Index(b.point-Vec3{16,0,16});
	const auto last = tracks.Index(b.point+Vec3{16,0,16});
	for (int row=first/tracks.width;row<=last/tracks.width;++row)
		for (int col=first%tracks.width;col<=last%tracks.width;++col)
		{
			const auto cell = unsigned(row*tracks.width+col);
			const auto d = tracks.Position(int(cell))-b.point;
			const float x = std::abs(dot(d,axis)), z = std::abs(dot(d,normal));
			if (z<1.8f && x<Door::span*stretch+.8f)
				foot.blocked[cell] |= std::uint8_t(x<Door::opening*stretch-.8f ? access : 1);
			if (z<5.f && x<Door::span*stretch+3.4f)
				tracks.blocked[cell] |= std::uint8_t(x<Door::opening*stretch-3.4f ? access : 1);
		}
}
