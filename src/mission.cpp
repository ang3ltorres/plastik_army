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
	owners.fill(-1);
	for (auto* flag : map.flags)
		for (float x : {-10.f,10.f}) for (float z : {-10.f,10.f})
			owners[unsigned(Tile(flag->home+Vec3{x,0,z}))] = int(flag->team);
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
		if (slot == 2) unit.Equip(Weapon::Auto);
		if (slot == 3) unit.Equip(Weapon::Bazooka);
		if (slot == 5) unit.Equip(Weapon::M60);
		if (!slot || (slot >= 7 && slot <= 9))
		{
			SetCrew(member,map.tanks[4*side+(slot ? slot-6 : 0)].actor);
		}
		unit.heading = side >= 2 ? -pi/2 : pi/2;
		member.order.goal = member.Position();
		member.groups = member.tank ? 4u << unsigned(member.tank->kind) : slot <= 3 ? 1u : 2u;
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
	if (unit.health && !Carrying(controlled)) member.order = {Ground(point,member.tank != nullptr)};
	player.mounted = true;
	player.character.set_external_position({0,-120,0});
	player.ClearInput();
	controlled = -1;
}

void Mission::Board()
{
	if (Strategic()) return;
	auto& member = roster[unsigned(controlled)];
	if (Carrying(controlled)) { Notify("Return the flag on foot"); return; }
	auto* tank = member.tank;
	if (!tank)
		for (auto& body : map.tanks)
			if (body.actor->team == player.team && !body.actor->driver && body.actor->armor &&
				body.actor->patrol.position.y < 1 && Range(player.character.feet(),body.actor->patrol.position)<7)
				tank = body.actor;
	if (member.tank)
	{
		const auto p = tank->patrol.position;
		if (p.y > 1) { Notify("Land first  /  hold Ctrl"); return; }
		const Vec3 side{std::cos(tank->patrol.heading),0,-std::sin(tank->patrol.heading)};
		const float clearance = tank->kind == VehicleKind::Plane ? 6.25f : 4.f;
		for (float offset : {clearance,-clearance})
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
	else if (tank)
	{
		SetCrew(member,tank);
		player.mounted = true;
		player.character.set_external_position({0,-120,0});
		player.yaw = pi-tank->patrol.heading-tank->turret_yaw;
		player.pitch = tank->pitch;
	}
	else Notify("Approach an empty friendly vehicle");
}

bool Mission::Purchase(int side, VehicleKind kind, Vec3 point, bool preview)
{
	auto& force = armies[unsigned(side)];
	const auto& spec = fleet[unsigned(kind)];
	if (force.purchases >= Force::vehicleSlots || force.plastik < spec.price) return false;

	// Snap the entire parking space to the same grid used by vehicle orders.
	point = tracks.Position(tracks.Index(point));
	const float radius = spec.clearance;
	for (float x : {-radius,0.f,radius}) for (float z : {-radius,0.f,radius})
	{
		const auto corner = point+Vec3{x,0,z};
		const int tile = Tile(corner);
		if (tile < 0 || owners[unsigned(tile)] != side ||
			std::abs(map.navigation.elevation[unsigned(map.navigation.Index(corner))]) > .1f) return false;
	}
	if (tracks.blocked[unsigned(tracks.Index(point))]) return false;
	for (auto* flag : map.flags) if (Range(flag->home,point) < radius+6) return false;
	for (const auto& building : buildings) if (Range(building.point,point) < radius+3) return false;
	for (const auto& body : map.tanks)
	{
		const auto& path = body.actor->patrol;
		const float gap = radius+body.actor->spec.clearance;
		// A wreck still needs its parking space when it returns.
		if (Range(path.start,point)<gap || (path.position.y<5 && Range(path.position,point)<gap)) return false;
	}
	for (const auto& u : roster)
	{
		if (!u.tank && u.Alive() && Range(u.Position(),point)<radius+1) return false;
		if (Range(u.soldier->spawn,point)<radius+1) return false;
	}
	if (preview) return true;

	auto& vehicle = map.SpawnVehicle(Team(side),kind,point);
	auto& member = roster[unsigned(side*squad+force.strength++)];
	member.enlisted = true;
	SetCrew(member,&vehicle);
	member.groups = 4u << unsigned(kind);
	member.order = {point};
	force.plastik -= spec.price;
	++force.purchases;
	if (!side)
	{
		for (auto& other : roster) other.selected = false;
		member.selected = true;
		Notify(std::string(spec.name)+" deployed   /   Right click to move or Tab to possess");
	}
	return true;
}

bool Mission::Reinforce(int side)
{
	const auto& force = armies[unsigned(side)];
	if (force.purchases >= Force::vehicleSlots) return false;
	const auto kind = VehicleKind((unsigned(side)+unsigned(force.purchases))%std::size(fleet));
	if (force.plastik < fleet[unsigned(kind)].price) return false;
	for (int tile=0; tile<int(owners.size()); ++tile)
	{
		if (owners[unsigned(tile)] != side) continue;
		if (Purchase(side,kind,Center(tile))) return true;
	}
	return false;
}

void Mission::Recruit(int side)
{
	auto& force = armies[unsigned(side)];
	if (force.strength-force.purchases >= squad-Force::vehicleSlots || force.production > 0 || force.plastik < 40)
	{
		if (!side) Notify(force.strength-force.purchases >= squad-Force::vehicleSlots ? "Rifleman slots full" : force.production > 0 ? "Mold in use" : "Need 40 PLASTIK");
		return;
	}
	force.plastik -= 40;
	force.production = 8;
	if (!side) Notify("Casting a rifleman at HQ");
}

int Mission::Tile(Vec3 p)
{
	if (p.x < -160 || p.x >= 160 || p.z < -110 || p.z >= 110) return -1;
	return int((p.x+160)/20)+columns*int((p.z+110)/20);
}

Vec3 Mission::Center(int tile)
{
	return {float(tile%columns*20-150),0,float(tile/columns*20-100)};
}

bool Mission::Buy(int side, Vec3 p, bool preview)
{
	const int tile = Tile(p);
	if (tile < 0 || owners[unsigned(tile)] >= 0 || armies[unsigned(side)].plastik < 25) return false;
	for (int neighbor : {tile-1,tile+1,tile-columns,tile+columns})
	{
		if (neighbor < 0 || neighbor >= int(owners.size()) || std::abs(neighbor%columns-tile%columns)>1 ||
			owners[unsigned(neighbor)] != side) continue;
		if (preview) return true;
		owners[unsigned(tile)] = side;
		armies[unsigned(side)].plastik -= 25;
		return true;
	}
	return false;
}

bool Mission::Build(int side, Vec3 p, Structure type, bool preview)
{
	auto& force = armies[unsigned(side)];
	const int cost = type == Structure::Depot ? 45 : 60;
	if (force.plastik < cost) return false;
	// Validate the entire foundation, including corners crossing a plot boundary.
	for (float x : {-2.f,0.f,2.f}) for (float z : {-2.f,0.f,2.f})
	{
		const auto at = p+Vec3{x,0,z};
		const int tile = Tile(at);
		if (tile < 0 || owners[unsigned(tile)] != side || map.navigation.blocked[unsigned(map.navigation.Index(at))]) return false;
	}
	for (auto* flag : map.flags) if (Range(flag->home,p)<7) return false;
	for (auto& plant : buildings) if (Range(plant.point,p)<6) return false;
	for (auto& body : map.tanks)
	{
		const auto& path = body.actor->patrol;
		const float gap = body.actor->spec.clearance+3;
		if (Range(path.start,p)<gap || (path.position.y<4 && Range(path.position,p)<gap)) return false;
	}
	if (preview) return true;
	p.y = 0;
	buildings.push_back({p,side,type});
	force.plastik -= cost;
	if (type == Structure::Generator) ++force.plants;
	return true;
}

// Overlapping service zones never stack. A depot replaces one spare per pulse.
void Mission::ServiceDepots()
{
	for (unsigned i=0; i<roster.size(); ++i)
	{
		auto& member = roster[i];
		if (!member.Alive()) continue;
		const auto point = Position(int(i));
		if (point.y > 4) continue;
		for (auto& depot : buildings)
		{
			if (depot.type != Structure::Depot || depot.side != int(i/squad) || Range(point,depot.point)>11) continue;
			if (auto* vehicle = member.tank)
			{
				vehicle->armor = std::min(vehicle->spec.armor,vehicle->armor+2);
				vehicle->magazines = std::min(3,vehicle->magazines+1);
			}
			else
			{
				auto& unit = int(i)==controlled ? static_cast<ArmyMen&>(player) : *member.soldier;
				if (!unit.health) break;
				unit.health = std::min(ArmyMen::full_health,unit.health+1);
				unit.magazines = std::min(ArmyMen::reserves,unit.magazines+1);
				if (!unit.rounds) unit.Reload();
			}
			break;
		}
	}
}

void Mission::Supply(int side)
{
	auto& force = armies[unsigned(side)];
	if (force.plastik < 30 || force.boost > 0)
	{
		if (!side) Notify(force.boost > 0 ? "Supply crew busy" : "Need 30 PLASTIK");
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
		for (auto& ammo : unit.inventory) ammo.magazines = ArmyMen::reserves;
		if (!unit.rounds) unit.Reload();
		if (auto* tank = member.tank)
		{
			tank->armor = std::min(tank->spec.armor,tank->armor+8);
			tank->magazines = 3;
		}
	}
	if (!side) Notify("Field repair  /  troops healed and resupplied");
}

bool Mission::Carrying(int index) const
{
	return std::ranges::any_of(map.flags,[index](auto* flag) { return flag->carrier == unsigned(index); });
}

void Mission::Capture()
{
	for (auto* flag : map.flags)
	{
		if (flag->carrier)
		{
			const int id = int(*flag->carrier);
			auto& member = roster[unsigned(id)];
			auto* home = map.flags[unsigned(id/squad)];
			flag->position = Position(id);
			if (member.Alive() && !member.tank)
			{
				if (Range(flag->position,home->home) > 7) continue;
				auto& winner = armies[unsigned(id/squad)];
				++winner.score;
				winner.plastik += 25;
				if (id < squad) Notify("Flag delivered   +1 point   +25 PLASTIK");
				else if (flag->team == Team::Green) Notify("Enemy scored with our flag");
			}
			else if (id < squad) Notify("Carrier lost  /  flag returned");
			flag->position = flag->home;
			flag->carrier.reset();
			flag->raised = false;
			if (id >= squad) member.order = {flag->home};
			else member.order = {home->home};
			continue;
		}
		for (unsigned i=0; i<roster.size(); ++i)
		{
			auto& member = roster[i];
			if (!member.Alive() || member.tank || member.soldier->team == flag->team ||
				Range(Position(int(i)),flag->home) > 7 || Carrying(int(i))) continue;
			flag->carrier = i;
			flag->position = Position(int(i));
			flag->raised = true;
			member.order = {map.flags[i/squad]->home};
			if (i < squad) Notify("Flag taken  /  return to Green HQ");
			else if (flag->team == Team::Green) Notify("Our flag was stolen! Stop the carrier");
			break;
		}
	}
}

// Keep one defender and split raiders between the two neighboring corners.
void Mission::Plan()
{
	for (unsigned side=1; side<4; ++side)
	{
		const auto home = map.flags[side]->home;
		for (unsigned slot=0; slot<squad; ++slot)
		{
			const auto id = side*squad+slot;
			auto& u = roster[id];
			if (Carrying(int(id))) continue;
			const unsigned enemy = (side+((slot%2) ? 1 : 3))%4;
			auto destination = map.flags[enemy]->home;
			if (slot == 6) destination = home;
			if (u.tank)
			{
				destination.x += destination.x < 0 ? 14.f : -14.f;
				destination.z += (destination.z < 0 ? 1.f : -1.f)*(slot == 0 || slot == 7 ? 12.f : 24.f);
			}
			else destination.x += float(slot%3)*3-3;
			u.order = {Ground(destination,u.tank != nullptr)};
		}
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
			const auto& body = *std::ranges::find(map.tanks,ally.tank,&Map::TankBody::actor);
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
	const auto eye = feet + Vec3{0,tank ? (tank->Airborne() ? -.25f : tank->kind == VehicleKind::Jeep ? 2.55f : 3.4f) : ArmyMen::StanceFor(unit.motion).eye_height,0};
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
		if (tank->Airborne()) path.target = goal;
		else if (distance < 1) path.target = feet;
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
		if (unit.equipped_weapon == Weapon::None || (!unit.rounds && !unit.magazines && !unit.reload))
			unit.Equip(Weapon::Rifle);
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
	for (int i = 0; i < int(roster.size()); ++i)
	{
		if (i/squad == index/squad) continue;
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
			if (!enemy.tank) continue;
			const auto& collider = *std::ranges::find(map.tanks,enemy.tank,&Map::TankBody::actor);
			if (body != collider.hull && body != collider.turret) continue;
		}
		best = range;
		aim = delta;
		if (order.focus == i) break;
	}
	if (aim == Vec3{}) return;
	const float heading = std::atan2(aim.x,aim.z);
	if (tank)
	{
		const auto elevation = std::atan2(aim.y+(tank->kind == VehicleKind::Tank ? .6f : 0.f),best);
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
	for (unsigned side = 0; side < 4; ++side)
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
				member.order.goal = member.soldier->spawn;
				Notify("Rifleman ready at HQ");
			}
		}
		if (ticks%300 == 0) force.plastik += 2+3*force.plants;
	}
	if (ticks%300 == 0) ServiceDepots();
	if (ticks == nextWave*60)
	{
		nextWave += 30;
		for (int side=1; side<4; ++side)
		{
			auto& force = armies[unsigned(side)];
			auto home = map.flags[unsigned(side)]->home;
			if (!force.plants) Build(side,home+Vec3{0,0,home.z<0 ? -10.f : 10.f});
			if (force.strength-force.purchases < squad-Force::vehicleSlots) Recruit(side);
			else if (force.plants >= 2 && Reinforce(side)) continue;
			else if (force.plastik >= 90)
			{
				for (int i=0; i<int(owners.size()); ++i)
					if (Buy(side,Center(i)))
					{
						Build(side,Center(i),force.plants >= 3 ? Structure::Depot : Structure::Generator);
						break;
					}
			}
			else Supply(side);
		}
		Plan();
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
				const auto attacker = tank ? tank->attacker : unit.attacker;
				if (attacker != unit.team)
				{
					auto& foe = armies[unsigned(attacker)];
					foe.plastik += tank ? 10 : 3;
					++foe.kills;
				}
				if (!tank) unit.recovery = std::max(6.f,12.f-2.f*float(armies[unsigned(i/squad)].plants));
			}
			continue;
		}
		member.lost = false;
		if (i == controlled) continue;
		unit.brain.cooldown -= dt;
		if ((ticks+i)%6 == 0) Act(i);
		if (tank)
		{
			if (tank->Airborne()) tank->Approach(member.order.goal,dt);
			else tank->patrol.Update(dt);
		}
	}
	Capture();
	const int high = std::ranges::max(armies,{},&Force::score).score;
	if (high >= target || ticks >= limit*60)
		phase = std::ranges::count(armies,high,&Force::score)>1 ? Phase::Draw :
			armies[0].score == high ? Phase::Victory : Phase::Defeat;
}
