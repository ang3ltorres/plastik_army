#include "mission.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <tuple>

using simplegl::Vec3;

static bool OnFoot(const SquadMember& member)
{
	return member.Alive() && !member.tank && member.soldier->facility<0;
}

bool Mission::BeginSwing(int index)
{
	if (unsigned(index)>=roster.size()) return false;
	auto& member = roster[unsigned(index)];
	if (!OnFoot(member)) return false;
	auto& actor = member.Actor();
	if (actor.glue.Stuck() || !actor.swing.Ready()) return false;
	// Alternate on repeated blows and stagger nearby attackers without
	// advancing any gameplay random stream or changing the contact tick.
	actor.swing = {.age=0,.second=(ticks/Swing::interval+index)%2!=0};
	actor.animation.replyAt = -1;
	swinging[unsigned(index/teamSize)].Add(unsigned(index%teamSize));
	return true;
}

// Strands let bullets through, so Jolt's projectile ray doesn't see them.
// A hand can't reach through a hostile strand to hit someone on the far side.
static bool CrossesWire(const Mission& m, unsigned side, Vec3 start, Vec3 delta)
{
	for (const auto& wire : m.wires)
	{
		if (wire.side==side) continue;
		const auto normal = Vec3{wire.axis.z,0,-wire.axis.x};
		const auto offset = start-wire.center;
		const float step = dot(delta,normal);
		if (std::abs(step)<.0001f) continue;
		const float t = -dot(offset,normal)/step;
		if (t<=0 || t>=1) continue;
		const auto p = offset+delta*t;
		if (std::abs(dot(p,wire.axis))<=wire.half && p.y<2.8f) return true;
	}
	return false;
}

// Before wind-up a soldier may turn to meet a threat. On the contact tick
// we check the actual positions again, this time inside the forward arc.
static int CloseEnemy(const Mission& m, Mission::Targets& targets, int index, float range, Vec3 facing = {})
{
	const auto chest = m.roster[unsigned(index)].Chest();
	const int side = index/Mission::teamSize;
	float best = range*range;
	int target = -1;
	for (const auto& [i,point] : targets.For(m,side))
	{
		const auto d = point-chest;
		const float distance = d.x*d.x+d.z*d.z;
		if (distance>best || std::abs(d.y)>1.15f || !OnFoot(m.roster[unsigned(i)])) continue;
		if (facing!=Vec3{})
		{
			// Troops steer horizontally. A player can also look up or
			// down, for instance to strike a prone soldier at their feet.
			const auto aim = m.roster[unsigned(index)].pilot ? d : Vec3{d.x,0,d.z};
			if (dot(facing,aim)<.65f*std::sqrt(dot(aim,aim))) continue;
		}
		if (m.map.physics.cast_ray(chest,d) || CrossesWire(m,unsigned(side),chest,d)) continue;
		target = i;
		best = distance;
	}
	return target;
}

static void PlantFeet(Marksman& unit)
{
	unit.brain.moving = unit.brain.velocity = {};
	unit.brain.jump = false;
	if (ArmyMen::StanceFor(unit.motion).upright) unit.motion = Motion::Standing;
}

static void Brace(Marksman& unit, Vec3 towards)
{
	PlantFeet(unit);
	unit.brain.facing = std::atan2(towards.x,towards.z);
	unit.brain.turning = true;
}

