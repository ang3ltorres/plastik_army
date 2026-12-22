#include "game.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

using simplegl::Vec3;
static constexpr float turn = 2.f * std::numbers::pi_v<float>;
static constexpr unsigned forward = 32, back = 64, left = 128, right = 256, fire = 512, reload = 1024;

static Vec3 Forward(float heading)
{
	return {std::sin(heading),0,std::cos(heading)};
}

static bool InReach(const Tank& tank, Vec3 feet)
{
	const auto offset = feet - tank.patrol.position;
	const auto axis = Forward(tank.patrol.heading);
	return std::abs(offset.y) < 4 && std::abs(simplegl::dot(offset,axis)) < 6.5f &&
		std::abs(simplegl::dot(offset,{axis.z,0,-axis.x})) < 4.5f;
}

Tank* Game::Nearby() const
{
	for (const auto& body : map.tanks)
		if (body.actor->armor && body.actor->team == player.team && InReach(*body.actor,player.character.feet()))
			return body.actor;
	return nullptr;
}

Tank* Game::Occupied(unsigned id) const
{
	for (const auto& body : map.tanks)
		if (body.actor->human_driver == id || body.actor->gunner == id) return body.actor;
	return nullptr;
}

void Game::RequestSeat(bool turret)
{
	auto* tank = vehicle ? vehicle : Nearby();
	if (!tank) return;
	for (std::size_t i = 0; i < map.tanks.size(); ++i)
		if (map.tanks[i].actor == tank)
			request = unsigned(2*i) + (turret ? 2u : 1u);
	request_until = frame_start + 600'000'000;
}

void Game::ReadControls(float advance, float strafe)
{
	controls = (advance > 0 ? forward : advance < 0 ? back : 0u)
		| (strafe > 0 ? right : strafe < 0 ? left : 0u);
}

void Game::Reload()
{
	if (gunner) reload_until = frame_start + 180'000'000;
	else if (!vehicle) player.Reload();
}

ActorPose Game::Command() const
{
	return {.position = vehicle ? vehicle->patrol.position : player.character.feet(),
		.heading = player.yaw, .phase = player.pitch,
		.equipped = vehicle ? Weapon::None : player.equipped_weapon, .motion = player.motion,
		.state = player.CombatState() | request | (vehicle ? controls : 0u) | (frame_start < reload_until ? reload : 0u)
			| (frame_start < trigger_until ? fire : 0u)};
}

static Vec3 ExitPoint(Map& map, const Tank& tank, Vec3 fallback)
{
	const auto axis = Forward(tank.patrol.heading);
	const Vec3 side{axis.z,0,-axis.x};
	for (auto delta : {side*3.6f,side*-3.6f,axis*-6.2f,axis*6.2f})
	{
		const auto top = tank.patrol.position + delta + Vec3{0,2,0};
		const auto floor = map.physics.cast_ray(top,{0,-4,0});
		if (!floor || *floor < 0.42f) continue;
		const auto feet = top - Vec3{0,4*(*floor)-0.06f,0};
		if (!map.physics.cast_ray(feet,{0,1.8f,0})) return feet;
	}
	return fallback;
}

void Game::SyncSeat()
{
	const auto id = unsigned(multiplayer.local_slot.value_or(0))+1;
	auto* next = Occupied(id);
	const bool turret = next && next->gunner == id;
	if (vehicle == next && gunner == turret)
	{
		if (request && frame_start > request_until)
		{
			request = 0;
			for (std::size_t i = 0; i < map.tanks.size(); ++i)
				if (vehicle == map.tanks[i].actor) request = unsigned(2*i)+(gunner ? 2u : 1u);
		}
		return;
	}
	if (!next && vehicle)
	{
		player.character.respawn(ExitPoint(map,*vehicle,player.spawn));
		request = 0;
	}
	vehicle = next;
	player.mounted = vehicle != nullptr;
	gunner = turret;
	trigger_until = reload_until = 0;
	player.ClearInput();
	if (vehicle)
	{
		player.character.set_external_position(vehicle->patrol.position - Vec3{0,100,0});
		player.yaw = std::remainder(std::numbers::pi_v<float> - vehicle->patrol.heading -
			(gunner ? vehicle->turret_yaw : 0.f),turn);
		player.pitch = gunner ? vehicle->pitch : 0;
	}
}

