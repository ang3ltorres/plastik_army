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
	simplegl::Rect DrawBounds() const;
	bool Visible(simplegl::Vec3 point) const { return Test(current,point); }
	bool Explored(simplegl::Vec3 point) const { return Test(explored,point); }
	bool Covers(simplegl::Vec3 center, float half) const
	{
		if (!Visible(center)) return false;
		for (const auto x : {-half,half}) for (const auto z : {-half,half})
			if (!Visible(center+simplegl::Vec3{x,0,z})) return false;
		return true;
	}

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
	int minX{}, maxX{}, minZ{}, maxZ{};
	unsigned width{}, stride{}, revision{};
	std::vector<Source> sources, previous;
	std::vector<std::uint64_t> current, explored;
};

// The minimap and the landscape use one single-channel texture. Switching
// teams replaces its contents, never the other teams' exploration history.
struct FogLayer
{
	void Update(simplegl::Renderer& renderer, const Vision& sight, float directView);
	static constexpr simplegl::Color dark{0,0,0};
	// Two texels for the blur and one solid dark texel so the sampler
	// cannot repeat a bright edge over scenery outside the playable yard.
	static constexpr int border = 3;
	simplegl::Texture mask;
	struct Samples { std::uint64_t visible{}, explored{}; };
	std::vector<Samples> previous;
	std::vector<std::uint8_t> values, horizontal, pixels;
	const Vision* displayed{};
	std::uint8_t memoryOpacity{};
	unsigned revision{};
};