bool Mission::CloseCombat(int index, Targets& targets)
{
	auto& member = roster[unsigned(index)];
	auto& unit = *member.soldier;
	if (unit.swing.Busy()) return true;
	const auto& order = member.order;
	if (order.Yielding() || unit.glue.Stuck() || (Captain(index) && order.focus<0 && !order.attackMove)) return false;
	// A mobile soldier can take one step during the wind-up. Commit to
	// that direction once. A retreating opponent can still dodge the hit.
	const bool step = !order.hold && !member.ServiceGoal() && ArmyMen::StanceFor(unit.motion).upright;
	const int target = CloseEnemy(*this,targets,index,Swing::reach+(step ? .6f : 0.f));
	if (target<0) return false;
	auto delta = Position(target)-member.Position();
	delta.y = 0;
	Brace(unit,delta);
	if (!BeginSwing(index) || dot(delta,delta)<=Swing::reach*Swing::reach) return true;

	// If the other soldier already committed to a step towards us, meet
	// them on the spot. Two full strides would put the rigs inside each other.
	const auto& rival = roster[unsigned(target)];
	if (!rival.pilot && rival.soldier->swing.age<Swing::contact &&
		dot(rival.soldier->brain.velocity,delta)<0) return true;
	constexpr float windup = float(Swing::contact)/simplegl::PhysicsWorld::ticks_per_second;
	const float distance = std::sqrt(dot(delta,delta));
	unit.motion = Motion::Walking;
	const float speed = std::min(ArmyMen::StanceFor(unit.motion).move_speed,(distance-Swing::surface)/windup);
	unit.brain.velocity = delta*(speed/distance);
	return true;
}

static int BashDamage(Structure type)
{
	switch (type)
	{
	case Structure::Door: return 5;
	case Structure::WirePost:
	case Structure::Wall: return 2;
	default: return 0;
	}
}

// Use the physical face of a wall, gate panel or post. Even a wide diagonal
// door can be hit near the jamb, and an open passage stays empty.
static std::optional<Mission::Blow> Contact(const Mission& m, Mission::Targets& targets, int index)
{
	const auto& member = m.roster[unsigned(index)];
	const auto heading = member.soldier->heading;
	const Vec3 axis = member.pilot ? member.pilot->Forward() : Vec3{std::sin(heading),0,std::cos(heading)};
	const auto view = member.pilot ? member.pilot->View(1) : PlayerView{{},member.Chest(),axis};
	const int enemy = CloseEnemy(m,targets,index,Swing::reach,view.direction);
	if (enemy>=0)
	{
		const auto& target = m.roster[unsigned(enemy)];
		const auto chest = target.Chest();
		const auto point = chest+(chest-target.Position())*.22f-axis*.21f;
		return Mission::Blow{index,enemy,-1,point,axis};
	}

	const auto start = view.eye;
	std::optional<std::size_t> body;
	const auto step = view.direction*Swing::surface;
	const auto hit = m.map.physics.cast_ray(start,step,&body);
	const auto side = unsigned(index/Mission::teamSize);
	if (!hit || !body || CrossesWire(m,side,start,step*(*hit))) return {};
	for (const auto& building : m.buildings)
		if (building.body==*body && BashDamage(building.type) && m.Spotted(side,building))
			return Mission::Blow{index,-1,int(&building-m.buildings.data()),start+step*(*hit),axis};
	return {};
}

static SquadMember::BreachPlan FindOpening(Mission& m, const SquadMember& member, int requested);

