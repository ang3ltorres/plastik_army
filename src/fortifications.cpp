#include "commander_plan.hpp"

#include <algorithm>
#include <array>
#include <bit>

using simplegl::Vec3;

// Keep both repairers working through rocket attacks. One dozer can
// handle rifle damage while the other sets up the sandbags.
static UnitMask CoverCrew(const Mission& m, unsigned side, std::size_t index)
{
	UnitMask crew = 0;
	float best = 1e6f;
	bool repairing = false;
	for (unsigned slot=0;slot<Mission::teamSize;++slot)
	{
		const auto& u = m.roster[side*Mission::teamSize+slot];
		if (!u.Alive() || !u.tank || !u.tank->Builder() || u.work || u.pilot || u.clinicGoal ||
			u.order.Yielding() || u.soldier->facility>=0) continue;
		const auto distance = GroundDistance(u.Position(),m.buildings[index].point);
		if (distance>48) continue;
		if (u.order.repair>=0)
		{
			if (u.order.repair!=int(index) || m.commanders[side].contact.heavy) continue;
			if (!repairing) { repairing = true; continue; }
		}
		// Always prefer a free dozer over a second repairer.
		const float cost = distance+(u.order.repair>=0 ? 50.f : 0.f);
		if (cost<best) { best = cost; crew = UnitMask::One(unsigned(slot)); }
	}
	return crew;
}

// Work outward from the impact, placing the section in the line of
// fire first. Use the same exit and supply checks as permanent walls.
bool ShieldHeadquarters(Mission& m, unsigned side, int spare)
{
	auto& report = m.commanders[side].contact;
	if (!report.directLine || report.screened || report.hits<(report.heavy ? 2 : 3) ||
		m.ticks<report.ready || m.ticks-report.last>=4*60 || spare<2*Cost(Structure::Wall)+Spec(Rank::Grunt).price)
		return false;
	const auto index = m.armies[side].Headquarters().building;
	const auto& hq = m.buildings[index];
	if (hq.health==hq.MaxHealth() || GroundDistance(report.impact,hq.point)>8 ||
		GroundDistance(report.origin,report.impact)<Shot::towerReach) return false;
	const auto crew = CoverCrew(m,side,index);
	if (!crew) return false;

	const auto ray = report.origin-report.impact;
	const bool eastWest = std::abs(ray.x)>std::abs(ray.z);
	const auto along = Front(eastWest ? 1 : 0);
	const float span = std::max(std::abs(ray.x),std::abs(ray.z));
	for (float depth : {8.f,12.f,16.f,20.f})
	{
		const auto point = m.map.yard.Surface(Snap(report.impact+ray*(depth/span),Structure::Wall));
		const auto offset = point-report.impact;
		const auto crossing = report.impact+ray*(eastWest ? offset.x/ray.x : offset.z/ray.z);
		// A high gun or steep shot can clear the whole stack.
		const float height = crossing.y-point.y;
		if (height<0 || height>WallLayout::height-.01f) continue;
		const float sign = dot(crossing-point,along)>0 ? 1.f : -1.f;
		for (float wing : {sign,-sign})
		{
			const auto job = m.PlanWall(side,point,point+along*(wing*cellSize));
			if (job.sections!=2 || !SuitableSite(m,job) || !PreservesAccess(m,job)) continue;
			if (!m.Build(job,false,crew)) continue;
			report.screened = true;
			return true;
		}
	}
	return false;
}

// A destroyed section retains the shape it had when it broke. Check the
// actual adjoining cells, including both sides of an elbow. Fitting a new
// straight line between the endpoints could close a deliberate opening.
static bool Breach(const Mission& m, const Building& wall)
{
	if (wall.health || !wall.wall || m.walls.Friendly(wall.point,unsigned(wall.side))) return false;
	for (unsigned links = wall.wall; links; links &= links-1)
	{
		const auto step = WallGrid::step[unsigned(std::countr_zero(links))];
		if (!m.walls.Friendly(wall.point+step*cellSize,unsigned(wall.side))) return false;
	}
	return true;
}

