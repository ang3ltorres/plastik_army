// Offline comparison with a locally extracted PC installation. Use the
// real gates and prices so an accidental change in production is visible.
#include "mission.hpp"

#include <cstdio>

template<class Predicate>
static void Gates(Predicate available)
{
	// Zero means the factory is absent. Test losing a prerequisite even
	// when the team has already upgraded its other buildings.
	Force army;
	const auto set = [&](Facility type, int level) {
		auto& site = army.Site(type);
		site.built = level>0;
		site.level = level;
	};
	for (int hq=1;hq<=3;++hq)
		for (int barracks=0;barracks<=2;++barracks)
			for (int garage=0;garage<=2;++garage)
			{
				set(Facility::HQ,hq);
				set(Facility::Barracks,barracks);
				set(Facility::Garage,garage);
				// Helicopters retain the Super garage prerequisite. Their
				// actual production line in Conquest is the airfield.
				set(Facility::Airfield,1);
				std::putchar(available(army) ? '1' : '0');
			}
	std::putchar('\n');
}

static void StructurePrice(const char* item, Structure type)
{
	const auto spec = BlueprintFor(type);
	std::printf("%s %d %d %d ",item,spec.plastik,spec.energy,spec.seconds);
	Gates([&](Force& army) { return !army.Requirement(type); });
}

static void Order(const char* item, Recruitment order)
{
	std::printf("%s %d %d %d ",item,order.Cost(),order.Energy(),order.Seconds());
	Gates([&](Force& army) { return army.Site(order.Site()).Offers(order) && !army.Requirement(order); });
}

int main()
{
	StructurePrice("hq1",Structure::HQ);
	StructurePrice("resourcedepot",Structure::Depot);
	StructurePrice("barracks1",Structure::Barracks);
	StructurePrice("garage1",Structure::Garage);
	StructurePrice("guardtower",Structure::Tower);
	StructurePrice("aagun",Structure::Turret);
	StructurePrice("pillbox",Structure::Pillbox);
	StructurePrice("bwpost",Structure::WirePost);
	Order("hq2",Recruitment::HQ(2));
	Order("hq3",Recruitment::HQ(3));
	Order("barracks2",{.upgrade=true});
	Order("garage2",{.upgrade=true,.upgradeSite=Facility::Garage});
	for (unsigned i=0;i<unsigned(Rank::Scorch);++i) Order(Spec(Rank(i)).asset,{.rank=Rank(i)});
	Order("radio",{.rank=Rank::Radio});
	Order("minejeep",{VehicleKind::Jeep});
	Order("chopper",{VehicleKind::Huey});
	Order("tank",{VehicleKind::Tank});
	Order("bulldozer",{VehicleKind::Bulldozer});
	Order("dumptruck",{VehicleKind::Truck});
	Order("medicjeep",{VehicleKind::Medic});
	Order("halftrack",{VehicleKind::Halftrack});
	Order("dumdum",{VehicleKind::Dumdum});

	// Power, trap and landing costs have separate deployment conditions.
	const auto& landing = Spec(Rank::Paratrooper);
	std::printf("paratrooper %d 0 %d -\n",landing.price,landing.seconds);
	const char* powers[]{"paratroopers","magnifyingglass","bombingrun"};
	static_assert(std::size(powers)==std::size(radioPowers));
	for (unsigned i=0;i<std::size(powers);++i)
	{
		const auto spec = radioPowers[i];
		std::printf("%s %d %d %d -\n",powers[i],spec.plastik,spec.energy,spec.seconds);
	}
	const char* mines[]{"mine","gluebomb","thumbtacks"};
	static_assert(std::size(mines)==std::size(traps));
	for (unsigned i=0;i<std::size(mines);++i)
		std::printf("%s %d %d %d -\n",mines[i],traps[i].plastik,traps[i].energy,Mine::armTicks/60);
	std::printf("capacity %d\n",Tank::capacity);
	for (const auto& map : battlefields)
		std::printf("map %s %d %d\n",map.asset,map.plastik,map.energy);
}
