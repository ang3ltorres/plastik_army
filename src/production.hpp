#pragma once

#include "mission.hpp"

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
	simplegl::Rect Box(int index, float width) const;
	int Pick(simplegl::Vec2 cursor, float width) const;
	static constexpr int capacity = int(Rank::Sarge)+1+int(std::size(fleet));
	std::array<ProductionCard,capacity> cards{};
	std::array<unsigned,4> buildings{};
	int count{};
	unsigned queued{}, active{};
};
