#include "common.hpp"

void Game::FocusSelection()
{
	// Keep the center of a squad visible when a second tap finds it
	// spread along a road. Fit the points between the two HUD strips.
	const auto visit = [&](auto each) {
		if (selectedProject) each(mission.projects.at(selectedProject).point);
		else if (!factories.empty())
		{
			for (const auto* site : factories) each(site->point);
		}
		else if (selectedBuilding) each(mission.buildings[*selectedBuilding].point);
		else
			for (const auto& unit : std::span(mission.roster).subspan(unsigned(First()),Mission::teamSize))
				if (unit.selected && unit.Alive()) each(unit.Position());
	};
	Vec3 sum{};
	unsigned count = 0;
	visit([&](Vec3 point){ sum = sum+point; ++count; });
	if (!count) return;
	strategy.Stop();
	strategy.center = sum*(1.f/float(count));
	strategy.Clamp();
	float zoom = std::min(65.f,strategy.zoom);
	const float halfWidth = Width()*.45f;
	visit([&](Vec3 point) {
		const auto offset = point-strategy.center;
		const float horizontal = std::abs(dot(offset,strategy.right))/halfWidth;
		const float vertical = std::abs(dot(offset,strategy.up))/190;
		const float depth = StrategyCamera::focal*std::max(horizontal,vertical)-dot(offset,strategy.direction);
		zoom = std::max(zoom,2*depth/StrategyCamera::lens);
	});
	strategy.targetZoom = std::min(zoom,strategy.Overview());
	strategy.anchor = {};
}

void Game::UpdateCamera(float dt)
{
	if (dragging || minimap.dragging || strategy.drag==StrategyCamera::Drag::Pan) return;
	const bool* keys = SDL_GetKeyboardState(nullptr);
	auto axis = [&](int a,int b) { return float(keys[a]-keys[b]); };
	strategy.Orbit(axis(SDL_SCANCODE_RIGHT,SDL_SCANCODE_LEFT)*dt*2,
		axis(SDL_SCANCODE_UP,SDL_SCANCODE_DOWN)*dt);
	strategy.Update(dt,{axis(SDL_SCANCODE_D,SDL_SCANCODE_A),axis(SDL_SCANCODE_W,SDL_SCANCODE_S)});
}

int Game::SelectedOperator() const
{
	if (mission.Observing() || !mission.Strategic() || !factories.empty() || selectedBuilding || selectedProject) return -1;
	int id = -1;
	for (int i=First();i<First()+Mission::teamSize;++i)
	{
		const auto& u = mission.roster[unsigned(i)];
		if (!u.selected || !u.Alive()) continue;
		if (id>=0 || u.pilot || !mission.Operator(i)) return -1;
		id = i;
	}
	return id;
}

// Ctrl-click gathers visible peers between the HUD strips. Always include
// the original target, even if only part of its model is visible.
static bool OnField(const Game& game, Vec3 point, float width)
{
	const auto p = game.strategy.Project(point,width);
	return p.x>=0 && p.x<width && p.y>=57 && p.y<game.FieldBottom() &&
		!(game.ChartVisible() && game.minimap.Contains(p)) && !game.GroupAt(p);
}

void Game::SelectProducers(Facility type, bool extend, const ProductionSite* clicked)
{
	const auto& sites = mission.armies[mission.Side()].sites;
	const auto matches = [type](const auto& site){ return site.type==type && site.built; };
	if (!std::ranges::any_of(sites,matches))
	{
		// Keep the current squad or blueprint when that line is unavailable.
		mission.Notify(std::string("No completed ")+siteNames[unsigned(type)]);
		return;
	}

	ClearBuildingSelection(extend);
	dragging = false;
	wallStart.reset();
	placement.reset();
	for (auto& u : mission.roster) u.selected = false;
	mission.noticeTime = 0;

	// Keyboard shortcuts reach every base. Orders still use the ordinary
	// factory selection, including local upgrades and per-site queues.
	const float width = Width();
	for (const auto& site : sites)
	{
		if (!matches(site) || (clicked && &site!=clicked && !OnField(*this,site.point,width))) continue;
		if (!extend || !Selected(site)) factories.push_back(&site);
	}
	if (!clicked && !extend && type==Facility::HQ) FocusSelection();
}

