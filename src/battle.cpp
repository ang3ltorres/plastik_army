#include "map.hpp"
#include "object.hpp"

#include <cmath>

using simplegl::Vec3;
using Task = Agent::Task;

static float DistanceSquared(Vec3 a, Vec3 b)
{
	return simplegl::dot(a-b, a-b);
}

void Flag::Update(float, std::minstd_rand&)
{
	if (carrier && !carrier->Active()) carrier = nullptr;
	raised = carrier != nullptr;
	position = carrier ? carrier->character.feet() : home;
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
	for (auto* unit : units)
	{
		auto& agent = unit->brain;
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
			agent.velocity = (path.position-feet)*0.8f;
			unit->heading = std::atan2(agent.velocity.x,agent.velocity.z);
			unit->motion = Motion::Walking;
			continue;
		}

		auto& home = *flags[static_cast<std::size_t>(unit->team)];
		// When another runner has already taken a flag, pick an available base.
		for (int attempt = 0; attempt < 4; ++attempt)
		{
			const auto* candidate = flags[static_cast<std::size_t>(unit->objective)];
			if (candidate->team != unit->team && (!candidate->carrier || candidate->carrier == unit)) break;
			unit->objective = (unit->objective+1)%4;
		}
		auto& flag = *flags[static_cast<std::size_t>(unit->objective)];
		if (!flag.carrier && DistanceSquared(feet,flag.home) < 1.5f) flag.carrier = unit;
		if (flag.carrier == unit && DistanceSquared(feet,home.home) < 1.5f)
		{
			++home.score;
			flag.carrier = nullptr;
			do unit->objective = (unit->objective+1)%4;
			while (unit->objective == static_cast<int>(unit->team));
		}
		agent.task = flag.carrier == unit ? Task::Deliver : Task::Seek;
		const auto goal = agent.task == Task::Deliver ? home.home : flag.home;
		agent.Navigate(navigation, feet, goal, agent.task == Task::Deliver ? 9.f : 7.f);
		if (unit->character.on_platform()) agent.velocity = {};
		unit->motion = agent.velocity == Vec3{} ? Motion::Standing : Motion::Running;
		if (agent.velocity != Vec3{}) unit->heading = std::atan2(agent.velocity.x, agent.velocity.z);

		// Aim independently of the route. Keep carrying the flag while under fire.
		if (agent.cooldown > 0) continue;
		const Vec3 eye = feet + Vec3{0,1.32f,0};
		const Vec3 forward{std::sin(unit->heading),0,std::cos(unit->heading)};
		float best = agent.range * agent.range;
		Vec3 aim{};
		const auto consider = [&](Target target) {
			if (target.team == unit->team) return;
			const float distance = DistanceSquared(eye,target.chest);
			if (distance >= best || !agent.CanSee(physics,eye,forward,target.chest)) return;
			for (const auto& barrel : barrels)
				if (barrel.actor->ShotIntersection(eye,target.chest-eye)) return;
			best = distance;
			aim = target.chest-eye;
		};
		for (const auto* other : units)
			if (other->Active()) consider({other->team,other->character.feet()+Vec3{0,1,0}});
		for (const auto target : players) consider(target);
		if (aim != Vec3{})
		{
			unit->heading = std::atan2(aim.x,aim.z);
			shots.push_back({eye, aim*(1.f/std::sqrt(best)), unit->team});
			agent.cooldown = 0.8f;
		}
	}
}