static unsigned Approach(const Mission& m, const Building& gun)
{
	const auto& report = m.commanders[unsigned(gun.side)].contact;
	if (!report.confirmed || report.Air() || m.ticks<report.ready || m.ticks>=report.until ||
		GroundDistance(report.impact,gun.point)>65) return gun.facing;
	const auto bearing = report.origin-gun.point;
	if (std::abs(bearing.x)>std::abs(bearing.z)) return bearing.x>0 ? 0u : 2u;
	return bearing.z>0 ? 1u : 3u;
}

static bool Screen(Mission& m, const Building& gun, int spare, bool underAttack,
	std::optional<UnitMask> crew, bool inside)
{
	const auto side = unsigned(gun.side);
	const auto offset = gun.point-m.map.Home(side);
	const bool right = dot(offset,Front(m.map.Facing(side,1)))>0;
	const auto facing = Approach(m,gun);
	const auto front = Front(facing);
	const auto along = (facing+(right!=inside ? 1u : 3u))%4;
	const auto outward = Front(along);
	// A tower and a pillbox may be neighbours. A screen protects a
	// particular approach, not every emplacement within the same radius.
	const auto covers = [&](Vec3 point) {
		const auto delta = point-gun.point;
		const auto ahead = dot(delta,front);
		const auto lateral = dot(delta,outward);
		if (ahead<6 || ahead>18) return false;
		if (gun.type==Structure::Pillbox) return lateral>=6 && lateral<=14;
		return std::abs(lateral)<=10;
	};
	for (const auto& [id,job] : m.projects)
		if (job.side==side && (job.type==Structure::Wall || job.type==Structure::Door))
			for (unsigned i=0;i<job.sections;++i)
				if (covers(job.Section(m.map,i))) return false;

	const auto place = [&](const Construction& job) {
		return job.Value()<=spare && SuitableSite(m,job) && PreservesAccess(m,job) && m.Build(job,false,crew);
	};
	unsigned standing = 0, lost = 0;
	const Building* gap = nullptr;
	for (const auto& b : m.buildings)
	{
		if (b.side!=gun.side || (b.type!=Structure::Wall && b.type!=Structure::Door) || !covers(b.point)) continue;
		if (b.door || b.retrofit) return false;
		if (b.Ready()) ++standing;
		else
		{
			++lost;
			if (!underAttack && Breach(m,b)) gap = &b;
		}
	}
	if (standing) return gap && place({Structure::Wall,gap->point,0,0,1,side});

	// Use a stable choice per flank and vary it when an entire line falls.
	const auto& bot = m.commanders[side];
	const auto variant = GroundDistance(gun.point,m.map.Home(side))>75 ? unsigned(m.walls.Index(gun.point)) : 0u;
	const unsigned plan = ((bot.layout>>(right ? 8 : 0))&255)+variant+lost;

	// Pillboxes fire at ground level. Keep at least six metres clear
	// on both sides of the firing line and along the flank.
	if (gun.type==Structure::Pillbox)
	{
		for (unsigned i=0;i<4;++i)
		{
			const auto corner = plan+i;
			const float advance = corner&1 ? 10.f : 6.f;
			const float lateral = corner&2 ? 14.f : 10.f;
			const auto start = gun.point+outward*lateral+front*advance;
			const auto job = m.PlanWall(side,start,start+front*(2*cellSize)-outward*cellSize);
			if (job.sections==3 && place(job)) return true;
		}
		return false;
	}

	// Each number shifts one column in the direction of the approach.
	// Consecutive columns share an edge or corner on the placement grid.
	// Shorter runs use the central columns of the same plan.
	static constexpr std::array<int,5> profiles[]{
		{ 0, 0, 0, 0, 0}, // straight, with room for a gate
		{-1, 0, 0, 0,-1}, // turned ends
		{-1, 0, 1, 0,-1}, // point toward the enemy
		{ 1, 0,-1, 0, 1}, // recessed center
		{-1,-1, 0, 0, 1}, // stepped flank
		{ 1, 1, 0,-1,-1},
		{-1, 0, 1, 1, 1},
		{ 0, 1, 1, 0,-1},
	};
	const unsigned length = 3+unsigned(m.Skill(side)>=Difficulty::Easy)+unsigned(m.Skill(side)>=Difficulty::Hard);
	const auto build = [&](unsigned count, unsigned pattern, float depth) {
		const auto& columns = profiles[pattern%std::size(profiles)];
		const unsigned first = (5-count)/2;
		const int start = -int(count/2)*cellSize+((count%2 && (pattern&8)) ? -2 : 2);
		Construction job{Structure::Wall,{},(along+4-m.map.Facing(side,1))%4,0,count,side};
		job.wallPath.reserve(count);
		for (unsigned i=0;i<count;++i)
		{
			const auto step = first+i;
			const int shift = columns[pattern&16 ? 4-step : step];
			// Leave a work lane even in the recess of a close screen.
			const auto advance = std::max(10.f,depth+float(shift*cellSize));
			const auto at = gun.point+front*advance+outward*float(start+int(i)*cellSize);
			job.wallPath.push_back(m.map.yard.Surface(Snap(at,Structure::Wall)));
		}
		job.point = job.wallPath.front();
		return place(job);
	};
	// Cap the number of expensive route previews in a crowded base.
	const float depth = plan&32 ? 10.f : 14.f;
	if (build(length,plan,depth) || build(length,plan+3,24-depth) || build(length,0,10)) return true;
	return length>3 && build(3,2,10);
}

