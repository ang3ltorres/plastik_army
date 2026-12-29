#include "logistics.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <map>
#include <stdexcept>

using namespace simplegl;

static Vec3 Offset(const Mat4& matrix)
{
	const auto& m = matrix.values;
	return {m[12],m[13],m[14]};
}

static float Roll(std::minstd_rand& random, float low, float high)
{
	return low+(high-low)*UnitRoll(random);
}

static Vec3 Scatter(std::minstd_rand& random, float speed)
{
	return {Roll(random,-speed,speed),Roll(random,-speed,speed),Roll(random,-speed,speed)};
}

void Map::Fall(Vec3 feet, float yaw, Motion motion, Team team, Vec3 hit, Rank rank, int worth)
{
	// Shared physical regions map to each uniform's own skinned joints.
	struct Bone
	{
		int parent;
		Vec3 center, half, pivot;
		float mass, swing;
	};
	static constexpr Bone bones[]{
		{-1,{0,0.93f,0.02f},{0.15f,0.10f,0.12f},{},4,0},
		{0,{0,1.26f,0},{0.18f,0.25f,0.13f},{0,1,0.01f},7,0.52f},
		{1,{0,1.66f,-0.02f},{0.14f,0.14f,0.15f},{0,1.535f,-0.01f},2,0.55f},
		{1,{0,1.29f,-0.22f},{0.23f,0.09f,0.17f},{0,1.414f,0},3,1.15f},
		{0,{0.088f,0.72f,0.02f},{0.08f,0.2f,0.09f},{0.088f,0.93f,0.02f},3,1.05f},
		{4,{0.088f,0.30f,0.03f},{0.07f,0.2f,0.07f},{0.088f,0.51f,0.02f},2,1.18f},
		{5,{0.088f,0.07f,-0.025f},{0.08f,0.07f,0.13f},{0.088f,0.095f,0.045f},1,0.38f},
		{0,{-0.088f,0.72f,0.02f},{0.08f,0.2f,0.09f},{-0.088f,0.93f,0.02f},3,1.05f},
		{7,{-0.088f,0.30f,0.03f},{0.07f,0.2f,0.07f},{-0.088f,0.51f,0.02f},2,1.18f},
		{8,{-0.088f,0.07f,-0.025f},{0.08f,0.07f,0.13f},{-0.088f,0.095f,0.045f},1,0.38f}
	};
	Remains effect;
	effect.origin = feet;
	effect.rank = rank;
	effect.worth = worth;
	effect.tint = TeamColor(team);
	if (motion==Motion::Crouch || motion==Motion::Prone) effect.transforms = soldier.uniforms[unsigned(rank)].Stance(motion);
	const auto root = translation(feet+Vec3{0,0.08f,0})*rotation_y(yaw);
	const float lift = Roll(debrisRandom,2.2f,3.8f);
	const auto launch = hit+Vec3{0,lift,0}+Scatter(debrisRandom,0.85f);
	const auto tumble = cross({0,1,0},hit)*1.6f+Scatter(debrisRandom,3.f);
	std::array<DebrisPart,std::size(bones)> parts;
	for (unsigned i=0; i<parts.size(); ++i)
	{
		const auto& bone = bones[i];
		const auto world = root*effect.transforms[i];
		auto& part = parts[i];
		part.pose = world*translation(bone.center);
		part.half_extent = bone.half;
		part.mass = bone.mass;
		part.velocity = launch+cross(tumble,Offset(part.pose)-Offset(parts[0].pose))+Scatter(debrisRandom,0.8f);
		part.spin = tumble+Scatter(debrisRandom,4.f);
		if (bone.parent >= 0)
		{
			part.parent = unsigned(bone.parent);
			part.pivot = Offset(world*translation(bone.pivot));
			part.swing = bone.swing;
		}
		effect.transforms[i] = translation(bone.center*-1);
	}
	effect.bodies = std::make_unique<Debris>(physics,parts);
	remains.push_back(std::move(effect));
}

