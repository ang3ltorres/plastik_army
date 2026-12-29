#include "mission.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <cmath>

using simplegl::Vec3;

// The original run approaches from home. Put the middle of its footprint
// under the cursor, so the first and last impacts straddle the target.
struct BombOffset { int across, along, beat; };
static constexpr BombOffset bombs[]{
	{-16,0,0}, {-16,8,1}, {-7,7,2}, {13,9,2}, {12,13,3}, {11,21,4},
	{0,12,4}, {3,23,5}, {-1,31,6}, {-12,27,6}, {-7,35,7}, {-13,37,8},
	{11,34,8}, {18,43,9}, {19,41,10}, {-3,37,10}, {2,46,11}, {5,51,12}
};
static_assert(std::size(bombs)==Spec(RadioPower::BombingRun).count);

int RadioCall::Impact(int index) const
{
	const auto& spec = Spec(power);
	const int beat = power==RadioPower::BombingRun ? bombs[index].beat : index;
	return launch+spec.delay+spec.spacing*beat;
}

void RadioCall::Aim(Vec3 base, Vec3 point)
{
	target = point;
	const auto delta = point-base;
	const float d = sim::hypot(delta.x,delta.z);
	forward = d>.01f ? Vec3{delta.x/d,0,delta.z/d} : Vec3{0,0,1};
}

Vec3 RadioCall::Bomb(int index) const
{
	const auto [x,z,beat] = bombs[index];
	return target+Vec3{forward.z,0,-forward.x}*(.5f*float(x))+forward*(.5f*float(z)-12.75f);
}

const RadioCall* Force::PendingCall(int caller) const
{
	for (const auto& call : calls)
		if (call.Pending() && call.caller==caller) return &call;
	return nullptr;
}

const char* Mission::PrepareCall(int id, RadioPower power)
{
	if (!Operator(id) || unsigned(power)>=std::size(radioPowers)) return "Select a radio operator on foot";
	auto& force = armies[unsigned(id)/teamSize];
	if (force.PendingCall(id)) return "Cancel the current request first";
	const auto& spec = Spec(power);
	if (force.plastik<spec.plastik) return "Not enough PLASTIK";
	if (force.energy<spec.energy) return "Not enough energy";
	RadioCall call{power,id,ticks+spec.seconds*60};
	if (force.FreeSlots()<call.Slots()) return "Paratroopers need five unit slots";
	force.calls.push_back(call);
	force.plastik -= spec.plastik;
	force.energy -= spec.energy;
	return nullptr;
}

bool Mission::Operator(int id) const
{
	if (unsigned(id)>=roster.size()) return false;
	const auto& u = roster[unsigned(id)];
	return u.Alive() && !u.tank && u.Actor().rank==Rank::Radio && !armies[unsigned(id)/teamSize].eliminated;
}

bool Mission::CancelCall(int id, bool casualty)
{
	if (unsigned(id)>=roster.size()) return false;
	auto& force = armies[unsigned(id)/teamSize];
	for (auto it=force.calls.begin();it!=force.calls.end();++it)
	{
		if (!it->Pending() || it->caller!=id) continue;
		if (casualty) map.Spill(roster[unsigned(id)].Position(),it->Material(),TeamColor(Team(unsigned(id)/teamSize)));
		else force.plastik += it->Material();
		force.energy += Spec(it->power).energy;
		force.calls.erase(it);
		return true;
	}
	return false;
}

const char* Mission::LaunchCall(int id, RadioPower power, Vec3 point)
{
	if (!Operator(id)) return "Select a radio operator on foot";
	const unsigned side = unsigned(id)/teamSize;
	auto& force = armies[side];
	for (auto& call : force.calls)
	{
		if (!call.Pending() || call.caller!=id || call.power!=power) continue;
		if (ticks<call.ready) return "Support is still preparing";
		if (!map.yard.Contains(point,1) || !vision[side].Visible(point)) return "Target visible ground";
		call.Aim(map.Home(side),map.yard.Surface(point));
		call.launch = ticks;
		call.caller = -1;
		force.spentEnergy += Spec(power).energy;
		if (power==RadioPower::Paratroopers)
		{
			const auto ahead = call.forward*8;
			const Vec3 right{ahead.z,0,-ahead.x};
			call.drops = {Ground(point-ahead),Ground(point+right),Ground(point+ahead),Ground(point-right),Ground(point)};
		}
		return nullptr;
	}
	return "Prepare a support call first";
}

// The area may have filled up since the canopy opened. Use the nearest
// free landing spot, or recover the whole package if there is no room.
static void Land(Mission& m, unsigned side, Vec3 point)
{
	const Recruitment trooper{.rank=Rank::Paratrooper};
	constexpr auto& spec = Spec(RadioPower::Paratroopers);
	int salvage = spec.plastik/spec.count;
	const auto& nav = m.map.navigation;
	for (int r=0;r<=3;++r)
		for (int z=-r;z<=r;++z)
			for (int x=-r;x<=r;++x)
			{
				if (std::max(std::abs(x),std::abs(z))!=r) continue;
				const auto p = point+Vec3{float(x)*2,0,float(z)*2};
				if (!m.map.yard.Contains(p,1)) continue;
				const int i = nav.Index(p);
				if (nav.blocked[unsigned(i)]) continue;
				const auto pad = nav.Position(i);
				if (!m.YardClear(pad,1.4f)) continue;
				if (m.Deploy(side,trooper,pad,pad)) salvage -= trooper.Cost();
				m.map.Spill(pad,salvage,TeamColor(Team(side)));
				return;
			}
	m.map.Spill(point,salvage,TeamColor(Team(side)));
}

void Mission::UpdateCalls(unsigned side)
{
	auto& force = armies[side];
	const auto team = Team(side);
	std::erase_if(force.calls,[&](RadioCall& call) {
		if (call.Pending())
		{
			if (ticks==call.ready && side==Side() && !Observing())
				Notify(std::string(Spec(call.power).name)+" ready   /   Select the radio operator");
			return false;
		}
		const auto& spec = Spec(call.power);
		while (call.delivered<spec.count && ticks>=call.Impact(call.delivered))
		{
			const int i = call.delivered++;
			if (call.power==RadioPower::Paratroopers)
			{
				Land(*this,side,call.drops[unsigned(i)]);
				continue;
			}
			const bool bomb = call.power==RadioPower::BombingRun;
			auto point = bomb ? call.Bomb(i) : call.target;
			if (!map.yard.Contains(point)) continue;
			point = map.yard.Surface(point)+Vec3{0,.8f,0};
			Splash(team,point,spec.radius,bomb ? 5 : 1,bomb ? 6 : 3);
			Strike(team,{},point,0,spec.radius);
			if (bomb) map.explosions.push_back({point,6.f});
		}
		if (call.delivered<spec.count) return false;
		if (call.power==RadioPower::Magnifier && ticks<call.Impact(spec.count)) return false;
		if (const int remaining = call.Material()) map.Spill(call.target,remaining,TeamColor(team));
		return true;
	});
}
