#include "game.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

using simplegl::Color;
using simplegl::Vec3;

static constexpr float markRange = 140.f;

// The gunner may issue orders as well. Followers track the driver's
// vehicle position, never a second independent copy of the same hull.
static int Leader(const Mission& m, int actor)
{
	const auto& member = m.roster[unsigned(actor)];
	if (member.Passenger() && member.tank->crew[0])
		return int(member.tank->crew[0]-m.roster.data());
	return actor;
}

static bool Available(const SquadMember& u)
{
	if (u.pilot || !u.Alive() || u.Passenger() || u.soldier->facility>=0) return false;
	if (u.tank && (u.tank->Collector() || u.tank->Builder())) return false;
	return u.Actor().rank!=Rank::Radio;
}

UnitMask Game::FieldSquad() const
{
	const auto id = mission.Local().controlled;
	if (id<0) return {};
	const auto leader = Leader(mission,id);
	UnitMask squad, reinforcements;
	int room = Mission::squadLimit;
	for (unsigned i=0;i<Mission::teamSize;++i)
	{
		const auto& u = mission.roster[unsigned(First())+i];
		if (u.selected) --room;
		if ((!u.selected && u.order.escort!=leader) || !Available(u)) continue;
		if (u.selected) squad.Add(i);
		else reinforcements.Add(i);
	}
	for (;room>0 && reinforcements;--room,reinforcements.DropFirst())
		squad.Add(reinforcements.First());
	return squad;
}

// A ray exactly along a shared mesh edge can miss both ground triangles.
// Only squad marks need the terrain fallback. Keep weapon traces unchanged.
static std::optional<Vec3> Mark(Mission& m, const Shot& sight, float distance)
{
	const auto ray = sight.direction*distance;
	const auto terrain = m.map.yard.field.cast_ray(sight.origin,ray);
	if (!terrain) return sight.SightHit(m,distance);
	if (*terrain<=0) return {};
	// Check for cover and soldiers in front of the ground first.
	if (auto hit = sight.SightHit(m,distance * *terrain)) return hit;
	const auto point = sight.origin+ray * *terrain;
	if (m.vision[unsigned(sight.team)].Visible(point)) return point;
	return {};
}

static std::optional<Vec3> Crosshair(Game& game)
{
	auto& m = game.mission;
	if (game.vehicle && game.HasGunControl())
	{
		const auto shot = game.VehicleRay();
		return Mark(m,shot,std::min(markRange,shot.Range(m.map.yard.extent)));
	}
	const auto view = game.Camera(1);
	auto ray = view.direction;
	if (view.horizontalShift!=0)
	{
		// Compensate for the off-center chase lens on an aircraft.
		const auto side = simplegl::cross(ray,{0,1,0});
		ray = ray+side*(view.horizontalShift/std::sqrt(simplegl::dot(side,side)));
		ray = ray*(1/std::sqrt(simplegl::dot(ray,ray)));
	}
	Shot sight{view.eye,ray,m.Local().team};
	if (game.vehicle) sight.source = game.vehicle->colliders;
	return Mark(m,sight,markRange);
}

void Game::PlaceMarker()
{
	std::optional<Vec3> point;
	if (!mission.Strategic()) point = Crosshair(*this);
	else if (ChartVisible() && minimap.Contains(mouse)) point = minimap.World(mouse);
	else if (mouse.y>=57 && mouse.y<536) point = Unproject(mouse);
	if (!point || !map.yard.Contains(*point))
	{
		mission.Notify(mission.Strategic() ? "Point inside the map" : "Aim at visible ground or a target");
		return;
	}
	Submit({Action::Mark,1,-1,{},point->x,point->z});
}

void Game::Signal(FieldOrder order)
{
	const auto members = FieldSquad();
	if (!members) { mission.Notify("Alt 1-9   /   Recall a squad first"); return; }
	Command signal{Action::Signal,int(order),mission.Local().controlled,members};
	if (order==FieldOrder::Advance)
	{
		const auto hit = Crosshair(*this);
		if (!hit || !map.yard.Contains(*hit))
		{
			mission.Notify("Aim at visible ground or a target");
			return;
		}
		signal.x = hit->x;
		signal.z = hit->z;
	}
	// A recruit sent from a factory stays in the squad after being
	// dispatched forward, so Q can bring the same people back.
	for (auto bits=members;bits;bits.DropFirst())
		mission.roster[unsigned(First())+bits.First()].selected = true;
	Submit(signal);
}

