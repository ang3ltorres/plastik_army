#include "mission.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using simplegl::Vec3;
constexpr float pi = std::numbers::pi_v<float>;

static float Range(Vec3 a, Vec3 b)
{
	return std::hypot(a.x-b.x,a.z-b.z);
}

bool SquadMember::Alive() const
{
	return enlisted && soldier->health && (!tank || tank->armor);
}

Vec3 SquadMember::Position() const
{
	return tank ? tank->patrol.position : soldier->character.feet();
}

Vec3 Mission::Position(int i) const
{
	const auto& member = roster[unsigned(i)];
	return i == controlled && !member.tank ? player.character.feet() : member.Position();
}

static void Park(Marksman& unit)
{
	unit.parked = true;
	unit.character.set_external_position(unit.spawn-Vec3{0,100,0});
}

void Mission::SetCrew(SquadMember& member, Tank* tank)
{
	if (member.tank) member.tank->driver = nullptr;
	member.tank = tank;
	if (tank)
	{
		tank->driver = member.soldier;
		Park(*member.soldier);
	}
}

Mission::Mission(Map& world, Player& operatorPlayer) :
	map(world), player(operatorPlayer), tracks(map.navigation)
{
	// A tank needs clearance to turn at every waypoint. Inflate static obstacles once.
	for (int i = 0; i < tracks.width*tracks.height; ++i)
		for (int z = -2; z <= 2; ++z)
			for (int x = -2; x <= 2; ++x)
			{
				const auto p = tracks.Position(i) + Vec3{float(x)*2,0,float(z)*2};
				if (map.navigation.blocked[unsigned(tracks.Index(p))]) tracks.blocked[unsigned(i)] = 1;
			}
	player.mounted = true;
	player.character.set_external_position({0,-120,0});
	for (unsigned i = 0; i < roster.size(); ++i)
	{
		auto& member = roster[i];
		auto& unit = *map.units[i];
		const unsigned side = i/squad, slot = i%squad;
		member.soldier = &unit;
		member.enlisted = int(slot) < armies[side].strength;
		if (!member.enlisted) Park(unit);
		if (!slot)
		{
			SetCrew(member,map.tanks[side].actor);
			auto& path = member.tank->patrol;
			path.previous_heading = path.heading = side ? -pi/2 : pi/2;
		}
		unit.heading = side ? -pi/2 : pi/2;
		member.order.goal = member.Position();
		member.groups = slot == 0 ? 4u : slot <= 3 ? 1u : 2u;
		member.selected = !side && member.enlisted;
	}
	Plan();
}

void Mission::Notify(std::string message)
{
	notice = std::move(message);
	noticeTime = 2.8f;
}

Vec3 Mission::Ground(Vec3 point, bool tank) const
{
	const auto& grid = tank ? tracks : map.navigation;
	point.y = 0;
	const int index = grid.Index(point);
	if (!grid.blocked[unsigned(index)]) return grid.Position(index);
	float best = 1e6f;
	Vec3 nearest{};
	for (int i = 0; i < grid.width*grid.height; ++i)
	{
		if (grid.blocked[unsigned(i)]) continue;
		const float distance = Range(grid.Position(i),point);
		if (distance < best) { best = distance; nearest = grid.Position(i); }
	}
	return nearest;
}

// Control borrows a soldier's combat state. Only one capsule can be live at a time.
static void Transfer(ArmyMen& from, ArmyMen& to, Vec3 point)
{
	to.health = from.health;
	to.attacker = from.attacker;
	to.inventory = from.inventory;
	to.rounds = from.rounds;
	to.magazines = from.magazines;
	to.cooldown = from.cooldown;
	to.reload = from.reload;
	to.recoil = from.recoil;
	to.recovery = from.recovery;
	to.equipped_weapon = from.equipped_weapon;
	to.motion = from.motion;
	to.character.set_external_position(point,ArmyMen::StanceFor(to.motion).capsule);
	if (to.health) to.character.respawn(point);
}

