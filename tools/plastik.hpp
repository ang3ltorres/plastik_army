#pragma once

#include "mission.hpp"

#include <cstdio>
#include <cstdlib>

// Recount live objects independently of cumulative delivery and KO stats.
// At a tick boundary a site owns its reservation OR a finished building does.
struct Plastik
{
	int sources{}, banks{}, infantry{}, vehicles{}, cargo{}, buildings{}, projects{};
	int orders{}, upgrades{}, mines{}, debris{}, clumps{};
	int energySources{}, energyBanks{}, energyCargo{}, energyOrders{}, spent{}, energyDebris{};

	explicit Plastik(const Mission& m)
	{
		for (const auto& source : m.map.yard.resources)
			(source.kind==ResourceKind::Energy ? energySources : sources) += source.remaining;
		for (const auto& army : m.armies)
		{
			banks += army.plastik;
			energyBanks += army.energy;
			spent += army.spentEnergy;
			for (const auto& call : army.calls)
			{
				orders += call.Material();
				if (call.Pending()) energyOrders += Spec(call.power).energy;
			}
			for (const auto& site : army.sites)
			{
				upgrades += site.Investment();
				for (const auto& card : site.queue)
				{
					orders += card.Cost();
					energyOrders += card.Energy();
				}
			}
		}
		for (const auto& member : m.roster)
			if (member.enlisted) infantry += member.Actor().material;
		for (const auto& body : m.map.tanks)
		{
			vehicles += body.actor->spec.price;
			(body.actor->cargoKind==ResourceKind::Energy ? energyCargo : cargo) += body.actor->cargo;
		}
		for (const auto& b : m.buildings) if (b.Ready()) buildings += b.Salvage();
		for (const auto& [id,job] : m.projects)
		{
			projects += job.Value();
			energyOrders += BlueprintFor(job.type).energy;
		}
		for (const auto& mine : m.mines) mines += Spec(mine.kind).plastik;
		for (const auto& effect : m.map.remains)
		{
			debris += effect.worth;
			energyDebris += effect.energyCargo;
		}
		for (const auto& chip : m.map.clumps) clumps += chip.worth;
		for (const auto& pool : m.map.deposits)
			(pool.kind==ResourceKind::Energy ? energyDebris : clumps) += pool.worth;
	}

	int Energy() const
	{
		return energySources+energyBanks+energyCargo+energyOrders+spent+energyDebris;
	}

	int Total() const
	{
		return sources+banks+infantry+vehicles+cargo+buildings+projects+orders+upgrades+mines+debris+clumps;
	}

	void Print(int tick) const
	{
		std::fprintf(stderr,"Tick %d   %d PLASTIK   sources %d  banks %d  infantry %d  vehicles %d  cargo %d"
			"  buildings %d  projects %d  orders %d  upgrades %d  mines %d  debris %d  clumps %d\n",
			tick,Total(),sources,banks,infantry,vehicles,cargo,buildings,projects,orders,upgrades,mines,debris,clumps);
		std::fprintf(stderr,"  %d energy   sources %d  banks %d  cargo %d  orders %d  spent %d  debris %d\n",
			Energy(),energySources,energyBanks,energyCargo,energyOrders,spent,energyDebris);
	}

	void Check(const Mission& m)
	{
		const Plastik next(m);
		if (next.Total()!=Total() || next.Energy()!=Energy())
		{
			Print(m.ticks-1);
			next.Print(m.ticks);
			std::abort();
		}
		*this = next;
	}
};

// Fixture setup jumps over training time. Finish the matching exit animation
// too, so later orders are issued to a free unit on the actual launch pad.
inline void FastProduce(Mission& m, unsigned side, float seconds)
{
	m.Produce(side,seconds);
	for (const auto& site : m.armies[side].sites)
	{
		if (!site.built) continue;
		const auto& passage = m.buildings[site.building].passage;
		for (int i=0;i<Passage::vehicle && passage.slot>=0;++i)
			m.AdvancePassage(m.roster[unsigned(passage.slot)]);
	}
}
