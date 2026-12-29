#include "../mission.hpp"
#include "../simulation.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>

using simplegl::Vec3;
constexpr float pi = std::numbers::pi_v<float>;

Vec3 Building::SightOrigin() const
{
	return point+Vec3{0,Defense(type)->muzzleHeight,0};
}

Shot Building::Sight(float yaw, float pitch) const
{
	const float horizontal = sim::cos(pitch);
	const Vec3 axis{sim::sin(yaw)*horizontal,sim::sin(pitch),-sim::cos(yaw)*horizontal};
	return {SightOrigin(),axis,Team(side),false,Defense(type)->weapon,body,type==Structure::Tower};
}

// Converge both AA barrels onto the sight line. Shorten the muzzle offset
// for point-blank targets so a gun pressed against cover cannot shoot through it.
static Shot GunRound(Building& b, Vec3 aim, int ticks)
{
	const auto& spec = *Defense(b.type);
	const auto eye = b.SightOrigin();
	const float length = std::sqrt(simplegl::dot(aim,aim));
	const auto axis = aim*(1.f/length);
	auto muzzle = eye+axis*std::min(spec.barrel,length*.8f);
	if (b.type==Structure::Turret)
	{
		const float barrel = (ticks/spec.interval)%2 ? .35f : -.35f;
		const float yaw = b.gun.yaw-float(b.facing+1)*pi*.5f;
		muzzle = muzzle+Vec3{sim::cos(yaw)*barrel,0,-sim::sin(yaw)*barrel};
	}
	const auto line = eye+aim-muzzle;
	b.nextShot = ticks+spec.interval;
	return {muzzle,line*(1.f/std::sqrt(simplegl::dot(line,line))),Team(b.side),false,spec.weapon,b.body,b.gunner && b.type==Structure::Tower};
}

void Mission::Operate(Building& b)
{
	const auto& player = *b.gunner;
	b.gun.yaw = float(b.facing+1)*pi*.5f-player.yaw;
	b.gun.pitch = player.pitch;
	if (ticks<b.nextShot || !(player.trigger || (player.buttons&Player::Fire))) return;
	const auto sight = b.Sight(player.yaw,player.pitch);
	const auto aim = sight.AimPoint(*this)-sight.origin;
	if (simplegl::dot(aim,aim)>.0001f) map.shots.push_back(GunRound(b,aim,ticks));
}

static Vec3 TrackMobileThreat(const Mission& mission, const Building& b, const Commander::Contact& contact)
{
	const auto& map = mission.map;
	const auto& spec = *Defense(b.type);
	const auto eye = b.SightOrigin();
	const bool antiAir = b.type==Structure::Turret;
	const float scan = spec.range*spec.range;
	float best = !contact.Gun() && contact.Warns(mission.ticks,b.point) ? 4*scan : scan;
	Vec3 aim{};
	for (const auto& enemy : mission.roster)
	{
		if (!mission.Spotted(unsigned(b.side),enemy)) continue;
		const auto* vehicle = enemy.tank;
		const auto position = enemy.Position();
		if (antiAir != (vehicle && vehicle->Airborne() && position.y-map.yard.Surface(position).y>1.f)) continue;
		const auto offset = position-eye;
		const float distance = offset.x*offset.x+offset.z*offset.z;
		if (distance>best || (distance>scan && !contact.Near(int(enemy.soldier->team),position))) continue;

		const float height = vehicle ? vehicle->parts.hull_center.y :
			ArmyMen::StanceFor(enemy.Actor().motion).capsule.height*.55f;
		auto delta = offset+Vec3{0,height,0};
		if (simplegl::dot(delta,delta)<.001f) continue;
		std::optional<std::size_t> body;
		if (map.physics.cast_ray(eye,delta,&body,{&b.body,1}) &&
			(!vehicle || !body || (*body!=vehicle->colliders[0] && *body!=vehicle->colliders[1]))) continue;

		// Lead moving targets by their recent displacement, capped to avoid
		// extrapolating a teleport when a player changes seats.
		const auto previous = vehicle ? vehicle->patrol.previous : enemy.Actor().character.feet(0);
		const auto travel = position-previous;
		if (simplegl::dot(travel,travel)<1.f)
		{
			const float seconds = std::max(0.f,std::sqrt(simplegl::dot(delta,delta))-spec.barrel)/Spec(spec.weapon).speed;
			delta = delta+travel*(seconds*60);
		}
		best = distance;
		aim = delta;
	}
	return aim;
}

// Acquire only on a firing tick. Stagger batteries so a wall of defenses
// doesn't perform every visibility query on the same frame.
void Mission::Defend(Building& b)
{
	const auto& spec = *Defense(b.type);
	const auto eye = b.SightOrigin();
	// A nearby observer can call a battery onto repeated incoming fire.
	// Only the reported patch gets extra attention, and only for five seconds.
	const auto& contact = commanders[unsigned(b.side)].contact;
	const float scan = spec.range*spec.range;
	float best = contact.Gun() && contact.Warns(ticks,b.point) ? 4*scan : scan;
	Vec3 aim{};
	const auto acquire = [&](const Building& site) {
		if (!Spotted(unsigned(b.side),site)) return;
		const auto delta = site.point-eye;
		const float distance = delta.x*delta.x+delta.z*delta.z;
		if (distance>best || (distance>scan && !(Defense(site.type) && contact.Near(site.side,site.point))) ||
			!site.VisibleFrom(map,eye,{&b.body,1},aim)) return;
		best = distance;
	};
	// A passing truck can briefly hide a designated target. Keep the
	// order and engage other visible threats until the line opens again.
	if (b.fireTarget>=0)
	{
		const auto& site = buildings[unsigned(b.fireTarget)];
		if (!Spotted(unsigned(b.side),site)) b.fireTarget = -1;
		else acquire(site);
	}
	if (aim==Vec3{}) aim = TrackMobileThreat(*this,b,contact);
	// AA batteries still cover aircraft first. Towers and pillboxes
	// defend against ground units first. Any idle gun can lay siege.
	if (aim==Vec3{})
		for (const auto& site : buildings) acquire(site);
	const float length = std::sqrt(simplegl::dot(aim,aim));
	if (length<.01f) return;
	const auto axis = aim*(1.f/length);
	b.gun.yaw = sim::atan2(-axis.x,-axis.z)+float(b.facing+1)*pi*.5f;
	b.gun.pitch = sim::atan2(axis.y,sim::hypot(axis.x,axis.z));
	map.QueueAutonomousShot(GunRound(b,aim,ticks),sim::hypot(aim.x,aim.z));
}

void Mission::UpdateDefenses()
{
	for (auto& building : buildings)
	{
		if (!building.Ready()) continue;
		if (building.fireTarget>=0 && !Spotted(unsigned(building.side),buildings[unsigned(building.fireTarget)]))
			building.fireTarget = -1;
		if (building.gunner) Operate(building);
		else if (const auto* spec = Defense(building.type); spec && ticks>=building.nextShot &&
			(ticks+int(building.body))%spec->interval==0) Defend(building);
	}
}
