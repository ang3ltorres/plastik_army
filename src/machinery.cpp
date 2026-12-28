#include "mission.hpp"

#include <algorithm>
#include <stdexcept>

using namespace simplegl;

// These two joints also anchor the collection beam and the liquid overlay.
static constexpr unsigned nozzle = 2, melt = 4;

MachineTime Mission::AnimationTime(std::size_t index, float interpolation)
{
	const auto& b = buildings[index];
	const float tick = std::max(0.f,float(ticks)-1+interpolation);
	MachineTime time{tick/60};
	if (b.type==Structure::HQ) time.hqLevel = armies[unsigned(b.side)].HQLevel();
	if (b.door) time.passage = float(b.door->tick);
	else if (b.passage.slot>=0) time.passage = std::max(0.f,float(b.passage.tick)-1+interpolation);
	else if (b.type==Structure::Barracks || b.type==Structure::Garage)
	{
		const auto* site = armies[unsigned(b.side)].FindSite(index);
		if (site && !site->queue.empty() && !site->queue.front().upgrade)
			time.progress = 1-site->production/float(site->queue.front().Seconds());
	}
	if (b.type==Structure::Turret && b.nextShot>0 && tick<float(b.nextShot))
		time.fire = std::max(0.f,1+(tick-float(b.nextShot))/float(Defense(b.type)->interval));
	return time;
}

void BuildingModel::LoadMachine(Renderer3D& renderer, const std::string& path)
{
	MeshData data;
	auto asset = load_animated_gltf(renderer,path.c_str(),&data,true);
	mesh = std::move(asset.mesh);
	mesh.set_tint_mask(TintMask::vertex_alpha);
	platform = data.bounds;
	const auto invalid = [&] { throw std::runtime_error("Rebuild animated machinery with tools/rts_assets.py for "+path); };
	if (asset.joints.empty() || asset.joints.size()>maxJoints) invalid();
	// The leading joints are physical sections. Details share one of those
	// bodies when the building explodes, regardless of their animation parent.
	for (const auto& name : asset.joints)
	{
		const auto split = name.find('/');
		if (split==std::string::npos)
		{
			if (!attachments.empty() || islands==maxParts) invalid();
			bounds[islands++] = {data.bounds.max,data.bounds.min};
		}
		else
		{
			const auto it = std::ranges::find(asset.joints,name.substr(0,split));
			const auto parent = unsigned(it-asset.joints.begin());
			if (parent>=islands) invalid();
			attachments.push_back(parent);
		}
	}
	for (std::size_t i=0;i<data.vertices.size();++i)
	{
		const unsigned joint = data.skin[i].joints[0];
		auto& box = bounds[joint<islands ? joint : attachments[joint-islands]];
		const auto p = data.vertices[i].position;
		box.min = {std::min(box.min.x,p.x),std::min(box.min.y,p.y),std::min(box.min.z,p.z)};
		box.max = {std::max(box.max.x,p.x),std::max(box.max.y,p.y),std::max(box.max.z,p.z)};
	}
	for (unsigned i=0;i<islands;++i)
		if (bounds[i].min.x>bounds[i].max.x) invalid();

	// Resolve clip names once. Each rendered instance only needs a small
	// stack palette and its own simulation time.
	const auto take = [&](const char* name) {
		const auto it = std::ranges::find(asset.clips,name,&AnimationClip::name);
		if (it==asset.clips.end()) invalid();
		return std::move(*it);
	};
	if (structure==Structure::Turret)
	{
		if (islands!=4 || asset.joints[1]!="Stand") invalid();
		platform = bounds[0];
		recoil = take("fire");
	}
	else if (structure==Structure::Garage || structure==Structure::Barracks)
	{
		process = take("process");
		open = take("postprocess1");
		close = take("postprocess2");
	}
	else
	{
		idle = take("default");
		// An older three-piece radar consumes fewer random impulses on
		// breakup and can desync the next wreck's salvage across peers.
		if (structure==Structure::Airfield &&
			(islands!=5 || asset.joints[2]!="Dish" || asset.joints[4]!="Feed")) invalid();
		if (structure==Structure::Radar)
		{
			if (islands!=4 || asset.joints[0]!="Tower" || asset.joints[1]!="Dish" || asset.joints[3]!="Feed") invalid();
			platform = bounds[0]; // The spinning dish overhangs the foot.
		}
		if (structure==Structure::Depot)
		{
			if (islands<=melt || asset.joints[nozzle]!="Nozzle" || asset.joints[melt]!="Melt") invalid();
			open = take("preprocess");
			close = take("postprocess");
		}
	}
}

// Center of the bell's bottom rim in local depot coordinates. The truck
// finds it once per unloading tick, whichever way it entered the lane.
Vec3 BuildingModel::Intake(float passage) const
{
	Palette pose{};
	Pose(pose,{.passage=passage});
	auto p = (bounds[nozzle].min+bounds[nozzle].max)*.5f;
	p.y = bounds[nozzle].min.y;
	const auto& m = pose[nozzle].values;
	return {m[0]*p.x+m[4]*p.y+m[8]*p.z+m[12],m[1]*p.x+m[5]*p.y+m[9]*p.z+m[13],
		m[2]*p.x+m[6]*p.y+m[10]*p.z+m[14]};
}

void BuildingModel::Pose(Palette& pose, MachineTime time, GunPose gun) const
{
	auto joints = std::span(pose).first(Joints());
	if (structure==Structure::Barracks || structure==Structure::Garage)
	{
		// The reservoir drains over a paid production order. After delivery
		// the molds wait for the real passenger before starting the return.
		if (time.passage<0)
		{
			if (time.progress>0) process.sample_clamped(process.duration*time.progress,joints);
			return;
		}
		const bool garage = structure==Structure::Garage;
		const float opening = garage ? 37.f : 28.f;
		const float closing = garage ? 25.f : 52.f;
		const float left = float(garage ? Passage::vehicle : Passage::infantry)-time.passage;
		if (left>closing) open.sample_clamped(open.duration*time.passage/opening,joints);
		else close.sample_clamped(close.duration*(1-left/closing),joints);
	}
	else if (idle.joint_count)
	{
		idle.sample(time.seconds,joints);
		const float cycle = time.passage-Passage::approach;
		if (structure!=Structure::Depot || cycle<=0 || cycle>=Passage::unload) return;
		// Keep the spinning liquid in phase while the nozzle and blender
		// move through the authored 1.25 s pre- and post-unload strokes.
		const auto spin = pose[melt];
		const float phase = cycle*(2.f/Passage::unload);
		if (phase<1) open.sample_clamped(open.duration*phase,joints);
		else close.sample_clamped(close.duration*(phase-1),joints);
		pose[melt] = pose[melt]*spin;
	}
	else if (Defense(structure))
	{
		if (time.fire>=0 && recoil.joint_count) recoil.sample_clamped(recoil.duration*time.fire,joints);
		for (unsigned i=1;i<Joints();++i) pose[i] = PartPose(i,gun)*pose[i];
	}
}