void Mission::AdvanceSwings()
{
	blows.clear();
	if (!swinging[0] && !swinging[1] && !swinging[2] && !swinging[3]) return;
	Targets targets;
	for (unsigned side=0;side<swinging.size();++side)
		for (auto active=swinging[side];active;active.DropFirst())
		{
			const auto slot = active.First();
			const auto index = side*teamSize+slot;
			auto& member = roster[index];
			auto& unit = member.Actor();
			auto& swing = unit.swing;
			if (!OnFoot(member) || unit.glue.Stuck() || ++swing.age>=Swing::interval)
			{
				swing = {};
				swinging[side] &= ~UnitMask::One(slot);
				continue;
			}
			// The air movement peaks 7 ticks into the clip, even on a miss.
			if (swing.age==Swing::contact-7) sounds.push_back({SoundEvent::Swish,member.Position()});
			if (swing.age!=Swing::contact) continue;
			if (!member.pilot) PlantFeet(*member.soldier);
			// A teammate may have opened the enclosure during wind-up.
			auto& plan = member.breach;
			if (plan.barrier>=0 && plan.version!=map.navigation.version && member.order.structure<0)
			{
				const int previous = plan.barrier;
				SeekAmmo(member);
				plan = member.ammoGoal ? SquadMember::BreachPlan{} : FindOpening(*this,member,-1);
				if (plan.barrier!=previous) continue;
			}
			if (auto blow = Contact(*this,targets,int(index)))
			{
				swing.hit = true;
				blows.push_back(*blow);
			}
		}

	// Both soldiers can land a lethal blow on the same tick. Resolve only
	// after gathering contacts so roster order can't cancel the second hit.
	for (const auto& blow : blows)
	{
		if (blow.victim<0)
		{
			const auto i = unsigned(blow.barrier);
			const bool alternate = roster[unsigned(blow.source)].Actor().swing.second;
			sounds.push_back({alternate ? SoundEvent::Clack : SoundEvent::Knock,blow.point});
			Warn(unsigned(buildings[i].side),Alarm::Base,blow.point);
			DamageBuilding(i,BashDamage(buildings[i].type),blow.point);
			continue;
		}
		auto& victim = roster[unsigned(blow.victim)].Actor();
		if (!victim.health) continue;
		sounds.push_back({SoundEvent::Thud,blow.point});
		victim.attacker = Team(blow.source/teamSize);
		victim.lastHit = blow.direction*4.f+Vec3{0,1.5f,0};
		victim.animation.hitAt = double(ticks)/simplegl::PhysicsWorld::ticks_per_second;
		victim.animation.hitDirection = blow.direction;
		victim.Hit();
		victim.Hit();
	}
}

// Measure to the actual surface. Walking to a nav cell alone can leave
// a soldier several metres short of a thin sandbag wall.
static std::optional<Vec3> ToBarrier(const Mission& m, unsigned side, const Building& b, Vec3 chest)
{
	auto step = b.point-chest;
	if (b.door)
	{
		step = step+b.door->Nearest(chest-b.point,b.facing);
		step = step*1.1f;
	}
	step.y = 0;
	std::optional<std::size_t> body;
	const auto hit = m.map.physics.cast_ray(chest,step,&body);
	if (!hit || body!=b.body || CrossesWire(m,side,chest,step*(*hit))) return {};
	return step*(*hit);
}

static SquadMember::BreachPlan FindOpening(Mission& m, const SquadMember& member, int requested)
{
	auto& grid = m.map.navigation;
	const auto team = member.soldier->team;
	const unsigned side = unsigned(team), pass = Access(team);
	const auto feet = member.Position();
	const auto start = grid.Index(grid.NearestOpen(feet,pass));
	SquadMember::BreachPlan plan{.retry=m.ticks+60,.version=grid.version};
	const auto& ammo = m.armies[side].footAmmo.destination;
	const bool supply = member.OutOfAmmo() && !ammo.empty();
	// No tent on this map yet? A route back to friendly ground is a
	// useful fallback. A dry soldier in the open should keep its orders.
	constexpr auto unreachable = std::numeric_limits<NavigationGrid::Distance>::max();
	const auto* home = requested>=0 || supply ? nullptr :
		&grid.Distances(grid.Index(grid.NearestOpen(m.map.Home(side),pass)),pass);
	if (home && (*home)[unsigned(start)]!=unreachable) return plan;

	// Only a disconnected soldier (or a direct attack order) needs a local
	// search. Check a pair of cells straddling each visible section. One
	// side must be reachable here and the other must lead out of the trap.
	std::vector<NavigationGrid::Distance> local;
	bool enclosed = false;
	const float radius = float(Spec(member.Actor().rank).sight);
	const unsigned limit = requested<0 ? unsigned(radius/grid.step)+8 : unreachable;
	const float heading = member.soldier->heading;
	const Vec3 forward{std::sin(heading),0,std::cos(heading)};
	std::tuple best{true,std::numeric_limits<int>::max(),false,0};
	for (const auto& b : m.buildings)
	{
		const int id = int(&b-m.buildings.data());
		if (requested>=0 && id!=requested) continue;
		const int damage = BashDamage(b.type);
		if (!damage || !m.Spotted(side,b)) continue;
		const auto offset = b.point-feet;
		if (requested<0 && dot(offset,offset)>radius*radius) continue;
		if (local.empty()) enclosed = grid.Flood(start,pass,local,limit);
		const int hits = (b.health+damage-1)/damage;
		// A missing corner can leave the two neighboring arms touching
		// diagonally on the walk grid. At equal health prefer a straight gap.
		const bool corner = b.wall && !(b.wall & std::rotl(b.wall,4));
		for (const auto& direction : WallGrid::step)
		for (const float gap : {grid.step,float(cellSize)})
		{
			const auto span = direction*gap;
			const int near = grid.Index(b.point+span);
			const int walk = local[unsigned(near)];
			if (walk==unreachable) continue;
			const auto far = unsigned(grid.Index(b.point-span));
			const bool exit = requested>=0 || (supply ? ammo[far]<ammo.size() : (*home)[far]!=unreachable);
			// A second fence may still separate us from supplies. Only open
			// an intermediate gap if this whole pocket fits in our probe
			// and the far cell adds ground we cannot already walk to.
			if (!exit)
			{
				if (!enclosed || local[far]!=unreachable) continue;
				// Two neighboring rows share an arm over the far cell.
				// Breaking this section also clears that half of the arm.
				if (grid.Blocked(far,pass) && !(b.wall && gap==grid.step &&
					m.walls.Friendly(b.point-direction*cellSize,unsigned(b.side)))) continue;
			}
			// Favor the next row straight ahead over a slightly shorter
			// walk to an adjacent section of the row we just breached.
			const bool turn = !exit && dot(offset,forward)<.7f*std::sqrt(dot(offset,offset));
			const std::tuple cost{!exit,hits,corner,walk+(turn ? 2 : 0)};
			if (cost>=best) continue;
			const auto stand = grid.Position(near)+Vec3{0,1,0};
			if (!ToBarrier(m,side,b,stand)) continue;
			plan.barrier = id;
			plan.approach = near;
			best = cost;
		}
	}
	return plan;
}

