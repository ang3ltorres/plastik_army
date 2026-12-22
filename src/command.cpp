#include "game.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>

using simplegl::Vec2;
using simplegl::Vec3;
using Phase = Mission::Phase;

// Work in a fixed-height UI space for both SDL picking and HUD drawing.
float Game::Width() const
{
	const auto size = renderer.framebuffer_size();
	return 640.f*float(size.width)/float(size.height);
}

constexpr float down = 0.8660254f;
PlayerView Game::CommandView() const
{
	const Vec3 direction{0,-down,-0.5f};
	return {center,center-direction*160.f,direction};
}

simplegl::Mat4 Game::CommandProjection() const
{
	const auto view = CommandView();
	const simplegl::Mat4 ortho{{1280.f/(Width()*zoom),0,0,0, 0,2/zoom,0,0,
		0,0,-2.f/320,0, 0,0,-1,1}};
	return ortho*simplegl::look_at(view.eye,center);
}

Vec2 Game::Project(Vec3 p) const
{
	const auto local = (p-center)*(640/zoom);
	return {Width()/2+local.x,320+down*local.z-0.5f*local.y};
}

Vec3 Game::Unproject(Vec2 p) const
{
	return center+Vec3{p.x-Width()/2,0,(p.y-320)/down}*(zoom/640);
}

int Game::Pick(Vec2 p, int side) const
{
	int picked = -1;
	float best = 1;
	for (int i = side*Mission::squad; i < (side ? 4 : 1)*Mission::squad; ++i)
	{
		const auto& member = mission->roster[unsigned(i)];
		if (!member.Alive()) continue;
		const auto pos = Project(member.Position());
		const float d = std::hypot(p.x-pos.x,p.y-pos.y+4)/std::max(12.f,(member.tank ? 3200.f : 700.f)/zoom);
		if (d < best) { picked = i; best = d; }
	}
	return picked;
}

void Game::OrderAt(Vec3 point, int focus, int structure)
{
	auto& m = *mission;
	int n = 0;
	for (auto& u : m.roster) if (u.selected && u.enlisted) ++n;
	if (!n) { m.Notify("Select troops first"); return; }
	if (focus >= 0) point = m.Position(focus);
	for (auto* flag : map.flags)
	{
		if (focus >= 0 || structure>=0) break;
		const auto p = Project(flag->home);
		const auto cursor = Project(point);
		const float y = p.y+(flag->home.z < 0 ? -24.f : 0.f);
		if (std::hypot(flag->home.x-point.x,flag->home.z-point.z)<9 ||
			(cursor.x>=p.x-4 && cursor.x<=p.x+23 && cursor.y>=y && cursor.y<=y+20))
			point = flag->home;
	}

	// Leave the center of the formation clear for the flag carrier.
	int slot = 0, vehicleSlot = 0;
	for (int i=0; i<Mission::squad; ++i)
	{
		auto& u = m.roster[unsigned(i)];
		if (!u.selected || !u.enlisted) continue;
		if (i!=0 && n > 1 && m.Carrying(i)) continue;
		Vec3 offset{};
		if (n > 1)
		{
			if (u.tank)
			{
				offset.x = (point.x < 0 ? 1.f : -1.f)*(11.f+float(vehicleSlot/4)*14.f);
				offset.z = float(vehicleSlot%4)*12-18;
				++vehicleSlot;
			}
			else
			{
				const int rows = std::min(n,4);
				offset = {float(slot/rows)*3-1,0,(float(slot%rows)-float(rows-1)*0.5f)*3};
				++slot;
			}
		}
		m.CancelWork(u);
		const bool tank = u.tank != nullptr;
		u.order = {m.Ground(point+offset,tank),m.Ground(u.Alive()?u.Position():u.soldier->spawn,tank),focus,patrolOrder,true};
		u.order.structure = structure;
		if (tank) u.tank->patrol.target = u.Position();
	}
	m.Notify(patrolOrder ? "Patrolling route" : structure>=0 ? "Attack building" : focus >= 0 ? "Focus fire" : "Moving to guard");
	patrolOrder = false;
}

