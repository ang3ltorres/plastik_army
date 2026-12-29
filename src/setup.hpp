#pragma once

#include <array>
#include <bit>
#include <cstdint>

// The lobby, checkpoint and simulation share one value. Team IDs are stable
// indices into the four armies. A uniform or starting pad is never an ID.
struct MatchSetup
{
	static constexpr unsigned random = 4, closed = 5, preset = 6;
	static constexpr unsigned paletteSize = 9;
	std::array<unsigned,4> colors{0,1,2,3};
	std::array<unsigned,4> starts{random,random,random,random};
	std::array<unsigned,4> bots{preset,preset,preset,preset};
	std::array<unsigned,8> teams{0,1,2,3,0,1,2,3};
	std::array<unsigned,4> commanders{0,1,2,3};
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
	bool Valid() const
	{
		if (limit<1 || limit>teams.size() || plastik< -1 || plastik>20000 || energy< -1 || energy>20000) return false;
		for (auto team : teams) if (team>=4) return false;
		for (unsigned i=0;i<4;++i)
		{
			if (colors[i]>=paletteSize || starts[i]>random || bots[i]>preset || commanders[i]>=8) return false;
			for (unsigned j=0;j<i;++j)
				if (colors[i]==colors[j] || (starts[i]!=random && starts[i]==starts[j])) return false;
		}
		return true;
	}
};
static_assert(sizeof(MatchSetup)==27*4);

enum class Role { Solo, Commander, Soldier };
