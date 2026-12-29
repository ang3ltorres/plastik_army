#include "game.hpp"

#include <SDL3/SDL_mouse.h>

#include <algorithm>
#include <random>

using simplegl::Vec3;

// Run one committed 60 Hz step. Resolve hits before the mission advances,
// then present its effects and bind the camera to the surviving actor.
void Game::MissionStep(float dt)
{
	auto& m = mission;
	auto& player = m.Local();
	const bool direct = !m.Strategic();
	const auto defense = player.defense;
	const auto health = [&] { return defense ? m.buildings[*defense].health : vehicle ? vehicle->armor : player.health; };
	const int hp = health();
	damageFlash = std::max(0.f,damageFlash-dt);
	for (auto& body : map.tanks) body.actor->RememberPose();
	shot_effects.Update(m,dt);
	if (selectedBuilding && !m.buildings[*selectedBuilding].health) ClearBuildingSelection();
	if (targetingCall>=0 && (SelectedOperator()!=targetingCall || !m.armies[m.Side()].PendingCall(targetingCall)))
		targetingCall = -1;
	for (auto& impact : shot_effects.impacts)
	{
		impact.variant = std::uniform_int_distribution<unsigned>(0,Impact::variants-1)(sound_random);
		PlayImpact(impact);
	}
	m.Tick(dt);
	debrief.Record(m);
	if (m.Finished()) pauseOpen = false;
	for (const auto& blow : m.blows)
	{
		const int side = blow.victim>=0 ? blow.victim/Mission::teamSize : m.buildings[unsigned(blow.barrier)].side;
		shot_effects.Strike(blow.point,blow.direction,Team(side));
	}
	if (direct && health()<hp) damageFlash = 0.3f;
	std::erase_if(factories,[](const auto* site){ return !site->built; });
	if (selectedProject && !m.projects.contains(selectedProject)) selectedProject = 0;
	if (DebugAllowed() && !m.Observing() && m.armies[m.Side()].eliminated && !m.Finished())
		SwitchTeam(unsigned(m.armies.size()));
	if (m.armies[m.Side()].eliminated && !m.Observing())
	{
		placement = Placement::None;
		debug.open = dragging = false;
		groundOrder = Action::Move;
	}
	// Resolve every casualty before binding the camera. A replacement on
	// this tick must fly straight from the old view without releasing the mouse.
	const bool released = m.Strategic() && (direct || vehicle);
	if (!m.Finished()) m.AssignSoldiers();
	if (released || (!direct && !m.Strategic())) SyncControl();
	if (released && m.Strategic())
	{
		if (!m.armies[m.Side()].eliminated && m.PlayerRole(m.localSlot)!=Role::Soldier)
			m.Notify(defense ? "Defense lost  /  returning to command" : "Unit lost  /  returning to command");
		SDL_SetWindowRelativeMouseMode(window,false);
	}
	for (auto& shot : map.shots) AddShot(shot);
	for (auto& ptr : m.pilots)
	{
		auto& pilot = *ptr;
		if (pilot.controlled<0) continue;
		auto& member = m.roster[unsigned(pilot.controlled)];
		if (member.Passenger() || member.soldier->facility>=0) continue;
		if (auto* tank = member.tank) DriveTank(pilot,*tank,dt);
		else
		{
			const auto keys = pilot.buttons;
			pilot.Move(float(bool(keys&Player::ForwardKey))-float(bool(keys&Player::Back)),
				float(bool(keys&Player::Right))-float(bool(keys&Player::Left)), keys&Player::Sprint);
			pilot.Update(dt);
			// A fresh dry click can bash. Holding an automatic weapon
			// through its final round must not start a surprise swing.
			if ((keys&Player::Melee) || (pilot.trigger && pilot.MeleePrimary()))
				m.BeginSwing(pilot.controlled);
			else if (pilot.trigger || ((keys&Player::Fire) && Spec(pilot.equipped_weapon).automatic))
				Fire(pilot,keys&Player::Aim);
		}
	}
	// Consume all inputs before clearing edge events, regardless of network slot order.
	for (auto& pilot : m.pilots) pilot->trigger = pilot->reloadRequested = false;
	for (const auto& entity : map.Entities()) entity->Update(dt);
	map.UpdateCollisions();
	for (const auto& blast : map.explosions)
	{
		auto effect = blast;
		if (effect.kind==Explosion::Building || effect.kind==Explosion::Demolition)
			effect.point = map.yard.Surface(blast.point)+Vec3{0,.045f,0};
		shot_effects.Explode(effect);
		using Event = Mission::SoundEvent;
		const auto sound = blast.kind==Explosion::Demolition ? Event::Demolition :
			blast.kind==Explosion::Building ? (blast.radius>=6 ? Event::LargeCollapse : Event::SmallCollapse) :
			Event::Explosion;
		m.sounds.push_back({sound,blast.point});
	}
	// Projectile contacts already emitted their own visuals and sounds.
	for (const auto& hit : shot_effects.impacts)
		if (hit.blast>0) map.explosions.push_back({hit.position,hit.blast});
	map.Step(m.pilots);
	PlayEvents();
	m.sounds.clear();
	if (m.Finished()) SDL_SetWindowRelativeMouseMode(window,false);
}