void Mission::Take(int index)
{
	if (!Strategic() || index < 0 || index >= squad || !roster[unsigned(index)].Alive()) return;
	auto& member = roster[unsigned(index)];
	auto& unit = *member.soldier;
	const auto point = member.Position();
	Park(unit);
	controlled = index;
	player.spawn = unit.spawn;
	player.mounted = member.tank != nullptr;
	Transfer(unit,player,member.tank ? Vec3{0,-120,0} : point);
	player.yaw = pi - (member.tank ? member.tank->patrol.heading + member.tank->turret_yaw : unit.heading);
	player.pitch = member.tank ? member.tank->pitch : -0.04f;
	player.ClearInput();
	noticeTime = 0;
}

void Mission::Release()
{
	if (Strategic()) return;
	auto& member = roster[unsigned(controlled)];
	auto& unit = *member.soldier;
	const auto point = Position(controlled);
	Transfer(player,unit,player.character.feet());
	unit.heading = pi-player.yaw;
	unit.brain = {};
	if (!player.health) unit.brain.task = Agent::Task::Recover;
	if (member.tank)
	{
		Park(unit);
		member.tank->patrol.target = point;
	}
	else unit.parked = false;
	if (unit.health) member.order = {Ground(point,member.tank != nullptr)};
	player.mounted = true;
	player.character.set_external_position({0,-120,0});
	player.ClearInput();
	controlled = -1;
}

void Mission::Board()
{
	if (Strategic()) return;
	auto& member = roster[unsigned(controlled)];
	auto* tank = map.tanks[0].actor;
	if (member.tank)
	{
		const auto p = tank->patrol.position;
		const Vec3 side{std::cos(tank->patrol.heading),0,-std::sin(tank->patrol.heading)};
		for (float offset : {4.f,-4.f})
		{
			auto exit = p + side*offset;
			if (map.navigation.blocked[unsigned(map.navigation.Index(exit))]) continue;
			SetCrew(member,nullptr);
			player.mounted = false;
			player.character.respawn(exit+Vec3{0,0.1f,0});
			player.ClearInput();
			return;
		}
		Notify("Exit blocked");
	}
	else if (!tank->driver && tank->armor && Range(player.character.feet(),tank->patrol.position)<7)
	{
		SetCrew(member,tank);
		player.mounted = true;
		player.character.set_external_position({0,-120,0});
		player.yaw = pi-tank->patrol.heading-tank->turret_yaw;
		player.pitch = tank->pitch;
	}
	else Notify(tank->driver ? "Tank already crewed" : "Move closer to the tank");
}

void Mission::Recruit(int side)
{
	auto& force = armies[unsigned(side)];
	if (force.strength >= squad || force.production > 0 || force.plastik < 40)
	{
		if (!side) Notify(force.strength >= squad ? "Roster full" : force.production > 0 ? "Mold in use" : "Need 40 plastik");
		return;
	}
	force.plastik -= 40;
	force.production = 8;
	if (!side) Notify("Casting a rifleman at HQ");
}

void Mission::Build()
{
	auto& force = armies[0];
	for (auto& press : presses)
	{
		if (press.owner != 0 || press.generator || press.contested) continue;
		if (force.plastik < 60) { Notify("Need 60 plastik"); return; }
		press.generator = true;
		force.plastik -= 60;
		Notify("Generator online  /  faster replacements");
		return;
	}
	Notify("Secure a free press first");
}

void Mission::Supply(int side)
{
	auto& force = armies[unsigned(side)];
	if (force.plastik < 30 || force.boost > 0)
	{
		if (!side) Notify(force.boost > 0 ? "Supply crew busy" : "Need 30 plastik");
		return;
	}
	force.plastik -= 30;
	force.boost = 35;
	for (int i = side*squad; i < (side+1)*squad; ++i)
	{
		auto& member = roster[unsigned(i)];
		if (!member.Alive()) continue;
		auto& unit = i == controlled ? static_cast<ArmyMen&>(player) : *member.soldier;
		unit.health = ArmyMen::full_health;
		unit.magazines = ArmyMen::reserves;
		if (!unit.rounds) unit.Reload();
		if (auto* tank = member.tank)
		{
			tank->armor = std::min(20,tank->armor+8);
			tank->magazines = 3;
		}
	}
	if (!side) Notify("Field repair  /  troops healed and resupplied");
}

