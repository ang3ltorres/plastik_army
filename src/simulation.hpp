#pragma once

#include <simplegl/math3d.hpp>
#include <simplegl/simulation_math.hpp>

#include <algorithm>
#include <cstdint>
#include <random>
#include <span>

namespace sim = simplegl::sim;

// Routes, construction and target selection all measure range in the ground plane.
inline float GroundDistance(simplegl::Vec3 a, simplegl::Vec3 b)
{
	return sim::hypot(a.x-b.x,a.z-b.z);
}

// The engines have prescribed sequences, but C++ distributions and shuffle
// are free to consume different numbers of samples on Linux and Android.
inline float UnitRoll(std::minstd_rand& random)
{
	constexpr auto range = std::minstd_rand::max()-std::minstd_rand::min()+1;
	return std::min(float(random()-std::minstd_rand::min())/float(range),0x1.fffffep-1f);
}

inline void ShufflePads(std::span<unsigned> pads, unsigned seed)
{
	std::mt19937 random(seed);
	const auto below = [&](unsigned limit) {
		std::uint64_t product;
		do product = std::uint64_t(random())*limit;
		while (std::uint32_t(product)<(0u-limit)%limit);
		return unsigned(product>>32);
	};
	// Pair successive Fisher-Yates swaps to preserve the original Linux
	// seed-to-pad mapping, including games loaded from an earlier snapshot.
	unsigned i = 1;
	if (pads.size()>1 && pads.size()%2==0)
	{
		std::swap(pads[1],pads[below(2)]);
		++i;
	}
	for (;i+1<pads.size();i+=2)
	{
		const unsigned pair = below((i+1)*(i+2));
		std::swap(pads[i],pads[pair/(i+2)]);
		std::swap(pads[i+1],pads[pair%(i+2)]);
	}
}
