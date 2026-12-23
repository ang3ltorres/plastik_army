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
	if (!Yard::Contains(point) || !map.navigation.ClearSegment(driver.Position(),point)) return false;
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
