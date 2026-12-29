#pragma once

#include "world.hpp"

#include <algorithm>
#include <cmath>

inline simplegl::Mat4 FacingAlong(simplegl::Vec3 point, simplegl::Vec3 forward)
{
	const auto back = forward*(-1.f/std::sqrt(std::max(dot(forward,forward),1.e-10f)));
	auto right = cross(std::abs(back.y)<.99f ? simplegl::Vec3{0,1,0} : simplegl::Vec3{1,0,0},back);
	right = right*(1.f/std::sqrt(std::max(dot(right,right),1.e-10f)));
	const auto up = cross(back,right);
	return {{right.x,right.y,right.z,0, up.x,up.y,up.z,0, back.x,back.y,back.z,0, point.x,point.y,point.z,1}};
}

inline simplegl::Color Opacity(simplegl::Color color, float amount)
{
	color.a = std::uint8_t(255*std::clamp(amount,0.f,1.f));
	return color;
}

// A bounded queue per frequently repeated mesh. Smoke stays in its sorted
// order. Additive sparks can share a draw even when emitted by different hits.
template<std::size_t size = 48>
struct EffectBatch
{
	simplegl::Renderer3D& scene;
	const simplegl::Mesh3D& mesh;
	simplegl::Blend blend;
	bool cull{};
	std::array<simplegl::UnlitInstance,size> items{};
	unsigned count{};

	void Add(const simplegl::Mat4& transform, simplegl::Color tint = {})
	{
		items[count++] = {transform,tint};
		if (count==items.size()) Flush();
	}

	void Billboard(const DrawContext& context, simplegl::Vec3 point, float radius, simplegl::Color tint)
	{
		const auto axis = point-context.eye;
		if (!tint.a || !context.Seen(point) || dot(axis,axis)<.16f) return;
		auto frame = context.view_projection*FacingAlong(point,axis);
		// Scale the right and up columns of the billboard in clip space.
		for (unsigned i=0;i<8;++i) frame.values[i] *= radius;
		Add(frame,tint);
	}

	void Flush()
	{
		if (count) scene.draw_instances(mesh,std::span(items).first(count),cull,blend);
		count = 0;
	}
};
