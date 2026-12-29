#include "../mission.hpp"
#include "../simulation.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>

using simplegl::Vec3;

NavigationGrid& Mission::PreviewTracks()
{
	routePreview.blocked = tracks.blocked;
	routePreview.passes = tracks.passes;
	routePreview.fields.clear();
	return routePreview;
}

Vec3 Mission::Ground(Vec3 point, bool tank, unsigned pass) const
{
	const auto& grid = tank ? tracks : map.navigation;
	point.y = 0;
	return grid.NearestOpen(point,pass);
}

static Vec3 BuildingAim(Vec3 eye, const Building& target)
{
	auto delta = target.point+Vec3{0,target.Height()*.6f,0}-eye;
	if (target.door && target.door->Open())
	{
		// Aim at the nearer drive housing instead of firing down the empty lane.
		const auto axis = WallGrid::Direction(target.facing);
		const float housing = (Door::span+Door::opening)*.5f*Door::Stretch(target.facing);
		delta = delta+axis*std::copysign(housing,dot(eye-target.point,axis));
	}
	return delta;
}

// A foundation has a physical body as soon as construction starts.
// Direct fire requires that exact body to be the first hit.
bool Building::VisibleFrom(const Map& map, Vec3 eye, std::span<const std::size_t> excluded, Vec3& aim) const
{
	const auto delta = BuildingAim(eye,*this);
	std::optional<std::size_t> hit;
	if (!map.physics.cast_ray(eye,delta,&hit,excluded) || hit!=body) return false;
	aim = delta;
	return true;
}

// Lead a moving target at launch. The missile itself flies straight, so
// a change of direction or diving behind cover can still dodge it.
static Vec3 Intercept(const SquadMember& target, Vec3 aim)
{
	const auto last = target.tank ? target.tank->patrol.previous : target.Actor().character.feet(0);
	const auto velocity = (target.Position()-last)*60.f;
	const float speed2 = dot(velocity,velocity);
	if (speed2<.01f || speed2>50*50) return aim; // Stationary or teleported.
	// Solve |aim + v*t| = missile speed * t for positive t.
	const float a = planeMissile.speed*planeMissile.speed-speed2;
	const float b = dot(aim,velocity);
	const float seconds = (b+std::sqrt(b*b+a*dot(aim,aim)))/a;
	return aim+velocity*seconds;
}

Vec3 SquadMember::Chest() const
{
	const float height = tank ? 1.2f : ArmyMen::StanceFor(Actor().motion).capsule.height*.55f;
	return Position()+Vec3{0,height,0};
}

// The roster advances one team at a time. Its enemies stay in place until
// the next team's turn. Share positions between gun and melee decisions
// in roster order so equal-range targets keep the same tie.
std::span<const Mission::Targets::Candidate> Mission::Targets::For(const Mission& mission, int team)
{
	if (team!=side)
	{
		side = team;
		count = 0;
		for (int i=0;i<int(mission.roster.size());++i)
		{
			const auto& enemy = mission.roster[unsigned(i)];
			if (i/teamSize==side || !mission.Spotted(unsigned(side),enemy)) continue;
			entries[count++] = {i,enemy.Chest()};
		}
	}
	return std::span(entries).first(count);
}

// Engage a barrier only when the intended march cuts through it.
// A parallel fence or an isolated post should not hold up the column.
// Use the near part of the order so a distant barrier costs no raycast.
static bool CutsRoute(const Mission& m, const Building& b, Vec3 feet, Vec3 goal)
{
	const auto d = b.point-feet;
	constexpr float nearby = 24;
	if (std::abs(d.x)>nearby || std::abs(d.z)>nearby) return false;
	auto step = goal-feet;
	step.y = 0;
	const float length2 = dot(step,step);
	if (length2<1 || dot(step,d)<=0) return false;
	if (b.type==Structure::WirePost)
	{
		for (const auto& wire : m.wires)
			if ((wire.from==b.point || wire.to==b.point) && wire.Crosses(feet,step,true)) return true;
	}
	const float along = std::min(1.f,dot(step,d)/length2);
	const auto gap = d-step*along;
	const auto radius = b.Radius();
	return gap.x*gap.x+gap.z*gap.z<radius*radius;
}

