#include "map.hpp"
#include "simulation.hpp"

#include <cmath>
#include <numbers>

using simplegl::Vec3;
using simplegl::Color;

Vec3 Map::Headquarters(Team team) const
{
	const auto facing = Facing(unsigned(team),0);
	return yard.Surface(Home(unsigned(team))-Front(facing)*10+Front(facing+1)*8);
}

void Map::Deploy()
{
	units.reserve(starts.size()*teamSize);
	entities.reserve(starts.size()*teamSize);
	for (unsigned index=0;index<starts.size();++index)
	{
		const auto team = Team(index);
		const auto forward = Front(Facing(index,0)), right = Front(Facing(index,1));
		const auto home = Home(index);
		std::array<Vec3,initialInfantry> line;
		for (unsigned i=0;i<line.size();++i)
			line[i] = yard.Surface(home+forward*12+right*(4+4*float(i)))+Vec3{0,.05f,0};

		for (unsigned i=0;i<teamSize;++i)
		{
			auto unit = std::make_unique<Marksman>(physics,soldier,team,line[i%line.size()]);
			// Every slot needs a stable character ID for LAN and saves. Park
			// reserves immediately so Jolt never sees a pile of 128 soldiers.
			if (i>=initialInfantry) unit->Park();
			units.push_back(unit.get());
			entities.push_back(std::move(unit));
		}
	}
}

Tank& Map::SpawnVehicle(Team team, VehicleKind kind, Vec3 start)
{
	const auto& rig = kind == VehicleKind::Tank ? tank : *models[unsigned(kind)-1];
	auto vehicle = std::make_unique<Tank>(physics,yard.field,rig,start,kind);
	vehicle->team = team;
	vehicle->flightLimit = yard.extent-8;
	auto& path = vehicle->patrol;
	const auto forward = Front(Facing(unsigned(team),0)), right = Front(Facing(unsigned(team),1));
	path.previous_heading = path.heading = sim::atan2(forward.x,forward.z);
	const auto center = [&](Vec3 offset) {
		return start+forward*offset.z-right*offset.x+Vec3{0,offset.y,0};
	};
	const auto hull = physics.add_kinematic_box(center(rig.hull_center),rig.half_extent);
	const auto turret = physics.add_kinematic_box(center(rig.turret_center),rig.turret_half_extent);
	if (kind==VehicleKind::Plane)
	{
		// Leave the air between the wings and tail clear. All three boxes
		// follow one hull body, with +Z forward in the physics frame.
		const auto& tail = rig.bounds[2];
		const auto mid = (tail.min+tail.max)*.5f;
		const std::array<simplegl::ColliderBox,3> body{{
			{{},{.54f,rig.half_extent.y,rig.half_extent.z}},
			{simplegl::translation(Vec3{0,1.17f,1.32f}-rig.hull_center),{rig.half_extent.x,.16f,1.2f}},
			{simplegl::translation(Vec3{0,mid.y,-mid.z}-rig.hull_center),(tail.max-tail.min)*.5f}
		}};
		physics.set_kinematic_boxes(hull,body);
	}
	physics.set_kinematic_pose(hull,center(rig.hull_center),path.heading);
	physics.set_kinematic_pose(turret,center(rig.turret_center),path.heading);
	vehicle->colliders = {hull,turret};
	tanks.push_back({vehicle.get(),hull,turret});
	entities.push_back(std::move(vehicle));
	return *tanks.back().actor;
}

// Flat markings have no physics faces. Batch all the paint into a single mesh.
static void Stripe(simplegl::MeshData& mesh, Vec3 p, float width, float depth, Color color, float angle = 0)
{
	const Vec3 u{std::cos(angle)*width/2,0,-std::sin(angle)*width/2};
	const Vec3 v{std::sin(angle)*depth/2,0,std::cos(angle)*depth/2};
	const auto i = static_cast<unsigned>(mesh.vertices.size());
	for (auto corner : {p-u-v,p-u+v,p+u+v,p+u-v})
	{
		mesh.vertices.push_back({corner,color});
		mesh.normals.push_back({0,1,0});
	}
	mesh.indices.insert(mesh.indices.end(),{i,i+1,i+2,i,i+2,i+3});
}

