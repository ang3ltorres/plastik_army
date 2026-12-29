#include "commander_plan.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <span>
#include <vector>

using simplegl::Vec3;

// A lone hit sends a patrol. Repeated fire warrants switching Sarge's
// kit, with the same magazine, recoil and reload rules as possession.
static Weapon ResponseWeapon(const SquadMember& member, const Commander::Contact& clue)
{
	const auto& unit = member.Actor();
	if (!member.tank && unit.rank==Rank::Sarge && unit.reload<=0 && clue.hits>=2)
	{
		const auto weapon = clue.Armored() ? Weapon::Bazooka : Weapon::Sniper;
		if (unit.inventory[unsigned(weapon)].rounds!=0) return weapon;
	}
	return unit.equipped_weapon;
}

// With a bearing to check, a shooter can spend time looking farther than
// its usual all-round scan. Lobbed rounds still need a feasible arc.
static float CounterRange(const SquadMember& member, const Commander::Contact& clue)
{
	if (auto* tank = member.tank)
	{
		// A reported cannon can be answered at the same range as a
		// possessed tank. Keep small, moving targets much closer.
		if (tank->kind==VehicleKind::Tank) return clue.Armored() ? Shot::shellRange : 125;
		if (tank->kind==VehicleKind::Plane) return planeMissile.range;
		return Spec(Weapon::Auto).range;
	}
	const auto weapon = ResponseWeapon(member,clue);
	return Spec(weapon).FiresInArc() || weapon==Weapon::Flame ? Spec(member.Actor().rank).reach : Spec(weapon).range;
}

// Consult damage delivered by the simulation, never the local radio alarm.
// The first accurate hit warrants a look. A single stray from an AI volley
// is weak evidence and must not pull a garrison across the map.
void Mission::ReportFire(const Shot& shot, Vec3 point, unsigned units, unsigned sites)
{
	if (armies[unsigned(shot.team)].eliminated) return;
	const float distance = GroundDistance(shot.origin,point);
	const bool direct = shot.control==Shot::Control::Direct;
	if (distance<(direct ? Spec(Rank::Grunt).reach : Shot::towerReach)) return;
	// A bullet can cross the entire yard, but the victim has no reason
	// to know who missed a different target on another front. Allow two
	// cells for movement and a hit on the far side of a large model.
	if (!direct && distance>std::min(shot.targetDistance,Spec(Rank::Sniper).reach)+2*cellSize) return;

	const auto cell = [](float p) { return std::round(p/cellSize)*cellSize; };
	// From the impact alone we can infer the incoming line, not how far
	// the round travelled. Search the same bounded stretch for all shooters
	// along that line. Even repeated hits do not reveal a hidden unit.
	const float horizontal = sim::hypot(shot.direction.x,shot.direction.z);
	const auto back = shot.direction*(-1.f/std::max(horizontal,.001f));
	const float search = direct ? 120.f : 72.f;
	const auto estimate = point+back*search;
	using Source = Commander::Contact::Source;
	const auto platform = shot.source.count==0 ? Source::Infantry : shot.source.count==1 ? Source::Emplacement :
		shot.origin.y-map.yard.Surface(shot.origin).y>6 ? Source::Aircraft : Source::Vehicle;
	const bool heavy = shot.shell || Spec(shot.weapon).radius>0;
	for (unsigned side=0;side<armies.size();++side)
	{
		const auto bit = 1u<<side;
		if (!((sites|units)&bit) || side==unsigned(shot.team) || Human(side) || armies[side].eliminated) continue;
		const bool observed = shot.witnesses & bit;
		if (!observed && horizontal<.001f) continue; // A vertical hit has no bearing.
		const int enemy = observed ? int(shot.team) : Commander::Contact::unknown;
		const auto at = observed ? shot.origin : estimate;
		const auto source = observed ? Vec3{cell(at.x),std::round(at.y),cell(at.z)} : at;
		auto& bot = commanders[side];
		auto& clue = bot.contact;
		const auto home = map.Home(side);
		const bool local = GroundDistance(point,home)<75;
		const bool building = sites & bit;
		const bool recent = clue.enemy>=0 && ticks-clue.last<8*60;
		// A round already in flight when the scout finds its shooter is
		// still part of the same volley. Do not recall the patrol on impact.
		// New cover can move an impact up to 20 m upstream. Keep the same
		// bearing when a hidden shooter starts hitting the crew's sandbags.
		const bool onScreen = clue.screened && clue.directLine && building && direct &&
			GroundDistance(point,clue.impact)<=6*cellSize;
		const bool sameLane = recent && !observed && (clue.enemy!=Commander::Contact::unknown || onScreen) &&
			clue.InFiringLane(source) && clue.InFiringLane(point+back*40.f);
		const bool repeated = recent && (sameLane || (clue.enemy==enemy && GroundDistance(source,clue.origin)<=16) ||
			(observed && clue.enemy==Commander::Contact::unknown && clue.Near(enemy,source)));
		if (!repeated)
		{
			// Finish responding to a serious attack before investigating a
			// weaker one elsewhere. A salvo is one lead, not a new squad per hit.
			if (recent && clue.confirmed && (!direct || (clue.home && !local) ||
				(clue.home==local && clue.building && !building))) continue;
			constexpr int delay[]{150,108,72,48,30};
			clue = {};
			const int reaction = delay[unsigned(Skill(side))];
			clue.ready = clue.next = ticks+(direct && heavy && local ? reaction/2 : reaction);
		}
		if (!sameLane)
		{
			clue.enemy = enemy;
			clue.origin = source;
		}
		clue.impact = point;
		clue.last = ticks;
		clue.source = observed ? platform : shot.shell ? Source::Vehicle :
			shot.weapon==Weapon::Missile ? Source::Aircraft : Source::Infantry;
		clue.directLine = direct && building && !clue.Air() && !Spec(shot.weapon).FiresInArc();
		clue.until = ticks+(clue.Air() ? 8 : 25)*60;
		clue.home |= local;
		clue.building |= building;
		clue.heavy |= heavy;
		clue.direct |= direct;
		++clue.hits;
		clue.confirmed |= direct || clue.hits>=2;
		if (clue.confirmed && local)
		{
			const auto flank = unsigned(dot(source-home,Front(map.Facing(side,1)))>0);
			bot.UnderAttack(ticks,flank,clue.Air());
		}
	}
}