void Map::Wreck(const Tank& vehicle)
{
	explosions.push_back({vehicle.patrol.position+Vec3{0,.68f,0},vehicle.fuse<0 ? 11.f : 4.4f,
		vehicle.fuse<0 ? Explosion::Demolition : Explosion::Vehicle,remains.size()});
	Remains effect;
	effect.vehicle = &vehicle.parts;
	effect.worth = vehicle.spec.price;
	if (vehicle.cargoKind==ResourceKind::Energy) effect.energyCargo = vehicle.cargo;
	else effect.worth += vehicle.cargo;
	effect.partCount = 3;
	effect.origin = vehicle.patrol.position;
	effect.tint = TeamColor(vehicle.team);
	const auto matrices = vehicle.PartTransforms(1);
	// Melt uses the first Jolt body for the pickup. A cab bounce must
	// not shift that body's landing point or change a truck's next trip.
	const auto chassis = vehicle.Hull(1);
	for (unsigned i=3;i<vehicle.parts.motion.joint_count;++i)
		effect.attachments.push_back(RelativePose(matrices[0],matrices[i]));
	std::array<DebrisPart,3> parts;
	const float angle = Roll(debrisRandom,0,2*std::numbers::pi_v<float>);
	const Vec3 outward{sim::cos(angle),0,sim::sin(angle)};
	for (unsigned i=0; i<parts.size(); ++i)
	{
		const auto& bounds = vehicle.parts.bounds[i];
		const auto center = (bounds.min+bounds.max)*0.5f;
		const auto& body = i==0 ? chassis : matrices[i];
		const auto& m = body.values;
		const float scale = sim::hypot(m[0],m[1],m[2]);
		auto& part = parts[i];
		part.pose = body*translation(center)*scaling({1/scale,1/scale,1/scale});
		part.half_extent = (bounds.max-bounds.min)*(scale*0.5f);
		part.velocity = outward*(i==0 ? -1.5f : i==1 ? 4.f : -6.f)+Scatter(debrisRandom,1.4f);
		part.velocity.y += i==0 ? 4.f : i==1 ? 14.f : 17.f;
		part.spin = Scatter(debrisRandom,i==0 ? 0.7f : 6.f);
		effect.transforms[i] = scaling({scale,scale,scale})*translation(center*-1);
	}
	// Freeze the visible chassis at its exact animation frame on impact.
	effect.transforms[0] = effect.transforms[0]*RelativePose(chassis,matrices[0]);
	effect.bodies = std::make_unique<Debris>(physics,parts);
	remains.push_back(std::move(effect));
}

enum class HQPart : unsigned { Platform, Can, Mast, SmallPanel, Pump, Tower, Dish };

enum class BarracksPart : unsigned { Platform, Press, Hopper, LeftMold, Hose, TallStack, ShortStack, RightMold, Reservoir, Count };
// Join triangles by shared positions across UV seams before assigning
// complete shells to machinery, breakaway parts or individual sandbags.
std::vector<unsigned> MeshIslands(const MeshData& mesh)
{
	const auto count = mesh.indices.size()/3;
	std::vector<unsigned> parent(count);
	std::iota(parent.begin(),parent.end(),0u);
	const auto root = [&](unsigned i) {
		while (parent[i]!=i) i = parent[i] = parent[parent[i]];
		return i;
	};
	std::map<std::array<float,3>,unsigned> connected;
	for (unsigned face=0;face<count;++face)
		for (unsigned j=0;j<3;++j)
		{
			const auto p = mesh.vertices[mesh.indices[3*face+j]].position;
			const auto [it,inserted] = connected.try_emplace({p.x,p.y,p.z},face);
			if (!inserted) parent[root(face)] = root(it->second);
		}

	for (unsigned i=0;i<count;++i) parent[i] = root(i);
	return parent;
}

// Preserve the indexed vertices and share identical textures across all parts.
// Each root doubles as a rigid joint during aiming and a fragment on destruction.
static MeshData DefenseMesh(BuildingModel& model, const std::string& path)
{
	MeshData data;
	for (auto root : {"base","mount","gun"})
	{
		auto part = load_gltf(path.c_str(),{.load_normals=true,.load_textures=true,.root_node=root});
		if (part.textures.size()!=1) throw std::runtime_error("Expected one texture per defense part");
		if (!model.islands) data.bounds = part.bounds;
		const unsigned joint = model.islands++;
		model.bounds[joint] = part.bounds;
		auto& box = data.bounds;
		const auto low = part.bounds.min, high = part.bounds.max;
		box.min = {std::min(box.min.x,low.x),std::min(box.min.y,low.y),std::min(box.min.z,low.z)};
		box.max = {std::max(box.max.x,high.x),std::max(box.max.y,high.y),std::max(box.max.z,high.z)};
		if (data.textures.empty() || data.textures.back().image!=part.textures.front().image)
		{
			data.textures.push_back(std::move(part.textures.front()));
			data.draw_ranges.push_back({data.indices.size(),0,data.textures.size()-1});
		}
		data.draw_ranges.back().index_count += part.indices.size();
		for (auto index : part.indices) data.indices.push_back(unsigned(data.vertices.size())+index);
		data.vertices.insert(data.vertices.end(),part.vertices.begin(),part.vertices.end());
		data.normals.insert(data.normals.end(),part.normals.begin(),part.normals.end());
		data.texture_coordinates.insert(data.texture_coordinates.end(),part.texture_coordinates.begin(),part.texture_coordinates.end());
		data.skin.resize(data.vertices.size(),SkinVertex{{std::uint8_t(joint)},{1.f}});
	}
	return data;
}

