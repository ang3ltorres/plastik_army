#pragma once

struct Mission;

enum class Difficulty { VeryEasy, Easy, Normal, Hard, VeryHard };
inline constexpr const char* difficulties[]{"Very easy","Easy","Normal","Hard","Very hard"};

// One state machine per unoccupied faction. All clocks are simulation ticks,
// so joining players reconstruct the same decisions from the command log.
struct Commander
{
	int nextThink{}, nextSquads{}, nextBuild{}, nextRecruit{}, nextVehicle{}, regroupUntil{}, nextTrap{};
	unsigned infantryOrders{}, vehicleOrders{}, doctrine{};
	void Update(Mission& mission, unsigned side);
};