void Game::SelectType(int exemplar, bool extend)
{
	ClearBuildingSelection();
	auto team = std::span(mission.roster).subspan(unsigned(First()),Mission::teamSize);
	auto& source = mission.roster[unsigned(exemplar)];
	int count = 0;
	for (auto& u : team)
	{
		u.selected = extend && u.selected && u.Alive() && !u.Passenger();
		count += u.selected;
	}
	const float width = Width();
	bool full = false;
	const auto include = [&](SquadMember& unit) {
		if (unit.selected) return;
		if (count==Mission::squadLimit) { full = true; return; }
		unit.selected = true;
		++count;
	};
	include(source);
	for (auto& unit : team)
	{
		if (!unit.Alive() || unit.Passenger() || unit.selected || bool(source.tank)!=bool(unit.tank)) continue;
		if (source.tank ? source.tank->kind!=unit.tank->kind : source.Actor().rank!=unit.Actor().rank) continue;
		if (OnField(*this,unit.Position(),width)) include(unit);
	}
	if (full) mission.Notify("Squad full   /   64 units");
	else
	{
		const auto name = source.tank ? source.tank->spec.name : Spec(source.Actor().rank).name;
		mission.Notify(std::string(name)+"   /   "+std::to_string(count)+" selected");
	}
	if (source.selected && !source.pilot && !source.tank) source.soldier->Respond(double(mission.ticks)/60);
}

void Game::ToggleControl(int index)
{
	auto& m = mission;
	damageFlash = 0;
	if (m.Strategic())
	{
		if (index<0 && selectedBuilding && Defense(m.buildings[*selectedBuilding].type))
		{
			Submit({Action::TakeDefense,int(*selectedBuilding)});
			return;
		}
		if (index < 0)
			for (int i = First(); i < First()+Mission::teamSize; ++i)
				if (m.roster[unsigned(i)].selected && m.roster[unsigned(i)].Alive()) { index = i; break; }
		// An empty selection used to submit an invalid index. Default to Sarge
		// or the first available unit, without displacing another human.
		if (index<0)
		{
			for (int i=First();i<First()+Mission::teamSize;++i)
			{
				const auto& unit = m.roster[unsigned(i)];
				if (unit.Alive() && !unit.pilot && unit.soldier->facility<0) { index = i; break; }
			}
			if (index<0) { m.Notify("No unit available"); return; }
		}
		Submit({Action::Take,index});
	}
	else Submit({Action::Release});
}

void Game::SyncControl()
{
	touch = {};
	auto& m = mission;
	auto& player = m.Local();
	if (m.PlayerRole(m.localSlot)==Role::Soldier)
	{
		for (auto& unit : m.roster) unit.selected = false;
		blockFire = true;
	}
	vehicle = player.controlled<0 ? nullptr : m.roster[unsigned(player.controlled)].tank;
	lookYaw = player.yaw;
	lookPitch = player.pitch;
	lastInput = {Action::Input,-1};
	advanceUntil = 0;
	placement.reset();
	ClearBuildingSelection();
	minimap.dragging = dragging = shotRequested = false;
	strategy.Stop();
}

std::optional<MeltOffer> Game::SelectedMelt()
{
	if (dragging || debug.open || placement || mission.Observing() || mission.PlayerRole(mission.localSlot)==Role::Soldier) return {};
	if (factories.size()==1) return mission.MeltValue(mission.Side(),factories.front()->building);
	if (selectedBuilding) return mission.MeltValue(mission.Side(),*selectedBuilding);
	return {};
}

void Game::RequestMelt()
{
	if (const auto offer = SelectedMelt())
	{
		Submit({Action::Melt,int(offer->building)});
		ClearBuildingSelection();
	}
	else mission.Notify("Melt needs one unoccupied building other than HQ");
}

void Game::ClearBuildingSelection(bool keepFactories)
{
	groundOrder = Action::Move;
	targetingCall = -1;
	selectedProject = 0;
	if (!keepFactories) factories.clear();
	selectedBuilding.reset();
}

void Game::ClearSelection()
{
	ClearBuildingSelection();
	placement.reset();
	wallStart.reset();
	minimap.dragging = dragging = false;
	recalledGroup = 0;
	for (auto& unit : std::span(mission.roster).subspan(unsigned(First()),Mission::teamSize))
		unit.selected = false;
}

void Game::SelectUnit(int id)
{
	strategy.Stop();
	ClearSelection();
	auto& unit = mission.roster[unsigned(id)];
	unit.selected = true;
	if (!unit.tank && !unit.pilot) unit.soldier->Respond(double(mission.ticks)/60);
}

// Use the same field edge for rendering, picking and the minimap frustum.
// Ordinary touch orders need no permanent row of keyboard shortcuts.
float Game::FieldBottom(bool mobile) const
{
	if (!mobile || debug.open) return 536;
	if (mission.Observing() || mission.armies[mission.Side()].eliminated ||
		mission.PlayerRole(mission.localSlot)==Role::Soldier) return 640;
	return !factories.empty() || mission.Builders(mission.Side(),{}) || SelectedOperator()>=0 ? 536 : 640;
}