Mat4 BuildingModel::PartPose(unsigned part, GunPose gun) const
{
	const auto* spec = Defense(structure);
	if (!spec || !part) return {};
	const auto turn = rotation_y(gun.yaw);
	if (part==1) return structure==Structure::Turret ? turn : Mat4{};
	if (structure==Structure::Tower) return turn;
	const Vec3 pivot{0,spec->muzzleHeight,0};
	return turn*translation(pivot)*rotation_x(gun.pitch)*translation(pivot*-1);
}

void BuildingModel::Load(Renderer3D& renderer, const std::string& path, Structure type)
{
	structure = type;
	if (type==Structure::Clinic || type==Structure::AmmoTent || type==Structure::Airfield)
		marking = renderer.create_mesh(BuildingMark(type));
	if (type==Structure::HQ || type==Structure::Garage || type==Structure::Barracks ||
		type==Structure::Depot || type==Structure::Airfield || type==Structure::Radar || type==Structure::Turret)
	{
		LoadMachine(renderer,path);
		if (type==Structure::Barracks && islands!=unsigned(BarracksPart::Count))
			throw std::runtime_error("Missing breakaway component in "+path);
		return;
	}
	if (Defense(type))
	{
		auto data = DefenseMesh(*this,path);
		platform = bounds[0]; // Rotating guns and roofs can overhang the base.
		mesh = CreateTeamMesh(renderer,data);
		return;
	}
	auto source = load_gltf(path.c_str(),{.load_normals=true,.load_textures=true});
	MeshData data;
	platform = source.bounds;
	data.textures = std::move(source.textures);
	data.draw_ranges = std::move(source.draw_ranges);
	data.bounds = source.bounds;
	// Keep materials in draw order. Each triangle follows one rigid body.
	const auto middle = (source.bounds.min+source.bounds.max)*.5f;
	std::array<bool,maxParts> used{};
	std::array<unsigned,maxParts> groups{};
	for (std::size_t face=0;face<source.indices.size();face+=3)
	{
		const auto a = source.vertices[source.indices[face]].position;
		const auto b = source.vertices[source.indices[face+1]].position;
		const auto c = source.vertices[source.indices[face+2]].position;
		const auto center = (a+b+c)*(1.f/3)-middle;
		const unsigned sector = center.y>0 ? (center.x>0 ? 4u : 5u)+(center.z>0 && center.x<=0 ? 1u : 0u) :
			(center.x>0 ? 2u : 0u)+(center.z>0 ? 1u : 0u);
		if (!used[sector])
		{
			used[sector] = true;
			groups[sector] = islands;
			bounds[groups[sector]] = {a,a};
			++islands;
		}
		const unsigned group = groups[sector];
		auto& box = bounds[group];
		for (unsigned i=0;i<3;++i)
		{
			const auto index = source.indices[face+i];
			const auto p = source.vertices[index].position;
			box.min={std::min(box.min.x,p.x),std::min(box.min.y,p.y),std::min(box.min.z,p.z)};
			box.max={std::max(box.max.x,p.x),std::max(box.max.y,p.y),std::max(box.max.z,p.z)};
			data.indices.push_back(unsigned(data.vertices.size()));
			data.vertices.push_back(source.vertices[index]);
			data.normals.push_back(source.normals[index]);
			data.texture_coordinates.push_back(source.texture_coordinates[index]);
			data.skin.push_back({{std::uint8_t(group)},{1.f}});
		}
	}
	const bool canvas = type==Structure::Clinic || type==Structure::AmmoTent;
	mesh = CreateTeamMesh(renderer,data,canvas ? Paint::GreenCanvas : Paint::Materials);
}

static Mat4 Orientation(unsigned facing)
{
	return rotation_y(-float(facing+1)*std::numbers::pi_v<float>*.5f);
}