bool Mission::Breach(int index)
{
	auto& member = roster[unsigned(index)];
	auto& unit = *member.soldier;
	auto& plan = member.breach;
	const auto& order = member.order;
	if (order.hold || order.Yielding() || unit.glue.Stuck() ||
		(unit.equipped_weapon!=Weapon::None && !member.OutOfAmmo()))
	{
		plan = {};
		return false;
	}
	auto& grid = map.navigation;
	const unsigned side = unsigned(unit.team);
	const int requested = order.structure>=0 && BashDamage(buildings[unsigned(order.structure)].type) ?
		order.structure : -1;
	if (plan.version!=grid.version || (requested>=0 && requested!=plan.barrier) ||
		(plan.barrier>=0 ? !Spotted(side,buildings[unsigned(plan.barrier)]) : ticks>=plan.retry))
		plan = FindOpening(*this,member,requested);
	if (plan.barrier<0) return false;

	const auto& target = buildings[unsigned(plan.barrier)];
	const auto chest = member.Chest();
	const auto offset = target.point-chest;
	const auto aim = dot(offset,offset)<64.f ? ToBarrier(*this,side,target,chest) : std::nullopt;
	if (aim && dot(*aim,*aim)<=Swing::surface*Swing::surface)
	{
		Brace(unit,*aim);
		BeginSwing(index);
		return true;
	}

	// The clearance margin is deliberately wider than a fist. Use the
	// grid for the approach, then walk the last few metres under Jolt.
	if (!ArmyMen::StanceFor(unit.motion).upright && !unit.TrySetMotion(Motion::Standing)) return false;
	unit.motion = Motion::Walking;
	const float speed = ArmyMen::StanceFor(unit.motion).move_speed;
	if (aim) unit.brain.velocity = *aim*(speed/std::sqrt(dot(*aim,*aim)));
	else unit.brain.Navigate(grid,member.Position(),grid.Position(plan.approach),speed,-1,Access(unit.team));
	const auto v = unit.brain.velocity;
	if (dot(v,v)>.0001f)
	{
		unit.brain.facing = std::atan2(v.x,v.z);
		unit.brain.turning = true;
	}
	return true;
}
