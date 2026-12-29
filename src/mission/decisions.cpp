#include "../mission.hpp"
#include "../simulation.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <span>

using simplegl::Vec3;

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

static Vec3 SightOrigin(const SquadMember& member, Vec3 feet)
{
	const auto* tank = member.tank;
	if (!tank) return feet+Vec3{0,ArmyMen::StanceFor(member.soldier->motion).eye_height,0};
	if (tank->kind==VehicleKind::Plane) return feet+Vec3{0,tank->parts.turret_center.y,0};
	if (tank->kind==VehicleKind::Huey)
	{
		const float forward = -tank->parts.turret_pivot.z;
		return feet+Vec3{sim::sin(tank->patrol.heading)*forward,tank->parts.turret_pivot.y,
			sim::cos(tank->patrol.heading)*forward};
	}
	if (tank->kind==VehicleKind::Jeep || tank->kind==VehicleKind::Halftrack)
	{
		// The gun turns over the cargo bed, well behind the vehicle center.
		const float heading = tank->patrol.heading;
		return feet+Vec3{0,tank->parts.cannon_pivot.y,0}
			- Vec3{sim::sin(heading),0,sim::cos(heading)}*tank->parts.turret_pivot.z;
	}
	return feet+Vec3{0,3.4f,0};
}

// One search per decision. Guards, explicit orders and opportunistic
// attacks share the closest valid hit. Steering and firing use that hit.
struct TargetSearch
{
	Mission& mission;
	Mission::Targets& targets;
	int index;
	Vec3 eye;
	bool lowerSight;

	int team = index/Mission::teamSize;
	unsigned side = unsigned(team);
	SquadMember& member = mission.roster[unsigned(index)];
	Marksman& unit = *member.soldier;
	Tank* tank = member.tank;
	std::span<const std::size_t> excluded = tank ? std::span<const std::size_t>(tank->colliders) : std::span<const std::size_t>{};
	bool flame = !tank && unit.equipped_weapon==Weapon::Flame;
	bool ballistic = !tank && Spec(unit.equipped_weapon).gravity>0;
	float reach = member.OutOfAmmo() ? 0.f : tank ? (tank->Armed() ? Shot::vehicleReach : 0.f) :
		flame ? Spec(Rank::Scorch).reach : Spec(unit.rank).reach;
	float best = reach;
	Vec3 aim{};
	const SquadMember* movingTarget{};

	// A grenade can be within nominal sight range but beyond its uphill throw.
	bool CanReach(Vec3 delta) const
	{
		return !ballistic || unit.Launch(eye,delta,true,0,0,true).has_value();
	}

	bool Consider(const Building& b, bool bombard = false)
	{
		if (!b.health || b.side==team) return false;
		if (std::abs(eye.x-b.point.x)>best || std::abs(eye.z-b.point.z)>best) return false;
		const float range = GroundDistance(eye,b.point);
		if (range>best || range<.2f || !mission.vision[side].Visible(b.point)) return false;
		Vec3 delta{};
		if (bombard) delta = BuildingAim(eye,b);
		else if (!b.VisibleFrom(mission.map,eye,excluded,delta)) return false;
		if (!CanReach(delta)) return false;
		aim = delta;
		best = range;
		return true;
	}

	bool Consider(int i, Vec3 chest)
	{
		const auto delta = chest-eye;
		if (std::abs(delta.x)>best || std::abs(delta.z)>best) return false;
		// An aircraft overhead can be close on the map but beyond the jet.
		if (flame && dot(delta,delta)>reach*reach) return false;
		const float range = GroundDistance(eye,chest);
		if (range < .2f || range > best) return false;
		const auto& enemy = mission.roster[unsigned(i)];
		std::optional<std::size_t> body;
		// Don't stop on the first sliver of a ridge visible at eye level.
		// Aimed rifles launch below the eye and can keep striking that lip.
		const auto sightline = lowerSight && !tank ? eye-Vec3{0,.14f,0} : eye;
		if (mission.map.physics.cast_ray(sightline,chest-sightline,&body,excluded))
		{
			if (!enemy.tank) return false;
			const auto& [hull,turret] = enemy.tank->colliders;
			if (body!=hull && body!=turret) return false;
		}
		if (!CanReach(delta)) return false;
		best = range;
		aim = delta;
		movingTarget = &enemy;
		return true;
	}