void Mission::Capture(float dt)
{
	for (auto& press : presses)
	{
		int count[2]{};
		for (int i = 0; i < int(roster.size()); ++i)
			if (roster[unsigned(i)].Alive() && Range(Position(i),press.point) <= 11.f) ++count[i/squad];
		press.contested = count[0] && count[1];
		if (press.contested || count[0] == count[1]) continue;
		const int side = count[1] ? 1 : 0;
		const float rate = (side ? -1.f : 1.f)*(1.f+0.25f*float(std::min(count[side]-1,3)));
		press.control = std::clamp(press.control + dt*rate/8.f,-1.f,1.f);
		if ((press.owner == 0 && press.control <= 0) || (press.owner == 1 && press.control >= 0))
		{
			press.owner = -1;
			press.generator = false;
		}
		if (press.owner < 0 && std::abs(press.control) == 1)
		{
			press.owner = side;
			Notify(std::string(side ? "Tan seized " : "Green secured ") +
				(press.point.z < 0 ? "Alpha" : press.point.z > 0 ? "Charlie" : "Bravo"));
		}
	}
}

// Tan keeps a garrison and sends a mobile reserve to a different weak lane each wave.
void Mission::Plan()
{
	const unsigned priority = unsigned(ticks/1800)%3;
	unsigned assault = priority;
	for (unsigned n = 0; n < 3; ++n)
	{
		const unsigned lane = (priority+n)%3;
		if (presses[lane].owner != 1) { assault = lane; break; }
	}
	for (unsigned i = 0; i < squad; ++i)
	{
		auto& member = roster[squad+i];
		const unsigned lane = i && i <= 6 ? (i-1)%3 : assault;
		const Vec3 offset = i ? Vec3{float(i%3)*3-2,0,i <= 3 ? -5.f : i <= 6 ? 5.f : float(i)-8} : Vec3{7,0,0};
		member.order = {Ground(presses[lane].point+offset,member.tank != nullptr)};
	}
}

// Look down the next stretch of a route, not toward the final destination.
// A stationary ally can vacate the lane without replacing its guard order.
void Mission::ClearLane(int index, Vec3 travel)
{
	const float length = std::hypot(travel.x,travel.z);
	if (length < 0.01f) return;
	const auto& mover = roster[unsigned(index)];
	const auto from = mover.Position();
	const float remaining = Range(from,mover.order.goal);
	const Vec3 forward{travel.x/length,0,travel.z/length};
	const Vec3 side{-forward.z,0,forward.x};
	const int first = index/squad*squad;
	for (int i = first; i < first+squad; ++i)
	{
		auto& ally = roster[unsigned(i)];
		auto& order = ally.order;
		if (i == index || i == controlled || !ally.Alive() || ally.selected ||
			order.patrol || order.yieldUntil) continue;
		const auto at = ally.Position();
		const auto delta = at-from;
		const float ahead = simplegl::dot(delta,forward);
		const float across = simplegl::dot(delta,side);
		const bool large = ally.tank || mover.tank;
		if (ahead <= 0 || ahead > (large ? 10.f : 2.f) || ahead > remaining + (large ? 5.5f : 0.6f) ||
			std::abs(across) > (ally.tank ? 6.f : mover.tank ? 3.f : 0.85f) || Range(at,order.goal) > 1.f) continue;

		// Test the oriented hull, so troops walking alongside it leave it alone.
		if (ally.tank)
		{
			const auto& body = map.tanks[unsigned(first/squad)];
			std::optional<std::size_t> hit;
			(void)map.physics.cast_ray(from+Vec3{0,0.85f,0},forward*4.f,&hit);
			if (hit != body.hull && hit != body.turret) continue;
		}
		const auto& grid = ally.tank ? tracks : map.navigation;
		const float step = large ? 10.f : 2.f;
		const float preferred = across >= 0 ? step : -step;
		for (float offset : {preferred,-preferred})
		{
			const auto point = at+side*offset;
			const auto goal = grid.Position(grid.Index(point));
			if (Range(point,goal) > 1.5f) continue;
			bool clear = true;
			for (float d = 1; d <= step; d += 1)
				if (grid.blocked[unsigned(grid.Index(at+(goal-at)*(d/step)))]) clear = false;
			if (!clear) continue;
			order.yieldPoint = goal;
			order.yieldUntil = ticks + (large ? 240 : 90);
			break;
		}
	}
}