// A blocked sight line can reject many posts in a crowded base. Flood
// from this guard once, only as far as it may walk. Reuse the scratch
// buffer for the next guard without evicting any squad's route.
struct PatrolRoutes
{
	NavigationGrid& grid;
	unsigned pass;
	Vec3 at;
	float limit;
	std::vector<NavigationGrid::Distance>& field;

	float Distance(int cell) const
	{
		if (field.empty())
		{
			const int start = grid.Index(grid.NearestOpen(at,pass));
			grid.Flood(start,pass,field,unsigned(limit/grid.step));
		}
		return float(field[unsigned(cell)])*grid.step;
	}
};

// A hill can hide the shooter on a straight approach. A ledge can even
// be disconnected from the defenders' grid. Probe a small arc on our
// side for a clear firing lane before committing to the foot of the hill.
static std::optional<Vec3> Lookout(const Mission& m, const PatrolRoutes& routes,
	const SquadMember& unit, const Commander::Contact& report, float sight, Vec3 post, float patrol)
{
	const auto& grid = routes.grid;
	const auto pass = routes.pass;
	const auto source = report.origin;
	const auto at = routes.at;
	const auto distance = GroundDistance(at,source);
	const auto toward = (at-source)*(1.f/std::max(1.f,distance));
	const Vec3 across{-toward.z,0,toward.x};
	const bool volley = report.direct && report.hits>=2;
	const auto target = report.source==Commander::Contact::Source::Vehicle ? source :
		m.map.yard.Surface(source)+Vec3{0,volley ? 1.4f : 1.f,0};
	const Vec3 height{0,unit.tank ? 3.f : 1.5f,0};
	const auto exclude = unit.tank ? std::span<const std::size_t>(unit.tank->colliders) : std::span<const std::size_t>{};
	std::optional<Vec3> result;
	// The firing position can be farther away than the shooter when the
	// direct path ends at a cliff. The patrol budget still limits the trip.
	float best = volley ? routes.limit : std::min(distance,routes.limit);
	const auto consider = [&](Vec3 candidate) {
		const auto cell = grid.Index(candidate);
		const auto point = grid.Position(cell);
		auto cost = GroundDistance(at,point);
		if (cost>=best || cost<1 || grid.Blocked(unsigned(cell),pass) || GroundDistance(post,point)>patrol ||
			GroundDistance(point,source)>sight-2) return;
		// Filter inaccessible positions before querying the physics world.
		if (!grid.ClearSegment(at,point,pass))
		{
			if (!volley) return;
			cost = routes.Distance(cell);
			if (cost>=best) return;
		}
		const auto eye = point+height;
		if (eye==target || m.map.physics.cast_ray(eye,target-eye,nullptr,exclude)) return;
		best = cost;
		result = point;
	};
	// A second direct hit identifies a firing lane. Check a short step
	// around cover and points along the incoming line before closing on
	// the ridge. Only the impact and reported launch cell are known.
	if (volley)
	{
		for (float lateral : {6.f,-6.f,14.f,-14.f,26.f,-26.f})
			consider(at+across*lateral);
		for (float part : {.15f,.3f,.45f,.6f})
			consider(report.impact+(source-report.impact)*part);
	}
	for (float depth : {.9f,.65f,.4f})
		for (float flank : {0.f,.4f,-.4f,.65f,-.65f,.85f,-.85f})
		{
			const auto direction = toward*std::sqrt(1-flank*flank)+across*flank;
			consider(source+direction*(sight*depth));
		}
	if (volley && !result)
		for (float radius : {12.f,28.f,44.f,60.f})
			for (unsigned dir=0;dir<8;++dir)
				consider(post+WallGrid::Direction(dir)*radius);
	return result;
}