// Peers receive a point and team-local mask. No camera or local group
// state enters the simulation. Recheck on arrival in case a seat changed,
// a squad member boarded a truck or the spotter lost sight of the mark.
std::optional<Command> Game::SignalOrder(unsigned slot, const Command& signal)
{
	auto& m = mission;
	const auto& pilot = *m.pilots[slot];
	const auto side = unsigned(pilot.team);
	if (pilot.controlled<0 || pilot.controlled!=signal.target || unsigned(signal.target)/Mission::teamSize!=side)
		return {};
	const int leader = Leader(m,pilot.controlled);
	const auto& captain = m.roster[unsigned(leader)];
	if (!captain.Alive()) return {};
	Command command;
	for (auto bits=signal.selection;bits;bits.DropFirst())
	{
		const auto& u = m.roster[side*Mission::teamSize+bits.First()];
		if (&u!=&captain && Available(u)) command.selection.Add(bits.First());
	}
	if (!command.selection || command.selection.Count()>Mission::squadLimit) return {};
	switch (FieldOrder(signal.arg))
	{
	case FieldOrder::Follow:
		command.action = Action::Escort;
		command.arg = leader;
		break;
	case FieldOrder::Hold:
		command.action = Action::Hold;
		break;
	case FieldOrder::Advance:
	{
		const Vec3 point{signal.x,0,signal.z};
		const auto d = point-captain.Position();
		if (!map.yard.Contains(point) || !m.vision[side].Visible(point) ||
			d.x*d.x+d.z*d.z>markRange*markRange)
		{
			if (slot==m.localSlot) m.Notify("Position out of sight or too far");
			return {};
		}
		command.action = Action::AttackMove;
		command.x = point.x;
		command.z = point.z;
		if (slot==m.localSlot) advancePoint = map.yard.Surface(point);
		break;
	}
	default: return {};
	}
	if (slot==m.localSlot) advanceUntil = command.action==Action::AttackMove ? m.ticks+180 : 0;
	return command;
}

void Game::DrawFieldOrders(const DrawContext& context)
{
	constexpr Color panel{17,30,38,222}, gold{255,197,80}, paper{248,242,211};
	const float s = label.scale;
	const auto rect = [&](float x, float y, float w, float h, Color c) {
		renderer.fill_rect({x*s,y*s,w*s,h*s},c);
	};
	if (mission.ticks<advanceUntil && context.Seen(advancePoint))
	{
		const auto& a = context.view_projection.values;
		const auto project = [&](unsigned i) {
			return a[i]*advancePoint.x+a[i+4]*advancePoint.y+a[i+8]*advancePoint.z+a[i+12];
		};
		const float depth = project(3);
		if (depth>1)
		{
			const float x = Width()*.5f*(1+project(0)/depth);
			const float y = 320*(1-project(1)/depth);
			if (y>92 && y<562)
				for (float i : {0.f,1.f,2.f,3.f})
					rect(x-7+2*i,y-13+2*i,14-4*i,2,gold);
		}
	}
	const int count = FieldSquad().Count();
	// Drivers with a dedicated gunner still have a squad sight.
	if (vehicle && !HasGunControl() && count)
	{
		const float x = Width()*.5f;
		rect(x-3,317,6,6,panel);
		rect(x-1,319,2,2,gold);
	}
	if (mission.Local().buttons & Player::Aim) return;
	char text[64];
	if (count) std::snprintf(text,sizeof text,"Squad  %d    /    Alt 1-9",count);
	else std::snprintf(text,sizeof text,"Alt 1-9   /   Recall squad");
	rect(12,543-(count ? 22 : 0),218,count ? 44 : 22,panel);
	small.draw(renderer,text,{20,count ? 523.f : 545.f},gold);
	if (count) small.draw(renderer,"Q Follow   F Advance   H Hold",{20,544},paper);
}