static void Drive(Map& map, Tank& tank, unsigned keys, float seconds)
{
	auto& path = tank.patrol;
	path.previous = path.position;
	path.previous_heading = path.heading;
	const float steering = float(bool(keys & left))-float(bool(keys & right));
	float throttle = float(bool(keys & forward))-float(bool(keys & back));
	if (tank.kind == VehicleKind::Plane && path.position.y >= 8)
		throttle = throttle < 0 ? .25f : throttle > 0 ? 1.f : .55f;
	if (!steering && !throttle) return;
	const float heading = std::remainder(path.heading + steering*Tank::steering_speed*seconds,turn);
	const auto axis = Forward(heading);
	const Vec3 side{axis.z,0,-axis.x};
	auto next = path.position + axis*(throttle*path.speed*seconds);
	if (tank.Airborne())
	{
		path.heading = heading;
		if (path.position.y >= 8) path.position = next;
		return;
	}
	// Probe just outside the hull to avoid hitting its own Jolt body.
	for (float end : {-1.f,1.f})
	{
		if (!steering && throttle*end < 0) continue;
		for (float edge : {-1.f,0.f,1.f})
		{
			const auto probe = next + axis*(end*(tank.kind == VehicleKind::Jeep || tank.Builder() ? 2.7f : 5.5f)) + side*(edge*(tank.kind == VehicleKind::Jeep || tank.Builder() ? 1.7f : 2.5f));
			const auto ground = map.physics.cast_ray(probe+Vec3{0,4,0},{0,-8,0});
			if (!ground || std::abs(4-8*(*ground)) > 1.2f) return;
			if (edge == 0 && throttle*end > 0)
				next.y += (4-8*(*ground))*seconds*2.f;
		}
	}
	path.position = next;
	path.heading = heading;
}

void Game::UpdateCrew(float seconds)
{
	// Only the host grants seats and simulates controls. Each client requests
	// one specific tank and seat, so a lost packet cannot toggle it twice.
	for (unsigned slot = 0; slot < Multiplayer::capacity; ++slot)
	{
		const auto id = slot+1;
		const auto& remote = network_view.players[slot];
		const auto command = slot == 0 ? Command() : remote.generation ? remote.pose : ActorPose{};
		auto* current = Occupied(id);
		const unsigned code = command.state & 31u;
		const bool turret = code && code%2 == 0;
		auto* wanted = code && code <= 2*map.tanks.size() ? map.tanks[(code-1)/2].actor : nullptr;
		if (current && (!current->armor || !wanted))
		{
			if (current->gunner == id) current->gunner = 0;
			if (current->human_driver == id) current->human_driver = 0;
			continue;
		}
		if ((command.state & ArmyMen::dead_bit) || !wanted || !wanted->armor || wanted->team != PlayerTeam(slot)) continue;
		if (current ? current != wanted : !InReach(*wanted,command.position)) continue;
		auto& seat = turret ? wanted->gunner : wanted->human_driver;
		if (seat && seat != id) continue;
		if (turret && wanted->human_driver == id) wanted->human_driver = 0;
		if (!turret && wanted->gunner == id) wanted->gunner = 0;
		const bool entering = seat != id;
		seat = id;
		if (!turret)
		{
			if (auto* bot = wanted->driver)
			{
				// A displaced driver can still man the cannon until a player claims it.
				bot->assignment = nullptr;
				wanted->ai_gunner = bot;
				wanted->driver = nullptr;
			}
			Drive(map,*wanted,command.state,seconds);
		}
		else
		{
			// Start at the cannon's orientation, not the infantry camera's heading.
			if (entering) continue;
			const auto shell = wanted->AimCannon(std::numbers::pi_v<float>-command.heading,
				command.phase, command.state & fire, command.state & reload);
			if (shell)
			{
				AddShot(*shell);
				multiplayer.SendShot(*shell);
			}
		}
	}
	for (const auto& body : map.tanks)
	{
		auto& tank = *body.actor;
		auto* bot = tank.ai_gunner;
		if (!bot || (tank.human_driver && !tank.gunner && tank.armor)) continue;
		bot->brain = {};
		bot->objective = (int(bot->team)+1)%4;
		bot->character.respawn(ExitPoint(map,tank,bot->spawn));
		tank.ai_gunner = nullptr;
	}
	SyncSeat();
}

