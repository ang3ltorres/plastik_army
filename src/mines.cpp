#include "mission.hpp"

#include <algorithm>
#include <cmath>

using simplegl::Vec3;

bool Mission::Plant(SquadMember& driver)
{
	auto* jeep = driver.tank;
	if (!jeep || jeep->kind!=VehicleKind::Jeep || !driver.Alive() || driver.Passenger() ||
		ticks<jeep->nextMine) return false;
	const auto side = unsigned(jeep->team);
	auto& army = armies[side];
	if (army.plastik<Mine::price || army.eliminated) return false;
	const auto angle = jeep->patrol.heading;
	const Vec3 rear{-std::sin(angle),0,-std::cos(angle)};
	const auto point = map.yard.Surface(driver.Position()+rear*4.2f);
	if (!map.yard.Contains(point) || !map.navigation.ClearSegment(driver.Position(),point)) return false;
	for (const auto& other : mines) if (dot(point-other.point,point-other.point)<25) return false;
	army.plastik -= Mine::price;
	jeep->nextMine = ticks+480;
	mines.push_back({point,side,1u<<side,ticks+Mine::armTicks});
	sounds.push_back({SoundEvent::Plant,point});
	return true;
}

// Detect before triggering, so a sweeper protects the squad regardless
// of roster order. At 15 checks per second a jeep travels at most 1.34 m.
void Mission::Sweep()
{
	std::erase_if(mines,[&](Mine& mine) {
		int trigger = -1;
		for (const auto& member : roster)
		{
			if (!member.Alive() || member.Passenger()) continue;
			const auto side = unsigned(member.Actor().team);
			if (side==mine.side) continue;
			const auto local = member.Position()-mine.point;
			const float squared = dot(local,local);
			if (!member.tank && member.Actor().rank==Rank::Sweeper && squared<Mine::detection*Mine::detection)
			{
				if (!mine.Visible(side))
				{
					mine.seen |= 1u<<side;
					if (side==Side())
					{
						Notify("Mine detected   /   Approach within 7 m to clear");
						sounds.push_back({SoundEvent::Detect,mine.point});
					}
				}
				if (squared<Mine::sweep*Mine::sweep)
				{
					map.Spill(mine.point,Mine::price,TeamColor(Team(mine.side)));
					if (side==Side()) Notify("Mine disarmed");
					return true;
				}
			}
			else if (ticks>=mine.armed && squared<(member.tank ? 10.f : 3.f)) trigger = int(side);
		}
		if (trigger<0) return false;
		armies[unsigned(trigger)].mineAlert = ticks+90*60;
		const auto origin = mine.point+Vec3{0,.4f,0};
		map.Spill(mine.point,Mine::price,TeamColor(Team(mine.side)));
		Splash(Team(mine.side),origin,6.f,8,11);
		map.explosions.push_back({origin,5.5f});
		return true;
	});
}

// Resolve demolition before the casualty pass. A blast can remove both an
// earlier roster slot and its pilot, regardless of who deployed first.
void Mission::Fuses()
{
	for (const auto& body : map.tanks)
	{
		auto& bot = *body.actor;
		if (!bot.Robot() || !bot.armor) continue;
		const auto at = bot.patrol.position+Vec3{0,1.45f,0};
		if (bot.fuse>1) { --bot.fuse; continue; }
		const bool explode = bot.fuse==1;
		const auto driver = std::ranges::find(roster,&bot,&SquadMember::tank);
		if (driver==roster.end() || driver->soldier->facility>=0) continue;
		const auto* pilot = driver->pilot;
		if (!explode && (pilot ? !pilot->trigger : ticks%6!=0)) continue;
		const auto side = unsigned(bot.team);

		// Measure from the closest visible wall. Vehicle routing deliberately
		// leaves room outside the footprint for the turn onto the final tile.
		std::optional<std::size_t> direct;
		float nearest = 8.f*8.f;
		for (const auto& b : buildings)
		{
			if (!b.health || b.side==int(bot.team)) continue;
			const auto delta = b.point-at;
			const float r = b.Radius();
			const auto edge = b.door ? delta+b.door->Nearest(at-b.point,b.facing) :
				Vec3{delta.x-std::clamp(delta.x,-r,r),delta.y+std::min(1.45f,b.Height()*.6f),
				delta.z-std::clamp(delta.z,-r,r)};
			const auto d2 = dot(edge,edge);
			if (d2>nearest) continue;
			// Automatic acquisition needs sight. A lit fuse and its blast
			// still resolve physically if the target leaves view.
			if (!explode && !pilot && !vision[side].Visible(b.point)) continue;
			std::optional<std::size_t> hit;
			if (map.physics.cast_ray(at,edge,&hit,bot.colliders) && hit!=b.body) continue;
			nearest = d2;
			direct = b.body;
		}
		if (!explode)
		{
			if (!pilot && !direct)
			{
				const auto close = [&](const SquadMember& enemy) {
					if (!Spotted(side,enemy) || (enemy.tank && enemy.tank->Airborne())) return false;
					const auto delta = enemy.Position()+Vec3{0,1,0}-at;
					if (dot(delta,delta)>36) return false;
					std::optional<std::size_t> hit;
					return !map.physics.cast_ray(at,delta,&hit,bot.colliders) ||
						(enemy.tank && (hit==enemy.tank->colliders[0] || hit==enemy.tank->colliders[1]));
				};
				if (std::ranges::none_of(roster,close)) continue;
			}
			bot.fuse = 18;
			sounds.push_back({SoundEvent::Plant,at});
			continue;
		}
		Splash(bot.team,at,13.f,14,16,bot.colliders);
		Strike(bot.team,direct,at,55,13.f,bot.colliders);
		bot.attacker = bot.team;
		bot.fuse = -1;
		bot.Damage(bot.armor);
	}
}
