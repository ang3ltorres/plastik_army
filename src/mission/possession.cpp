#include "../mission.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>

using simplegl::Vec3;
constexpr float pi = std::numbers::pi_v<float>;

Role Mission::PlayerRole(unsigned slot) const
{
	if (pilots.size()==1) return Role::Solo;
	const auto side = setup.teams[slot];
	if (std::popcount(Slots(side)&participants)<=1) return Role::Solo;
	return setup.Leader(side,participants)==slot ? Role::Commander : Role::Soldier;
}

bool Mission::CanReplace(const Player& player) const
{
	const auto leader = setup.Leader(unsigned(player.team),participants);
	return leader<pilots.size() && pilots[leader].get()==&player && PlayerRole(leader)==Role::Commander;
}

void Mission::LoseControl(Player& player, Vec3 point)
{
	// Infantry, gun emplacements and vehicle optics use first person.
	// Use replicated input so every peer makes the same decision.
	const auto* vehicle = player.controlled<0 ? nullptr : roster[unsigned(player.controlled)].tank;
	const bool firstPerson = !vehicle || (vehicle->Armed() && (player.buttons&Player::Aim));
	Release(player);
	if (firstPerson) player.redeployFrom = point;
	else
		for (unsigned slot=0;slot<pilots.size();++slot)
			if (pilots[slot].get()==&player && PlayerRole(slot)==Role::Soldier)
				player.redeployFrom = point;
}

void Mission::AssignSoldiers(bool opening)
{
	for (unsigned slot=0;slot<pilots.size();++slot)
	{
		auto& player = *pilots[slot];
		if (!opening && !player.redeployFrom) continue;
		const bool soldier = PlayerRole(slot)==Role::Soldier;
		const auto side = unsigned(player.team);
		const bool connected = pilots.size()==1 ? Human(side) : (participants&(1u<<slot))!=0;
		if (!connected || player.InControl() || armies[side].eliminated || (opening && !soldier))
		{
			player.redeployFrom.reset();
			continue;
		}

		// Resolve simultaneous casualties in seat order. Roster order breaks
		// distance ties and gives the opening infantry to the lobby seats.
		const auto base = side*teamSize;
		int next = -1;
		float best = std::numeric_limits<float>::max();
		for (unsigned i=base;i<base+teamSize;++i)
		{
			const auto& member = roster[i];
			if (member.pilot || !member.Alive() || member.soldier->facility>=0 || member.Passenger()) continue;
			if (opening)
			{
				if (member.tank) continue;
				next = int(i);
				break;
			}
			const auto delta = member.Position()-*player.redeployFrom;
			const float distance = dot(delta,delta);
			if (distance<best) { best = distance; next = int(i); }
		}
		if (next>=0) Take(player,next);
		// A commander without a replacement can keep managing the army.
		// Do not pull them out of RTS when a factory finishes later.
		else if (!soldier) player.redeployFrom.reset();
		// A saved base can have fewer infantry than its new field players.
		// Wait for a recruit without granting extra units or resources.
		else if (opening) player.redeployFrom = map.Home(side);
	}
}

void Mission::SetParticipants(unsigned mask)
{
	const auto previous = participants;
	participants = mask;
	if (pilots.size()>1)
		for (unsigned slot=0;slot<pilots.size();++slot)
			if (!(mask&(1u<<slot))) Release(*pilots[slot]);
	for (unsigned side=0;side<armies.size();++side)
	{
		const auto slots = Slots(side);
		if ((previous & slots) || !Human(side)) continue;
		commanders[side].raid = {};
		commanders[side].posts = {};
		commanders[side].rally = {};
		commanders[side].watch = {};
		commanders[side].contact = {};
		armies[side].supplies.runner = -1;
		// A captain inherited from the AI may still be running an assault.
		auto& captain = roster[side*teamSize];
		captain.order = {captain.Position()};
		captain.soldier->brain.velocity = {};
		if (ArmyMen::StanceFor(captain.soldier->motion).upright) captain.soldier->motion = Motion::Standing;
	}
}

// Control borrows a soldier's combat state. Only one capsule can be live at a time.
static void Transfer(ArmyMen& from, ArmyMen& to, Vec3 point)
{
	to.rank = from.rank;
	to.material = from.material;
	to.shotAge = from.shotAge;
	to.swing = from.swing;
	to.animation = from.animation;
	to.animation.replyAt = -1;
	to.pace = from.pace;
	to.rates = from.rates;
	to.glue = from.glue;
	to.health = from.health;
	to.attacker = from.attacker;
	to.inventory = from.inventory;
	to.rounds = from.rounds;
	to.magazines = from.magazines;
	to.cooldown = from.cooldown;
	to.reload = from.reload;
	to.recoil = from.recoil;
	to.equipped_weapon = from.equipped_weapon;
	to.motion = from.motion;
	to.character.set_external_position(point,ArmyMen::StanceFor(to.motion).capsule);
	if (to.health) to.character.respawn(point);
}

