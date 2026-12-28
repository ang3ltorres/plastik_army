#pragma once

#include "mission.hpp"

#include <limits>

// Both the planner and live trucks must agree on the last few meters of
// each trip. Distances on the vehicle grid count steps, lane length is in m.
inline constexpr float loadingReach = 7.5f;
inline constexpr int anyRoute = std::numeric_limits<NavigationGrid::Distance>::max()-1;
struct DepotRoute
{
	simplegl::Vec3 entry, exit;
	float length;
};

NavigationGrid& RecoveryRoads(Mission& m, Team team);
std::optional<simplegl::Vec3> LoadingBay(NavigationGrid& grid, simplegl::Vec3 from,
	Pickup target, unsigned pass, int hops = anyRoute);
std::optional<DepotRoute> DepotLane(NavigationGrid& grid, const NavigationGrid& ground,
	const Building& depot, simplegl::Vec3 from);
bool GiveWayAtRamp(Mission& mission, SquadMember& driver, const Building& depot);

// Positive IDs index map props. Wrecks have stable negative IDs even while
// neighboring stains merge. Iterate in the same order for tied choices.
template<class Visit>
void ForEachPickup(const Mission& m, unsigned side, Visit visit)
{
	for (unsigned i=0;i<m.map.yard.resources.size();++i)
	{
		const auto toy = m.KnownStock(side,int(i)+1);
		if (toy.amount) visit(toy);
	}
	// Another truck may already have taken the last unit this tick.
	const auto& sight = m.vision[side];
	for (const auto& scrap : m.map.deposits)
		if (sight.Visible(scrap.origin)) visit(Pickup{scrap.scrapId,scrap.worth,scrap.origin,{},scrap.kind});
	for (const auto& scrap : sight.salvage)
		if (!sight.Visible(scrap.origin)) visit(Pickup{scrap.scrapId,scrap.worth,scrap.origin,{},scrap.kind});
}
