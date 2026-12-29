#pragma once

// The army list and LAN roster are different things. Larger maps get the
// extra space below the seats that normally contains the desktop hints.
struct LobbyRows
{
	LobbyRows(unsigned count, bool online) :
		army(count>4 ? (online ? 272.f : 312.f)/float(count) : 48.f),
		heading(count>4 ? (online ? 363.f : 405.f) : 296.f),
		seats(heading+30),
		player(count>4 ? 40.f : 47.f) {}

	static constexpr float top = 90;
	float army, heading, seats, player;

	float ArmyY(unsigned index) const { return top+float(index)*army; }
	float SeatY(unsigned index) const { return seats+float(index%4)*player; }
	float DifficultyY() const { return seats+80; }
};
