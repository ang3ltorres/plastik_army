#include "map.hpp"
#include "object.hpp"

#include <algorithm>
#include <cmath>

using simplegl::Vec3;
using Task = Agent::Task;

static float DistanceSquared(Vec3 a, Vec3 b)
{
	return simplegl::dot(a-b, a-b);
}

void Map::UpdateFlags(std::span<const Target> players)
{
	// Only active infantry can carry a flag. Losing the carrier returns it home.
	for (auto* flag : flags) flag->raised = false;
	const auto touch = [&](std::size_t id, Team team, Vec3 feet) {
		auto& base = *flags[static_cast<std::size_t>(team)];
		for (auto* flag : flags)
		{
			if (flag->carrier != id) continue;
			if (DistanceSquared(feet,base.home) < 1.5f) ++base.score;
			else flag->raised = true;
			flag->position = feet;
			return;
		}
		for (auto* flag : flags)
		{
			if (flag->team == team || flag->carrier || DistanceSquared(feet,flag->home) >= 1.5f) continue;
			flag->carrier = id;
			flag->position = feet;
			flag->raised = true;
			return;
		}
	};
	for (std::size_t i = 0; i < units.size(); ++i)
		if (units[i]->Active()) touch(i,units[i]->team,units[i]->character.feet());
	for (const auto& player : players) touch(units.size()+player.slot,player.team,player.feet);
	for (auto* flag : flags)
	{
		if (flag->raised) continue;
		flag->carrier.reset();
		flag->position = flag->home;
	}
}

void Flag::SetNetworkPose(const ActorPose& pose)
{
	position = pose.position;
	raised = pose.phase > 0.5f;
	score = static_cast<std::uint8_t>(pose.state);
}

void Flag::Draw(const DrawContext& context) const
{
	const auto pole = simplegl::translation(position + Vec3{0, raised ? 1.f : 0.f, 0});
	const float height = raised ? 1.6f : 3.f;
	context.DrawMesh(cube, pole * simplegl::scaling({0.06f,height,0.06f}), {170,170,170});
	context.DrawMesh(cube, pole * simplegl::translation({0.53f,height-0.65f,0})
		* simplegl::scaling({1.06f,0.65f,0.05f}), TeamColor(team));
}

