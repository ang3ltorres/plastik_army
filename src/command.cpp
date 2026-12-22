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
	for (int i=0;i<int(mission.roster.size());++i)
	{
		if ((unsigned(i/Mission::squad)!=mission.Side())!=bool(side)) continue;
		const auto& member = mission.roster[unsigned(i)];
		if (!member.Alive()) continue;
		const auto pos = Project(member.Position());
		const float d = std::hypot(p.x-pos.x,p.y-pos.y+4)/std::max(12.f,(member.tank ? 3200.f : 700.f)/zoom);
		if (d < best) { picked = i; best = d; }
	}
	return picked;
}

void Game::OrderAt(Vec3 point, int focus, int structure)
{
	for (auto& flag : map.flags)
	{
		if (focus >= 0 || structure>=0) break;
		const auto p = Project(flag.home);
		const auto cursor = Project(point);
		const float y = p.y+(flag.home.z < 0 ? -24.f : 0.f);
		if (std::hypot(flag.home.x-point.x,flag.home.z-point.z)<9 ||
			(cursor.x>=p.x-4 && cursor.x<=p.x+23 && cursor.y>=y && cursor.y<=y+20))
			point = flag.home;
	}

	Submit({patrolOrder ? Action::Patrol : Action::Move,focus,structure,0,point.x,point.z});
	patrolOrder = false;
}

void Game::Formation(int side, Command command)
{
	auto& m = mission;
	const int focus = command.arg, structure = command.target;
	const bool patrol = command.action==Action::Patrol;
	if (focus>=0 && (focus>=int(m.roster.size()) || focus/Mission::squad==side)) return;
	if (structure>=0 && (unsigned(structure)>=m.buildings.size() || m.buildings[unsigned(structure)].side==side)) return;
	const auto point = focus>=0 ? m.Position(focus) : Vec3{command.x,0,command.z};
	int n = 0;
	for (auto& u : m.roster) if (u.selected && u.enlisted) ++n;
	if (!n) { m.Notify("Select troops first"); return; }
	// Leave the center of the formation clear for the flag carrier.
	int slot = 0, vehicleSlot = 0;
	for (int i=side*Mission::squad; i<(side+1)*Mission::squad; ++i)
	{
		auto& u = m.roster[unsigned(i)];
		if (!u.selected || !u.enlisted) continue;
		if (!m.Captain(i) && n > 1 && m.Carrying(i)) continue;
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
		u.order = {m.Ground(point+offset,tank),m.Ground(u.Alive()?u.Position():u.soldier->spawn,tank),focus,patrol,true};
		u.order.structure = structure;
		if (tank) u.tank->patrol.target = u.Position();
	}
	m.Notify(patrol ? "Patrolling route" : structure>=0 ? "Attack building" : focus >= 0 ? "Focus fire" : "Moving to guard");
}

void Game::SelectGroup(unsigned group, bool save)
{
	if (!save) { ClearBuildingSelection(); placement = Placement::None; }
	for (int i = First(); i < First()+Mission::squad; ++i)
	{
		auto& u = mission.roster[unsigned(i)];
		if (save)
		{
			if (u.selected) u.groups |= group;
			else u.groups &= ~group;
		}
		else u.selected = u.enlisted && (!group || (u.groups & group));
	}
	if (save) mission.Notify("Group saved");
}

void Game::ToggleControl(int index)
{
	auto& m = mission;
	damageFlash = 0;
	if (m.Strategic())
	{
		if (index < 0)
			for (int i = First(); i < First()+Mission::squad; ++i)
				if (m.roster[unsigned(i)].selected && m.roster[unsigned(i)].Alive()) { index = i; break; }
		Submit({Action::Take,index});
	}
	else Submit({Action::Release});
}

