#include "mission.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>

using simplegl::Vec3;

void Vision::Initialize(int halfWidth)
{
	extent = halfWidth;
	minX = minZ = extent;
	maxX = maxZ = -extent;
	width = unsigned(2*extent+1);
	stride = (width+63)/64;
	sources.clear();
	previous.clear();
	current.assign(stride*width,0);
	explored.assign(stride*width,0);
	++revision;
}

simplegl::Rect Vision::DrawBounds() const
{
	// Include the feather and models extending beyond a visible origin.
	constexpr int pad = 20;
	if (minX>maxX) return {};
	return {float(minX-pad),float(minZ-pad),float(maxX-minX+2*pad),float(maxZ-minZ+2*pad)};
}

void Vision::Reveal(Vec3 point, int radius)
{
	const auto x = Cell(point.x), z = Cell(point.z);
	if (x<width && z<width) sources.push_back({int(x),int(z),radius});
}

// Integer disc profiles fit in a few KiB and give identical boundaries
// across machines. Compute just one quadrant, once at compile time.
static constexpr auto halfWidths = [] {
	std::array<std::array<std::uint8_t,90>,90> widths{};
	for (unsigned r=0;r<widths.size();++r)
	{
		auto half = r;
		for (unsigned dy=0;dy<=r;++dy)
		{
			while (half*half+dy*dy>r*r) --half;
			widths[r][dy] = std::uint8_t(half);
		}
	}
	return widths;
}();

// Prefix n covers the first n metres in a four-word window. XOR of two
// prefixes gives one interval with neither shifts nor per-word branches.
static constexpr auto prefix = [] {
	std::array<std::array<std::uint64_t,4>,257> table{};
	for (unsigned i=0;i<256;++i)
	{
		table[i+1] = table[i];
		table[i+1][i/64] |= std::uint64_t{1}<<(i%64);
	}
	return table;
}();

void Vision::Resolve()
{
	// Sources arrive in stable roster/building order. A stationary army
	// costs only a comparison and never triggers a texture upload.
	if (sources==previous)
	{
		sources.clear();
		return;
	}
	sources.swap(previous);
	sources.clear();
	std::ranges::fill(current,0);
	for (const auto [x,z,r] : previous)
	{
		// Exploration is permanent until the next mission.
		minX = std::min(minX,x-extent-r);
		maxX = std::max(maxX,x-extent+r);
		minZ = std::min(minZ,z-extent-r);
		maxZ = std::max(maxZ,z-extent+r);
		// A diameter of 179 m fits in four consecutive words even with
		// the worst possible alignment. GCC can combine the four ORs.
		static_assert(2*(halfWidths.size()-1)+1+63<=256);
		if (unsigned(r)<halfWidths.size() && stride>=4)
		{
			const auto first = std::min(unsigned(std::max(0,x-r))/64,stride-4);
			const auto center = x-int(first*64);
			const auto limit = std::min(256,int(width-first*64));
			const auto& profile = halfWidths[unsigned(r)];
			// Stamp both halves together until one reaches a map edge.
			// Then continue only on the longer side of the disc.
			const auto top = std::min(z,r), bottom = std::min(2*extent-z,r);
			const auto both = std::min(top,bottom);
			auto* base = current.data()+unsigned(z)*stride+first;
			const auto stamp = [&](int dy, bool pair) {
				const int half = profile[unsigned(dy)];
				const auto& lower = prefix[unsigned(std::max(0,center-half))];
				const auto& upper = prefix[unsigned(std::min(limit,center+half+1))];
				const int offset = dy*int(stride);
				auto* row = base+(top>bottom ? -offset : offset);
				for (unsigned i=0;i<4;++i) row[i] |= lower[i]^upper[i];
				if (pair)
				{
					auto* mirror = base+(top>bottom ? offset : -offset);
					for (unsigned i=0;i<4;++i) mirror[i] |= lower[i]^upper[i];
				}
			};
			for (int dy=0;dy<=both;++dy) stamp(dy,true);
			for (int dy=both+1;dy<=std::max(top,bottom);++dy) stamp(dy,false);
			continue;
		}

		// Small grids and custom radii may not fit the four-word window.
		for (int y=std::max(0,z-r);y<=std::min(2*extent,z+r);++y)
		{
			const int dy = y-z;
			const int half = int(std::sqrt(double(r)*r-double(dy)*dy));
			const auto left = unsigned(std::max(0,x-half)), right = unsigned(std::min(2*extent,x+half));
			const auto lo = ~std::uint64_t{}<<(left%64);
			const auto hi = ~std::uint64_t{}>>(63-right%64);
			auto* row = current.data()+unsigned(y)*stride;
			if (left/64==right/64) { row[left/64] |= lo & hi; continue; }
			row[left/64] |= lo;
			for (auto i=left/64+1;i<right/64;++i) row[i] = ~std::uint64_t{};
			row[right/64] |= hi;
		}
	}
	for (unsigned i=0;i<current.size();++i) explored[i] |= current[i];
	++revision;
}

