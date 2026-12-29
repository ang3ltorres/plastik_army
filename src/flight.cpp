#include "vehicle.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using simplegl::Vec3;
static constexpr float circle = 2*std::numbers::pi_v<float>;
static constexpr float maxBank = 1.09f;
static constexpr float liftHeight = 8.f;

static float SignedTurn(float target, float heading)
{
	return std::remainder(target-heading,circle);
}

static Vec3 Forward(float heading)
{
	return {sim::sin(heading),0,sim::cos(heading)};
}

static float Clearance(const Tank& plane)
{
	const auto p = plane.patrol.position;
	return p.y-plane.terrain.height(p.x,p.z);
}

void Tank::Fly(float seconds, float climb, float floor)
{
	auto& p = patrol.position;
	p.y = std::clamp(p.y+climb*seconds*10,floor,floor+26.f);
	p.x = std::clamp(p.x,-flightLimit.x,flightLimit.x);
	p.z = std::clamp(p.z,-flightLimit.y,flightLimit.y);
}

struct FlightControl
{
	float speed; // requested forward speed
	float bank;  // left positive, right negative, in radians
	float height; // target clearance over the terrain
};

// Turn with the lift vector. At high speed a pilot needs a wider arc.
// The same angular speed drives the autopilot's orbit calculation.
static float TurnRate(float speed)
{
	return std::clamp(42.f/std::max(1.f,speed),1.4f,2.75f);
}

// A straight look-ahead misses the outside of a turn near a corner.
// Compare both possible turning circles after allowing time to roll.
static int EdgeTurn(const Tank& plane, Vec3 ahead, float rate)
{
	const auto& f = plane.fighter;
	const auto p = plane.patrol.position;
	if (f.recovery)
	{
		if (f.speed<1 || dot(ahead,p)<-.56f*sim::hypot(p.x,p.z)) return 0;
		return f.recovery;
	}
	const auto limit = plane.flightLimit;
	const float radius = f.speed/(rate*sim::sin(maxBank));
	const float reach = 2*radius+.6f*f.speed+1;
	if (std::abs(p.x)+reach<limit.x && std::abs(p.z)+reach<limit.y) return 0;
	const auto margin = [&](float side) {
		const float lead = f.speed*(.32f+.25f*std::max(0.f,-side*plane.slope.z));
		const float x = p.x+ahead.x*lead+side*radius*ahead.z;
		const float z = p.z+ahead.z*lead-side*radius*ahead.x;
		return std::min(limit.x-std::abs(x),limit.y-std::abs(z))-radius;
	};
	const float left = margin(1), right = margin(-1);
	if (std::max(left,right)>1 || dot(p,ahead)<-.56f*sim::hypot(p.x,p.z)) return 0;
	if (std::abs(left-right)<.1f) return plane.slope.z<0 ? -1 : 1;
	return left>right ? 1 : -1;
}

static void FlyPlane(Tank& plane, FlightControl input, float dt)
{
	auto& path = plane.patrol;
	auto& position = path.position;
	auto& speed = plane.fighter.speed;
	auto& pitch = plane.slope.x;
	auto& bank = plane.slope.z;
	const float floor = plane.terrain.height(position.x,position.z);
	const float altitude = position.y-floor;
	const bool landing = input.height==0;
	const float lift = std::clamp((altitude-3.f)/(liftHeight-3.f),0.f,1.f);
	const float pace = plane.rates.move*plane.glue.Speed();
	const float target = input.speed*pace*lift;
	speed += std::clamp(target-speed,-30*dt,23*dt);

	const float rate = TurnRate(speed);
	const auto ahead = Forward(path.heading);
	const auto limit = plane.flightLimit;
	auto& recovery = plane.fighter.recovery;
	recovery = EdgeTurn(plane,ahead,rate);
	if (recovery) input.bank = maxBank*float(recovery);
	const float desired = std::clamp(input.bank,-maxBank,maxBank)*lift;
	bank += std::clamp((desired-bank)*8.f,-3.6f,3.6f)*dt;
	if (std::abs(bank)<.0001f) bank = 0;
	path.heading = std::remainder(path.heading+sim::sin(bank)*rate*dt,circle);
	const auto axis = Forward(path.heading);

	// Look underneath the next stretch of flight so a rising terrace
	// prompts a climb before the fuselage reaches it. Near a landing the
	// pilot trades speed for lift and settles on the clear patch below.
	const auto look = position+axis*(speed*.48f);
	// Only intervene when the next ridge is a hazard. Adding the full
	// change in elevation at every bump slowly ratchets the plane skyward.
	const float safe = plane.terrain.height(look.x,look.z)+liftHeight;
	const float height = landing ? floor : std::max(floor+input.height,safe);
	const float climb = std::clamp((height-position.y)*2.8f,-14.f,15.f);
	const float liftSpeed = std::max(20.f,speed);
	// At the pad the tail must clear the ground before rotating up.
	// Blend the vertical launch and flare into normal pitched flight.
	const float nose = std::clamp(sim::asin(climb/liftSpeed),-.69f,.69f)*lift;
	pitch += std::clamp((nose-pitch)*9.f,-2.8f,2.8f)*dt;
	if (altitude<liftHeight) pitch = std::clamp(pitch,-lift,lift);
	if (std::abs(pitch)<.0001f) pitch = 0;
	position = position+axis*(speed*sim::cos(pitch)*dt);
	position.x = std::clamp(position.x,-limit.x,limit.x);
	position.z = std::clamp(position.z,-limit.y,limit.y);
	position.y += std::lerp(climb,liftSpeed*sim::sin(pitch),lift)*dt;
	const float ground = plane.terrain.height(position.x,position.z);
	if (landing && position.y<=ground+.06f)
	{
		position.y = ground;
		speed = pitch = bank = 0;
	}
	else if (altitude>=liftHeight && !landing)
		position.y = std::max(position.y,ground+liftHeight);
	else position.y = std::max(position.y,ground);
}