// A sandbag screen stops incoming rounds but leaves the tower's sides
// exposed. Wire slows a rush around that corner without masking the gun.
static bool WireFlank(Mission& m, const Building& tower, int spare, std::optional<UnitMask> crew)
{
	const auto side = unsigned(tower.side);
	if (spare<Cost(Structure::WirePost)+Spec(Rank::Grunt).price) return false;
	const auto facing = Approach(m,tower);
	const auto front = Front(facing), right = Front(facing+1);
	const bool outer = dot(tower.point-m.map.Home(side),right)>0;
	bool screen = false;
	unsigned covered = 0;
	for (const auto& b : m.buildings)
	{
		if (!b.Ready() || b.side!=tower.side) continue;
		const auto d = b.point-tower.point;
		if (b.type==Structure::Wall && dot(d,front)>=6 && GroundDistance(b.point,tower.point)<=20) screen = true;
		if (b.type==Structure::WirePost && GroundDistance(b.point,tower.point)<=WireLink::range)
			covered |= dot(d,right)>0 ? 1u : 2u;
	}
	if (!screen || covered==3 || (covered && spare<Cost(Structure::Tower))) return false;
	for (const auto& [id,job] : m.projects)
		if (job.side==side && job.type==Structure::WirePost &&
			GroundDistance(job.point,tower.point)<=WireLink::range) return false;

	// Extend outwards first. The extra post itself is solid for both
	// armies, so approve it only if the normal truck routes survive.
	for (bool flank : {outer,!outer})
	{
		if (covered & (flank ? 1u : 2u)) continue;
		const auto across = right*(flank ? 1.f : -1.f);
		for (const auto offset : {across*14+front*2,across*14-front*2,across*10+front*6})
		{
			const auto at = m.map.yard.Surface(tower.point+offset);
			const Construction job{Structure::WirePost,at,0,0,1,side};
			if (m.CanLink(tower.point,at) && SuitableSite(m,job) && PreservesAccess(m,job) && m.Build(job,false,crew)) return true;
		}
	}
	return false;
}

bool Fortify(Mission& m, const Building& gun, int spare, bool underAttack,
	std::optional<UnitMask> crew)
{
	if (Screen(m,gun,spare,underAttack,crew,false)) return true;
	if (gun.type==Structure::Tower) return WireFlank(m,gun,spare,crew);
	// A prosperous base can bracket its low gun or use the other corner
	// if the outer one is blocked. Leave the center clear in either case.
	return gun.type==Structure::Pillbox && !underAttack && spare>=120 &&
		Screen(m,gun,spare,false,crew,true);
}