void Game::SyncControl()
{
	auto& m = mission;
	auto& player = m.Local();
	vehicle = m.Strategic() ? nullptr : m.roster[unsigned(player.controlled)].tank;
	lookYaw = player.yaw;
	lookPitch = player.pitch;
	lastInput = {Action::Input,-1};
	placement = Placement::None;
	ClearBuildingSelection();
	dragging = patrolOrder = shotRequested = false;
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
	for (std::size_t i=0; i<mission.buildings.size(); ++i)
	{
		const auto& building = mission.buildings[i];
		if (!building.health || (enemy ? building.side==int(mission.Side()) : building.side!=int(mission.Side()) || building.Production())) continue;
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
	const auto& sites = mission.armies[mission.Side()].sites;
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
	case 3: Submit({Action::Supply}); break;
	case 4: patrolOrder = !patrolOrder; break;
	case 5: ToggleControl(); break;
	case 6: placement = Placement::Garage; break;
	case 7: placement = Placement::Airfield; break;
	case 8: placement = Placement::Barracks; break;
	case 9: placement = Placement::HQ; break;
	case 10:
		SelectGroup(64,false);
		if (!mission.armies[mission.Side()].builders) mission.Notify("Select HQ and train a bulldozer");
		break;
	}
	if (placement>=Placement::Generator && !mission.Builder(mission.Side()))
	{
		placement = Placement::None;
		mission.Notify("Train a bulldozer at HQ and select it to build");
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
	auto& m = mission;
	const auto required = order.vehicle ? Factory(*order.vehicle) : Facility::Barracks;
	if (selectedSite!=required) { m.Notify(std::string("Select your ")+siteNames[unsigned(required)]); return; }
	Submit({Action::Train,order.vehicle ? int(*order.vehicle) : -1});
}

bool Game::MissionEvent(const SDL_Event& event)
{
	auto& m = mission;
	const bool key = event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat;
	const bool click = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
	const auto code = key ? event.key.scancode : SDL_SCANCODE_UNKNOWN;
	if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED || code == SDL_SCANCODE_F11)
		return false;
	if (code == SDL_SCANCODE_F5 && m.phase == Phase::Paused) { restart = true; return true; }
	if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST && !multiplayer.Online() && m.phase == Phase::Live)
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
			if (multiplayer.Client()) return true;
			if (m.Finished()) restart = true;
			else
			{
				if (m.phase==Phase::Briefing) Start(multiplayer.seed);
				else m.phase = Phase::Live;
			}
		}
		return true;
	}
	if (code == SDL_SCANCODE_ESCAPE)
	{
		if (multiplayer.Online()) return false;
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
			if (!vehicle) Submit({Action::Equip,code == SDL_SCANCODE_0 ? 0 : 1+code-SDL_SCANCODE_1});
			return true;
		}
		if (code == SDL_SCANCODE_E)
		{
			Submit({Action::Board});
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
			const auto index = selectedSite ? m.armies[m.Side()].Site(*selectedSite).building : *selectedBuilding;
			Submit({Action::Demolish,int(index)});
			ClearBuildingSelection();
		}
		else Submit({Action::Delete});
		break;
	case SDL_SCANCODE_J: CommandAction(9); break;
	case SDL_SCANCODE_N: CommandAction(8); break;
	case SDL_SCANCODE_V: CommandAction(6); break;
	case SDL_SCANCODE_Y: CommandAction(7); break;
	case SDL_SCANCODE_C:
		if (m.roster[unsigned(First())].Alive()) ToggleControl(First());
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
	case SDL_SCANCODE_H: Submit({Action::Hold}); break;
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
		else if (m.Builder(m.Side()))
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
			Submit({land ? Action::Buy : Action::Build,int(type),-1,0,point.x,point.z});
		}
		placement = Placement::None;
		return true;
	}
	if (click && event.button.button == SDL_BUTTON_RIGHT)
	{
		if (selectedSite)
		{
			const auto at = Unproject(mouse);
			Submit({Action::Rally,int(*selectedSite),-1,0,at.x,at.z});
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
		for (int i = First(); i < First()+Mission::squad; ++i)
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
	auto& m = mission;
	auto& player = m.Local();
	const bool direct = !m.Strategic();
	const int hp = vehicle ? vehicle->armor : player.health;
	damageFlash = std::max(0.f,damageFlash-dt);
	shot_effects.Update(m,dt);
	if ((selectedSite && !m.armies[m.Side()].Site(*selectedSite).built) ||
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
		SyncControl();
		m.Notify("Unit lost  /  returning to command");
		SDL_SetWindowRelativeMouseMode(window,false);
	}
	for (auto& shot : map.shots) AddShot(shot);
	for (auto& ptr : m.pilots)
	{
		auto& pilot = *ptr;
		if (pilot.controlled<0) continue;
		if (auto* tank = m.roster[unsigned(pilot.controlled)].tank) DriveTank(pilot,*tank,dt);
		else
		{
			const auto keys = pilot.buttons;
			pilot.Move(float(bool(keys&Player::ForwardKey))-float(bool(keys&Player::Back)),
				float(bool(keys&Player::Right))-float(bool(keys&Player::Left)), keys&Player::Sprint);
			pilot.Update(dt,random);
			if (pilot.trigger || ((keys&Player::Fire) && Spec(pilot.equipped_weapon).automatic))
				Fire(pilot,keys&Player::Aim);
		}
		pilot.trigger = pilot.reloadRequested = false;
	}
	for (const auto& entity : map.Entities()) entity->Update(dt,random);
	map.UpdateCollisions();
	map.Step(m.pilots);
	if (m.Finished()) SDL_SetWindowRelativeMouseMode(window,false);
}