void Game::SelectGroup(unsigned group, bool save)
{
	if (!save) { ClearBuildingSelection(); placement = Placement::None; }
	for (int i = 0; i < Mission::squad; ++i)
	{
		auto& u = mission->roster[unsigned(i)];
		if (save)
		{
			if (u.selected) u.groups |= group;
			else u.groups &= ~group;
		}
		else u.selected = u.enlisted && (!group || (u.groups & group));
	}
	if (save) mission->Notify("Group saved");
}

void Game::ToggleControl(int index)
{
	auto& m = *mission;
	damageFlash = 0;
	if (m.Strategic())
	{
		if (index < 0)
			for (int i = 0; i < Mission::squad; ++i)
				if (m.roster[unsigned(i)].selected && m.roster[unsigned(i)].Alive()) { index = i; break; }
		m.Take(index);
		if (m.Strategic()) { m.Notify("Select a live unit"); return; }
	}
	else
	{
		center = m.Position(m.controlled);
		center.y = 0;
		if (zoom >= 245) center = {};
		m.Release();
	}
	vehicle = m.Strategic() ? nullptr : m.roster[unsigned(m.controlled)].tank;
	gunner = vehicle != nullptr;
	placement = Placement::None;
	ClearBuildingSelection();
	dragging = patrolOrder = shot_requested = false;
	trigger_until = reload_until = 0;
	controls = 0;
	SDL_SetWindowRelativeMouseMode(window,!m.Strategic());
}

void Game::ClearBuildingSelection()
{
	selectedSite.reset();
	selectedBuilding.reset();
}

std::optional<std::size_t> Game::PickBuilding(Vec2 cursor, bool enemy) const
{
	std::optional<std::size_t> picked;
	const float scale = 640/zoom;
	float best = 1;
	for (std::size_t i=0; i<mission->buildings.size(); ++i)
	{
		const auto& building = mission->buildings[i];
		if (!building.health || (enemy ? building.side==0 : building.side!=0 || building.Production())) continue;
		const auto p = Project(building.point);
		const float height = building.Height()*.5f;
		const float dy = std::clamp(cursor.y-p.y,-height*scale,0.f);
		const float distance = std::hypot(cursor.x-p.x,cursor.y-p.y-dy)/std::max(8.f,(building.Radius()+.7f)*scale);
		if (distance<best) { picked = i; best = distance; }
	}
	return picked;
}

std::optional<Facility> Game::PickSite(Vec2 cursor) const
{
	const auto& sites = mission->armies[0].sites;
	for (unsigned i=0; i<sites.size(); ++i)
	{
		if (!sites[i].built) continue;
		const auto base = Project(sites[i].point);
		const Vec2 d{cursor.x-base.x,cursor.y-base.y};
		const float r = (i==0 || i==3 ? 3840.f : 3200.f)/zoom;
		if (std::abs(d.x)<=r && d.y>=-1.25f*r && d.y<=down*r) return Facility(i);
		const bool labelVisible = zoom<100 || (i==3 && !sites[0].built);
		const float offset = zoom>=100 ? 42.f : 0.f;
		if (labelVisible && std::abs(d.x+offset)<=55 && d.y>=-1.25f*r-30 && d.y<=-1.25f*r-6)
			return Facility(i);
	}
	return {};
}