void Mission::Take(Player& player, int index)
{
	auto& controlled = player.controlled;
	if (player.InControl() || unsigned(index)>=roster.size() || index/teamSize!=int(player.team)) return;
	// Tab can reclaim a seated soldier that returned to command mode.
	auto& requested = roster[unsigned(index)];
	if (!requested.Alive() || requested.soldier->facility>=0) return;
	// Keep the exact vehicle seat during a takeover, even with a human gunner.
	if (requested.pilot && CanReplace(player)) Release(*requested.pilot,true);
	else if (requested.pilot && requested.tank)
		for (auto* rider : requested.tank->crew)
			if (rider && !rider->pilot) { index = int(rider-roster.data()); break; }
	if (roster[unsigned(index)].pilot || !roster[unsigned(index)].Alive() || roster[unsigned(index)].soldier->facility>=0) return;
	auto& member = roster[unsigned(index)];
	auto& unit = *member.soldier;
	const auto point = member.Position();
	member.StopRepair();
	unit.Park();
	member.LeaveWork();
	member.ammoGoal.reset();
	member.clinicGoal.reset();
	player.redeployFrom.reset();
	controlled = index;
	member.breach = {};
	// A former guard can lead their own squad during possession.
	member.order.escort = -1;
	member.pilot = &player;
	if (member.tank)
	{
		member.tank->ArrangeCrew();
		member.tank->haul = {};
		member.tank->bends.clear();
		member.tank->roadVersion = 0;
	}
	player.buttons = 0;
	player.trigger = player.reloadRequested = false;
	player.spawn = unit.spawn;
	player.mounted = member.tank != nullptr;
	Transfer(unit,player,member.tank ? Vec3{0,-120,0} : point);
	player.yaw = pi - (member.tank ? member.tank->patrol.heading + member.tank->turret_yaw : unit.heading);
	player.pitch = member.tank ? member.tank->pitch : -0.04f;
	if (member.Seat()>=2) player.yaw = pi-member.tank->patrol.heading+(member.Seat()==2 ? -pi/2 : pi/2);
	player.ClearInput();
	if (&player==&Local()) noticeTime = 0;
}

bool Mission::TakeDefense(Player& player, std::size_t index)
{
	if (player.InControl() || index>=buildings.size()) return false;
	auto& b = buildings[index];
	if (b.side!=int(player.team) || !b.Ready() || !Defense(b.type)) return false;
	if (b.gunner)
	{
		if (!CanReplace(player)) return false;
		Release(*b.gunner);
	}
	player.redeployFrom.reset();
	b.gunner = &player;
	player.defense = index;
	player.buttons = 0;
	player.trigger = player.reloadRequested = false;
	player.yaw = std::remainder(float(b.facing+1)*pi*.5f-b.gun.yaw,2*pi);
	player.pitch = std::clamp(b.gun.pitch,-1.45f,1.45f);
	if (&player==&Local()) noticeTime = 0;
	return true;
}

void Mission::Release(Player& player, bool replacing)
{
	if (player.defense)
	{
		buildings[*player.defense].gunner = nullptr;
		player.defense.reset();
		player.buttons = 0;
		player.trigger = false;
		return;
	}
	auto& controlled = player.controlled;
	if (controlled<0) return;
	auto& member = roster[unsigned(controlled)];
	auto& unit = *member.soldier;
	const auto point = Position(controlled);
	member.pilot = nullptr;
	Transfer(player,unit,player.character.feet());
	// Map::Step creates ragdolls after automatic possession. Leave the fall
	// with this body so the next unit cannot change its rank or salvage.
	if (player.fallen)
	{
		unit.fallen = player.fallen;
		unit.lastHit = player.lastHit;
		player.fallen.reset();
		player.lastHit = {};
	}
	unit.heading = pi-player.yaw;
	unit.brain = {};
	if (member.tank)
	{
		unit.Park();
		if (!replacing && member.tank->armor) member.tank->ArrangeCrew();
		if (member.tank->Collector() && unit.facility<0) member.tank->haul = {.returning=member.tank->cargo==Tank::capacity};
		if (!member.Passenger())
		{
			member.tank->patrol.target = point;
			if (!replacing && !member.tank->drive.flying) member.tank->drive.Stop();
		}
	}
	else unit.parked = false;
	// Possession can end between navigation cells. Never move a unit just
	// to align it with the grid when control returns to the commander.
	if (unit.health) member.order = {point};
	player.mounted = true;
	player.character.set_external_position({0,-120,0});
	player.ClearInput();
	controlled = -1;
}
