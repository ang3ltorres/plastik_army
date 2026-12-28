#include "game.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

using namespace simplegl;

void Map::LoadSupport(Renderer3D& renderer, const std::string& path)
{
	auto landing = load_animated_gltf((path+"parachute.glb").c_str(),true);
	if (landing.clips.empty() || landing.clips.front().name!="land")
		throw std::runtime_error("Missing parachute landing clip");
	descent = std::move(landing.clips.front());
	parachute = CreateTeamMesh(renderer,landing.mesh);
	const auto part = [&](const char* root) {
		auto data = load_gltf((path+"air_support.glb").c_str(),
			{.load_normals=true,.load_textures=true,.root_node=root});
		return renderer.create_mesh(data);
	};
	lens = part("lens");
	bomb = part("bomb");
}

void Game::DrawCalls(const DrawContext& context)
{
	const auto& m = mission;
	const float now = float(m.ticks)-1+context.interpolation;
	const auto marker = [&](Vec3 point, float radius, Color color) {
		if (!context.Seen(point)) return;
		const auto scale = radius/ringRadius;
		context.DrawMesh(map.ring,translation(point+Vec3{0,.18f,0})*scaling({scale,1,scale}),color,false);
	};
	// Preview the actual strip of impacts. Do not probe heights in the fog.
	if (targetingCall>=0 && mouse.y>=57 && mouse.y<536 && !(ChartVisible() && Minimap::Contains(mouse)))
	{
		const auto p = Unproject(mouse);
		const auto* pending = m.armies[m.Side()].PendingCall(targetingCall);
		if (pending && map.yard.Contains(p,1) && context.Seen(p))
		{
			const auto& spec = Spec(pending->power);
			marker(p,spec.radius,{255,205,75});
			if (pending->power==RadioPower::BombingRun)
			{
				auto preview = *pending;
				preview.Aim(map.Home(m.Side()),p);
				for (int i=0;i<spec.count;++i)
				{
					const auto at = preview.Bomb(i);
					if (map.yard.Contains(at) && context.Seen(at)) marker(map.yard.Surface(at),1.1f,{255,145,82});
				}
			}
		}
	}
	for (unsigned side=0;side<m.armies.size();++side)
		for (const auto& call : m.armies[side].calls)
		{
			if (call.Pending()) continue;
			const auto& spec = Spec(call.power);
			const auto tint = TeamColor(Team(side));
			const float age = (now-float(call.launch))/60;
			if (!call.delivered) marker(call.target,spec.radius,tint);
			if (call.power==RadioPower::Magnifier)
			{
				if (!context.Seen(call.target) || !context.bounds.Visible(call.target,26)) continue;
				const float rise = std::max(0.f,1-age);
				const float height = 12+14*rise*rise;
				const auto p = call.target+Vec3{0,height,0};
				context.DrawMesh(map.lens,translation(p)*rotation_y(std::atan2(call.forward.x,call.forward.z)),{},false);
				if (!call.delivered) continue;
				const float width = .24f+.07f*std::sin(age*24);
				context.renderer.draw(map.cube,context.view_projection*translation(call.target)*scaling({width,height,width}),{255,248,160});
				marker(call.target,spec.radius,{255,147,62});
				marker(call.target,1+1.5f*std::fmod(age,1.f),{255,233,125});
				continue;
			}
			for (int i=call.delivered;i<spec.count;++i)
			{
				const float until = (float(call.Impact(i))-now)/60;
				if (call.power==RadioPower::Paratroopers)
				{
					if (until>3) break;
					const auto point = call.drops[unsigned(i)];
					if (!context.Seen(point) || !context.bounds.Visible(point,34)) continue;
					std::array<Mat4,max_skin_joints> pose;
					auto skin = std::span(pose).first(map.descent.joint_count);
					// Switch to the ground rig when the boots touch down.
					map.descent.sample_clamped(3-until,skin);
					context.DrawMesh(map.parachute,translation(point),Uniform::Tint(tint),false,skin);
				}
				else
				{
					if (until>1.1f) break;
					auto point = call.Bomb(i);
					if (!map.yard.Contains(point) || !context.Seen(point)) continue;
					point = map.yard.Surface(point)+Vec3{0,1+until*(34-7*until),0};
					if (context.bounds.Visible(point,2))
						context.DrawMesh(map.bomb,translation(point)*rotation_x(-1.5707963f),{},false);
				}
			}
		}
}
