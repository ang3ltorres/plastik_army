#pragma once

#include "unit_mask.hpp"
#include "setup.hpp"

#include <simplegl/math3d.hpp>
#include <array>
#include <cstdint>

struct Mission;

enum class Difficulty { VeryEasy, Easy, Normal, Hard, VeryHard };
inline constexpr const char* difficulties[]{"Very easy","Easy","Normal","Hard","Very hard"};

// One state machine per unoccupied faction. All clocks are simulation ticks,
// so joining players reconstruct the same decisions from the command log.
struct Commander
{
	struct Raid
	{
		UnitMask units{};
		// The destination is an authored starting position. Its color
		// and defenses are discovered by the advancing column.
		int start = -1, gather{}, end{}, next{};
		int strength{}, initialHealth{};
		// A small part of this wave may peel off once to cut a supply line.
		UnitMask strikers{};
		int depot = -1, rejoin{};
	} raid;
	// Shortlist by stable depot index. A survivor can change posts without
	// becoming part of the next assault while travelling between them.
	struct Post
	{
		int depot = -1;
		UnitMask units{};
	};
	static constexpr unsigned maxPosts = 3;
	std::array<Post,maxPosts> posts{};
	struct Rally
	{
		int minimum{}, until{}, failures{}, start = -1;
		int road = -1; // Last approach via a fallen base. Negative means direct.
		bool Active(int ticks) const { return ticks<until; }
	} rally;
	struct Watch
	{
		int holdUntil{}, coverUntil{};
		unsigned flank{};
		bool air{};
		bool Holding(int ticks) const { return ticks<holdUntil; }
		bool Recent(int ticks) const { return ticks<coverUntil; }
	} watch;
	// Incoming fire from the dark gives a bearing, never a live enemy
	// position. Only an observer can identify the firer and narrow it down.
	struct Contact
	{
		static constexpr int unknown = maxArmies;
		simplegl::Vec3 origin{}, impact{};
		int enemy = -1, hits{}, last{}, seen{}, ready{}, until{}, next{};
		enum class Source { Infantry, Vehicle, Aircraft, Emplacement };
		Source source{};
		bool home{}, building{}, heavy{}, direct{}, confirmed{};
		bool directLine{}, screened{};
		bool Air() const { return source==Source::Aircraft; }
		bool Gun() const { return source==Source::Emplacement; }
		bool Armored() const { return source==Source::Vehicle || Gun(); }
		bool ThreatensSite(int ticks, simplegl::Vec3 site) const
		{
			// Hits on the adjacent cover or crew still endanger this job.
			if (!direct || !building || ticks-last>=4*60) return false;
			const auto d = site-impact;
			return d.x*d.x+d.z*d.z<=32*32;
		}
		bool InFiringLane(simplegl::Vec3 point) const
		{
			const auto line = origin-impact;
			const auto d = point-impact;
			const float cross = d.x*line.z-d.z*line.x;
			// Five metres either side. The far face of the building is safe.
			return d.x*line.x+d.z*line.z>0 && cross*cross<25*(line.x*line.x+line.z*line.z);
		}
		bool Near(int team, simplegl::Vec3 point) const
		{
			if (enemy==unknown)
			{
				const auto line = origin-impact, d = point-impact;
				const auto along = line.x*d.x+line.z*d.z;
				const auto cross = line.x*d.z-line.z*d.x;
				const auto length2 = line.x*line.x+line.z*line.z;
				return along>0 && along*along<180*180*length2 && cross*cross<12*12*length2;
			}
			const auto d = point-origin;
			const float radius = Gun() ? 8.f : Air() ? 16.f : 10.f;
			return team==enemy && d.x*d.x+d.z*d.z<radius*radius;
		}
		bool Warns(int ticks, simplegl::Vec3 battery) const
		{
			if (hits<2 || ticks<ready || ticks-last>=5*60) return false;
			const auto d = battery-impact;
			return d.x*d.x+d.z*d.z<60*60;
		}
		struct Guard
		{
			int slot = -1;
			simplegl::Vec3 goal{}, post{};
			float sight{};
			bool vantage{}; // Keep a reachable firing lane while walking around a ridge.
		};
		std::array<Guard,3> guards{};
		UnitMask units{};
		const Guard* Assigned(int slot) const
		{
			if (units.Contains(unsigned(slot)))
				for (const auto& guard : guards) if (guard.slot==slot) return &guard;
			return nullptr;
		}
	} contact;
	void Respond(Mission& m, unsigned side);
	int nextThink{}, nextSquads{}, nextBuild{}, nextRecruit{}, nextVehicle{}, nextTrap{}, nextSurvey{}, nextOutpost{};
	int supplyReserve{}; // Also applies between decisions, while dozers spend on repairs.
	unsigned infantryOrders{}, vehicleOrders{}, doctrine{}, layout{};
	unsigned OpeningTarget(const Mission& m, unsigned side) const;
	void UnderAttack(int ticks, unsigned flank, bool aircraft);
	void Update(Mission& mission, unsigned side);
};
