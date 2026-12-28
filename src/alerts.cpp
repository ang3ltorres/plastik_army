#include "game.hpp"

#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <cstdio>
#include <tuple>

using simplegl::Color;
using simplegl::Vec2;
using simplegl::Vec3;

// Emergency first, then the latest incident. A running firefight keeps
// its place while it is active so packets of hits cannot shuffle buttons.
static auto Priority(const Alarm::Incident& report, int now)
{
	const bool live = report.Active(now);
	return std::tuple{live,live ? int(report.kind) : 0,live ? report.opened : report.until};
}

int Alarm::Best(int now, unsigned skip) const
{
	int best = -1;
	for (unsigned i=0;i<reports.size();++i)
	{
		if ((skip & (1u<<i)) || !reports[i].Recent(now)) continue;
		if (best<0 || Priority(reports[i],now)>Priority(reports[unsigned(best)],now)) best = int(i);
	}
	return best;
}

void Alarm::Report(Kind kind, Vec3 point, int now)
{
	// Merge one exchange of fire, even if a single blast hit a squad,
	// two trucks and a wall. The most important victim owns the marker.
	unsigned slot = 0;
	bool nearby = false;
	float nearest = 24*24;
	for (unsigned i=0;i<reports.size();++i)
	{
		const auto& hit = reports[i];
		const auto d = point-hit.point;
		const float distance = d.x*d.x+d.z*d.z;
		if (hit.Recent(now) && distance<nearest)
		{
			slot = i;
			nearby = true;
			nearest = distance;
		}
		else if (!nearby && Priority(hit,now)<Priority(reports[slot],now)) slot = i;
	}
	auto& hit = reports[slot];
	if (hit.Active(now) && hit.kind>kind) return;
	const bool refresh = nearby && hit.Active(now) && hit.kind==kind;
	if (!refresh) visited &= ~(1u<<slot);
	hit = {kind,point,refresh ? hit.opened : now,now+lifetime};
	// Let a new HQ hit cut through the chatter, once. Squad contacts
	// are visual only and never consume the radio cooldown.
	if (kind!=Squad && (now>=nextRadio || (kind==Home && !refresh)))
	{
		call = kind;
		nextRadio = now+12*60;
	}
}

void Mission::Warn(unsigned side, Alarm::Kind kind, Vec3 point)
{
	if (side==Side() && !Observing() && !armies[side].eliminated) alarm.Report(kind,point,ticks);
}

// The notification and its mouse targets share the same logical pixels.
// Keep the first-person view clear of routine exchanges of small arms.
struct AlertRow
{
	static constexpr float heading = 148, column = 104, height = 26;
	std::array<int,Alarm::capacity> slots{};
	int count{};
	float x{}, y{};

	explicit AlertRow(const Game& game)
	{
		const auto& m = game.mission;
		if (m.Observing() || m.phase!=Mission::Phase::Live || m.armies[m.Side()].eliminated || game.debug.open) return;
		auto id = m.alarm.Best(m.ticks);
		if (id<0 || !m.alarm.reports[unsigned(id)].Active(m.ticks)) return;
		const float width = game.Width();
		unsigned seen = 0;
		for (;id>=0;id=m.alarm.Best(m.ticks,seen))
		{
			const auto& hit = m.alarm.reports[unsigned(id)];
			if (!hit.Active(m.ticks)) break;
			seen |= 1u<<unsigned(id);
			if (hit.kind==Alarm::Squad)
			{
				if (!m.Strategic()) continue;
				const auto p = game.Project(hit.point);
				if (p.x>0 && p.x<width && p.y>57 && p.y<536) continue;
			}
			slots[unsigned(count++)] = id;
		}
		const float available = width-heading-column*float(count);
		x = available*.5f;
		const auto& kits = m.armies[m.Side()].supplies;
		if (kits.speedUntil>m.ticks || kits.rapidUntil>m.ticks)
			x = std::max(x,std::min(164.f,available-3));
		y = m.noticeTime>0 || m.armies[m.Side()].sargeWait>0 ? 94.f : 62.f;
	}