void TeamVision::Observe(const Map& map)
{
	const auto& objects = map.yard.resources;
	stock.resize(objects.size());
	for (unsigned i=0;i<objects.size();++i)
		if (Visible(objects[i].shape.center)) stock[i] = objects[i].remaining;

	// A stain never moves and its ID is never reused. Merge in spawn order,
	// forgetting an empty site only when someone goes back to check it.
	if (map.deposits.empty() && salvage.empty()) return;
	scratch.clear();
	auto old = salvage.begin();
	const auto remember = [&] {
		if (!Visible(old->origin)) scratch.push_back(*old);
		++old;
	};
	for (const auto& pile : map.deposits)
	{
		while (old!=salvage.end() && old->scrapId>pile.scrapId) remember();
		const bool known = old!=salvage.end() && old->scrapId==pile.scrapId;
		if (Visible(pile.origin)) scratch.push_back(pile);
		else if (known) scratch.push_back(*old);
		if (known) ++old;
	}
	while (old!=salvage.end()) remember();
	salvage.swap(scratch);
}

void Mission::UpdateVision()
{
	for (unsigned side=0;side<armies.size();++side)
	{
		auto& sight = vision[side];
		if (armies[side].eliminated) continue;
		for (const auto& member : std::span(roster).subspan(side*teamSize,teamSize))
		{
			if (!member.Alive() || member.Passenger() || member.soldier->facility>=0) continue;
			const int range = member.tank ? member.tank->spec.sight : Spec(member.Actor().rank).sight;
			sight.Reveal(member.Position(),range);
		}
		for (const auto& site : armies[side].sites)
			if (site.built) sight.Reveal(site.point,site.type==Facility::HQ || site.upgraded ? 73 : 65);
	}
	for (const auto& b : buildings)
	{
		if (!b.Ready() || b.Production()) continue;
		int range = 57;
		switch (b.type)
		{
		case Structure::Wall: case Structure::Door: range = 10; break;
		case Structure::Depot: case Structure::Pillbox: range = 73; break;
		case Structure::Turret: case Structure::Tower: range = 81; break;
		default: break;
		}
		vision[unsigned(b.side)].Reveal(b.point,range);
	}
	// An armed mine watches the road for its owner. Spotting the mine
	// itself still requires an enemy sweeper, even inside enemy sight.
	for (const auto& mine : mines)
		if (ticks>=mine.armed) vision[mine.side].Reveal(mine.point,Mine::sight);
	for (auto& sight : vision)
	{
		sight.Resolve();
		sight.Observe(map);
		for (unsigned team=0;team<armies.size();++team)
		{
			const auto& hq = armies[team].Headquarters();
			auto& base = sight.bases[map.starts[team]];
			if (sight.Visible(armies[team].eliminated ? map.Headquarters(Team(team)) : hq.point))
			{
				base.team = int(team);
				base.health = armies[team].eliminated ? 0 : buildings[hq.building].health;
			}
			// Elimination is announced to everyone. It only identifies a
			// particular corner if we had already seen its flag.
			else if (base.team==int(team) && armies[team].eliminated) base.health = 0;
		}
	}
	// Remember why a sortie failed while buying siege equipment. A tower
	// demolished in the fog is only forgotten when that position is scouted.
	for (unsigned i=0;i<buildings.size();++i)
	{
		const auto& b = buildings[i];
		if (b.type!=Structure::Tower) continue;
		for (unsigned side=0;side<vision.size();++side)
		{
			auto& sight = vision[side];
			if (unsigned(b.side)==side || !sight.Visible(b.point)) continue;
			for (unsigned start=0;start<sight.bases.size();++start)
			{
				const auto delta = b.point-map.yard.homes[start];
				if (dot(delta,delta)>=75*75) continue;
				auto& tower = sight.bases[start].tower;
				if (b.Ready()) tower = int(i);
				else if (tower==int(i)) tower = -1;
			}
		}
	}
}

