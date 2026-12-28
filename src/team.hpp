#pragma once

#include <simplegl/simplegl.hpp>
#include <array>

// Applied only to locomotion and the cooldown between rounds. Reloading,
// construction, melee and medical timers always use the simulation clock.
struct UnitRates
{
	float move = 1, fire = 1;
};

enum class Team { Green, Tan, Blue, Gray };
// Bit zero is reserved for solid terrain on the navigation grid.
constexpr unsigned Access(Team team) { return 2u<<unsigned(team); }
// Indexed by team ID, in the same order on every peer.
using BaseTeams = std::array<Team, 4>;
inline constexpr BaseTeams default_teams{Team::Green, Team::Tan, Team::Blue, Team::Gray};
inline constexpr simplegl::Color energyColor{96,228,255};
inline constexpr std::array teamNames{"Green","Tan","Blue","Gray"};
inline constexpr std::array hudTeams{
	simplegl::Color{143,240,126}, simplegl::Color{255,155,83},
	simplegl::Color{114,190,255}, simplegl::Color{212,209,217}
};
inline constexpr std::array team_colors{
	simplegl::Color{8,156,14}, simplegl::Color{215,166,99},
	simplegl::Color{6,100,206}, simplegl::Color{155,155,155}
};

constexpr simplegl::Color TeamColor(Team team)
{
	return team_colors[static_cast<std::size_t>(team)];
}