	std::optional<int> Pick(Vec2 cursor) const
	{
		if (!count || cursor.x<x || cursor.y<y || cursor.y>=y+height) return {};
		if (cursor.x<x+heading) return -1;
		const auto col = unsigned((cursor.x-x-heading)/column);
		if (col>=unsigned(count)) return {};
		return slots[col];
	}
};

void Game::LocateAttack(int slot)
{
	auto& alarm = mission.alarm;
	const auto now = SDL_GetTicks();
	if (now>=alarm.cycleUntil) alarm.visited = 0;
	if (slot<0)
	{
		// Visit visible buttons first, even when a nearer squad is also
		// fighting on screen. Fall back to recent reports after the row.
		const AlertRow row(*this);
		for (int i=0;i<row.count;++i)
		{
			const int id = row.slots[unsigned(i)];
			if (alarm.visited & (1u<<unsigned(id))) continue;
			slot = id;
			break;
		}
		if (slot<0) slot = alarm.Best(mission.ticks,alarm.visited);
		if (slot<0)
		{
			alarm.visited = 0;
			slot = row.count ? row.slots[0] : alarm.Best(mission.ticks);
		}
	}
	if (slot<0) { mission.Notify("No recent attacks"); return; }
	const auto& hit = alarm.reports[unsigned(slot)];
	alarm.visited |= 1u<<unsigned(slot);
	alarm.cycleUntil = now+2500;
	strategy.Stop();
	strategy.center = hit.point;
	strategy.targetZoom = 55;
	strategy.Clamp();
	if (!hit.Active(mission.ticks))
	{
		const int age = (mission.ticks-hit.until+Alarm::lifetime)/60;
		mission.Notify("Last hit   /   "+std::to_string(age)+"s ago");
	}
}

std::optional<int> Game::AlertAt(Vec2 p) const
{
	if (!mission.Strategic() || placement!=Placement::None || targetingCall>=0) return {};
	return AlertRow(*this).Pick(p);
}

// Sectors always match the minimap, regardless of camera rotation.
static const char* Sector(Vec3 p, float extent)
{
	constexpr const char* sectors[]{"NW","N","NE","W","Mid","E","SW","S","SE"};
	const auto axis = [limit=extent/3](float v) { return v<-limit ? 0 : v>limit ? 2 : 1; };
	return sectors[3*axis(p.z)+axis(p.x)];
}

void Game::DrawAlerts()
{
	const AlertRow row(*this);
	if (!row.count) return;
	constexpr const char* names[]{"Squad","Truck","Dozer","Base","HQ"};
	constexpr Color ink{17,30,38}, hover{70,52,47}, warning{255,103,66}, front{255,193,78};
	const auto hot = mission.Strategic() && placement==Placement::None && targetingCall<0 ? row.Pick(mouse) : std::nullopt;
	const auto rect = [&](float x, float y, float w, float h, Color c) {
		const float s = label.scale;
		renderer.fill_rect({x*s,y*s,w*s,h*s},c);
	};
	const auto button = [&](float x, float w, int id, const char* text, Color color) {
		rect(x,row.y,w-2,row.height,hot==id ? hover : ink);
		small.draw(renderer,text,{x+(w-small.Width(text))*.5f,row.y+3},color);
	};
	char text[48];
	std::snprintf(text,sizeof text,"Under fire  /  %s%s",mission.Strategic() ? "" : "Tab ",DebugAllowed() ? "F7" : "F2");
	button(row.x,row.heading,-1,text,warning);
	for (int i=0;i<row.count;++i)
	{
		const int id = row.slots[unsigned(i)];
		const auto& hit = mission.alarm.reports[unsigned(id)];
		const float x = row.x+row.heading+row.column*float(i);
		const Color c = hit.kind==Alarm::Squad ? front : warning;
		std::snprintf(text,sizeof text,"%s  %s",names[hit.kind],Sector(hit.point,strategy.extent));
		button(x,row.column,id,text,{248,242,211});
		rect(x,row.y+row.height-2,(row.column-2)*float(hit.until-mission.ticks)/Alarm::lifetime,2,c);
	}
}