// The damage box can be shorter than the roof, stacks or antenna.
float BuildingModel::RoofHeight() const
{
	float top = 0;
	for (unsigned i=0;i<islands;++i) top = std::max(top,bounds[i].max.y);
	return top;
}

void BuildingModel::Draw(const DrawContext& context, Vec3 point, Color color,
	unsigned facing, bool ghost, GunPose gun, float rise, MachineTime time) const
{
	const float fade = ghost ? .375f : 0.f;
	// Keep the model rigid. Terrain and the pool hide the unpoured part.
	if (rise<1) point.y -= (1-rise)*RoofHeight();
	const auto root = translation(point)*Orientation(facing);
	if (islands)
	{
		Palette bind{};
		Pose(bind,time,gun);
		context.renderer.draw_lit(mesh,root,context.view_projection,context.eye,
			context.light,color,true,context.fog,std::span(bind).first(Joints()),fade);
	}
	if (marking && !ghost) context.DrawMesh(marking,root,{},false);
}

void BuildingModel::DrawUpgrade(const DrawContext& context, Vec3 point, Color color,
	unsigned facing, float progress, bool ghost) const
{
	if (progress<=0 || !upgrade) return;
	const float height = progress*progress*(3-2*progress);
	const auto root = translation(point)*Orientation(facing)*scaling({1,std::max(.01f,height),1});
	context.renderer.draw_lit(upgrade,root,context.view_projection,context.eye,
		context.light,color,false,context.fog,{},ghost ? .375f : 0.f);
}

static void LaunchHQPart(DebrisPart& part, HQPart id, std::minstd_rand& random)
{
	// The can lies along local Z. Launch in building space, then rotate into the world.
	constexpr float facing = -1.f;
	switch (id)
	{
	case HQPart::Platform:
		part.velocity = {0,1,0};
		part.spin = {};
		break;
	case HQPart::Can:
		part.velocity = {Roll(random,-1.f,1.f),Roll(random,6.f,8.f),facing*4.f};
		// The shelter is half a can with an open underside. Tip it off
		// the platform without spinning the label out of sight.
		part.spin = {facing*Roll(random,.7f,1.f),Roll(random,-.5f,.5f),0};
		break;
	case HQPart::Dish:
		part.velocity = {facing*2.f,14.f,-facing*3.f};
		part.spin = Scatter(random,8.f);
		break;
	case HQPart::Tower:
	case HQPart::Mast:
		part.velocity = {-facing*4.f,9.f,facing*3.f};
		part.spin = {0,0,facing*Roll(random,4.f,6.f)};
		break;
	default:
		part.velocity = {facing*(id==HQPart::SmallPanel ? 4.f : -3.f),Roll(random,8.f,12.f),-facing*4.f};
		part.spin = Scatter(random,5.f);
	}
}

static void LaunchBarracksPart(DebrisPart& part, BarracksPart id, std::minstd_rand& random)
{
	using enum BarracksPart;
	if (id==Platform) return;
	// Push the machinery away from the center, then let the hose and
	// stacks tumble above it without tearing triangles off the housing.
	constexpr Vec3 kick[]{{},{-4,4,3},{5,7,2},{-1,5,-5},{2,10,-4},{3,12,4},{-5,10,2},{3,5,-5},{0,6,1}};
	part.velocity = kick[unsigned(id)]+Scatter(random,.8f);
	part.spin = Scatter(random,id>=Hose ? 5.f : 1.6f);
}

static void RotateLaunch(DebrisPart& part, unsigned heading)
{
	// Match Orientation. Local -Z is the front of each model.
	const auto rotate = [heading](Vec3 v) {
		return Front(heading+1)*v.x-Front(heading)*v.z+Vec3{0,v.y,0};
	};
	part.velocity = rotate(part.velocity);
	part.spin = rotate(part.spin);
}