// Response is a short detour. The underlying patrol, escort or guard post
// remains in place and the ordinary commander continues to run the economy.
void Commander::Respond(Mission& m, unsigned side)
{
	auto& clue = contact;
	// Don't keep running at an empty firing position after winning the duel.
	const bool quiet = clue.seen && m.ticks-std::max(clue.seen,clue.last)>=4*60;
	if (clue.enemy<0 || quiet || m.ticks>=clue.until ||
		(clue.enemy!=Contact::unknown && m.armies[unsigned(clue.enemy)].eliminated))
	{
		clue = {};
		nextSquads = 0;
		return;
	}
	clue.next = std::min(clue.until,m.ticks+60);
	if (!clue.confirmed || m.ticks<clue.ready) return;

	const auto home = m.map.Home(side);
	const auto from = clue.origin-clue.impact;
	const auto across = Vec3{-from.z,0,from.x}*(1.f/std::max(1.f,GroundDistance(clue.origin,clue.impact)));
	const auto pass = Access(Team(side));
	auto team = std::span(m.roster).subspan(side*Mission::teamSize,Mission::teamSize);
	std::array<std::pair<float,int>,Mission::teamSize> candidates;
	int count = 0, local = 0;
	for (int i=0;i<Mission::teamSize;++i)
	{
		const auto& u = team[unsigned(i)];
		const auto bit = UnitMask::One(unsigned(i));
		if (!u.Alive() || u.pilot || u.Passenger() || u.soldier->facility>=0 || u.ServiceGoal() || u.boardGoal ||
			u.order.clearing || u.OutOfAmmo() || (raid.units & bit)) continue;
		if (u.tank ? !u.tank->Armed() : Spec(u.Actor().rank).weapon==Weapon::None) continue;
		if (clue.Air() && !u.tank && (Spec(u.Actor().equipped_weapon).FiresInArc() || u.Actor().equipped_weapon==Weapon::Flame)) continue;
		const auto at = u.Position();
		const float distance = GroundDistance(at,clue.origin);
		const bool assigned = clue.units.Contains(unsigned(i));
		const bool nearby = GroundDistance(at,home)<70;
		local += nearby;
		const bool relief = clue.direct && clue.building && clue.hits>=2 && u.tank && distance<180;
		if (!assigned && !relief && !(clue.home && nearby) && GroundDistance(at,clue.impact)>60 && distance>60) continue;
		// Compare time to firing range. Prefer a rifle over sending a
		// short-range specialist on a long chase, and retain moving guards.
		const float speed = u.tank ? u.tank->spec.speed : ArmyMen::StanceFor(Motion::Running).move_speed*u.Actor().pace;
		const float eta = std::max(0.f,distance-CounterRange(u,clue))/speed;
		const bool counter = u.tank ? u.tank->kind==VehicleKind::Tank : ResponseWeapon(u,clue)==Weapon::Bazooka;
		const float advantage = clue.Armored() && counter ? 5.f : 0.f;
		candidates[unsigned(count++)] = {eta-advantage-(assigned ? 8.f : 0.f),i};
	}

	std::sort(candidates.begin(),candidates.begin()+count);
	const int wanted = 1+int(clue.heavy || clue.hits>=2)+int(clue.hits>=3 && m.Skill(side)>=Difficulty::Hard);
	const auto previous = clue;
	clue.guards = {};
	clue.units = 0;
	int sent = 0;
	std::vector<NavigationGrid::Distance> scratch;
	for (int i=0;i<count && sent<wanted;++i)
	{
		const int slot = candidates[unsigned(i)].second;
		const auto& u = team[unsigned(slot)];
		const auto bit = UnitMask::One(unsigned(slot));
		const auto at = u.Position();
		const bool near = GroundDistance(at,home)<70;
		if (near && local<=1 && !(previous.units&bit) && (sent || count>1 || !clue.home)) continue;
		auto& grid = u.tank ? m.tracks : m.map.navigation;
		const auto approach = grid.NearestOpen(clue.origin,pass);
		const auto flank = across*(sent==1 ? 10.f : sent==2 ? -10.f : 0.f);
		auto goal = grid.NearestOpen(approach+flank,pass);
		const float sight = CounterRange(u,clue);
		const bool searching = clue.enemy==Contact::unknown || !m.vision[side].Visible(clue.origin);
		const bool flying = u.tank && u.tank->Airborne();
		const auto* last = previous.Assigned(slot);
		// Anchor to the original post, not the position at the last poll.
		// A real sniper can draw a patrol out, never across the entire map.
		const auto post = last ? last->post : at;
		const float patrol = cellSize*(clue.direct ? (u.tank ? 24.f : 18.f) : 8.f);
		if (!searching && GroundDistance(post,clue.origin)>patrol+sight) continue;
		scratch.clear();
		const PatrolRoutes routes{grid,pass,at,1.5f*patrol,scratch};
		bool searched = false, vantage = false;
		// The flanker heads toward cover. If it takes the lead, let it
		// choose a firing position even when its weapon hasn't changed.
		const bool promoted = !sent && last && last!=previous.guards.data();
		if (searching && !sent && !flying && clue.directLine && count>1 && sight>=100)
		{
			// One guard scouts forward. Keep the long-range weapon back
			// on the incoming line, ready to exploit the spotter's sight.
			goal = grid.NearestOpen(clue.impact+from*.3f,pass);
		}
		else if (last && !promoted && (sent || clue.seen || searching || last->vantage) &&
			last->sight==sight && !grid.Blocked(unsigned(grid.Index(last->goal)),pass) &&
			GroundDistance(at,last->goal)>1 && GroundDistance(last->goal,clue.origin)<=sight)
		{
			goal = last->goal;
			vantage = last->vantage;
		}
		else if (!searching && !sent && !clue.Air() && !clue.Gun() && !flying)
		{
			searched = true;
			if (auto lane = Lookout(m,routes,u,clue,sight,post,patrol))
			{
				goal = *lane;
				vantage = true;
			}
		}
		const float travel = GroundDistance(post,goal);
		if (travel>patrol)
			goal = grid.NearestOpen(post+(goal-post)*((patrol-grid.step)/travel),pass);
		if (!flying && !grid.ClearSegment(at,goal,pass) && routes.Distance(grid.Index(goal))>routes.limit)
		{
			if (searching || searched) continue;
			const auto lane = Lookout(m,routes,u,clue,sight,post,patrol);
			if (!lane) continue;
			goal = *lane;
			vantage = true;
		}
		if (GroundDistance(goal,post)>patrol) continue;
		if (!u.tank && u.Actor().rank==Rank::Sarge) u.Actor().Equip(ResponseWeapon(u,clue));
		clue.guards[unsigned(sent++)] = {slot,goal,post,sight,vantage};
		clue.units |= bit;
		local -= near;
	}
}