	// A warning narrows the search to the launch area. The observer must
	// reacquire a visible target there. Leaving that patch breaks contact.
	bool Investigate(const Commander::Contact::Guard& guard, Commander::Contact& contact)
	{
		if (contact.enemy!=Commander::Contact::unknown && GroundDistance(eye,contact.origin)>=guard.sight+16)
			return false;
		bool spotted = false;
		best = guard.sight;
		if (contact.Gun())
		{
			for (const auto& b : mission.buildings)
				if (contact.Near(b.side,b.point) && Defense(b.type) && Consider(b))
					spotted = true;
		}
		else
		{
			for (const auto& [i,chest] : targets.For(mission,team))
			{
				if (!contact.Near(i/Mission::teamSize,chest)) continue;
				if (Consider(i,chest)) { spotted = true; continue; }
				// A shoulder or turret can be exposed above a ridge. Only
				// check a second sight line after repeated direct hits.
				if (!contact.direct || contact.hits<2) continue;
				const auto& rival = mission.roster[unsigned(i)];
				const auto height = rival.tank ? rival.tank->parts.turret_center.y :
					ArmyMen::StanceFor(rival.Actor().motion).capsule.height*.8f;
				if (Consider(i,rival.Position()+Vec3{0,height,0})) spotted = true;
			}
		}
		if (spotted)
		{
			contact.seen = mission.ticks;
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
		return spotted;
	}

	void FindOpportunity(const Order& order, Vec3 feet, Vec3 goal, bool advance)
	{
		// A raiding mortar carries five bombs. Save those for designated
		// buildings. The last three rockets can also stop hostile armor.
		const bool raiding = mission.commanders[side].raid.units.Contains(unsigned(index%Mission::teamSize));
		const bool mortarCrew = raiding && !tank && unit.rank==Rank::Mortar;
		const bool antiArmor = raiding && !tank && unit.rank==Rank::Bazooka && unit.magazines<=2;
		// A Half-track screens the column against aircraft before ground
		// troops. Check contacts here once so the same shot drives movement.
		if (tank && tank->kind==VehicleKind::Halftrack)
			for (const auto& [i,chest] : targets.For(mission,team))
				if (const auto* aircraft=mission.roster[unsigned(i)].tank; aircraft && aircraft->Airborne()) Consider(i,chest);
		if (!mortarCrew && aim==Vec3{})
			for (const auto& [i,chest] : targets.For(mission,team))
			{
				if (i==order.focus) continue;
				const auto* enemy = mission.roster[unsigned(i)].tank;
				if (!antiArmor || (enemy && enemy->Combat())) Consider(i,chest);
			}
		if (aim==Vec3{})
			for (const auto& building : mission.buildings)
			{
				if ((advance || raiding) && (building.type==Structure::Wall || building.door || building.type==Structure::WirePost))
				{
					if ((tank && tank->Airborne()) || !building.health || unsigned(building.side)==side ||
						!CutsRoute(mission,building,feet,goal)) continue;
				}
				// A siege crew can spend a reserved shell cutting its way
				// through the fence, even if no riflemen remain.
				else if (mortarCrew || antiArmor) continue;
				Consider(building);
			}
	}

	void Fire(bool attack)
	{
		if (movingTarget && tank && tank->kind==VehicleKind::Plane)
		{
			aim = Intercept(*movingTarget,aim);
			best = sim::hypot(aim.x,aim.z);
		}
		if (tank)
		{
			if (tank->kind==VehicleKind::Plane && !tank->LineUp(aim,best,attack)) return;
			float horizontal = best;
			if (tank->kind==VehicleKind::Tank)
			{
				// Aim from the rotating gun pivot. Gravity starts at the muzzle,
				// so only the distance beyond the barrel contributes to drop.
				const auto& rig = tank->parts;
				const auto pivot = tank->patrol.position+Vec3{-sim::sin(tank->patrol.heading)*rig.turret_pivot.z,
					rig.cannon_pivot.y,-sim::cos(tank->patrol.heading)*rig.turret_pivot.z};
				aim = eye+aim-pivot;
				horizontal = std::max(.1f,sim::hypot(aim.x,aim.z)+rig.cannon_pivot.z-rig.turret_pivot.z);
				const float barrel = rig.cannon_pivot.z-rig.muzzle.z;
				const float flight = std::max(0.f,sim::hypot(horizontal,aim.y)-barrel)/Shot::cannon.speed;
				aim.y += .5f*Shot::cannon.gravity*flight*flight;
			}
			const float elevation = sim::atan2(aim.y,horizontal);
			if (auto shot = tank->AimCannon(sim::atan2(aim.x,aim.z),elevation,true,false)) mission.map.QueueAutonomousShot(*shot,best);
		}
		else
		{
			unit.brain.facing = sim::atan2(aim.x,aim.z);
			unit.brain.turning = true;
			unit.brain.aiming = true;
			if (unit.brain.cooldown > 0) return;
			if (auto shot = unit.FireRifle(eye,aim,true,mission.map.rifle_random,true))
			{
				mission.map.QueueAutonomousShot(*shot,best);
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
};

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
	AdvanceOrder(index,order,feet);
	const auto& goal = order.Yielding() ? order.yieldPoint : order.goal;

	const bool advance = order.attackMove && !order.Yielding() && !guard && !service;
	TargetSearch search{*this,targets,index,SightOrigin(member,feet),guard || advance};
	const bool spotted = guard && search.Investigate(*guard,contact);
	// A designated mortar target can be behind cover. FireRifle solves
	// the high arc and the shell still collides along its entire path.
	const bool firing = !order.clearing && order.structure>=0 &&
		search.Consider(buildings[unsigned(order.structure)],!tank && unit.equipped_weapon==Weapon::Mortar);
	const bool focused = !firing && order.focus>=0 && search.Consider(order.focus,roster[unsigned(order.focus)].Chest());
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
	if (order.approach>=0 && order.commanded && !order.Yielding() && search.reach>0 &&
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

	const bool autonomous = advance || !Captain(index);
	const bool canEngage = !service && search.reach!=0 && (autonomous || order.focus>=0 || firing);
	if (canEngage && autonomous && !firing && !focused && !spotted)
		search.FindOpportunity(order,feet,goal,advance);

	const bool engaged = advance && search.aim!=Vec3{};
	// Keep the lead guard in cover while the others close on a flank.
	const bool covering = spotted && (guard==contact.guards.data() || search.best<=search.reach);
	const bool hold = firing || (focused && chase) || covering || engaged;
	FollowOrder(index,order,feet,hold ? 0.f : GroundDistance(feet,goal),engaged);
	if (tank && tank->kind==VehicleKind::Plane) tank->fighter.intercept.reset();
	if (canEngage && search.aim!=Vec3{})
		search.Fire(!order.commanded || advance || focused || firing || spotted);
}
