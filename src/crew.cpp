#include "game.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

using simplegl::Vec3;
static constexpr float turn = 2.f * std::numbers::pi_v<float>;
using enum Player::Button;

static Vec3 Forward(float heading)
{
	return {sim::sin(heading),0,sim::cos(heading)};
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
		view.direction = Vec3{sim::sin(lookYaw),0,-sim::cos(lookYaw)}*sim::cos(elevation)
			+ Vec3{0,sim::sin(elevation),0};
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
		const auto direction = Vec3{sim::sin(lookYaw),0,-sim::cos(lookYaw)}*sim::cos(lookPitch)
			+ Vec3{0,sim::sin(lookPitch),0};
		return {center,center+Vec3{0,2,0}+Forward(path.heading),direction};
	}
	float yaw = lookYaw;
	if (seat>=2)
	{
		const float centerYaw = turn*.5f-path.heading+(seat==2 ? -turn*.25f : turn*.25f);
		yaw = centerYaw+std::clamp(std::remainder(yaw-centerYaw,turn),-1.42f,1.42f);
	}
	const Vec3 ahead{sim::sin(yaw),0,-sim::cos(yaw)};
	const bool air = vehicle->Airborne();
	const bool pilot = !seat && vehicle->kind==VehicleKind::Plane;
	const auto attitude = vehicle->previousSlope+(vehicle->slope-vehicle->previousSlope)*interpolation;
	// Follow a fraction of the bank and pitch. Fade the lean when looking
	// straight down so the wing stays outside the aiming lane.
	const float follow = pilot ? std::clamp(1.f+lookPitch*1.25f,0.f,1.f) : 0;
	const float distance = pilot ? 17.f+.12f*vehicle->fighter.speed :
		air ? 19.f : vehicle->kind==VehicleKind::Jeep ? 11.f : 14.f;
	const float tilt = air ? std::clamp(.32f-lookPitch*1.13f-.26f*follow*attitude.x,-.16f,1.57f) :
		std::clamp(.24f-lookPitch*.76f,-.16f,1.28f);
	const auto direction = ahead*sim::cos(tilt)-Vec3{0,sim::sin(tilt),0};
	const auto& rig = vehicle->parts;
	const float roof = std::max(rig.hull_center.y+rig.half_extent.y,rig.turret_center.y+rig.turret_half_extent.y);
	const auto pivot = center+Vec3{0,std::max(4.5f,roof+1.2f),0};
	// Clear the wings and rotor as the pilot aims down. At full offset
	// the sight line crosses the middle of the frame 42 m from the eye.
	const float t = air ? std::clamp((-lookPitch-.12f)*1.65f,0.f,1.f) : 0.f;
	const float side = 18.f*t*t*(3-2*t);
	const auto boom = direction*(-distance)+Vec3{-ahead.z,0,ahead.x}*side;
	float reach = 1;
	if (const auto hit = map.physics.cast_ray(pivot,boom))
		reach = std::max(.04f,*hit-.4f/distance);
	// Frame the hull above the lower HUD while leaving room to aim.
	const float pitch = std::lerp(1.42f,air ? tilt-.04f : tilt+.13f,std::min(1.f,reach*1.6f));
	return {center,pivot+boom*reach,ahead*sim::cos(pitch)-Vec3{0,sim::sin(pitch),0},
		-side*reach/42.f,.24f*follow*attitude.z};
}

void Game::DriveTank(Player& pilot, Tank& tank, float dt)
{
	if (!tank.armor || (!tank.Remote() && (!tank.crew[0] || tank.crew[0]->pilot!=&pilot))) return;
	const float heading = tank.patrol.heading;
	const auto keys = pilot.buttons;
	mission.driving.Drive(mission,tank,keys,dt);
	// Ride the turn in chase view. A gunner or a driver using the sight
	// can still hold a bearing while the hull turns underneath.
	if (tank.Airborne() || !(keys&(Aim|Player::Fire)))
	{
		const auto turnDelta = std::remainder(heading-tank.patrol.heading,turn);
		pilot.yaw += turnDelta;
		if (&pilot==&mission.Local()) lookYaw += turnDelta;
	}
	if (tank.kind==VehicleKind::Huey)
	{
		const auto p = tank.patrol.position;
		const bool clear = !mission.tracks.blocked[unsigned(mission.tracks.Index(p))];
		const float floor = map.yard.Surface(p).y;
		const bool climb = (keys & Climb) || ((keys & ForwardKey) && p.y-floor < tank.spec.altitude);
		tank.Fly(dt,(keys & Land) && clear ? -1.f : climb ? 1.f : 0.f,floor);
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
	const auto direction = Forward(side+std::clamp(offset,-1.42f,1.42f))*sim::cos(player.pitch)
		+ Vec3{0,sim::sin(player.pitch),0};
	const auto origin = tank.patrol.position+Vec3{0,2,0}
		+ Forward(side)*(tank.parts.half_extent.x+std::abs(tank.parts.hull_center.x)+.5f);
	return {origin,direction,player.team,false,player.equipped_weapon};
}