// Only divert a stalled walker. Jolt knows which part actually stopped
// the capsule, including high wings and low tracks that a waist ray misses.
static void PassObstacle(Mission& mission, Marksman& unit, Vec3 feet, unsigned pass)
{
	auto& map = mission.map;
	auto& brain = unit.brain;
	const float speed = sim::hypot(brain.velocity.x,brain.velocity.z);
	if (speed<.1f) return;
	const auto travel = brain.velocity*(1.f/speed);
	const Vec3 side{travel.z,0,-travel.x};
	const auto steer = [&](Vec3 point) {
		brain.waypoint = point;
		const auto delta = point-feet;
		brain.velocity = delta*(speed/std::max(.1f,sim::hypot(delta.x,delta.z)));
		brain.jump = false;
	};
	// If the tail stops the retreat, take the sideways leg early.
	// Planning a fresh retreat here would send us back into the wing.
	if (brain.sidestep)
	{
		const auto edge = *brain.sidestep;
		brain.sidestep.reset();
		if (map.navigation.ClearSegment(feet,edge,pass))
		{
			steer(edge);
			return;
		}
	}
	const auto skirt = [&](Vec3 center,float width,float back = 0) {
		const float lateral = dot(center-feet,side);
		const float near = lateral<0 ? width : -width;
		// Back out from between a wing and the tail before moving sideways.
		const auto start = back>1 ? feet-travel*back : feet;
		if (back>1 && (!map.yard.Contains(start) || !map.navigation.ClearSegment(feet,start,pass))) return;
		for (const float edge : {near,-near})
		{
			const auto corner = feet+side*(lateral+edge)-travel*back;
			if (!map.yard.Contains(corner) || !map.navigation.ClearSegment(start,corner,pass)) continue;
			if (back>1) brain.sidestep = corner;
			steer(back>1 ? start : corner);
			return;
		}
	};
	if (const auto hit = unit.character.blocking_box(travel))
	{
		for (const auto& body : map.tanks)
		{
			if (body.hull!=*hit && body.turret!=*hit) continue;
			const auto& tank = *body.actor;
			if (!tank.armor) return;
			const float heading = tank.patrol.heading;
			const Vec3 front{sim::sin(heading),0,sim::cos(heading)}, right{front.z,0,-front.x};
			const auto& model = tank.parts;
			const auto center = tank.patrol.position+front*model.hull_center.z+right*model.hull_center.x;
			const float width = std::abs(dot(front,side))*model.half_extent.z+
				std::abs(dot(right,side))*model.half_extent.x+1.6f;
			const float depth = std::abs(dot(front,travel))*model.half_extent.z+
				std::abs(dot(right,travel))*model.half_extent.x;
			skirt(center,width,std::max(0.f,depth+.5f-dot(center-feet,travel)));
			return;
		}
		return;
	}
	// Other walkers are characters, separate from the vehicle colliders.
	const auto first = unsigned(unit.team)*Mission::teamSize;
	for (const auto& ally : std::span(mission.roster).subspan(first,Mission::teamSize))
	{
		if (ally.tank || ally.soldier==&unit || !ally.Alive()) continue;
		const auto offset = ally.Position()-feet;
		if (dot(offset,offset)>1.4f || dot(offset,travel)<.25f) continue;
		skirt(feet+offset,2.5f);
		return;
	}
}

static void DriveGround(Tank& tank, NavigationGrid& roads, Vec3 goal)
{
	auto& path = tank.patrol;
	const auto from = path.position;
	const auto pass = tank.RoutePass();
	auto& bends = tank.bends;
	const bool changed = path.routeGoal!=goal || tank.roadVersion!=roads.version;
	// A player can park inside the turning margin. PlanRoad already
	// starts from the closest lane. Aim down its first leg instead of
	// trying to turn sideways on the spot to reach the sample centre.
	const bool blocked = !changed && !bends.empty() && !roads.Blocked(unsigned(roads.Index(from)),pass) &&
		!roads.ClearSegment(from,bends.back(),pass);
	if (changed || blocked)
	{
		path.routeGoal = goal;
		tank.roadVersion = roads.version;
		if (roads.Blocked(unsigned(roads.Index(goal)),pass)) goal = roads.NearestOpen(goal,pass);
		const NavigationGrid::Stop stop{goal};
		roads.PlanRoad(from,{&stop,1},pass,&bends);
	}
	// Straighten a turn as soon as the next leg is visible. An unreachable
	// order waits for a road change instead of searching again every tick.
	while (bends.size()>1 && roads.ClearSegment(from,bends[bends.size()-2],pass)) bends.pop_back();
	path.target = bends.empty() ? from : bends.back();
}