void Game::CommandAction(int button)
{
	ClearBuildingSelection();
	placement = Placement::None;
	switch (button)
	{
	case 0: placement = Placement::Generator; break;
	case 1: placement = Placement::Depot; break;
	case 2: placement = Placement::Land; break;
	case 3: mission->Supply(0); break;
	case 4: patrolOrder = !patrolOrder; break;
	case 5: ToggleControl(); break;
	case 6: placement = Placement::Garage; break;
	case 7: placement = Placement::Airfield; break;
	case 8: placement = Placement::Barracks; break;
	case 9: placement = Placement::HQ; break;
	case 10:
		SelectGroup(64,false);
		if (!mission->armies[0].builders) mission->Notify("Select HQ and train a bulldozer");
		break;
	}
	if (placement>=Placement::Generator && !mission->Builder(0))
	{
		placement = Placement::None;
		mission->Notify("Train a bulldozer at HQ and select it to build");
	}
}

Recruitment Game::TrainingOption(int button) const
{
	if (*selectedSite==Facility::HQ) return {VehicleKind::Bulldozer};
	if (*selectedSite==Facility::Barracks) return {};
	return {VehicleKind((*selectedSite==Facility::Garage ? 0 : 2)+button)};
}

void Game::Train(Recruitment order)
{
	auto& m = *mission;
	auto& force = m.armies[0];
	const auto required = order.vehicle ? Factory(*order.vehicle) : Facility::Barracks;
	if (selectedSite!=required) { m.Notify(std::string("Select your ")+siteNames[unsigned(required)]); return; }
	auto& site = force.Site(required);
	if (site.Full()) m.Notify("Production queue full");
	else if (!force.HasSlot(order)) m.Notify("Unit slots full");
	else if (force.plastik<order.Cost()) m.Notify("Need "+std::to_string(order.Cost())+" PLASTIK");
	else if (!order.vehicle) m.Recruit(0);
	else if (!m.Purchase(0,*order.vehicle,site.rally)) m.Notify("Choose a clear rally point");
}

