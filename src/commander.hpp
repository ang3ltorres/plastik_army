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
		int strength{}, initialHealth{};
	} raid;
	struct Rally
	{
		int minimum{}, until{}, failures{}, enemy = -1;
		int road = -1; // Last approach via a fallen base. Negative means direct.
		bool Active(int ticks) const { return ticks<until; }
	} rally;
	struct Watch
	{
		int holdUntil{}, coverUntil{};
		unsigned flank{};
		bool air{};
		bool Holding(int ticks) const { return ticks<holdUntil; }
		bool Recent(int ticks) const { return ticks<coverUntil; }
	} watch;
	int nextThink{}, nextSquads{}, nextBuild{}, nextRecruit{}, nextVehicle{}, nextTrap{}, nextSurvey{};
	int supplyReserve{}; // Also applies between decisions, while dozers spend on repairs.
	unsigned infantryOrders{}, vehicleOrders{}, doctrine{};
	unsigned OpeningTarget(unsigned side) const
	{
		constexpr unsigned clockwise[]{3,2,0,1};
		return clockwise[side]^((doctrine+side)&1);
	}
	void UnderAttack(int ticks, unsigned flank, bool aircraft);
	void Update(Mission& mission, unsigned side);
};