void Map::Shatter(Vec3 point, Team team, Structure type, unsigned facing, int worth, GunPose gun, MachineTime time,
	bool upgraded, WallGrid::Mask wall)
{
	const auto layout = wall ? std::optional<WallLayout>{std::in_place,yard,point,wall} : std::nullopt;
	const auto& model = layout ? WallModel(layout->count) : Model(type,time.hqLevel);
	Remains effect;
	explosions.push_back({point,type==Structure::Wall ? 2.f : type>=Structure::Garage ? 7.f : 4.f,
		type==Structure::Wall ? Explosion::Impact : Explosion::Building,remains.size()});
	effect.origin = point;
	effect.tint = TeamColor(team);
	effect.building = &model;
	effect.worth = worth;
	effect.partCount = model.islands;
	BuildingModel::Palette pose{};
	if (type==Structure::Door)
	{
		const auto& clip = doorClips[0];
		clip.sample_clamped(clip.duration*time.passage/Door::duration,std::span(pose).first(Door::parts));
	}
	else model.Pose(pose,time,gun);
	for (unsigned parent : model.attachments)
	{
		const auto detail = model.islands+effect.attachments.size();
		effect.attachments.push_back(RelativePose(pose[parent],pose[detail]));
	}
	std::array<DebrisPart,10> parts;
	for (unsigned i=0;i<effect.partCount;++i)
	{
		auto& part = parts[i];
		if (layout)
		{
			// Each stack comes away from the actual bend at the point of impact.
			const auto& stack = layout->parts[i];
			part.pose = translation(point)*stack.pose;
			part.half_extent = stack.half_extent;
			effect.transforms[i] = layout->Stretch(i);
			part.velocity = (Offset(part.pose)-point)*1.9f+Scatter(debrisRandom,2.f)+Vec3{0,6,0};
			part.spin = Scatter(debrisRandom,6.f);
			continue;
		}
		const auto& box = model.bounds[i];
		const auto center = (box.min+box.max)*.5f;
		if (type==Structure::Door)
		{
			// Preserve the visible panel width and center as the slider breaks.
			const float width = pose[i].values[0]*Door::Stretch(facing);
			auto at = Offset(pose[i]*translation(center));
			at.x *= Door::Stretch(facing);
			part.pose = Door::Frame(point,facing)*translation(at);
			part.half_extent = (box.max-box.min)*.5f;
			part.half_extent.x *= width;
			effect.transforms[i] = simplegl::scaling({width,1,1})*translation(center*-1);
			part.velocity = (Offset(part.pose)-point)*1.1f+Scatter(debrisRandom,2.f)+Vec3{0,6,0};
			part.spin = Scatter(debrisRandom,6.f);
			continue;
		}
		part.pose = translation(point)*Orientation(facing)*pose[i]*translation(center);
		part.half_extent = (box.max-box.min)*.5f;
		for (auto* extent : {&part.half_extent.x,&part.half_extent.y,&part.half_extent.z})
			*extent = std::max(.08f,*extent);
		effect.transforms[i] = translation(center*-1);
		if (type==Structure::HQ || type==Structure::Barracks)
		{
			if (type==Structure::HQ) LaunchHQPart(part,HQPart(i),debrisRandom);
			else LaunchBarracksPart(part,BarracksPart(i),debrisRandom);
			RotateLaunch(part,facing);
			continue;
		}
		const auto out = Offset(part.pose)-point;
		part.velocity = out*1.6f+Scatter(debrisRandom,4.f);
		part.velocity.y = Roll(debrisRandom,6.f,15.f);
		part.spin = Scatter(debrisRandom,6.f);
	}
	if (upgraded && model.upgrade)
	{
		// The extra mold is a separate physical piece. The wreck still owns
		// exactly one salvage balance for both the building and the upgrade.
		const auto& box = model.upgradeBounds;
		const auto center = (box.max+box.min)*.5f;
		auto& part = parts[effect.partCount];
		part.pose = translation(point)*Orientation(facing)*translation(center);
		part.half_extent = (box.max-box.min)*.5f;
		part.velocity = (Offset(part.pose)-point)*1.7f+Vec3{0,9,0};
		part.spin = Scatter(debrisRandom,4.f);
		effect.transforms[effect.partCount++] = translation(center*-1);
	}
	effect.bodies = std::make_unique<Debris>(physics,std::span(parts).first(effect.partCount));
	remains.push_back(std::move(effect));
}

Mat4 Remains::Pose(unsigned i, float interpolation) const
{
	return bodies->transform(i,interpolation)*transforms[i];
}

float Remains::Dissolve() const
{
	return std::max(0.f,1.f-float(freeze-age)/24);
}

unsigned Deposit::Model() const
{
	return worth<20 ? unsigned(-scrapId)%2 : worth<64 ? 2u : 3u;
}

float Deposit::Width() const
{
	return std::min(6.f,.8f+.44f*std::sqrt(float(worth)));
}

