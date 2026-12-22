#include "map.hpp"

#include <cmath>
#include <numbers>

using simplegl::Vec3;
using simplegl::Color;

// Build one static mesh for both GLES and Jolt. All three lanes stay level.
simplegl::MeshData Desktop()
{
	simplegl::MeshData mesh;
	mesh.bounds = {{-164,-2,-114},{164,9,114}};
	const auto box = [&](Vec3 base, Vec3 size, Color color) {
		base.x *= 2; base.z *= 2; size.x *= 2; size.z *= 2;
		for (Vec3 n : {Vec3{1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}})
		{
			const Vec3 u = n.y ? Vec3{0,0,1} : Vec3{0,1,0};
			const auto v = simplegl::cross(n,u);
			const auto i = static_cast<unsigned>(mesh.vertices.size());
			for (auto p : {n-u-v,n+u-v,n+u+v,n-u+v})
			{
				mesh.vertices.push_back({base + Vec3{p.x*size.x,(p.y+1)*size.y,p.z*size.z}*0.5f,color});
				mesh.normals.push_back(n);
			}
			mesh.indices.insert(mesh.indices.end(),{i,i+1,i+2,i,i+2,i+3});
		}
	};
	// Desk planks, pencil tray rim and two pairs of hardcover books.
	for (int i = -5; i <= 5; ++i)
		box({0,-2,10.f*float(i)}, {160,2,10}, i%2 ? Color{182,131,84} : Color{193,143,95});
	for (float s : {-1.f,1.f})
	{
		box({81*s,-2,0},{2,9,114},{115,64,39});
		box({0,-2,56*s},{160,9,2},{115,64,39});
		for (float z : {-18.f,18.f})
		{
			const auto cover = z*s>0 ? Color{40,107,139} : Color{182,60,49};
			box({28*s,0,z},{18,0.6f,10},cover);
			box({28*s,0.6f,z},{17.6f,3.8f,9.7f},{241,217,159});
			box({28*s,4.4f,z},{18,0.6f,10},cover);
			box({28*s,5.01f,z},{11,0.04f,4},{229,184,91});
			box({28*s,5.06f,z},{8,0.04f,1},cover);
		}
		// Two oversized erasers break the sight line along the center line.
		box({0,0,18*s},{12,3.5f,6},{230,114,104});
		box({1,0,18*s},{6,3.6f,6.1f},{65,106,144});
	}
	return mesh;
}

Vec3 Map::Barracks(Team team)
{
	return {unsigned(team)<2 ? -146.f : 146.f,0,team==Team::Green || team==Team::Gray ? 78.f : -78.f};
}

Vec3 Map::Yard(Team team)
{
	auto point = Barracks(team);
	point.x += point.x < 0 ? 16.f : -16.f;
	return point;
}

void Map::Deploy()
{
	for (auto team : default_teams)
	{
		const auto index = unsigned(team);
		const float x = index < 2 ? -1.f : 1.f, z = !index || index == 3 ? 1.f : -1.f;
		const Vec3 home{140*x,0,90*z};
		auto flag = std::make_unique<Flag>(team,home,cube);
		flags[index] = flag.get();
		entities.push_back(std::move(flag));
		const auto base = Barracks(team);
		(void)physics.add_kinematic_box(base+Vec3{0,2,0},{5.5f,2,5.5f});
		for (int cell=0; cell<navigation.width*navigation.height; ++cell)
		{
			const auto offset = navigation.Position(cell)-base;
			if (std::abs(offset.x)<=6 && std::abs(offset.z)<=6) navigation.blocked[unsigned(cell)]=1;
		}
		for (int i = 0; i < teamSize; ++i)
		{
			// Distinct exits prevent simultaneous replacements sharing a capsule.
			const float lane = i==0 ? 68.f : i==1 ? 77.f : i==2 ? 86.f : 71.f+2.f*float((i-3)%7);
			const Vec3 spawn{(i>=10 ? 136.f : 138.f)*x,.05f,lane*z};
			auto unit = std::make_unique<Marksman>(physics,soldier,team,spawn);
			units.push_back(unit.get());
			entities.push_back(std::move(unit));
		}
	}
}

Tank& Map::SpawnVehicle(Team team, VehicleKind kind, Vec3 start)
{
	const auto& rig = kind == VehicleKind::Tank ? tank : *models[unsigned(kind)-1];
	auto vehicle = std::make_unique<Tank>(rig,start,start,kind);
	vehicle->team = team;
	vehicle->manual = true;
	vehicle->patrol.speed *= .52f;
	auto& path = vehicle->patrol;
	path.previous_heading = path.heading = start.x > 0 ? -std::numbers::pi_v<float>/2 : std::numbers::pi_v<float>/2;
	const auto center = [&](Vec3 offset) {
		const float sign = start.x > 0 ? -1.f : 1.f;
		return start+Vec3{sign*offset.z,offset.y,-sign*offset.x};
	};
	const auto hull = physics.add_kinematic_box(center(rig.hull_center),rig.half_extent);
	const auto turret = physics.add_kinematic_box(center(rig.turret_center),rig.turret_half_extent);
	physics.set_kinematic_pose(hull,center(rig.hull_center),path.heading);
	physics.set_kinematic_pose(turret,center(rig.turret_center),path.heading);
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

simplegl::MeshData CaptureRing()
{
	simplegl::MeshData mesh;
	mesh.bounds = {{-12,0,-12},{12,0.1f,12}};
	for (int i = 0; i < 24; ++i)
	{
		const float a = float(i)*std::numbers::pi_v<float>/12;
		Stripe(mesh,{11*std::sin(a),0.07f,11*std::cos(a)},2.1f,0.55f,{},a);
	}
	return mesh;
}

simplegl::MeshData DeskPaint()
{
	simplegl::MeshData mesh;
	mesh.bounds = {{-160,0,-110},{160,0.1f,110}};
	constexpr Color pencil{107,70,47}, cream{236,198,130};
	for (float side : {-1.f,1.f})
	{
		// Ruler ticks along the tray and a strip of colored tape at each HQ.
		Stripe(mesh,{0,0.012f,side*52},160,5,cream);
		for (int i = -39; i <= 39; ++i)
		{
			const float size = i%5 ? 1.5f : 3.8f;
			Stripe(mesh,{float(i)*2,0.031f,side*(54-size/2)},0.3f,size,pencil);
		}
		const auto tape = side < 0 ? Color{48,110,73} : Color{174,81,44};
		Stripe(mesh,{side*76,0.02f,0},4,96,tape);
		for (int i = -11; i <= 11; ++i)
			Stripe(mesh,{side*76,0.04f,float(i)*4},4.4f,1.3f,cream,side*0.45f);
		for (float z : {-36.f,0.f,36.f})
		{
			for (float s : {-1.f,1.f})
				Stripe(mesh,{side*48,0.025f,z+s*1.6f},4.6f,1.4f,cream,-s*side*0.83f);
			for (int i = 0; i < 5; ++i)
				Stripe(mesh,{side*(17+6*float(i)),0.02f,z},2.8f,0.45f,cream);
		}
	}
	for (auto& vertex : mesh.vertices) { vertex.position.x *= 2; vertex.position.z *= 2; }
	return mesh;
}
