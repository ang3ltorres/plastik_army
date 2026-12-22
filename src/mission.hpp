#pragma once

#include "map.hpp"
#include <string>

struct Press
{
	simplegl::Vec3 point;
	float control{}; // Signed, Green is positive.
	int owner = -1;
	bool generator{};
	bool contested{};
};

struct Force
{
	int score{}, plastik = 50, kills{};
	int strength = 7;
	float production{}, boost{};
};

struct Order
{
	simplegl::Vec3 goal{}, anchor{};
	int focus = -1;
	bool patrol{};
	simplegl::Vec3 yieldPoint{};
	int yieldUntil{};
};

struct SquadMember
{
	Marksman* soldier{};
	Tank* tank{};
	Order order;
	bool enlisted{}, selected{}, lost{};
	unsigned groups{};
	[[nodiscard]] bool Alive() const;
	[[nodiscard]] simplegl::Vec3 Position() const;
};

// Roster indices are stable for a whole round, including casualties and production.
struct Mission
{
	static constexpr int limit = 720, target = 1740;
	static constexpr int squad = 12;
	enum class Phase { Briefing, Live, Paused, Victory, Defeat, Draw };
	Phase phase = Phase::Briefing;
	bool Strategic() const { return controlled < 0; }
	bool Finished() const { return phase >= Phase::Victory; }
	std::array<Press,3> presses{{{{0,0,-36}},{{0,0,0}},{{0,0,36}}}};
	std::array<Force,2> armies{};
	std::array<SquadMember,squad*2> roster{};
	Map& map;
	Player& player;
	NavigationGrid tracks;
	int controlled = -1, ticks{}, nextWave = 30;
	float noticeTime{};
	std::string notice;

	explicit Mission(Map& world, Player& operatorPlayer);
	void Tick(float dt);
	void Capture(float dt);
	void Plan();
	void Act(int index);
	void ClearLane(int index, simplegl::Vec3 travel);
	void Notify(std::string message);
	void Recruit(int side);
	void Build();
	void Supply(int side);
	void Take(int index);
	void Release();
	void Board();
	void SetCrew(SquadMember& member, Tank* tank);
	simplegl::Vec3 Position(int i) const;
	simplegl::Vec3 Ground(simplegl::Vec3 point, bool tank = false) const;
};
