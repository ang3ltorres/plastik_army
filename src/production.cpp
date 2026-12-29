#include "game.hpp"

#include <SDL3/SDL_keyboard.h>
#include <algorithm>
#include <bit>
#include <cmath>

using simplegl::Vec3;

ProductionMenu::ProductionMenu(std::span<const ProductionSite* const> sites)
{
	// Keep card order independent of click order. A regular barracks can
	// still upgrade while a different one is already training specialists.
	const auto add = [&](Recruitment order) {
		ProductionCard card{order};
		for (const auto* site : sites)
		{
			if (!site->Offers(order)) continue;
			if (!order.upgrade || !site->Upgrading()) ++card.eligible;
			card.queued += unsigned(std::ranges::count(site->queue,order.Code(),&Recruitment::Code));
			if (site->queue.empty() || site->queue.front().Code()!=order.Code()) continue;
			++card.active;
			card.progress = std::max(card.progress,1-site->production/float(order.Seconds()));
		}
		if (card.eligible || card.queued) cards[unsigned(count++)] = card;
	};
	for (const auto* site : sites)
	{
		++buildings[unsigned(site->type)];
		queued += unsigned(site->queue.size());
		active += !site->queue.empty();
	}
	if (buildings[unsigned(Facility::Barracks)])
	{
		for (unsigned i=0;i<unsigned(Rank::Sarge);++i) add({.rank=Rank(i)});
		add({.upgrade=true});
	}
	for (auto kind : {VehicleKind::Tank,VehicleKind::Jeep,VehicleKind::Medic,VehicleKind::Halftrack,
		VehicleKind::Dumdum,VehicleKind::Huey,
		VehicleKind::Plane,VehicleKind::Bulldozer,VehicleKind::Truck})
		if (buildings[unsigned(Factory(kind))])
			add({kind});
	if (buildings[unsigned(Facility::HQ)])
	{
		add(Recruitment::HQ(2));
		add(Recruitment::HQ(3));
		add({.rank=Rank::Radio});
	}
	if (buildings[unsigned(Facility::Garage)]) add({.upgrade=true,.upgradeSite=Facility::Garage});
}

simplegl::Rect BuildBox(int index, float width)
{
	// Two banks of seven construction tools. Driving stays on the tray.
	if (buildMenu[index].action==BuildChoice{BuilderTool::Drive}) return {width-chartSpace-178,566,170,66};
	return {6+73*float(index/7),96+62*float(index%7),73,62};
}

int PickBuild(simplegl::Vec2 cursor, float width)
{
	for (int i=0;i<int(std::size(buildMenu));++i)
	{
		const auto box = BuildBox(i,width);
		if (cursor.x>=box.x && cursor.x<box.x+box.width && cursor.y>=box.y && cursor.y<box.y+box.height) return i;
	}
	return -1;
}

simplegl::Rect ActionBox(int count, int index, float width)
{
	const int columns = count>11 ? (count+1)/2 : count;
	const float height = count>11 ? 35.f : 70.f;
	const int row = index/columns;
	const float cell = (width-chartSpace-12)/float(row ? count-columns : columns);
	return {6+cell*float(index%columns),565+height*float(row),cell,height};
}

int PickAction(int count, simplegl::Vec2 cursor, float width)
{
	for (int i=0;i<count;++i)
	{
		const auto box = ActionBox(count,i,width);
		if (cursor.x>=box.x && cursor.x<box.x+box.width && cursor.y>=box.y && cursor.y<box.y+box.height) return i;
	}
	return -1;
}

bool Game::Selected(const ProductionSite& site) const
{
	return std::ranges::find(factories,&site)!=factories.end();
}

bool Game::SelectFactories(bool box, SDL_Keymod mods)
{
	const bool shift = mods & SDL_KMOD_SHIFT;
	if (!box)
	{
		// Pick before changing selection so the visible name is clickable.
		const auto* site = PickSite(mouse);
		if (!site) { factories.clear(); return false; }
		if (!shift) factories.clear();
		if (shift && Selected(*site)) std::erase(factories,site);
		else factories.push_back(site);
		return true;
	}
	if (!shift) factories.clear();
	for (const auto& site : mission.armies[mission.Side()].sites)
	{
		if (!site.built || !strategy.CanProject(site.point)) continue;
		const auto p = Project(site.point);
		if ((p.x-mouse.x)*(p.x-dragStart.x)>0 || (p.y-mouse.y)*(p.y-dragStart.y)>0) continue;
		if (!shift || !Selected(site)) factories.push_back(&site);
	}
	return !factories.empty();
}

void Game::Train(Recruitment order, bool each)
{
	if (!std::ranges::any_of(factories,[&](const auto* site){ return site->Offers(order); }))
	{
		mission.Notify(std::string("Select your ")+siteNames[unsigned(order.Site())]);
		return;
	}
	FactoryOrder(each ? Action::TrainEach : Action::Train,order.Code());
}

Vec3 Game::RallyPoint(const ProductionSite& site) const
{
	return site.rallyLeader>=0 ? mission.Position(site.rallyLeader) : site.rally;
}

void Game::RallyAt(Vec3 point, int leader)
{
	if (factories.empty()) return;
	const bool advance = groundOrder==Action::AttackMove;
	groundOrder = Action::Move;
	const bool mobile = leader>=0 && !advance && !(SDL_GetModState() & SDL_KMOD_CTRL) &&
		std::ranges::any_of(factories,[](const auto* site) { return site->type!=Facility::HQ; });
	if (mobile) FactoryOrder(Action::Reinforce,leader);
	else FactoryOrder(advance ? Action::AttackRally : Action::Rally,int(factories.front()->type),point);
}