// Search from the frontier, without consulting deposit or enemy positions.
// Sample once per 24 m patch, using one shared navigation field to reject
// unreachable destinations. Prefer new ground within a short trip of home.
std::optional<Vec3> Mission::ScoutGoal(unsigned side, Vec3 from, bool vehicle)
{
	auto& grid = vehicle ? tracks : map.navigation;
	const auto pass = Access(Team(side));
	const auto& sight = vision[side];
	const auto home = map.Home(side);
	const auto& paths = grid.Distances(grid.Index(grid.NearestOpen(from,pass)),pass);
	constexpr int step = 24;
	std::optional<Vec3> choice;
	float best = std::numeric_limits<float>::max();
	for (int z=step/2-sight.extent;z<sight.extent;z+=step)
		for (int x=step/2-sight.extent;x<sight.extent;x+=step)
		{
			const Vec3 p{float(x),0,float(z)};
			if (sight.Explored(p)) continue;
			const auto cell = grid.Index(p);
			const auto hops = paths[unsigned(cell)];
			if (hops==std::numeric_limits<NavigationGrid::Distance>::max()) continue;
			const auto delta = p-home;
			const float cost = float(hops)*grid.step+.5f*std::sqrt(delta.x*delta.x+delta.z*delta.z);
			if (cost<best) { best = cost; choice = grid.Position(cell); }
		}
	return choice;
}

// A separable five-tap filter keeps the terrain shader at one texture read.
// Pad horizontal edges so the inner loops have no branches or clamps.
static void FilterRow(std::uint8_t* out, int width, const std::uint8_t* a, const std::uint8_t* b,
	const std::uint8_t* c, const std::uint8_t* d, const std::uint8_t* e)
{
	for (int x=0;x<width;++x)
		out[x] = std::uint8_t((a[x]+4*b[x]+6*c[x]+4*d[x]+e[x]+8)/16);
}

void FogLayer::Update(simplegl::Renderer& renderer, const Vision& sight, float directView)
{
	// Command covers all unseen ground. Fade remembered terrain back in
	// during possession, even if no unit has moved since the last frame.
	const auto opacity = std::uint8_t(std::lerp(255.f,151.f,directView));
	const bool fading = opacity!=memoryOpacity;
	if (!fading && displayed==&sight && revision==sight.revision) return;
	memoryOpacity = opacity;
	displayed = &sight;
	revision = sight.revision;

	// One texel per two metres, sampling odd X and Z cells. Compare
	// against the last rendered frame, even when several ticks elapsed
	// or the user switched teams while spectating.
	const int n = sight.extent+2*border;
	const bool resize = !mask || mask.size().width!=n;
	if (resize)
	{
		previous.assign(unsigned(sight.extent)*sight.stride,{});
		values.assign(unsigned(n*(n+4)),255);
		horizontal.assign(unsigned(n*n),255);
		pixels.assign(unsigned(n*n),255);
	}
	int top = n, bottom = 0;
	for (int z=0;z<sight.extent;++z)
	{
		const auto y = z+border;
		auto* row = values.data()+y*(n+4)+2;
		auto* last = previous.data()+unsigned(z)*sight.stride;
		const auto at = unsigned(2*z+1)*sight.stride;
		bool dirty = false;
		for (unsigned w=0;w<sight.stride;++w)
		{
			const auto seen = sight.current[at+w], known = sight.explored[at+w];
			auto changed = (seen^last[w].visible) | (known^last[w].explored);
			if (fading) changed |= known & ~seen;
			changed &= 0xaaaaaaaaaaaaaaaaULL;
			if (!changed) continue;
			last[w] = {seen,known};
			dirty = true;
			for (;changed;changed &= changed-1)
			{
				const auto bit = std::countr_zero(changed);
				row[border+w*32+unsigned(bit)/2] = (seen>>bit)&1 ? 0 : (known>>bit)&1 ? opacity : 255;
			}
		}
		if (!dirty) continue;
		top = std::min(top,y);
		bottom = y+1;
		FilterRow(horizontal.data()+y*n,n,row-2,row-1,row,row+1,row+2);
	}
	if (top<bottom)
	{
		// The vertical pass can affect two adjacent rows in either direction.
		// Upload the band in one call to avoid per-row driver overhead.
		top = std::max(0,top-2);
		bottom = std::min(n,bottom+2);
		const auto row = [&](int z) { return horizontal.data()+std::clamp(z,0,n-1)*n; };
		for (int z=top;z<bottom;++z)
			FilterRow(pixels.data()+z*n,n,row(z-2),row(z-1),row(z),row(z+1),row(z+2));
		if (!resize)
			mask.update_mask({0,top,n,bottom-top},std::span(pixels).subspan(unsigned(top*n),unsigned((bottom-top)*n)));
	}
	if (resize) mask = renderer.create_mask_texture({n,n},pixels,simplegl::Filter::linear);
}
