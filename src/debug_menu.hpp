#pragma once

#include "mission.hpp"

struct DebugBuilding
{
	Structure type;
	const char* name;
	bool upgraded{};
};

// The palette is local UI state. It never adds a command to a LAN replay.
struct DebugMenu
{
	enum class Tab { Troops, Fleet, Buildings };
	static constexpr DebugBuilding buildings[]{
		{Structure::Barracks,"Barracks"}, {Structure::Barracks,"Super barracks",true},
		{Structure::Garage,"Garage"}, {Structure::Garage,"Super garage",true},
		{Structure::Airfield,"Airfield"}, {Structure::Depot,"Depot"},
		{Structure::Clinic,"Medical tent"}, {Structure::AmmoTent,"Ammo tent"},
		{Structure::Tower,"Guard tower"}, {Structure::Turret,"AA gun"},
		{Structure::Pillbox,"Pillbox"}, {Structure::Wall,"Wall"},
		{Structure::Door,"Door"}, {Structure::Radar,"Radar"}, {Structure::WirePost,"Wire post"}
	};
	static constexpr const char* tabs[]{"Troops","Fleet","Buildings"};
	static constexpr float left = 16, width = 276, tabWidth = width/3;
	struct Rate { double factor; const char* label; };
	static constexpr Rate rates[]{
		{.2,"0.2x"},{.5,"0.5x"},{1,"1.0x"},{1.5,"1.5x"},{2,"2.0x"},{3,"3.0x"},{5,"5.0x"}
	};
	static constexpr unsigned normal = 2;
	unsigned speed = normal;
	static constexpr simplegl::Rect SpeedBox(unsigned i)
	{
		constexpr float cell = width/std::size(rates);
		return {left+cell*float(i)+1,501,cell-2,27};
	}

	static float HeaderWidth(float screen) { return std::min(150.f,screen*.155f); }
	static float TeamWidth(std::size_t count) { return width/float(count); }
	bool open{};
	Tab tab{};
	unsigned side{}, index{};

	bool Building() const { return open && tab==Tab::Buildings; }
	const DebugBuilding& Card() const { return buildings[index]; }
	unsigned Count() const
	{
		if (tab==Tab::Buildings) return std::size(buildings);
		return tab==Tab::Fleet ? std::size(fleet) : std::size(infantry)-1;
	}
	Recruitment Order(unsigned i) const
	{
		if (tab==Tab::Fleet) return {VehicleKind(i)};
		return {.rank=Rank(i+(i>=unsigned(Rank::Sarge)))};
	}
	const char* Name(unsigned i) const
	{
		return tab==Tab::Buildings ? buildings[i].name : Order(i).Name();
	}
	bool Contains(simplegl::Vec2 cursor) const
	{
		return cursor.x>=left && cursor.x<left+width && cursor.y>=104 && cursor.y<530;
	}
	// Picking and painting use the very same cells at every display scale.
	simplegl::Rect Box(unsigned i) const
	{
		if (tab!=Tab::Buildings) return {left+3,211+24*float(i),width-6,22};
		const auto span = std::size(buildings)%2 && i+1==std::size(buildings) ? width : width/2;
		return {left+3+width/2*float(i%2),211+31*float(i/2),span-6,28};
	}
};
