#pragma once

#include <cstdint>

struct Mission;

enum class Difficulty { VeryEasy, Easy, Normal, Hard, VeryHard };
inline constexpr const char* difficulties[]{"Very easy","Easy","Normal","Hard","Very hard"};

// One state machine per unoccupied faction. All clocks are simulation ticks,
// so joining players reconstruct the same decisions from the command log.
struct Commander
{
	struct Raid
	{
		std::uint64_t units{};
		int enemy = -1, gather{}, end{}, next{};
	} raid;
	int nextThink{}, nextSquads{}, nextBuild{}, nextRecruit{}, nextVehicle{}, regroupUntil{}, nextTrap{}, nextSurvey{};
	int supplyReserve{}; // Also applies between decisions, while dozers spend on repairs.
	unsigned infantryOrders{}, vehicleOrders{}, doctrine{};
	unsigned OpeningTarget(unsigned side) const
	{
		constexpr unsigned clockwise[]{3,2,0,1};
		return clockwise[side]^((doctrine+side)&1);
	}
	void Update(Mission& mission, unsigned side);
};