void Map::Melt(const Remains& effect)
{
	// The hip and chassis track the final resting place. Buildings leave
	// their material at the foundation even if the roof flew over a wall.
	Vec3 point = effect.origin;
	if (effect.landing) point = {effect.landing->x,0,effect.landing->y};
	else if (!effect.building) point = effect.bodies->center(0);
	Spill(point,effect.worth,effect.tint);
	Spill(point,effect.energyCargo,{70,204,255},ResourceKind::Energy);
}

void Map::Spill(Vec3 point, int worth, Color tint, ResourceKind kind)
{
	if (!worth) return;
	// A flying wreck may clear the terrain entirely. Keep the whole stain
	// inside the yard and project inaccessible landings onto dry truck routes.
	point.x = std::clamp(point.x,-yard.extent,yard.extent);
	point.z = std::clamp(point.z,-yard.extent,yard.extent);
	point = yard.Surface(point);
	const auto cell = unsigned(navigation.Index(point));
	const bool unsafe = !yard.Contains(point,3.f) || point.y<yard.waterline;
	if (unsafe || salvageBlocked[cell])
	{
		const auto bay = navigation.NearestOpen(point,0,salvageBlocked);
		// The suction beam can reach past a truck's wheel clearance.
		// Keep distinct stains in place if a truck can already load them.
		if (unsafe || Pickup{0,0,point,{}}.Distance(bay)>loadingReach) point = bay;
	}
	Deposit* pool = nullptr;
	float best = 5.5f*5.5f;
	for (auto& other : deposits)
	{
		if (other.kind!=kind) continue;
		const auto delta = other.origin-point;
		const auto distance = dot(delta,delta);
		if (distance>best || std::abs(delta.y)>1.6f) continue;
		if (distance>.25f && physics.cast_ray(point+Vec3{0,1,0},delta)) continue;
		pool = &other;
		best = distance;
	}
	if (!pool)
	{
		// A loaded truck or HQ can drop both currencies. Spread their
		// markers so a player can pick either with the mouse. Keep the
		// original landing spot if there is no safe alternative.
		if (kind==ResourceKind::Energy && std::ranges::any_of(deposits,[&](const Deposit& other) {
			const auto d = point-other.origin;
			return other.kind!=kind && dot(d,d)<25;
		}))
		{
			for (unsigned i=0;i<8;++i)
			{
				const auto nearby = yard.Surface(point+WallGrid::Direction(i)*6);
				if (!yard.Contains(nearby,3) || nearby.y<yard.waterline ||
					salvageBlocked[unsigned(navigation.Index(nearby))] ||
					physics.cast_ray(point+Vec3{0,1,0},nearby-point)) continue;
				point = nearby;
				break;
			}
		}
		deposits.push_back({nextScrap--,worth,point,tint,kind});
		return;
	}
	// Keep the older location as well as its ID. A truck that already
	// started loading will finish and leave any overflow for another trip.
	const auto mix = [&](int a,int b) {
		return std::uint8_t((a*pool->worth+b*worth)/(pool->worth+worth));
	};
	pool->tint = {mix(pool->tint.r,tint.r),mix(pool->tint.g,tint.g),mix(pool->tint.b,tint.b)};
	pool->worth += worth;
}

static constexpr float gravity = 32.f;

void Mission::ScatterPlastik(const Building& b, std::optional<Vec3> impact, int worth)
{
	auto& random = map.clumpRandom;
	const auto offset = impact.value_or(b.point)-b.point;
	const bool directed = offset.x*offset.x+offset.z*offset.z>.01f;
	const float heading = directed ? sim::atan2(offset.x,offset.z) : Roll(random,0,6.28f);
	const float radius = b.Radius();
	const float height = std::clamp(offset.y,.55f,b.Height());
	const Vec3 contact{std::clamp(offset.x,-radius,radius),height,std::clamp(offset.z,-radius,radius)};
	const auto tint = TeamColor(Team(b.side));
	const int count = std::min(3,1+worth/4);
	for (int i=0;i<count;++i)
	{
		// Spread from the struck face. Hits smaller than one plastik still
		// throw a tiny fleck, but have no material to deposit yet.
		const float angle = heading+Roll(random,-1.45f,1.45f);
		const Vec3 out{sim::sin(angle),0,sim::cos(angle)};
		const auto edge = out*(1.f/std::max(std::abs(out.x),std::abs(out.z)));
		const auto start = b.point+(directed ? contact : edge*radius+Vec3{0,height,0});
		const auto aim = b.point+edge*(HalfFootprint(b.type)+Roll(random,3.f,6.f));
		const auto landing = Ground(aim,true);
		const int share = worth/count+int(i<worth%count);
		// Bound the draw cost during a barrage without losing any salvage.
		if (map.clumps.size()>=128)
		{
			map.Spill(landing,share,tint);
			continue;
		}
		const float flight = Roll(random,.55f,.82f);
		// Leave the last part of horizontal travel for the bounce.
		auto velocity = (landing-start)*(.88f/flight);
		velocity.y = (landing.y-start.y)/flight+.5f*gravity*flight;
		const float size = (share ? .72f+.09f*float(std::min(share,6)) : .43f)*Roll(random,.83f,1.17f);
		map.clumps.push_back({start,start,velocity,tint,size,Roll(random,-17.f,17.f),share});
	}
}