bool Game::MissionEvent(const SDL_Event& event)
{
	auto& m = *mission;
	const bool key = event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat;
	const bool click = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
	const auto code = key ? event.key.scancode : SDL_SCANCODE_UNKNOWN;
	if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED || code == SDL_SCANCODE_F11)
		return false;
	if (code == SDL_SCANCODE_F5 && m.phase == Phase::Paused) { restart = true; return true; }
	if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST && m.phase == Phase::Live)
	{
		m.phase = Phase::Paused;
		dragging = false;
		SDL_SetWindowRelativeMouseMode(window,false);
	}
	if (m.phase != Phase::Live)
	{
		if (code == SDL_SCANCODE_ESCAPE) return false;
		if (code == SDL_SCANCODE_RETURN || (click && event.button.button == SDL_BUTTON_LEFT))
		{
			if (m.Finished()) restart = true;
			else
			{
				m.phase = Phase::Live;
				SDL_SetWindowRelativeMouseMode(window,!m.Strategic());
			}
		}
		return true;
	}
	if (code == SDL_SCANCODE_ESCAPE)
	{
		m.phase = Phase::Paused;
		dragging = false;
		SDL_SetWindowRelativeMouseMode(window,false);
		return true;
	}
	if (code == SDL_SCANCODE_TAB) { ToggleControl(); return true; }
	if (!m.Strategic())
	{
		if (code == SDL_SCANCODE_0 || (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_7))
		{
			if (!vehicle) player.Equip(code == SDL_SCANCODE_0 ? Weapon::None : Weapon(1+code-SDL_SCANCODE_1));
			return true;
		}
		if (code == SDL_SCANCODE_E)
		{
			m.Board();
			vehicle = m.roster[unsigned(m.controlled)].tank;
			gunner = vehicle != nullptr;
			return true;
		}
		return code == SDL_SCANCODE_F1 || code == SDL_SCANCODE_F2;
	}
	const auto mods = key ? event.key.mod : SDL_GetModState();
	if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_7)
		SelectGroup(1u << unsigned(code-SDL_SCANCODE_1),mods & SDL_KMOD_CTRL);
	switch (code)
	{
	case SDL_SCANCODE_DELETE:
		if (placement!=Placement::None || dragging) break;
		if (selectedSite || selectedBuilding)
		{
			const auto index = selectedSite ? m.armies[0].Site(*selectedSite).building : *selectedBuilding;
			m.DamageBuilding(index,m.buildings[index].health);
			ClearBuildingSelection();
		}
		else m.KillSelected();
		break;
	case SDL_SCANCODE_J: CommandAction(9); break;
	case SDL_SCANCODE_N: CommandAction(8); break;
	case SDL_SCANCODE_V: CommandAction(6); break;
	case SDL_SCANCODE_Y: CommandAction(7); break;
	case SDL_SCANCODE_C:
		if (m.roster[0].Alive()) ToggleControl(0);
		else m.Notify("Sarge recovering at the barracks");
		break;
	case SDL_SCANCODE_Q: SelectGroup(0,false); break;
	case SDL_SCANCODE_HOME: center = {}; zoom = 284; break;
	case SDL_SCANCODE_R: Train({}); break;
	case SDL_SCANCODE_T: CommandAction(1); break;
	case SDL_SCANCODE_B: CommandAction(2); break;
	case SDL_SCANCODE_G: CommandAction(0); break;
	case SDL_SCANCODE_F: CommandAction(3); break;
	case SDL_SCANCODE_P: CommandAction(4); break;
	case SDL_SCANCODE_H:
		for (auto& u : m.roster)
			if (u.selected && u.Alive())
			{
				m.CancelWork(u);
				u.order = {u.Position()};
				u.soldier->brain.velocity = {};
				if (u.tank) u.tank->patrol.target = u.Position();
			}
		m.Notify("Hold position");
		break;
	default: break;
	}
	int w,h;
	SDL_GetWindowSize(window,&w,&h);
	if (h <= 0 || w <= 0) return true;
	if (event.type == SDL_EVENT_MOUSE_MOTION)
		mouse = {event.motion.x*Width()/float(w),event.motion.y*640/float(h)};
	if (event.type == SDL_EVENT_MOUSE_WHEEL)
	{
		const auto old = Unproject(mouse);
		zoom = std::clamp(zoom*std::pow(0.84f,event.wheel.y),22.f,345.f);
		center = center+(old-Unproject(mouse));
	}
	if (!click && event.type != SDL_EVENT_MOUSE_BUTTON_UP) return true;
	mouse = {event.button.x*Width()/float(w),event.button.y*640/float(h)};
	if (click && (mouse.y < 57 || (mouse.y >= 536 && mouse.y < 565))) return true;
	if (click && mouse.y >= 565)
	{
		if (event.button.button != SDL_BUTTON_LEFT) { ClearBuildingSelection(); placement = Placement::None; return true; }
		const int button = int(mouse.x*float(ActionCount())/Width());
		if (button<0 || button>=ActionCount()) return true;
		if (selectedSite) Train(TrainingOption(button));
		else if (m.Builder(0))
		{
			constexpr int actions[]{0,1,2,6,7,8,9,5};
			CommandAction(actions[button]);
		}
		else
		{
			constexpr int actions[]{2,3,4,5,10};
			CommandAction(actions[button]);
		}
		return true;
	}
	if (click && placement != Placement::None)
	{
		if (event.button.button == SDL_BUTTON_LEFT)
		{
			const auto point = Unproject(mouse);
			const bool land = placement == Placement::Land;
			const auto type = land ? Structure::Generator : PlacementType();
			if (land ? m.Buy(0,point) : m.Build(0,point,type))
			{
				m.Notify(land ? "Plot purchased" : "Bulldozer dispatched");
			}
			else
			{
				const bool duplicate = type>=Structure::Garage && m.armies[0].Site(SiteType(type)).built;
				if (!land && type==Structure::Generator && m.GeneratorCount(point)>=Mission::generatorLimit)
					m.Notify("This plot already has four generators");
				else if (duplicate) { placement = Placement::None; m.Notify("You already have this building"); }
				else m.Notify(land ? "Need 25 PLASTIK and a neighboring free plot" :
					"Need "+std::to_string(Cost(type))+" PLASTIK and clear owned ground");
				return true;
			}
		}
		placement = Placement::None;
		return true;
	}
	if (click && event.button.button == SDL_BUTTON_RIGHT)
	{
		if (selectedSite)
		{
			const auto at = Unproject(mouse);
			const auto cell = m.tracks.Index(at);
			if (m.Tile(at)<0 || m.tracks.blocked[unsigned(cell)]) m.Notify("Choose open ground for the rally point");
			else
			{
				m.armies[0].Site(*selectedSite).rally = m.tracks.Position(cell);
				m.Notify("Rally point set");
			}
		}
		else if (selectedBuilding) ClearBuildingSelection();
		else if (const auto target = PickBuilding(mouse,true))
			OrderAt(m.buildings[*target].point,-1,int(*target));
		else OrderAt(Unproject(mouse),Pick(mouse,1));
		return true;
	}
	if (event.button.button != SDL_BUTTON_LEFT) return true;
	if (click)
	{
		const int id = Pick(mouse,0);
		if (event.button.clicks >= 2 && id >= 0 && !PickSite(mouse) && !PickBuilding(mouse)) ToggleControl(id);
		else { dragStart = mouse; dragging = true; }
	}
	else if (dragging)
	{
		dragging = false;
		const bool box = std::hypot(mouse.x-dragStart.x,mouse.y-dragStart.y)>5;
		selectedSite = box ? std::nullopt : PickSite(mouse);
		selectedBuilding = box || selectedSite ? std::nullopt : PickBuilding(mouse);
		if (selectedSite || selectedBuilding)
		{
			for (auto& u : m.roster) u.selected = false;
			patrolOrder = false;
			m.noticeTime = 0;
			return true;
		}
		const int id = Pick(mouse,0);
		for (int i = 0; i < Mission::squad; ++i)
		{
			auto& member = m.roster[unsigned(i)];
			if (!member.Alive()) { member.selected = false; continue; }
			const auto p = Project(member.Position());
			const bool inside = box ? (p.x-mouse.x)*(p.x-dragStart.x)<=0 && (p.y-mouse.y)*(p.y-dragStart.y)<=0 : i==id;
			if (inside) member.selected = !(mods & SDL_KMOD_SHIFT) || !member.selected;
			else if (!(mods & SDL_KMOD_SHIFT)) member.selected = false;
		}
	}
	return true;
}

