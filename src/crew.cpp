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
	const float length = tank.Robot() ? 1.3f : tank.kind==VehicleKind::Halftrack ? 3.3f :
		tank.Medic() ? 2.45f : tank.kind==VehicleKind::Jeep ? 2.25f : tank.Collector() ? 3.1f : tank.Builder() ? 2.7f : 5.5f;
	const float width = tank.Robot() ? .85f : tank.kind==VehicleKind::Halftrack ? 1.65f :
		tank.kind==VehicleKind::Jeep || tank.Medic() ? 1.4f : tank.Collector() ? 1.9f : tank.Builder() ? 1.7f : 2.5f;
	for (float end : {-1.f,1.f})
	{
		if (!steering && throttle*end < 0) continue;
		for (float edge : {-1.f,0.f,1.f})
		{
			const auto probe = next + axis*(end*length) + side*(edge*width);
			const auto ground = map.yard.Surface(probe);
			if (std::abs(ground.y-next.y)>length*.5f+.2f ||
				map.navigation.blocked[unsigned(map.navigation.Index(ground))]) return;
			// Buildings and moving vehicles may block the probe. Ignore the
			// driver's own articulated hull when turning on the incline.
			if (map.physics.cast_ray(ground+Vec3{0,3,0},{0,-2.65f,0},nullptr,tank.colliders)) return;
		}
	}
	path.position = map.yard.Surface(next);
	path.heading = heading;
}

bool Game::UsingOptic() const
{
	return ((vehicle && vehicle->Armed()) || mission.Local().defense) && !mission.Strategic() && (mission.Local().buttons & Player::Aim);
}

bool Game::HasGunControl() const
{
	if (mission.Local().defense) return true;
	if (!vehicle || !vehicle->Armed() || mission.Strategic()) return false;
	const auto seat = mission.roster[unsigned(mission.Local().controlled)].Seat();
	if (seat>=2) return mission.Local().equipped_weapon!=Weapon::None;
	return seat==1 || !vehicle->crew[1] || !vehicle->crew[1]->pilot;
}

Shot Game::VehicleRay() const
{
	const auto& player = mission.Local();
	const auto seat = mission.roster[unsigned(player.controlled)].Seat();
	return seat>=2 ? WindowAim(*vehicle,player,seat) : vehicle->Shell();
}

PlayerView Game::Camera(float interpolation) const
{
	if (mission.Strategic()) return strategy.View();
	const auto& player = mission.Local();
	if (const auto* gun = mission.LocalDefense())
	{
		const auto sight = gun->Sight(lookYaw,lookPitch);
		return {gun->point,sight.origin,sight.direction};
	}
	if (!vehicle)
	{
		auto view = player.View(interpolation);
		// Mouse look is local even while waiting for the next host tick.
		const float elevation = lookPitch+player.recoil*.044f;
		view.direction = Vec3{std::sin(lookYaw),0,-std::cos(lookYaw)}*std::cos(elevation)
			+ Vec3{0,std::sin(elevation),0};
		return view;
	}
	// Follow aim independently of hull steering. Start the collision ray above
	// the roof, then draw the boom in when a wall would hide the vehicle.
	const auto& path = vehicle->patrol;
	const auto center = path.previous+(path.position-path.previous)*interpolation;
	const auto seat = mission.roster[unsigned(player.controlled)].Seat();
	if (UsingOptic())
	{
		// Use the actual firing pose, including pitch stops and door arcs.
		// A driver with a separate gunner gets an independent observation view.
		if (HasGunControl() || seat>=2)
		{
			const auto shot = VehicleRay();
			return {center,shot.origin,shot.direction};
		}
		const auto direction = Vec3{std::sin(lookYaw),0,-std::cos(lookYaw)}*std::cos(lookPitch)
			+ Vec3{0,std::sin(lookPitch),0};
		return {center,center+Vec3{0,2,0}+Forward(path.heading),direction};
	}
	float yaw = lookYaw;
	if (seat>=2)
	{
		const float centerYaw = turn*.5f-path.heading+(seat==2 ? -turn*.25f : turn*.25f);
		yaw = centerYaw+std::clamp(std::remainder(yaw-centerYaw,turn),-1.42f,1.42f);
	}
	const Vec3 ahead{std::sin(yaw),0,-std::cos(yaw)};
	const float distance = vehicle->Airborne() ? 19.f : vehicle->kind==VehicleKind::Jeep ? 11.f : 14.f;
	const float tilt = std::clamp(.24f-lookPitch*.76f,-.16f,1.28f);
	const auto direction = ahead*std::cos(tilt)-Vec3{0,std::sin(tilt),0};
	const auto& rig = vehicle->parts;
	const float roof = std::max(rig.hull_center.y+rig.half_extent.y,rig.turret_center.y+rig.turret_half_extent.y);
	const auto pivot = center+Vec3{0,std::max(4.5f,roof+1.2f),0};
	const auto boom = direction*(-distance);
	float reach = 1;
	if (const auto hit = map.physics.cast_ray(pivot,boom))
		reach = std::max(.04f,*hit-.4f/distance);
	// Frame the hull above the lower HUD while leaving room to aim.
	const float pitch = std::lerp(1.42f,tilt+.13f,std::min(1.f,reach*1.6f));
	return {center,pivot+boom*reach,ahead*std::cos(pitch)-Vec3{0,std::sin(pitch),0}};
}

void Game::DriveTank(Player& pilot, Tank& tank, float dt)
{
	if (!tank.armor || (!tank.Remote() && (!tank.crew[0] || tank.crew[0]->pilot!=&pilot))) return;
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
		tank.Fly(dt,(keys & Land) && clear ? -1.f : climb ? 1.f : 0.f,map.yard.Surface(p).y);
	}
	if (!tank.Armed()) return;
	auto* gunner = tank.crew[1] ? tank.crew[1]->pilot : nullptr;
	auto& aim = gunner ? *gunner : pilot;
	if (auto shell = tank.AimCannon(std::numbers::pi_v<float>-aim.yaw,aim.pitch,
		aim.trigger || (aim.buttons & Player::Fire),aim.reloadRequested)) AddShot(*shell);
	for (unsigned seat=2;seat<tank.Seats();++seat)
	{
		auto* rider = tank.crew[seat] ? tank.crew[seat]->pilot : nullptr;
		if (!rider || !(rider->trigger || ((rider->buttons&Player::Fire) && Spec(rider->equipped_weapon).automatic))) continue;
		const auto ray = WindowAim(tank,*rider,seat);
		if (auto shot = rider->FireRifle(ray.origin,ray.direction*20.f,rider->buttons&Player::Aim,random))
		{
			shot->source = tank.colliders;
			AddShot(*shot);
		}
	}
}

// Keep the shot outside the fuselage. Each door covers its own outward arc.
Shot Game::WindowAim(const Tank& tank, const Player& player, unsigned seat)
{
	const float side = tank.patrol.heading+(seat==2 ? turn*.25f : -turn*.25f);
	const float offset = std::remainder(turn*.5f-player.yaw-side,turn);
	const auto direction = Forward(side+std::clamp(offset,-1.42f,1.42f))*std::cos(player.pitch)
		+ Vec3{0,std::sin(player.pitch),0};
	const auto origin = tank.patrol.position+Vec3{0,2,0}
		+ Forward(side)*(tank.parts.half_extent.x+std::abs(tank.parts.hull_center.x)+.5f);
	return {origin,direction,player.team,false,player.equipped_weapon};
}