void Map::StepClumps()
{
	constexpr float dt = 1.f/Remains::rate;
	std::erase_if(clumps,[&](FlyingClump& chip) {
		++chip.age;
		chip.previous = chip.position;
		chip.velocity.y -= gravity*dt;
		chip.position = chip.position+chip.velocity*dt;
		const float floor = yard.Surface(chip.position).y+.28f*chip.size;
		if (chip.position.y>floor) return false;
		if (!chip.bounced)
		{
			chip.position.y = floor;
			chip.velocity = chip.velocity*.38f;
			chip.velocity.y = std::abs(chip.velocity.y);
			chip.bounced = true;
			return false;
		}
		// Bounce clear of live structures before checking permanent terrain.
		auto point = chip.position;
		if (yard.Contains(point) && navigation.Blocked(unsigned(navigation.Index(point))))
			point = navigation.NearestOpen(point);
		Spill(point,chip.worth,chip.tint);
		return true;
	});
}

void Map::DrawDeposits(const DrawContext& context) const
{
	for (const auto& chip : clumps)
	{
		const auto at = chip.previous+(chip.position-chip.previous)*context.interpolation;
		if (!context.Seen(at) || !context.bounds.Visible(at,4)) continue;
		const float angle = chip.spin*(float(chip.age)-1+context.interpolation)/Remains::rate;
		const float s = chip.size;
		const auto pose = translation(at)*rotation_y(angle)*rotation_x(angle*1.4f)*
			scaling({s,2.8f*s,s})*translation({0,-.115f,0});
		const auto lift = [](int c) { return std::uint8_t(std::min(255,12+c*5/4)); };
		context.DrawMesh(blobs[0],pose,{lift(chip.tint.r),lift(chip.tint.g),lift(chip.tint.b)},false);
	}
	for (const auto& pool : deposits)
	{
		if (!context.Seen(pool.origin)) continue;
		const float size = pool.Width();
		const auto point = pool.origin + Vec3{0,.04f,0};
		if (!context.bounds.Visible(point,size*2)) continue;
		const auto pose = translation(point)*rotation_y(float(pool.scrapId)*2.4f)*scaling({size,std::min(3.f,size),size});
		context.DrawMesh(blobs[pool.Model()],pose,pool.tint,false);
	}
}

// Sample each loose piece at its current location. A roof or turret can
// be far from the original wreck when the next shell lands.
static void BlastDebris(Remains& wreck, std::size_t index, std::span<const Explosion> blasts)
{
	for (unsigned i=0;i<wreck.partCount;++i)
	{
		const auto center = wreck.bodies->center(i);
		Vec3 kick{};
		for (const auto& blast : blasts)
		{
			if (blast.source==index) continue;
			const auto delta = center-blast.point;
			const float distance2 = dot(delta,delta);
			const float reach = blast.radius*1.25f;
			if (distance2>=reach*reach) continue;

			// Ground bursts deflect upward. Soften the center so a direct
			// hit lifts the body instead of dividing by a tiny distance.
			const float distance = std::sqrt(distance2);
			const float strength = std::min(16.f,8.f+blast.radius)*(1-distance/reach);
			const auto outward = delta*(1/std::max(distance,.8f));
			kick = kick+(outward+Vec3{0,.72f,0})*strength;
		}
		const float speed2 = dot(kick,kick);
		if (speed2<.01f) continue;

		// Limit simultaneous chain reactions. Heavy chassis and foundations
		// move less than loose pieces. Jolt keeps the soldier joints linked.
		const float response = wreck.vehicle ? (i==0 ? .36f : .75f) :
			wreck.building ? (i==0 ? .28f : .65f) : 1.f;
		kick = kick*(response*std::min(1.f,18.f/std::sqrt(speed2)));
		wreck.bodies->add_velocity(i,kick,cross({0,1,0},kick)*.65f);
	}
}