void Game::MissionStep(float dt)
{
	auto& m = *mission;
	const bool direct = !m.Strategic();
	const int hp = vehicle ? vehicle->armor : player.health;
	damageFlash = std::max(0.f,damageFlash-dt);
	shot_effects.Update(map,dt,true,player,{},&m);
	if ((selectedSite && !m.armies[0].Site(*selectedSite).built) ||
		(selectedBuilding && !m.buildings[*selectedBuilding].health)) ClearBuildingSelection();
	if (direct && (vehicle ? vehicle->armor : player.health) < hp) damageFlash = 0.3f;
	for (auto& impact : std::span(shot_effects.impacts).first(shot_effects.impact_count))
	{
		impact.variant = std::uniform_int_distribution<unsigned>(0,Impact::variants-1)(sound_random);
		PlayImpact(impact);
	}
	m.Tick(dt);
	if (direct && m.Strategic())
	{
		vehicle = nullptr;
		gunner = false;
		m.Notify("Unit lost  /  returning to command");
		SDL_SetWindowRelativeMouseMode(window,false);
	}
	for (auto& shot : map.shots) AddShot(shot);
	if (vehicle) DriveTank(dt);
	else if (!m.Strategic()) player.Update(dt,random);
	for (const auto& entity : map.Entities()) entity->Update(dt,random);
	map.UpdateCollisions(true);
	map.Step(player);
	if (m.Finished()) SDL_SetWindowRelativeMouseMode(window,false);
}