// Group commands carry permanent building IDs. Masks cover sparse runs
// of up to 128 IDs, so the usual five-factory group needs just one mask.
void Game::FactoryOrder(Action action, int code, Vec3 point)
{
	if (factories.empty()) return;
	if (factories.size()==1)
	{
		Submit({action,code,int(factories.front()->building),0,point.x,point.z});
		return;
	}
	std::ranges::sort(factories,{},&ProductionSite::building);
	for (std::size_t i=0;i<factories.size();)
	{
		const auto base = factories[i]->building;
		Command page{Action::FactoryMask,int(i!=0),int(base)};
		while (i<factories.size() && factories[i]->building-base<UnitMask::capacity)
		{
			const auto bit = factories[i++]->building-base;
			page.selection.Add(unsigned(bit));
		}
		Submit(page);
	}
	Submit({action,code,-int(factories.size()),0,point.x,point.z});
}

// Choose on the simulation tick so rapid clicks and LAN teammates see
// the work already assigned by earlier commands on the same tick.
void Game::ExecuteProduction(unsigned slot, Command command)
{
	auto& m = mission;
	auto& ids = productionTargets[slot];
	const unsigned side = unsigned(m.pilots[slot]->team);
	auto& army = m.armies[side];
	if (command.action==Action::FactoryMask)
	{
		if (!command.arg) ids.clear();
		else if (ids.empty()) return;
		for (auto bits=command.selection;bits;bits.DropFirst())
		{
			const unsigned id = unsigned(command.target)+bits.First();
			if (id>=m.buildings.size() || (!ids.empty() && id<=ids.back())) { ids.clear(); return; }
			ids.push_back(id);
		}
		return;
	}
	if (command.target>=0) ids.assign(1,unsigned(command.target));
	else if (command.target!=-int(ids.size())) { ids.clear(); return; }
	const auto selected = [&](const ProductionSite& site) {
		return site.built && std::ranges::binary_search(ids,unsigned(site.building));
	};
	if (command.action==Action::Reinforce || command.action==Action::AttackRally || command.action==Action::Rally)
	{
		const bool mobile = command.action==Action::Reinforce;
		const bool advance = command.action==Action::AttackRally;
		const Vec3 point{command.x,0,command.z};
		const auto cell = m.tracks.Index(point);
		const bool valid = mobile ? m.CanLead(side,command.arg) :
			m.map.yard.Contains(point) && !m.tracks.blocked[unsigned(cell)];
		unsigned changed = 0;
		if (valid)
			for (auto& site : army.sites)
			{
				if (!selected(site)) continue;
				if (site.type==Facility::HQ && (mobile || advance)) continue;
				if (!mobile && command.target>=0 && site.type!=Facility(command.arg)) continue;
				if (!mobile) site.rally = m.tracks.Position(cell);
				site.rallyLeader = mobile ? command.arg : -1;
				site.attackRally = advance;
				++changed;
			}
		ids.clear();
		if (slot==m.localSlot)
		{
			if (!changed) m.Notify(mobile ? "Choose a friendly leader" : "Choose open ground for the rally point");
			else m.Notify(mobile ? "Reinforcing friendly unit" : advance ? "Attack-move rally set" : "Rally point set");
		}
		return;
	}

	const auto order = Recruitment::Decode(command.arg);
	const bool cancel = command.action==Action::Cancel;
	if (const auto* lock = army.Requirement(order); !cancel && lock)
	{
		ids.clear();
		m.Notify(lock);
		return;
	}
	ProductionSite* best = nullptr;
	float score = -1e9f;
	unsigned placed = 0;
	for (auto& site : army.sites)
	{
		if (!selected(site) || !site.Offers(order)) continue;
		if (!cancel && order.upgrade && site.Upgrading()) continue;
		if (!cancel && order.vehicle && m.tracks.Blocked(unsigned(m.tracks.Index(site.rally)),VehicleAccess(Team(side),*order.vehicle))) continue;
		if (command.action==Action::TrainEach)
		{
			placed += m.Train(side,site,order);
			continue;
		}
		// For cancellation prefer a waiting order over a partially trained
		// unit. Among active orders preserve the most advanced one.
		float time = 0, candidate = -1e9f;
		for (std::size_t i=0;i<site.queue.size();++i)
		{
			const auto& item = site.queue[i];
			time += i==0 ? site.production : float(item.Seconds());
			if (cancel && item.Code()==order.Code()) candidate = time;
		}
		if (!cancel) candidate = -time;
		if (candidate>score) { best = &site; score = candidate; }
	}
	ids.clear();
	if (cancel)
	{
		if (best && army.Cancel(*best,order))
			m.Notify(std::string(order.Name())+" cancelled   /   "+std::to_string(order.Cost())+" P   "+std::to_string(order.Energy())+" E refunded");
		else m.Notify("No matching order in the queue");
	}
	else if (placed) m.Notify(std::to_string(placed)+" ordered   /   "+order.Name());
	else if (!order.upgrade && !army.HasSlot()) m.Notify("Unit slots full");
	else if (army.plastik<order.Cost()) m.Notify("Need "+std::to_string(order.Cost())+" PLASTIK");
	else if (army.energy<order.Energy()) m.Notify("Need "+std::to_string(order.Energy())+" energy");
	else if (!best || !m.Train(side,*best,order))
		m.Notify(order.upgrade ? "Check upgrade queue" : "Check factory and rally point");
}
