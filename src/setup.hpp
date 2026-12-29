#pragma once

#include <array>
#include <bit>
#include <cstdint>

inline constexpr unsigned maxArmies = 8;
template<class T> using PerArmy = std::array<T,maxArmies>;

// The lobby, checkpoint and simulation share one value. Team IDs are stable
// indices into the armies. A uniform or starting pad is never an ID.
struct MatchSetup
{
	static constexpr unsigned random = 8, closed = 5, preset = 6;
	static constexpr unsigned paletteSize = 9;
	PerArmy<unsigned> colors{0,1,2,3,4,5,6,7};
	PerArmy<unsigned> starts{random,random,random,random,random,random,random,random};
	PerArmy<unsigned> bots{preset,preset,preset,preset,preset,preset,preset,preset};
	std::array<unsigned,8> teams{0,1,2,3,4,5,6,7};
	PerArmy<unsigned> commanders{0,1,2,3,4,5,6,7};
	unsigned limit = 8;
	int plastik = -1, energy = -1; // -1 follows the selected map.
	bool operator==(const MatchSetup&) const = default;

	unsigned Slots(unsigned side) const
	{
		unsigned mask = 0;
		for (unsigned i=0;i<teams.size();++i)
			if (teams[i]==side) mask |= 1u<<i;
		return mask;
	}
	unsigned Leader(unsigned side, unsigned connected) const
	{
		const auto members = Slots(side)&connected;
		const auto preferred = commanders[side];
		return members&(1u<<preferred) ? preferred : unsigned(std::countr_zero(members));
	}
	unsigned Active(unsigned connected) const
	{
		unsigned result = 0;
		for (unsigned i=0;i<bots.size();++i)
			if (bots[i]!=closed || (connected&Slots(i))) result |= 1u<<i;
		return result;
	}
	// Preserve the host's wider-map assignments while browsing duels.
	// Clients receive only the effective choices for the selected field.
	MatchSetup ForMap(unsigned pads) const
	{
		auto result = *this;
		for (unsigned side=0;side<maxArmies;++side)
		{
			if (side>=pads) result.bots[side] = closed;
			if (side>=pads || starts[side]>=pads) result.starts[side] = random;
		}
		for (auto& side : result.teams) side %= pads;
		return result;
	}
	bool Valid(unsigned pads = 8) const
	{
		if (!pads || pads>maxArmies || *this!=ForMap(pads)) return false;
		if (limit<1 || limit>teams.size() || plastik< -1 || plastik>20000 || energy< -1 || energy>20000) return false;
		for (auto team : teams) if (team>=pads) return false;
		for (unsigned i=0;i<maxArmies;++i)
		{
			if (colors[i]>=paletteSize || starts[i]>random || bots[i]>preset || commanders[i]>=8) return false;
			for (unsigned j=0;j<i;++j)
				if (colors[i]==colors[j] || (starts[i]!=random && starts[i]==starts[j])) return false;
		}
		return true;
	}
};
static_assert(sizeof(MatchSetup)==43*4);

enum class Role { Solo, Commander, Soldier };