void Map::Step(std::span<const std::unique_ptr<Player>> pilots)
{
	const auto check = [&](ArmyMen& actor,float yaw) {
		if (!actor.fallen) return;
		if (actor.fallen->y < -30) { actor.fallen.reset(); return; }
		Fall(*actor.fallen,yaw,actor.motion,actor.team,actor.lastHit,actor.rank,actor.material);
		actor.fallen.reset();
		actor.lastHit = {};
	};
	for (auto& player : pilots) check(*player,-player->yaw);
	for (auto* unit : units) check(*unit,unit->heading+std::numbers::pi_v<float>);

	// Resolve once, after this tick's casualties have their Jolt bodies.
	if (!explosions.empty())
	{
		// Wreck indices stay stable until the melt pass below.
		for (std::size_t i=0;i<remains.size();++i) BlastDebris(remains[i],i,explosions);
		explosions.clear();
	}
	physics.step();
	StepClumps();
	for (auto& effect : remains)
		if (++effect.age==Remains::freeze) Melt(effect);
	std::erase_if(remains,[](const Remains& effect) { return effect.age>=Remains::freeze; });
}

void Remains::Draw(const Map& map, const DrawContext& context) const
{
	if (!vehicle && !building)
	{
		// The soldier stays connected. Cull the body as a whole before
		// interpolating the skinned joints.
		const auto center = bodies->center(0);
		if (!context.Seen(center) || !context.bounds.Visible(center,6)) return;
		const auto& uniform = map.soldier.uniforms[unsigned(rank)];
		std::array<Mat4,10> palette;
		for (unsigned i=0;i<palette.size();++i) palette[i] = Pose(i,context.interpolation);
		uniform.DrawPose(context,{},tint,palette,Dissolve());
		return;
	}

	// A flying turret can cross the fog boundary independently of the
	// chassis. Check the cheap physics centers before building any poses.
	unsigned visible = 0;
	for (unsigned i=0;i<partCount;++i)
	{
		const auto center = bodies->center(i);
		if (context.Seen(center) && context.bounds.Visible(center,14)) visible |= 1u<<i;
	}
	if (!visible) return;
	// Rigid islands share a draw call. Move hidden islands beyond the far
	// plane, retaining valid normals and the same attachment hierarchy.
	const auto part = [&](unsigned i) {
		return visible & (1u<<i) ? Pose(i,context.interpolation) :
			translation(context.eye+Vec3{0,-10.f*Yard::maxExtent,0});
	};
	if (building)
	{
		if (visible & ((1u<<building->islands)-1))
		{
			BuildingModel::Palette palette{};
			for (unsigned i=0;i<building->islands;++i) palette[i] = part(i);
			for (unsigned i=0;i<attachments.size();++i)
				palette[building->islands+i] = palette[building->attachments[i]]*attachments[i];
			context.DrawMesh(building->mesh,{},tint,false,std::span(palette).first(building->Joints()),{},Dissolve());
		}
		if (visible & (1u<<building->islands))
			context.DrawMesh(building->upgrade,Pose(building->islands,context.interpolation),tint,false,{},{},Dissolve());
	}
	else
	{
		if ((visible & 1) && vehicle->wheels)
		{
			const std::array<Mat4,4> rest{};
			context.DrawMesh(vehicle->wheels,Pose(0,context.interpolation),{60,57,53},false,rest);
		}
		if ((visible & 1) && vehicle->tracks) context.DrawMesh(vehicle->tracks,Pose(0,context.interpolation),{60,57,53},false);
		const Color scorched{std::uint8_t(32+tint.r/4),std::uint8_t(30+tint.g/4),std::uint8_t(30+tint.b/4)};
		if (vehicle->motion.joint_count)
		{
			TankModel::Palette pose{};
			for (unsigned i=0;i<3;++i) pose[i] = part(i);
			for (unsigned i=0;i<attachments.size();++i) pose[i+3] = pose[0]*attachments[i];
			context.DrawMesh(vehicle->base,{},scorched,false,std::span(pose).first(vehicle->motion.joint_count),{},Dissolve());
			return;
		}
		const Mesh3D* parts[]{&vehicle->base,&vehicle->turret,&vehicle->cannon};
		for (unsigned i=0;i<3;++i)
			if (visible & (1u<<i))
				context.DrawMesh(*parts[i],Pose(i,context.interpolation),scorched,false,{},{},Dissolve());
	}
}