PlayerView Game::Camera(float interpolation) const
{
	if (mission && mission->Strategic()) return CommandView();
	if (!vehicle) return player.View(interpolation);
	const auto position = vehicle->patrol.position;
	if (gunner)
	{
		const auto shell = vehicle->Shell();
		return {position,shell.origin,shell.direction};
	}
	const auto axis = Forward(vehicle->patrol.heading);
	return {position,position + axis*3.8f + Vec3{0,3.4f,0},axis};
}

void Game::DrawStatus()
{
	constexpr float y = 640-104;
	const float s = hud_font.scale;
	renderer.fill_rect({12*s,y*s,610*s,92*s},{9,15,21,215});
	const auto bar = [&](float x, float fraction, simplegl::Color tint) {
		renderer.fill_rect({x*s,(y+36)*s,156*s,6*s},{62,68,74});
		renderer.fill_rect({x*s,(y+36)*s,156*fraction*s,6*s},tint);
	};
	char line[96];
	std::snprintf(line,sizeof line,"HP %d",player.health*100/ArmyMen::full_health);
	hud_font.draw(renderer,line,{24,y+4});
	bar(24,float(player.health)/ArmyMen::full_health,{72,218,116});
	if (!player.health)
	{
		std::snprintf(line,sizeof line,"RESPAWN %.1f",player.recovery);
	}
	else if (vehicle)
	{
		std::snprintf(line,sizeof line,"TANK %d",vehicle->armor*5);
		hud_font.draw(renderer,line,{205,y+4});
		bar(205,float(vehicle->armor)/20,{100,182,255});
		hud_font.draw(renderer,gunner ? "GUNNER" : "DRIVER",{392,y+4});
		if (vehicle->reload > 0) hud_font.draw(renderer,"RELOAD",{509,y+4},{255,197,85});
		std::snprintf(line,sizeof line,"CANNON %d/12  MAGS %d   F1/F2   E EXIT",
			vehicle->shells,vehicle->magazines);
	}
	else
	{
		if (player.equipped_weapon == Weapon::None) hud_font.draw(renderer,"UNARMED",{206,y+4});
		else
		{
			std::snprintf(line,sizeof line,"RIFLE %d/30  MAGS %d  %s",player.rounds,player.magazines,player.reload>0 ? "RELOADING" : player.magazines ? "R RELOAD" : "NO SPARES");
			hud_font.draw(renderer,line,{206,y+4});
		}
		std::snprintf(line,sizeof line,"%s",Nearby() ? "E ENTER TANK   F1 DRIVE   F2 GUN" : "ON FOOT");
	}
	hud_font.draw(renderer,line,{24,y+52});
}

void Game::DriveTank(float dt)
{
	const float heading = vehicle->patrol.heading;
	Drive(map,*vehicle,controls,dt);
	if (vehicle->Airborne())
	{
		player.yaw += std::remainder(heading-vehicle->patrol.heading,turn);
		const auto* keys = SDL_GetKeyboardState(nullptr);
		const auto p = vehicle->patrol.position;
		const bool clear = !mission->tracks.blocked[unsigned(mission->tracks.Index(p))];
		const bool climb = keys[SDL_SCANCODE_SPACE] || ((controls & forward) && p.y < vehicle->spec.altitude);
		vehicle->Fly(dt,keys[SDL_SCANCODE_LCTRL] && clear ? -1.f : climb ? 1.f : 0.f);
	}
	const bool firing = frame_start < trigger_until || (SDL_GetMouseState(nullptr,nullptr) & SDL_BUTTON_LMASK);
	if (auto shell = vehicle->AimCannon(std::numbers::pi_v<float>-player.yaw,player.pitch,
		firing,frame_start < reload_until)) AddShot(*shell);
}