void Tank::PilotPlane(simplegl::Vec2 stick, bool climb, bool descend, bool clear, float dt)
{
	fighter.intercept.reset();
	fighter.breakTicks = 0;
	const float altitude = Clearance(*this);
	if (altitude<=.01f && !climb && (descend || stick.y<=0)) return;
	const float throttle = 1.f+stick.y*(stick.y<0 ? .48f : .68f);
	float height = std::max(liftHeight,altitude);
	if (descend) height = clear ? 0.f : liftHeight;
	else if (climb) height = 40.f;
	else if (stick.y>0) height = std::max(height,spec.altitude);
	FlyPlane(*this,{patrol.speed*throttle,-stick.x*maxBank,height},dt);
}

// A movement order allows a passing shot, but only a combat order or an
// autonomous pilot can turn off course to pursue the visible intercept.
bool Tank::LineUp(Vec3 aim, float range, bool attack)
{
	if (attack) fighter.intercept = patrol.position+aim;
	if (fighter.breakTicks || range<9 || Clearance(*this)<6) return false;
	return dot(Forward(patrol.heading),aim)>.82f*range;
}

static FlightControl Route(Tank& plane, Vec3 goal, bool rearming, bool landing)
{
	const auto& path = plane.patrol;
	auto& flight = plane.fighter;
	if (rearming || landing)
	{
		flight.intercept.reset();
		flight.breakTicks = 0;
	}
	const bool attacking = flight.intercept.has_value();
	if (attacking) goal = *flight.intercept;
	const auto delta = goal-path.position;
	const float distance = sim::hypot(delta.x,delta.z);
	const float bearing = sim::atan2(delta.x,delta.z);
	const float cruise = path.speed;
	const float height = plane.spec.altitude;
	if (landing)
	{
		// Aim at the landing pad itself and slow early enough to stop on it.
		const float turn = SignedTurn(bearing,path.heading);
		const float speed = std::min(cruise,std::max(0.f,distance-.5f)*1.6f);
		// Clinic landing cells have one metre of margin inside the ring.
		if (distance<1.f) return {0,0,0};
		return {speed*std::max(.26f,sim::cos(turn)),turn*1.7f,height};
	}
	if (attacking && !flight.breakTicks && distance<15)
		flight.breakTicks = 100;
	if (flight.breakTicks)
	{
		--flight.breakTicks;
		return {cruise*1.22f,0,height+5};
	}
	if (attacking)
	{
		// Roll out on the target's predicted crossing, then make a
		// shallow attack dive. Never circle directly above the target.
		const float turn = SignedTurn(bearing,path.heading);
		const float speed = cruise*(std::abs(turn)>.9f ? .74f : 1.f);
		return {speed,turn*1.8f,std::clamp(6.f+distance*.23f,10.f,height)};
	}

	// Blend the incoming course into a tangent. Supply tents need a
	// smaller orbit than the usual patrol, so approach at lower speed.
	const float radius = rearming ? 7.f : 14.f;
	const float speed = rearming ? cruise*.55f : cruise;
	const float orbit = std::clamp(1.54f-.54f*distance/radius,0.f,1.6f);
	const float side = std::copysign(1.f,SignedTurn(path.heading,bearing));
	const float turn = SignedTurn(bearing+side*orbit*circle*.25f,path.heading);
	const float lead = sim::asin(std::min(.85f,speed/(radius*TurnRate(speed))));
	return {speed,turn*1.75f-side*std::min(1.f,orbit)*lead,height};
}

void Tank::Approach(Vec3 goal, float seconds, float floor, bool rearming, bool landing)
{
	if (!crew[0] || !armor) return;
	auto& path = patrol;
	path.previous = path.position;
	path.previous_heading = path.heading;
	const float distance = GroundDistance(path.position,goal);
	if (kind==VehicleKind::Plane)
	{
		if (distance<1 && Clearance(*this)<.01f && !fighter.intercept) return;
		FlyPlane(*this,Route(*this,goal,rearming,landing),seconds);
		return;
	}
	// Helicopters hover instead of circling.
	if (path.position.y<=floor && distance<1) return;
	if (landing && distance<1)
	{
		Fly(seconds,-1,floor);
		return;
	}
	if (path.position.y-floor>=liftHeight)
	{
		goal.y = path.position.y;
		path.target = goal;
		path.Update(seconds*rates.move);
	}
	path.position.y += std::clamp(floor+spec.altitude-path.position.y,-seconds*10,seconds*10);
	Fly(seconds,0,floor);
}
