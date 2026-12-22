#pragma once

#include "armymen.hpp"

class Map;
struct TankModel;

// The mesh outlives its actor's respawn. Only the first ten seconds need Jolt.
struct Remains
{
	static constexpr int rate = simplegl::PhysicsWorld::ticks_per_second;
	static constexpr int freeze = 10*rate, fade = 60*rate, expire = 63*rate;
	int age{};
	const TankModel* vehicle{};
	bool building{};
	simplegl::Color tint;
	simplegl::Vec3 origin;
	std::unique_ptr<simplegl::Debris> bodies;
	// While moving these map mesh coordinates into rigid body space. Once
	// frozen they contain final skin matrices or individual part transforms.
	std::array<simplegl::Mat4,10> transforms;

	void Update();
	void Draw(const Map& map, const DrawContext& context) const;
	[[nodiscard]] float Dissolve() const;
	[[nodiscard]] simplegl::Mat4 Pose(unsigned part, float interpolation) const;
};
