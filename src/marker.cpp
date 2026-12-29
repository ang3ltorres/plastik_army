#include "game.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

using simplegl::Vec3;

void Game::DrawMarker(const DrawContext& context, const PlayerView& view)
{
	const auto* mark = mission.TeamMarker();
	if (!mark) return;
	const auto point = *mark;
	const auto tint = hudTeams[mission.Side()];
	// Drape once when the point changes. Neither the animation nor the
	// camera requires another terrain query or buffer upload.
	if (ringCenter!=point)
	{
		auto ring = ringSource;
		ring.bounds = {point,point};
		for (auto& v : ring.vertices)
		{
			auto& p = v.position;
			p = map.yard.Surface(p+point);
			ring.bounds.min = {std::min(ring.bounds.min.x,p.x),std::min(ring.bounds.min.y,p.y),std::min(ring.bounds.min.z,p.z)};
			ring.bounds.max = {std::max(ring.bounds.max.x,p.x),std::max(ring.bounds.max.y,p.y),std::max(ring.bounds.max.z,p.z)};
		}
		markerRing = scene.create_mesh(ring);
		ringCenter = point;
	}

	// The marker is an overlay. Preserve the perspective divide, but put
	// the ring at the near plane so hills and the fog cutoff can't hide it.
	auto overlay = context.view_projection;
	auto& a = overlay.values;
	for (unsigned i=2;i<16;i+=4) a[i] = -a[i+1]*.9999f;
	const auto clip = [&](unsigned i) {
		return a[i]*point.x+a[i+4]*point.y+a[i+8]*point.z+a[i+12];
	};
	const float depth = clip(3);
	auto ringTint = tint;
	ringTint.a = 205;
	scene.draw(markerRing,overlay,ringTint,false,simplegl::Blend::alpha);

	const float width = Width();
	const float x = clip(0), y = clip(1);
	const bool direct = !mission.Strategic();
	const auto delta = point-view.eye;
	const float distance = std::hypot(delta.x,delta.z);
	if (depth>.1f && std::abs(x)<depth && std::abs(y)<depth)
	{
		// Billboard the arrow above the projected foot. A world-Y bob
		// alone would disappear when looking straight down in command view.
		const float focal = 320*std::hypot(a[1],a[5],a[9]);
		const float scale = std::clamp(focal/depth,5.f,10.f);
		const float bob = float(.5-.5*std::cos(context.seconds*3));
		// Point up from below when the top HUD would cover the arrow.
		const float ground = 320*y/depth;
		const float sign = ground+10*scale>258 ? -1.f : 1.f;
		const float travel = std::min(12*scale,258-sign*ground-10*scale);
		const float tip = ground+sign*(2*scale+travel*bob);
		const auto arrow = simplegl::translation({x/depth,tip/320,-.9999f})
			* simplegl::scaling({2*scale/width,sign*scale/320,1});
		scene.draw(markerArrow,arrow,tint,false,simplegl::Blend::alpha);
	}
	else if (direct && distance>5)
	{
		// A soldier looking away still knows which way to turn.
		const bool left = simplegl::dot(delta,simplegl::cross(view.direction,{0,1,0}))<0;
		char text[48];
		std::snprintf(text,sizeof text,left ? "<<  Mark  %.0f m" : "Mark  %.0f m  >>",double(distance));
		const float w = small.Width(text)+18, s = label.scale;
		const float edge = left ? 12 : width-w-12;
		renderer.fill_rect({edge*s,182*s,w*s,25*s},{15,22,19,222});
		small.draw(renderer,text,{edge+9,186},tint);
	}
}
