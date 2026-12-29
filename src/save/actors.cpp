#include "archive.hpp"

namespace savegame
{
static void Suspension(Archive& a, Tank& tank)
{
	bool active = bool(tank.mount);
	a(active);
	if (!active) return;
	if (a.reading) tank.MountSuspension();
	auto& mount = *tank.mount;
	auto state = a.reading ? simplegl::RigidMotion{} : mount.spring.capture();
	a(mount.previous,mount.current,state.pose,state.velocity,state.spin,state.active);
	if (a.reading) mount.spring.restore(state);
}

static void VehicleState(Archive& a, Tank& t)
{
	auto& p = t.patrol;
	a(p.previous,p.position,p.target,p.start,p.routeGoal,p.speed,p.turn_speed,p.previous_heading,p.heading);
	if (t.kind==VehicleKind::Plane)
	{
		auto& f = t.fighter;
		a(f.speed,f.breakTicks,f.recovery,f.intercept);
		Require(f.speed>=0 && f.speed<=80 && f.breakTicks>=0 && f.breakTicks<=180 &&
			f.recovery>=-1 && f.recovery<=1);
	}
	else if (!t.Airborne())
	{
		auto& d = t.drive;
		a(d.speed,d.turn,d.vertical,d.charge,d.flying,d.boosting,d.depleted);
		Require(std::abs(d.speed)<=40 && std::abs(d.turn)<=6 && std::abs(d.vertical)<=128 &&
			d.charge>=0 && d.charge<=GroundDrive::full);
	}
	a(t.slope,t.previousSlope,t.roll,t.previousRoll,t.steering,t.previousSteering,
		t.phase,t.previousPhase,t.moving,t.previousMoving,t.glue,t.rates,
		t.cargo,t.nextMine,t.fuse,t.cargoKind,t.tipping,t.previousTipping);
	auto& h = t.haul;
	a(h.source,h.assigned,h.stop,h.progress,h.retry,h.escort,h.avoid,h.avoidUntil,h.lastArmor,
		h.routeVersion,h.automatic,h.returning,h.beam,h.entry,h.exit,h.salvageBase,h.outpost);
	a.Vector(h.course,65536);
	a(t.roadVersion,t.trafficSample);
	a.Vector(t.bends,65536);
	a(t.aidPoint,t.aidUntil,t.attacker,t.armor,t.shells,t.magazines,t.reload,t.cooldown,
		t.previousCooldown,t.pitch,t.previousPitch,t.turret_yaw,t.previous_yaw);
	Require(t.cargo>=0 && t.cargo<=Tank::capacity && t.armor>=0 && t.armor<=t.spec.armor);
	Suspension(a,t);
}

void Vehicles(Archive& a, Mission& m, Colliders& bodies)
{
	auto& map = m.map;
	const unsigned count = a.Count(map.tanks.size(),8192,sizeof(Tank));
	for (unsigned i=0;i<count;++i)
	{
		VehicleKind kind{};
		Team team{};
		simplegl::Vec3 start;
		if (!a.reading)
		{
			const auto& t = *map.tanks[i].actor;
			kind = t.kind;
			team = t.team;
			start = t.patrol.position;
		}
		a(team,kind,start);
		Require(unsigned(team)<m.armies.size());
		if (a.reading) map.SpawnVehicle(team,kind,start);
		auto& body = map.tanks[i];
		auto& tank = *body.actor;
		VehicleState(a,tank);
		for (auto& id : tank.colliders)
		{
			const auto current = id;
			auto pose = a.reading ? simplegl::Mat4{} : map.physics.kinematic_pose(id);
			a(id,pose);
			if (a.reading)
			{
				bodies.Add(current,id);
				map.physics.set_kinematic_pose(current,pose);
			}
		}
		if (a.reading)
		{
			body.hull = tank.colliders[0];
			body.turret = tank.colliders[1];
		}
	}
}

static void Soldier(Archive& a, ArmyMen& u)
{
	a(u.team,u.rank,u.attacker,u.motion,u.spawn,u.health,u.material,u.equipped_weapon,
		u.rounds,u.magazines,u.shotAge,u.reload,u.cooldown,u.recoil,u.jump_requested,
		u.swing.age,u.swing.hit,u.swing.second,u.glue,u.rates,u.pace,u.fallen,u.lastHit);
	Require(unsigned(u.equipped_weapon)<std::size(arsenal) && u.health>=0 && u.health<=u.MaxHealth());
	for (auto& ammo : u.inventory) a(ammo.rounds,ammo.magazines);
	auto& anim = u.animation;
	a(anim.current,anim.previous,anim.changed,anim.previousChanged,anim.phase_offset,anim.aimChanged,
		anim.hitAt,anim.hitDirection,anim.aiming,anim.replyAt,anim.reply);
	auto c = a.reading ? simplegl::CharacterMotion{} : u.character.capture();
	a(c.spawn,c.previous,c.position,c.velocity,c.pending,c.capsule.height,c.capsule.radius,c.groups,c.jump,c.external,
		c.support,c.support_velocity,c.platform,c.on_body);
	a.ListOf(c.contacts,512,[&](simplegl::CharacterMotion::Contact& plane) {
		a(plane.normal,plane.surface_normal,plane.obstacle);
	});
	if (a.reading) u.character.restore(c);
}

static void Orders(Archive& a, SquadMember& unit)
{
	auto& o = unit.order;
	a(o.goal,o.anchor,o.focus,o.patrol,o.commanded,o.yieldPoint,o.yieldUntil,o.structure,o.approach,
		o.returnApproach,o.escort,o.repair,o.hold,o.attackMove,o.escortSlot,o.throttle,o.clearing);
	a.ListOf(o.waypoints,Order::maxWaypoints,[&](Order::Waypoint& w){ a(w.goal,w.approach,w.attackMove); });
	a(unit.work,unit.autoRepair,unit.ammoGoal,unit.clinicGoal,unit.boardGoal,
		unit.breach.barrier,unit.breach.approach,unit.breach.retry,unit.breach.version,unit.refillUntil);
	a.Vector(unit.buildQueue,65536);
}

void Actors(Archive& a, Mission& m, const SaveInfo& info)
{
	// A remote dozer occupies a roster slot without a crew. Other vehicles
	// also need the seat number so a gunner never turns into the driver.
	std::unordered_map<const Tank*,unsigned> ids;
	if (!a.reading)
		for (unsigned i=0;i<m.map.tanks.size();++i) ids.emplace(m.map.tanks[i].actor,i);
	for (unsigned i=0;i<m.roster.size();++i)
	{
		auto& unit = m.roster[i];
		a(unit.enlisted,unit.selected,unit.groups,unit.automaticGroup);
		Require(!(unit.groups & ~(numberedGroups | 128u)));
		auto& soldier = *unit.soldier;
		Soldier(a,soldier);
		Require(unsigned(soldier.team)==i/Mission::teamSize);
		auto& b = soldier.brain;
		a(soldier.parked,soldier.heading,soldier.facility,b.velocity,b.cooldown,b.last_position,b.waypoint,
			b.goal,b.moving,b.sidestep,b.version,b.facing,b.turning,b.aiming,b.stalled,b.jump);
		Orders(a,unit);
		if (soldier.facility>=0) Require(unsigned(soldier.facility)<m.buildings.size());
		int id = unit.tank ? int(ids.at(unit.tank)) : -1;
		a(id);
		if (id<0) continue;
		Require(unsigned(id)<m.map.tanks.size());
		if (a.reading) unit.tank = m.map.tanks[unsigned(id)].actor;
		Require(unit.tank->team==soldier.team);
		if (unit.tank->Remote()) continue;
		unsigned seat = a.reading ? 0 : unit.Seat();
		a(seat);
		Require(seat<unit.tank->Seats());
		if (a.reading)
		{
			Require(!unit.tank->crew[seat]);
			unit.tank->crew[seat] = &unit;
		}
	}

	// Decode the old seats first, including the active capsule and borrowed
	// inventory. A new lobby hands the body back before assigning new seats.
	const unsigned seats = info.lan ? Multiplayer::capacity : 1;
	if (a.reading) m.CreatePilots(seats);
	for (unsigned slot=0;slot<seats;++slot)
	{
		auto& pilot = *m.pilots[slot];
		Soldier(a,pilot);
		a(pilot.mounted,pilot.controlled,pilot.redeployFrom,pilot.defense,pilot.buttons,pilot.trigger,
			pilot.reloadRequested,pilot.walk_velocity,pilot.breath,pilot.stride,pilot.yaw,pilot.pitch);
		Require(Player::ValidButtons(pilot.buttons) && unsigned(pilot.team)<m.armies.size() &&
			!(pilot.defense && pilot.controlled>=0));
		if (!a.reading) continue;
		if (pilot.controlled>=0)
		{
			Require(unsigned(pilot.controlled)<m.roster.size());
			auto& unit = m.roster[unsigned(pilot.controlled)];
			Require(unit.enlisted && !unit.pilot && unit.soldier->team==pilot.team);
			unit.pilot = &pilot;
		}
		if (pilot.defense)
		{
			Require(*pilot.defense<m.buildings.size());
			auto& gun = m.buildings[*pilot.defense];
			Require(!gun.gunner && gun.side==int(pilot.team) && Defense(gun.type));
			gun.gunner = &pilot;
		}
	}
}
}
