#include "world.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

simplegl::Mat4 RelativePose(const simplegl::Mat4& parent, const simplegl::Mat4& child)
{
	const auto& m = parent.values;
	const simplegl::Mat4 unturn{{m[0],m[4],m[8],0, m[1],m[5],m[9],0, m[2],m[6],m[10],0, 0,0,0,1}};
	return unturn*simplegl::translation({-m[12],-m[13],-m[14]})*child;
}

// The aircraft and tents were scenery. They have fixed green paint and
// markings in one texture, with no team slots. Extract only the green
// pigment before mip generation. Preserve the roundels, glass and dirt.
static void GreenMask(std::span<unsigned char> pixels)
{
	for (std::size_t i=0;i<pixels.size();i+=4)
	{
		const int green = pixels[i+1];
		const int excess = green-std::max(pixels[i],pixels[i+2]);
		const int weight = std::clamp((excess-3)*12,0,255);
		pixels[i+3] = std::uint8_t(weight);
		if (!weight) continue;
		const int shade = green+green*(255-green)/340;
		for (unsigned c=0;c<3;++c)
			pixels[i+c] = std::uint8_t((shade*weight+pixels[i+c]*(255-weight))/255);
	}
}

simplegl::Mesh3D CreateTeamMesh(simplegl::Renderer3D& renderer, simplegl::MeshData& data, Paint paint)
{
	if (paint==Paint::GreenCanvas)
		for (auto& texture : data.textures) texture.process_rgba = GreenMask;
	auto mesh = renderer.create_mesh(data);
	mesh.set_tint_mask(paint==Paint::GreenCanvas ? simplegl::TintMask::texture_alpha : simplegl::TintMask::vertex_alpha);
	return mesh;
}

ViewBounds::ViewBounds(const simplegl::Mat4& projection)
{
	// GLES clips at -w and +w on all three axes. Normalize once per view
	// so the margin in Visible is a world-space distance.
	const auto& m = projection.values;
	for (unsigned i=0;i<6;++i)
	{
		const unsigned axis = i/2;
		const float side = i%2 ? -1.f : 1.f;
		const simplegl::Vec3 n{m[3]+side*m[axis],m[7]+side*m[axis+4],m[11]+side*m[axis+8]};
		const float length = std::sqrt(dot(n,n));
		if (length>0) planes[i] = {n*(1/length),(m[15]+side*m[axis+12])/length};
		else planes[i] = {};
	}
}

bool ViewBounds::Visible(simplegl::Vec3 center, float radius) const
{
	for (const auto& plane : planes)
		if (dot(plane.normal,center)+plane.offset < -radius) return false;
	return true;
}

void DrawContext::DrawMesh(const simplegl::Mesh3D& mesh, const simplegl::Mat4& transform,
	simplegl::Color tint, bool cull_back_faces, std::span<const simplegl::Mat4> pose,
	simplegl::Vec2 offset, float dissolve) const
{
	if (!groups || dissolve!=0)
	{
		renderer.draw_lit(mesh,transform,view_projection,eye,light,tint,cull_back_faces,fog,pose,dissolve,offset);
		return;
	}
	auto group = std::ranges::find_if(*groups,[&](const MeshGroup& g) {
		return g.mesh==&mesh && g.cull==cull_back_faces;
	});
	if (group==groups->end())
	{
		groups->push_back({&mesh,cull_back_faces,{},{}});
		group = std::prev(groups->end());
	}
	group->copies.push_back({transform,tint,offset});
	group->poses.insert(group->poses.end(),pose.begin(),pose.end());
}

void DrawContext::Flush() const
{
	if (!groups) return;
	for (auto& group : *groups)
	{
		if (group.copies.empty()) continue;
		renderer.draw_lit_instances(*group.mesh,group.copies,view_projection,eye,light,group.cull,fog,group.poses);
		group.copies.clear();
		group.poses.clear();
	}
}

Patrol::Patrol(simplegl::Vec3 origin, float move_speed, float radians_per_second) :
	previous(origin), position(origin), target(origin), start(origin), speed(move_speed), turn_speed(radians_per_second)
{
}

void Patrol::Update(float seconds, float cruise, bool reverse)
{
	previous = position;
	previous_heading = heading;

	const auto offset = target - position;
	const float distance = std::sqrt(simplegl::dot(offset, offset));
	if (distance == 0.0f) return;

	const float target_heading = reverse ? sim::atan2(-offset.x,-offset.z) : sim::atan2(offset.x,offset.z);
	float throttle = 1;
	if (turn_speed > 0.0f)
	{
		// Ease into the new course while keeping the hull on the cleared segment.
		constexpr float full_turn = 2.0f * std::numbers::pi_v<float>;
		const float difference = std::remainder(target_heading - heading, full_turn);
		const float turn_step = turn_speed * seconds;
		heading = std::remainder(heading + std::clamp(difference, -turn_step, turn_step), full_turn);
		if (std::abs(difference) > turn_step) throttle = std::max(0.f,sim::cos(difference));
	}
	else
	{
		heading = previous_heading = target_heading;
	}

	const float step = speed * seconds * throttle * cruise;
	// Snap to the waypoint if the next step reaches it, so short paths never overshoot.
	position = distance <= step ? target : position + offset * (step / distance);
}

simplegl::Mat4 Patrol::Transform(float interpolation) const
{
	const auto interpolated_position = previous + (position - previous) * interpolation;
	constexpr float full_turn = 2.0f * std::numbers::pi_v<float>;
	const float interpolated_heading = previous_heading
		+ std::remainder(heading - previous_heading, full_turn) * interpolation;
	auto frame = simplegl::rotation_y(interpolated_heading);
	frame.values[12] = interpolated_position.x;
	frame.values[13] = interpolated_position.y;
	frame.values[14] = interpolated_position.z;
	return frame;
}