// Paint stays separate from the team tint and never becomes flying debris.
simplegl::MeshData BuildingMark(Structure type)
{
	simplegl::MeshData mesh;
	if (type==Structure::Airfield)
	{
		constexpr Color paint{245,232,165};
		mesh.bounds = {{-1.7f,0,-2},{1.7f,1,2}};
		for (float x : {-1.4f,1.4f}) Stripe(mesh,{x,.9f,0},.6f,4,paint);
		Stripe(mesh,{0,.9f,0},2.2f,.6f,paint);
		return mesh;
	}
	// A field cross and three brass rounds fit both slopes of the canvas.
	const bool clinic = type==Structure::Clinic;
	mesh.bounds = {{-3,0,-2},{3,4,2}};
	for (float side : {-1.f,1.f})
	{
		if (clinic)
		{
			const Vec3 center{side*1.35f,0,0};
			Stripe(mesh,center,1.8f,.64f,{});
			for (float z : {-.74f,.74f}) Stripe(mesh,center+Vec3{0,0,z},.56f,.84f,{});
		}
		else for (float z : {-.54f,0.f,.54f})
		{
			const Color brass{255,204,63};
			Stripe(mesh,{side*.88f,0,z},.75f,.32f,brass);
			Stripe(mesh,{side*.42f,0,z},.17f,.18f,brass);
		}
	}
	for (auto& vertex : mesh.vertices)
	{
		auto& p = vertex.position;
		p.y = clinic ? 3.62f-.66f*std::abs(p.x) : 2.53f-1.04f*std::abs(p.x);
	}
	return mesh;
}

simplegl::MeshData RangeRing()
{
	simplegl::MeshData mesh;
	mesh.bounds = {{-12,0,-12},{12,0.1f,12}};
	for (int i = 0; i < 24; ++i)
	{
		const float a = float(i)*std::numbers::pi_v<float>/12;
		Stripe(mesh,{ringRadius*std::sin(a),0.07f,ringRadius*std::cos(a)},2.1f,0.55f,{},a);
	}
	return mesh;
}

simplegl::MeshData Puddle()
{
	simplegl::MeshData mesh;
	mesh.bounds = {{-1.3f,0,-1.3f},{1.3f,.18f,1.3f}};
	// Concentric rings give the liquid a rounded lip, a dark contact
	// edge and a few soft bulges without a texture or an extra draw.
	constexpr unsigned edges = 48;
	mesh.vertices.push_back({{0,.16f,0}});
	mesh.normals.push_back({0,1,0});
	for (const float r : {.57f,.81f,.93f,1.f})
	{
		const auto base = unsigned(mesh.vertices.size());
		for (unsigned i=0;i<edges;++i)
		{
			const float a = float(i)*2*std::numbers::pi_v<float>/edges;
			const float wave = std::sin(a*7)+.45f*std::sin(a*11);
			const float x = std::sin(a), z = std::cos(a);
			const float at = r*(1+.08f*wave);
			const float edge = std::max(0.f,(r-.81f)/.19f);
			const float height = (.15f+.02f*wave)*(1-edge);
			const auto shade = std::uint8_t(218-122*edge+24*wave);
			mesh.vertices.push_back({{at*x,height,at*z},{shade,shade,shade}});
			mesh.normals.push_back({edge*x,1-edge*.6f,edge*z});
			const auto next = base+(i+1)%edges;
			if (base==1) mesh.indices.insert(mesh.indices.end(),{0,base+i,next});
			else mesh.indices.insert(mesh.indices.end(),{base+i-edges,base+i,next,next,next-edges,base+i-edges});
		}
	}
	return mesh;
}
