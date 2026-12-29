#pragma once

#include "mission.hpp"

// The chart and squad controls occupy the right side of the command tray.
inline constexpr float chartSpace = 176;
simplegl::Rect BuildBox(int index, float width);
int PickBuild(simplegl::Vec2 cursor, float width);
simplegl::Rect ActionBox(int count, int index, float width);
int PickAction(int count, simplegl::Vec2 cursor, float width);

struct BuildCard
{
	const char* label;
	int action;
	std::optional<Structure> type{};
	int Price() const { return type ? Cost(*type) : 0; }
};

inline constexpr int repairButton = 16;
inline constexpr BuildCard buildMenu[]{
	{"G Depot",0,Structure::Depot}, {"T Clinic",1,Structure::Clinic}, {"E Ammo",15,Structure::AmmoTent},
	{"V Garage",6,Structure::Garage}, {"Y Airfield",7,Structure::Airfield},
	{"N Barracks",8,Structure::Barracks}, {"F Repair",repairButton},
	{"U AA gun",9,Structure::Turret}, {"I Tower",11,Structure::Tower},
	{"O Pillbox",12,Structure::Pillbox}, {"L Wall",13,Structure::Wall}, {"B Door",17,Structure::Door},
	{"K Radar",18,Structure::Radar}, {"Ctrl L Wire",19,Structure::WirePost}, {"Tab Drive",5}
};

struct ProductionCard
{
	Recruitment order;
	unsigned eligible{}, queued{}, active{};
	float progress{};
};

// One card per order code, even when several buildings can produce it.
struct ProductionMenu
{
	explicit ProductionMenu(std::span<const ProductionSite* const> sites);
	simplegl::Rect Box(int index, float width) const { return ActionBox(count,index,width); }
	int Pick(simplegl::Vec2 cursor, float width) const { return PickAction(count,cursor,width); }
	static constexpr int capacity = int(Rank::Sarge)+3+int(std::size(fleet));
	std::array<ProductionCard,capacity> cards{};
	std::array<unsigned,4> buildings{};
	int count{};
	unsigned queued{}, active{};
};