void Mission::Act(int index)
{
	auto& member = roster[unsigned(index)];
	auto& unit = *member.soldier;
	auto& order = member.order;
	auto* tank = member.tank;
	const auto feet = member.Position();
	const auto eye = feet + Vec3{0,tank ? 3.4f : ArmyMen::StanceFor(unit.motion).eye_height,0};
	if (order.yieldUntil && ticks >= order.yieldUntil)
	{
		order.yieldUntil = 0;
		// Wait for the last squad member before pulling back into the lane.
		const int first = index/squad*squad;
		for (int i = first; i < first+squad; ++i)
		{
			const auto& other = roster[unsigned(i)];
			if (i == index || !other.Alive()) continue;
			if (Range(Position(i),order.goal) < (tank || other.tank ? 7.f : 1.f))
			{
				order.yieldUntil = ticks+30;
				break;
			}
		}
	}
	const auto& goal = order.yieldUntil ? order.yieldPoint : order.goal;
	const auto distance = Range(feet,goal);
	if (order.focus >= 0 && !roster[unsigned(order.focus)].Alive()) order.focus = -1;
	if (order.patrol && distance < 2) std::swap(order.anchor,order.goal);
	if (tank)
	{
		auto& path = tank->patrol;
		if (distance < 1) path.target = feet;
		else if (Range(path.target,feet) < 0.2f)
		{
			// A human driver can park closer to the wall than AI turn clearance.
			path.target = tracks.blocked[unsigned(tracks.Index(feet))] ?
				Ground(feet,true) : tracks.Next(feet, goal);
			if (!order.yieldUntil) ClearLane(index,path.target-feet);
		}
	}
	else
	{
		if (!ArmyMen::StanceFor(unit.motion).upright) (void)unit.TrySetMotion(Motion::Standing);
		if (unit.equipped_weapon == Weapon::None) unit.Equip(Weapon::Rifle);
		const auto motion = distance < 0.9f ? Motion::Standing : distance < 6 ? Motion::Walking : Motion::Running;
		unit.motion = motion;
		if (motion == Motion::Standing) unit.brain.velocity = {};
		else
		{
			unit.brain.Navigate(map.navigation,feet,goal,ArmyMen::StanceFor(motion).move_speed);
			const auto v = unit.brain.velocity;
			if (!order.yieldUntil) ClearLane(index,v);
			unit.heading = std::atan2(v.x,v.z);
		}
	}

	// Focus orders take priority only with a clear shot. A hull hit is valid
	// when the target is the tank itself, never through cover.
	float best = tank ? 56.f : 34.f;
	Vec3 aim{};
	const int first = index < squad ? squad : 0;
	for (int i = first; i < first+squad; ++i)
	{
		auto& enemy = roster[unsigned(i)];
		if (!enemy.Alive()) continue;
		const auto motion = i == controlled ? player.motion : enemy.soldier->motion;
		const auto chest = Position(i)+Vec3{0,enemy.tank ? 1.2f : ArmyMen::StanceFor(motion).capsule.height*0.55f,0};
		auto delta = chest-eye;
		const float range = Range(eye,chest);
		if (range < 0.2f || (range > best && order.focus != i) || range > (tank ? 56.f : 34.f)) continue;
		std::optional<std::size_t> body;
		const float skip = tank ? std::min(0.8f,3.f/range) : 0;
		if (map.physics.cast_ray(eye+delta*skip,delta*(1-skip),&body))
		{
			const auto& collider = map.tanks[unsigned(i/squad)];
			if (!enemy.tank || (body != collider.hull && body != collider.turret)) continue;
		}
		best = range;
		aim = delta;
		if (order.focus == i) break;
	}
	if (aim == Vec3{}) return;
	const float heading = std::atan2(aim.x,aim.z);
	if (tank)
	{
		const auto elevation = std::atan2(aim.y+0.6f,best);
		if (auto shot = tank->AimCannon(heading,elevation,true,false)) map.shots.push_back(*shot);
	}
	else
	{
		unit.heading = heading;
		if (unit.brain.cooldown > 0) return;
		if (auto shot = unit.FireRifle(eye,aim,true,map.rifle_random))
		{
			map.shots.push_back(*shot);
			unit.brain.cooldown = unit.rounds%3 ? 0.14f : 0.8f;
		}
	}
}

