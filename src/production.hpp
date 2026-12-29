#pragma once

#include "mission.hpp"

#include <variant>

// The chart and squad controls occupy the right side of the command tray.
inline constexpr float chartSpace = 176;
simplegl::Rect BuildBox(int index, float width);
int PickBuild(simplegl::Vec2 cursor, float width);
simplegl::Rect ActionBox(int count, int index, float width);
int PickAction(int count, simplegl::Vec2 cursor, float width);

// Both shortcuts and the touch tray choose either a concrete blueprint
// or an immediate action. Card order has no effect on the command.
enum class BuilderTool { AutoRepair, Drive };
using BuildChoice = std::variant<Structure,BuilderTool>;

struct BuildCard
{
	const char* label;
	BuildChoice action;
	const Structure* Blueprint() const { return std::get_if<Structure>(&action); }
};

inline constexpr BuildCard buildMenu[]{
	{"G Depot",Structure::Depot}, {"T Clinic",Structure::Clinic}, {"E Ammo",Structure::AmmoTent},
	{"V Garage",Structure::Garage}, {"Y Airfield",Structure::Airfield},
	{"N Barracks",Structure::Barracks}, {"F Repair",BuilderTool::AutoRepair},
	{"U AA gun",Structure::Turret}, {"I Tower",Structure::Tower},
	{"O Pillbox",Structure::Pillbox}, {"L Wall",Structure::Wall}, {"B Door",Structure::Door},
	{"K Radar",Structure::Radar}, {"Ctrl L Wire",Structure::WirePost}, {"Tab Drive",BuilderTool::Drive}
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
