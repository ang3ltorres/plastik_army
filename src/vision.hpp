#pragma once

#include <simplegl/simplegl.hpp>
#include <simplegl/math3d.hpp>

#include <cstdint>
#include <vector>

// One bit per metre, inclusive of both edges of the playable square.
// Simulation and rendering query the same unfiltered cells. Only the
// locally displayed team's texture needs a feathered border.
struct Vision
{
	struct Source
	{
		int x, z, radius;
		bool operator==(const Source&) const = default;
	};

	void Initialize(int halfWidth);
	void Reveal(simplegl::Vec3 point, int radius);
	void Resolve();
	bool Visible(simplegl::Vec3 point) const { return Test(current,point); }
	bool Explored(simplegl::Vec3 point) const { return Test(explored,point); }

	bool Test(const std::vector<std::uint64_t>& bits, simplegl::Vec3 p) const
	{
		const auto x = Cell(p.x), z = Cell(p.z);
		return x<width && z<width && ((bits[z*stride+x/64]>>(x%64))&1);
	}
	unsigned Cell(float x) const
	{
		const auto shifted = x+float(extent)+.5f;
		return shifted<0 || shifted>=float(width) ? width : unsigned(shifted);
	}

	int extent{};
	unsigned width{}, stride{}, revision{};
	std::vector<Source> sources, previous;
	std::vector<std::uint64_t> current, explored;
};

// The minimap and the landscape use one single-channel texture. Switching
// teams replaces its contents, never the other teams' exploration history.
struct FogLayer
{
	void Update(simplegl::Renderer& renderer, const Vision& sight);
	static constexpr simplegl::Color dark{9,16,24};
	simplegl::Texture mask;
	struct Samples { std::uint64_t visible{}, explored{}; };
	std::vector<Samples> previous;
	std::vector<std::uint8_t> values, horizontal, pixels;
	const Vision* displayed{};
	unsigned revision{};
};