void Mission::Tick(float dt)
{
	++ticks;
	noticeTime -= dt;
	map.shots.clear();
	for (unsigned side = 0; side < 2; ++side)
	{
		auto& force = armies[side];
		force.boost = std::max(0.f,force.boost-dt);
		if (force.production > 0 && (force.production -= dt) <= 0)
		{
			auto& member = roster[side*squad+unsigned(force.strength++)];
			member.enlisted = true;
			member.soldier->parked = false;
			member.soldier->character.respawn(member.soldier->spawn);
			if (side) Plan();
			else
			{
				member.order.goal = {-58,0,12};
				Notify("Rifleman ready at HQ");
			}
		}
		if (ticks%300 == 0) force.plastik += 2;
	}
	if (ticks == nextWave*60)
	{
		nextWave += 30;
		Plan();
		// Leave room for a player who invests in production to outnumber Tan.
		if (armies[1].strength < 10) Recruit(1);
		else Supply(1);
	}
	if (!Strategic()) player.Tick(dt);
	for (int i = 0; i < int(roster.size()); ++i)
	{
		auto& member = roster[unsigned(i)];
		if (!member.enlisted) continue;
		auto& unit = *member.soldier;
		auto* tank = member.tank;
		const bool dead = tank ? !tank->armor : !(controlled == i ? player.health : unit.health);
		if (dead)
		{
			if (i == controlled) Release();
			if (!member.lost)
			{
				member.lost = true;
				member.order.yieldUntil = 0;
				auto& foe = armies[unsigned(1-i/squad)];
				foe.plastik += tank ? 10 : 3;
				++foe.kills;
				if (!tank)
				{
					const auto plants = std::ranges::count_if(presses,[i](const Press& p) {
						return p.owner == i/squad && p.generator && !p.contested;
					});
					unit.recovery = 12.f - 2.5f*float(plants);
				}
			}
			continue;
		}
		member.lost = false;
		if (i == controlled) continue;
		unit.brain.cooldown -= dt;
		if ((ticks+i)%6 == 0) Act(i);
		if (tank) tank->patrol.Update(dt);
	}
	Capture(dt);
	if (ticks%60 == 0)
	{
		for (auto& press : presses)
		{
			if (press.owner < 0 || press.contested) continue;
			auto& force = armies[unsigned(press.owner)];
			++force.score;
			if (ticks%300 == 0) force.plastik += press.generator ? 3 : 1;
		}
		const int green = armies[0].score, tan = armies[1].score;
		if (std::max(green,tan) >= target || ticks >= limit*60)
			phase = green == tan ? Phase::Draw : green > tan ? Phase::Victory : Phase::Defeat;
	}
}
