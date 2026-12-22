#include "map.hpp"

using simplegl::Vec3;
using simplegl::Color;

// Build one static mesh for both GLES and Jolt. All three lanes stay level.
simplegl::MeshData Desktop()
{
	simplegl::MeshData mesh;
	mesh.bounds = {{-82,-2,-57},{82,9,57}};
	const auto box = [&](Vec3 base, Vec3 size, Color color) {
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
		// Two oversized erasers break the sight line between adjacent presses.
		box({0,0,18*s},{12,3.5f,6},{230,114,104});
		box({1,0,18*s},{6,3.6f,6.1f},{65,106,144});
	}
	return mesh;
}

void Map::Deploy()
{
	for (auto team : {Team::Green,Team::Tan})
	{
		const float side = team == Team::Green ? -1.f : 1.f;
		for (int i = 0; i < 12; ++i)
		{
			const Vec3 spawn{side*(64+4*float(i/4)),0.05f,float(i%4)*5-7.5f};
			auto unit = std::make_unique<Marksman>(physics,soldier,team,spawn);
			units.push_back(unit.get());
			entities.push_back(std::move(unit));
		}
		const Vec3 start{side*54,0,0};
		auto vehicle = std::make_unique<Tank>(tank,start,start);
		vehicle->team = team;
		vehicle->manual = true;
		const auto hull = physics.add_kinematic_box(start+tank.hull_center,tank.half_extent);
		const auto turret = physics.add_kinematic_box(start+tank.turret_center,tank.turret_half_extent);
		tanks.push_back({vehicle.get(), hull, turret});
		entities.push_back(std::move(vehicle));
	}
}