void Mission::Act(int index)
{
	Targets targets;
	Act(index,targets);
}

void Mission::Act(int index, Targets& targets)
{
	auto& member = roster[unsigned(index)];
	auto& unit = *member.soldier;
	unit.brain.aiming = false;
	auto* tank = member.tank;
	const auto feet = member.Position();
	const auto pass = member.RoutePass();
	if (!tank && CloseCombat(index,targets)) return;
	// Keep patrol, escort and attack orders intact through the supply trip.
	// A construction clearance or a short traffic detour still takes priority.
	if (!member.clinicGoal) SeekAmmo(member);
	auto service = member.ServiceGoal();
	if (service || tank) member.breach = {};
	else if (Breach(index)) return;
	if (!service && !tank && !member.order.hold) service = member.boardGoal;
	Order detour{service.value_or(feet)};
	const auto side = unsigned(index/teamSize);
	auto& contact = commanders[side].contact;
	const auto* assigned = contact.Assigned(index%teamSize);
	if (!tank && unit.rank==Rank::Sarge && !Captain(index) && !assigned &&
		!service && unit.equipped_weapon!=Weapon::Sidearm) unit.Equip(Weapon::Sidearm);
	const auto* guard = !service && !member.order.Yielding() && !member.order.clearing ? assigned : nullptr;
	if (guard) detour.goal = guard->goal;
	const auto kit = guard || service || member.order.Yielding() ? std::nullopt : Detour(index);
	if (kit) detour.goal = *kit;
	auto& order = (guard || service || kit) && !member.order.Yielding() ? detour : member.order;
	// Another crew may have closed the path while leaving the actual work
	// spot open. Reconsider the other faces before circling the new wall.
	if (tank && tank->Builder() && &order==&member.order && !order.Yielding() &&
		(member.work || order.repair>=0) && tank->roadVersion!=tracks.version &&
		GroundDistance(feet,order.goal)>1.1f && !tracks.ClearSegment(feet,order.goal,tank->RoutePass()))
	{
		if (member.work)
		{
			if (!ApproachSite(member,projects.at(member.work),member.work)) AdvanceQueue(member);
		}
		else if (!SendToRepair(member,order.repair)) member.StopRepair();
	}
	// Use physical arrival, never the zero steering distance used while
	// firing. A fighter circles at 14 m and cannot reach its orbit center.
	if (!order.waypoints.empty() && !order.Yielding())
	{
		const float radius = !tank ? 1.6f : tank->kind==VehicleKind::Plane ? 17.f : 3.f;
		const auto& grid = tank ? tracks : map.navigation;
		const bool flying = tank && tank->Airborne();
		if (!flying && grid.Blocked(unsigned(grid.Index(order.goal)),pass))
			order.goal = Ground(order.goal,tank!=nullptr,pass);
		if (GroundDistance(feet,order.goal)<=radius)
		{
			const auto next = order.waypoints.front();
			order.waypoints.erase(order.waypoints.begin());
			order.goal = flying ? next.goal : Ground(next.goal,tank!=nullptr,pass);
			order.approach = next.approach;
			order.attackMove = next.attackMove;
			member.breach = {};
		}
	}
	auto eye = feet + Vec3{0,tank ? 3.4f : ArmyMen::StanceFor(unit.motion).eye_height,0};
	if (tank && tank->kind==VehicleKind::Plane) eye.y = feet.y+tank->parts.turret_center.y;
	if (tank && tank->kind==VehicleKind::Huey)
	{
		const float forward = -tank->parts.turret_pivot.z;
		eye = feet+Vec3{sim::sin(tank->patrol.heading)*forward,tank->parts.turret_pivot.y,
			sim::cos(tank->patrol.heading)*forward};
	}
	if (tank && (tank->kind==VehicleKind::Jeep || tank->kind==VehicleKind::Halftrack))
	{
		// The gun turns over the cargo bed, well behind the vehicle center.
		const float heading = tank->patrol.heading;
		eye = feet + Vec3{0,tank->parts.cannon_pivot.y,0}
			- Vec3{sim::sin(heading),0,sim::cos(heading)}*tank->parts.turret_pivot.z;
	}
	if (order.yieldUntil && ticks >= order.yieldUntil)
	{
		order.yieldUntil = 0;
		// Wait for the last squad member before pulling back into the lane.
		// A collector has a new pickup or ramp to reach after yielding.
		// Waiting for an entire queue to leave the ramp would deadlock it.
		const int first = index/teamSize*teamSize;
		const bool busy = member.work || order.repair>=0 || (tank && tank->Collector() && tank->haul.automatic) ||
			(tank && (order.Marching() || GroundDistance(feet,order.goal)>14.f));
		bool occupied = !busy && tank && driving.Occupied(map,*tank,order.goal,tank->patrol.heading);
		for (int i = first; !busy && i < first+teamSize; ++i)
		{
			const auto& other = roster[unsigned(i)];
			if (i==index || (tank && other.tank) || !other.Alive() || other.Passenger()) continue;
			const float radius = (tank ? tank->spec.clearance : .5f)+(other.tank ? other.tank->spec.clearance : .5f);
			if (GroundDistance(Position(i),order.goal)<radius) { occupied = true; break; }
		}
		if (occupied)
		{
			if (!order.clearing) order.yieldPoint = feet;
			order.yieldUntil = ticks+30;
		}
		// A human captain skips AI updates while idle. Keep steering
		// through the return trip so the last walking input can stop.
		else if (Captain(index)) order.commanded = true;
	}
	if (order.escort>=0)
	{
		const auto& leader = roster[unsigned(order.escort)];
		if (!leader.Alive()) order = {feet};
		else
		{
			const auto destination = leader.Position()+order.anchor;
			if (GroundDistance(destination,order.goal)>3.f) order.goal = Ground(destination,tank!=nullptr,pass);
		}
	}
	const auto& goal = order.Yielding() ? order.yieldPoint : order.goal;
	// Explicit attacks stop at firing range. Other troops fire on visible
	// structures opportunistically while carrying out their original order.
	const auto excluded = tank ? std::span<const std::size_t>(tank->colliders) : std::span<const std::size_t>{};
	const bool flame = !tank && unit.equipped_weapon==Weapon::Flame;
	const bool advance = order.attackMove && !order.Yielding() && !guard && !service;
	const float reach = member.OutOfAmmo() ? 0.f : tank ? (tank->Armed() ? Shot::vehicleReach : 0.f) :
		flame ? Spec(Rank::Scorch).reach : Spec(unit.rank).reach;
	// A grenade can be within the unit's nominal sight range but beyond
	// its uphill throw. Do not stop the squad until the actual arc fits.
	const bool ballistic = !tank && Spec(unit.equipped_weapon).gravity>0;
	const auto canReach = [&](Vec3 delta) {
		return !ballistic || unit.Launch(eye,delta,true,0,0,true).has_value();
	};
	Vec3 aim{};
	float best = reach;
	const SquadMember* movingTarget = nullptr;
	const auto sight = [&](const Building& b, bool bombard=false) {
		if (!b.health || b.side==index/teamSize) return false;
		if (std::abs(eye.x-b.point.x)>best || std::abs(eye.z-b.point.z)>best) return false;
		const float range = GroundDistance(eye,b.point);
		if (range>best || range<.2f || !vision[side].Visible(b.point)) return false;
		Vec3 delta{};
		if (bombard) delta = BuildingAim(eye,b);
		else if (!b.VisibleFrom(map,eye,excluded,delta)) return false;
		if (!canReach(delta)) return false;
		aim = delta;
		best = range;
		return true;
	};
	const auto visible = [&](int i, Vec3 chest) {
		const auto delta = chest-eye;
		if (std::abs(delta.x)>best || std::abs(delta.z)>best) return false;
		// An aircraft overhead can be close on the map but beyond the jet.
		if (flame && dot(delta,delta)>reach*reach) return false;
		const float range = GroundDistance(eye,chest);
		if (range < .2f || range > best) return false;
		const auto& enemy = roster[unsigned(i)];
		std::optional<std::size_t> body;
		// Don't stop on the first sliver of a ridge visible at eye level.
		// Aimed rifles launch below the eye and can keep striking that lip.
		const auto sightline = (guard || advance) && !tank ? eye-Vec3{0,.14f,0} : eye;
		if (map.physics.cast_ray(sightline,chest-sightline,&body,excluded))
		{
			if (!enemy.tank) return false;
			const auto& [hull,turret] = enemy.tank->colliders;
			if (body!=hull && body!=turret) return false;
		}
		if (!canReach(delta)) return false;
		best = range;
		aim = delta;
		movingTarget = &enemy;
		return true;
	};
	// A warning narrows the search to the launch area. The observer must
	// reacquire a visible target there. Leaving that patch breaks contact.
	bool spotted = false;
	if (guard && (contact.enemy==Commander::Contact::unknown || GroundDistance(eye,contact.origin)<guard->sight+16))
	{
		best = guard->sight;
		if (contact.Gun())
		{
			for (const auto& b : buildings)
				if (contact.Near(b.side,b.point) && Defense(b.type) && sight(b))
					spotted = true;
		}
		else
		{
			for (const auto& [i,chest] : targets.For(*this,index/teamSize))
			{
				if (!contact.Near(i/teamSize,chest)) continue;
				if (visible(i,chest)) { spotted = true; continue; }
				// A shoulder or turret can be exposed above a ridge. Only
				// check a second sight line after repeated direct hits.
				if (!contact.direct || contact.hits<2) continue;
				const auto& rival = roster[unsigned(i)];
				const auto height = rival.tank ? rival.tank->parts.turret_center.y :
					ArmyMen::StanceFor(rival.Actor().motion).capsule.height*.8f;
				if (visible(i,rival.Position()+Vec3{0,height,0})) spotted = true;
			}
		}
		if (spotted)
		{
			contact.seen = ticks;
			if (contact.enemy==Commander::Contact::unknown && movingTarget)
			{
				contact.origin = eye+aim;
				contact.enemy = int(movingTarget->soldier->team);
				using Source = Commander::Contact::Source;
				contact.source = !movingTarget->tank ? Source::Infantry :
					movingTarget->tank->Airborne() ? Source::Aircraft : Source::Vehicle;
			}
		}
		else best = reach;
	}
	// A designated mortar target can be behind cover. FireRifle solves
	// the high arc and the shell still collides along its entire path.
	const bool firing = !order.clearing && order.structure>=0 &&
		sight(buildings[unsigned(order.structure)],!tank && unit.equipped_weapon==Weapon::Mortar);
	const bool focused = !firing && order.focus>=0 && visible(order.focus,roster[unsigned(order.focus)].Chest());
	const bool chase = order.focus>=0 && order.commanded && !order.patrol && !order.Yielding();
	// Reuse a shared approach cell until the target moves a few meters.
	// When the shot opens up, hold our firing position instead of charging.
	if (chase && !focused)
	{
		const auto enemy = Position(order.focus);
		const auto slot = enemy+order.anchor;
		if (GroundDistance(slot,order.goal)>3.f)
		{
			order.goal = Ground(slot,tank!=nullptr,pass);
			order.approach = (tank ? tracks : map.navigation).Index(Ground(enemy,tank!=nullptr,pass));
		}
	}
	// A wide rank can leave short-range weapons guarding an empty spot
	// outside range. Close in only while the explicit target is visible.
	if (order.approach>=0 && order.commanded && !order.Yielding() && reach>0 &&
		(chase || order.structure>=0) && !firing && !focused && GroundDistance(feet,goal)<3)
	{
		const auto enemy = chase ? Position(order.focus) : buildings[unsigned(order.structure)].point;
		if (GroundDistance(enemy,goal)>3)
		{
			order.anchor = {};
			order.goal = Ground(enemy,tank!=nullptr,pass);
			order.approach = -1;
		}
	}
	const bool canEngage = !service && reach!=0 && (advance || !Captain(index) || order.focus>=0 || firing);
	if (canEngage && !firing && !focused && !spotted && (advance || !Captain(index)))
	{
		// A raiding mortar carries five bombs. Save those for designated
		// buildings. The last three rockets can also stop hostile armor.
		const bool raiding = commanders[side].raid.units.Contains(unsigned(index%teamSize));
		const bool mortarCrew = raiding && !tank && unit.rank==Rank::Mortar;
		const bool antiArmor = raiding && !tank && unit.rank==Rank::Bazooka && unit.magazines<=2;
		// A Half-track screens the column against aircraft before ground
		// troops. Check contacts here once so the same shot drives movement.
		if (tank && tank->kind==VehicleKind::Halftrack)
			for (const auto& [i,chest] : targets.For(*this,index/teamSize))
				if (const auto* aircraft=roster[unsigned(i)].tank; aircraft && aircraft->Airborne()) visible(i,chest);
		if (!mortarCrew && aim==Vec3{})
			for (const auto& [i,chest] : targets.For(*this,index/teamSize))
			{
				if (i==order.focus) continue;
				const auto* enemy = roster[unsigned(i)].tank;
				if (!antiArmor || (enemy && enemy->Combat())) visible(i,chest);
			}
		if (aim==Vec3{})
			for (const auto& building : buildings)
			{
				if ((advance || raiding) && (building.type==Structure::Wall || building.door || building.type==Structure::WirePost))
				{
					if ((tank && tank->Airborne()) || !building.health || unsigned(building.side)==side ||
						!CutsRoute(*this,building,feet,goal)) continue;
				}
				// A siege crew can spend a reserved shell cutting its way
				// through the fence, even if no riflemen remain.
				else if (mortarCrew || antiArmor) continue;
				sight(building);
			}
	}
	const bool engaged = advance && aim!=Vec3{};
	// Keep the lead guard in cover while the others close on a flank.
	const bool covering = spotted && (guard==contact.guards.data() || best<=reach);
	const auto distance = firing || (focused && chase) || covering || engaged ? 0.f : GroundDistance(feet,goal);
	if (order.patrol && !order.Yielding() && distance < 2)
	{
		std::swap(order.anchor,order.goal);
		std::swap(order.approach,order.returnApproach);
	}
	const int approach = order.Yielding() ? -1 : order.approach;
	if (Captain(index) && !order.Yielding() && !engaged && !order.patrol && order.escort<0 &&
		order.focus<0 && order.structure<0 && distance<.9f && !(tank && tank->Airborne()))
		order.commanded = false;
	if (tank)
	{
		auto& path = tank->patrol;
		if (tank->kind==VehicleKind::Plane) path.target = goal;
		else if (distance < (order.yieldUntil ? .2f : 1.f)) path.target = feet;
		else if (tank->Airborne()) path.target = goal;
		else
		{
			const auto previousTarget = path.target;
			DriveGround(*tank,tracks,goal);
			if (!order.Yielding() && !ClearLane(index,path.target-feet)) path.target = feet;
			else driving.Steer(*this,*tank,previousTarget);
		}
	}
	else
	{
		if (!ArmyMen::StanceFor(unit.motion).upright) (void)unit.TrySetMotion(Motion::Standing);
		if (unit.rank==Rank::Sarge && unit.equipped_weapon==Weapon::None)
			unit.Equip(Spec(unit.rank).weapon);
		const bool sprint = member.clinicGoal || distance>=12;
		const auto motion = distance<.9f ? Motion::Standing : sprint ? Motion::Running : Motion::Walking;
		unit.motion = motion;
		if (motion == Motion::Standing) unit.brain.velocity = {};
		else
		{
			const float speed = ArmyMen::StanceFor(motion).move_speed;
			unit.brain.Navigate(map.navigation,feet,goal,motion==Motion::Running ? speed*unit.pace : speed,approach,pass);
			if (unit.brain.jump && distance>3 && !order.Yielding())
				PassObstacle(*this,unit,feet,pass);
			const auto v = unit.brain.velocity;
			if (!order.Yielding()) ClearLane(index,v);
			if (simplegl::dot(v,v)>.0001f)
			{
				unit.brain.facing = sim::atan2(v.x,v.z);
				unit.brain.turning = true;
			}
		}
	}

	if (!canEngage || aim==Vec3{}) return;
	if (movingTarget && tank && tank->kind==VehicleKind::Plane)
	{
		aim = Intercept(*movingTarget,aim);
		best = sim::hypot(aim.x,aim.z);
	}
	const float heading = sim::atan2(aim.x,aim.z);
	if (tank)
	{
		const auto elevation = sim::atan2(aim.y+(tank->kind == VehicleKind::Tank ? .6f : 0.f),best);
		if (auto shot = tank->AimCannon(heading,elevation,true,false)) map.QueueAutonomousShot(*shot,best);
	}
	else
	{
		unit.brain.facing = heading;
		unit.brain.turning = true;
		unit.brain.aiming = true;
		if (unit.brain.cooldown > 0) return;
		if (auto shot = unit.FireRifle(eye,aim,true,map.rifle_random,true))
		{
			map.QueueAutonomousShot(*shot,best);
			// Sustain a short stream, then pause to reacquire a moving target.
			if (flame) unit.brain.cooldown = unit.rounds%10 ? Spec(Weapon::Flame).interval : .55f;
			else
			{
				const bool rapid = unit.equipped_weapon==Weapon::M60;
				unit.brain.cooldown = unit.rounds%(rapid ? 7 : 3) ? (rapid ? .14f : .32f) : 1.3f;
			}
		}
	}
}
