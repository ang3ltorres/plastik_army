#include "game.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

using simplegl::Vec3;
static constexpr float turn = 2.f * std::numbers::pi_v<float>;
using enum Player::Button;

static Vec3 Forward(float heading)
{
	return {std::sin(heading),0,std::cos(heading)};
}

static void Drive(Map& map, Tank& tank, unsigned keys, float seconds)
{
	auto& path = tank.patrol;
	path.previous = path.position;
	path.previous_heading = path.heading;
	const float steering = float(bool(keys & Left))-float(bool(keys & Right));
	float throttle = float(bool(keys & ForwardKey))-float(bool(keys & Back));
	if (tank.kind == VehicleKind::Plane && path.position.y >= 8)
		throttle = throttle < 0 ? .25f : throttle > 0 ? 1.f : .55f;
	if (!steering && !throttle) return;
	const float heading = std::remainder(path.heading + steering*path.turn_speed*seconds,turn);
	const auto axis = Forward(heading);
	const Vec3 side{axis.z,0,-axis.x};
	auto next = path.position + axis*(throttle*path.speed*seconds);
	if (tank.Airborne())
	{
		path.heading = heading;
		if (path.position.y >= 8) path.position = next;
		return;
	}
	// Probe just outside the hull to avoid hitting its own Jolt body.
	const float length = tank.kind==VehicleKind::Jeep ? 2.25f : tank.Builder() ? 2.7f : 5.5f;
	const float width = tank.kind==VehicleKind::Jeep ? 1.4f : tank.Builder() ? 1.7f : 2.5f;
	for (float end : {-1.f,1.f})
	{
		if (!steering && throttle*end < 0) continue;
		for (float edge : {-1.f,0.f,1.f})
		{
			const auto probe = next + axis*(end*length) + side*(edge*width);
			const auto ground = map.physics.cast_ray(probe+Vec3{0,4,0},{0,-8,0});
			if (!ground || std::abs(4-8*(*ground)) > 1.2f) return;
			if (edge == 0 && throttle*end > 0)
				next.y += (4-8*(*ground))*seconds*2.f;
		}
	}
	path.position = next;
	path.heading = heading;
}

PlayerView Game::Camera(float interpolation) const
{
	if (mission.Strategic()) return strategy.View();
	const auto& player = mission.Local();
	if (!vehicle)
	{
		auto view = player.View(interpolation);
		// Mouse look is local even while waiting for the next host tick.
		const float elevation = lookPitch+player.recoil*.044f;
		view.direction = Vec3{std::sin(lookYaw),0,-std::cos(lookYaw)}*std::cos(elevation)
			+ Vec3{0,std::sin(elevation),0};
		return view;
	}
	const auto shell = vehicle->Shell();
	return {vehicle->patrol.position,shell.origin,shell.direction};
}

void Game::DriveTank(Player& pilot, Tank& tank, float dt)
{
	if (!tank.driver || !tank.armor) return;
	const float heading = tank.patrol.heading;
	const auto keys = pilot.buttons;
	Drive(map,tank,keys,dt);
	if (tank.Airborne())
	{
		const auto turnDelta = std::remainder(heading-tank.patrol.heading,turn);
		pilot.yaw += turnDelta;
		if (&pilot==&mission.Local()) lookYaw += turnDelta;
		const auto p = tank.patrol.position;
		const bool clear = !mission.tracks.blocked[unsigned(mission.tracks.Index(p))];
		const bool climb = (keys & Climb) || ((keys & ForwardKey) && p.y < tank.spec.altitude);
		tank.Fly(dt,(keys & Land) && clear ? -1.f : climb ? 1.f : 0.f);
	}
	if (auto shell = tank.AimCannon(std::numbers::pi_v<float>-pilot.yaw,pilot.pitch,
		pilot.trigger || (keys & Player::Fire),pilot.reloadRequested)) AddShot(*shell);
}
