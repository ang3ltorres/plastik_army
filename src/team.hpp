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
struct UniformColor
{
	const char* name;
	simplegl::Color model, label;
};
inline constexpr UniformColor armyPaints[]{
	{"Green",{8,156,14},{143,240,126}}, {"Tan",{215,149,63},{255,171,85}},
	{"Blue",{6,100,206},{114,190,255}}, {"Gray",{155,155,155},{212,209,217}},
	{"Red",{202,36,28},{255,117,106}}, {"Yellow",{228,199,10},{255,234,79}},
	{"Olive",{122,151,27},{192,216,90}}, {"Teal",{0,159,167},{78,232,227}},
	{"Purple",{147,68,181},{219,154,255}}
};

// One world is rendered at a time. Apply the match palette before loading
// its meshes. The menu reads the immutable swatches even after a rematch.
inline std::array teamNames{"Green","Tan","Blue","Gray"};
inline std::array<simplegl::Color,4> hudTeams{}, team_colors{};
inline void SetUniforms(const std::array<unsigned,4>& colors)
{
	for (unsigned i=0;i<colors.size();++i)
	{
		const auto& paint = armyPaints[colors[i]];
		teamNames[i] = paint.name;
		hudTeams[i] = paint.label;
		team_colors[i] = paint.model;
	}
}

inline simplegl::Color TeamColor(Team team)
{
	return team_colors[unsigned(team)];
}