void Map::Think(float seconds, std::span<const Target> players)
{
	shots.clear();
	UpdateFlags(players);
	// The same visibility test serves both infantry and occupied turrets.
	const auto acquire = [&](const ArmyMen& shooter, const Agent& agent, Vec3 eye, Vec3 forward) {
		float best = agent.range * agent.range;
		Vec3 aim{};
		const auto consider = [&](Team team, Vec3 chest) {
			if (team == shooter.team) return;
			const float distance = DistanceSquared(eye,chest);
			if (distance >= best || !agent.CanSee(physics,eye,forward,chest)) return;
			for (const auto& barrel : barrels)
				if (barrel.actor->ShotIntersection(eye,chest-eye)) return;
			best = distance;
			aim = chest-eye;
		};
		for (const auto* other : units)
		{
			if (!other->Active()) continue;
			const float height = ArmyMen::StanceFor(other->motion).capsule.height;
			consider(other->team,other->character.feet()+Vec3{0,height*0.55f,0});
		}
		for (const auto& target : players) consider(target.team,target.chest);
		return aim;
	};
	for (auto& body : tanks)
	{
		auto& vehicle = *body.actor;
		auto* bot = vehicle.ai_gunner;
		if (!bot || !vehicle.armor || vehicle.cooldown > 0 || vehicle.reload > 0) continue;
		const auto shot = vehicle.Shell();
		const auto aim = acquire(*bot,bot->brain,shot.origin,shot.direction);
		if (aim == Vec3{}) continue;
		const auto delta = shot.origin + aim - (vehicle.patrol.position + Vec3{0,2.5f,0});
		const float pitch = std::atan2(delta.y,std::hypot(delta.x,delta.z));
		if (const auto shell = vehicle.AimCannon(std::atan2(delta.x,delta.z),pitch,true,false))
			shots.push_back(*shell);
	}
	const float walk_speed = ArmyMen::StanceFor(Motion::Walking).move_speed;
	for (std::size_t id = 0; id < units.size(); ++id)
	{
		auto* unit = units[id];
		auto& agent = unit->brain;
		if (agent.task == Task::Drive && !unit->assignment) continue;
		agent.cooldown -= seconds;
		agent.decision_time -= seconds;
		if (agent.decision_time > 0 || agent.task == Task::Recover) continue;
		agent.decision_time = 0.1f;
		const auto feet = unit->character.feet();
		if (auto* vehicle = unit->assignment)
		{
			auto& path = vehicle->patrol;
			if (vehicle->human_driver)
			{
				unit->assignment = nullptr;
				unit->objective = (int(unit->team)+1)%4;
				agent.task = Task::Seek;
				agent.velocity = {};
				unit->motion = Motion::Standing;
				continue;
			}
			if (!vehicle->driver && vehicle->armor && DistanceSquared(feet,path.position) <= 3.f*3.f)
			{
				vehicle->driver = unit;
				agent.task = Task::Drive;
			}
			if (vehicle->driver == unit)
			{
				// The driver gives the next order. An empty tank never steers itself.
				if (path.position == path.target)
					path.target = path.position == path.start ? path.end : path.start;
				continue;
			}
			agent.task = Task::Board;

			// Board from the side before the vehicle starts moving.
			auto approach = path.position - feet;
			approach.y = 0;
			const float distance = std::sqrt(simplegl::dot(approach,approach));
			agent.velocity = approach * (walk_speed / std::max(distance, 0.1f));
			unit->heading = std::atan2(agent.velocity.x,agent.velocity.z);
			unit->motion = distance > 0 ? Motion::Walking : Motion::Standing;
			continue;
		}

		auto& home = *flags[static_cast<std::size_t>(unit->team)];
		agent.task = Task::Seek;
		for (auto* carried : flags)
			if (carried->carrier == id) agent.task = Task::Deliver;
		// Avoid chasing a flag which another runner has already picked up.
		for (std::size_t attempt = 0; attempt < flags.size(); ++attempt)
		{
			const auto* candidate = flags[static_cast<std::size_t>(unit->objective)];
			if (candidate->team != unit->team && !candidate->carrier) break;
			unit->objective = (unit->objective+1)%int(flags.size());
		}
		auto& flag = *flags[static_cast<std::size_t>(unit->objective)];
		const auto goal = agent.task == Task::Deliver ? home.home : flag.home;
		// Walk through base areas and while firing. Carriers sprint all the way home.
		const bool carrying = agent.task == Task::Deliver;
		const bool near_base = DistanceSquared(feet, home.home) < 8.f*8.f ||
			DistanceSquared(feet, goal) < 12.f*12.f;
		// Hold the slower gait across the next firing decision to avoid a one-tick sprint.
		const bool walk = !carrying && (near_base || agent.cooldown > -0.2f);
		// Take a lower firing stance between bursts, subject to Jolt clearance.
		const bool brace = !carrying && agent.cooldown > -0.2f && agent.stalled == 0;
		const Motion gait = brace ? (id%2 ? Motion::Crouch : Motion::Prone)
			: walk ? Motion::Walking : Motion::Running;
		if (gait != unit->motion && !unit->TrySetMotion(gait))
		{
			agent.velocity = {};
			continue;
		}
		agent.Navigate(navigation, feet, goal, ArmyMen::StanceFor(gait).move_speed);
		if (unit->character.on_platform()) agent.velocity = {};
		if (agent.velocity == Vec3{} && !brace) unit->motion = Motion::Standing;
		else
		{
			unit->motion = gait;
			unit->heading = std::atan2(agent.velocity.x, agent.velocity.z);
		}

		// Aim independently of the route. Keep carrying the flag while under fire.
		if (agent.cooldown > 0) continue;
		const Vec3 eye = feet + Vec3{0, ArmyMen::StanceFor(unit->motion).eye_height, 0};
		const Vec3 forward{std::sin(unit->heading),0,std::cos(unit->heading)};
		const Vec3 aim = acquire(*unit,agent,eye,forward);
		if (aim != Vec3{})
		{
			unit->heading = std::atan2(aim.x,aim.z);
			if (const auto shot = unit->FireRifle(eye, aim, walk, rifle_random))
			{
				shots.push_back(*shot);
				// Short bursts give the rifle time to settle between engagements.
				agent.cooldown = unit->rounds % 3 == 0 ? 0.55f : 0.f;
			}
		}
	}
}
