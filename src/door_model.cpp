#include "map.hpp"

#include <algorithm>
#include <stdexcept>

using simplegl::Vec3;

void Map::LoadDoor(simplegl::Renderer3D& renderer, const std::string& path)
{
	simplegl::MeshData bind;
	auto asset = simplegl::load_animated_gltf(renderer,path.c_str(),&bind,true);
	auto& model = structures[unsigned(Structure::Door)];
	model.structure = Structure::Door;
	model.islands = Door::parts;
	model.mesh = std::move(asset.mesh);
	for (unsigned i=0;i<2;++i)
	{
		const auto clip = std::ranges::find(asset.clips,i ? "Close" : "Open",&simplegl::AnimationClip::name);
		if (clip==asset.clips.end() || clip->joint_count!=Door::parts)
			throw std::runtime_error("Door requires Open and Close clips with two posts and two panels");
		doorClips[i] = std::move(*clip);
	}
	// A demolished gate breaks into its actual posts and sliding panels.
	for (auto& part : model.bounds) part = {bind.bounds.max,bind.bounds.min};
	for (unsigned i=0;i<bind.vertices.size();++i)
	{
		const auto p = bind.vertices[i].position;
		auto& box = model.bounds[bind.skin[i].joints[0]];
		box.min = {std::min(box.min.x,p.x),std::min(box.min.y,p.y),std::min(box.min.z,p.z)};
		box.max = {std::max(box.max.x,p.x),std::max(box.max.y,p.y),std::max(box.max.z,p.z)};
	}
}

void Map::DrawDoor(const DrawContext& context, Vec3 point, simplegl::Color tint, unsigned axis,
	float tick, bool closing, bool ghost, float rise) const
{
	const auto& clip = doorClips[unsigned(closing)];
	std::span<const simplegl::Mat4> frames(clip.frames), pose;
	std::array<simplegl::Mat4,Door::parts> moving;
	// Reuse the exact end keys while stationary, with no palette copy.
	const float key = closing ? Door::duration-tick : tick;
	if (key<=0) pose = frames.first(Door::parts);
	else if (key>=Door::duration) pose = frames.last(Door::parts);
	else
	{
		clip.sample(clip.duration*key/Door::duration,moving);
		pose = moving;
	}
	point.y -= (1-rise)*Door::height;
	const auto root = Door::Frame(point,axis)*simplegl::scaling({Door::Stretch(axis),1,1});
	context.renderer.draw_lit(structures[unsigned(Structure::Door)].mesh,root,context.view_projection,
		context.eye,context.light,tint,true,context.fog,pose,ghost ? .375f : 0.f);
}
