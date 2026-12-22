#include "game.hpp"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <string>

static constexpr double physics_step = 1.0 / simplegl::PhysicsWorld::ticks_per_second;

static std::string asset_directory()
{
	return std::string(SDL_GetBasePath()) + "assets/";
}

Game::Game(const MultiplayerOptions& options, bool desktop, bool mute) :
	multiplayer(options),
	renderer({.title = "Plastik Army", .size = {960, 640}, .batch_capacity = 1024, .depth_buffer = true}),
	scene(renderer),
	map(scene, asset_directory(), multiplayer.base_teams, desktop),
	player(map.Physics(), scene, (asset_directory() + "rifle.glb").c_str(), desktop ? simplegl::Vec3{} : map.PlayerSpawn(0)),
	label(renderer, (asset_directory() + "comic.ttf").c_str(), {.pixel_size = 16}),
	hud_font(renderer, (asset_directory() + "comic.ttf").c_str(),
		{.pixel_size = 24, .characters = U"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz:0123456789./-", .atlas_width = 256}),
	window(SDL_GetWindowFromID(renderer.window_id()))
{
	// Reuse the navigation samples for the overview. Upload once per map.
	const auto& grid = map.navigation;
	std::vector<simplegl::Color> pixels;
	pixels.reserve(grid.blocked.size());
	for (const auto wall : grid.blocked)
		pixels.push_back(wall ? simplegl::Color{16,22,31,225} : simplegl::Color{76,90,97,210});
	overview = renderer.create_texture({grid.width,grid.height}, pixels);
	if (desktop) mission.emplace(map,player);
	SDL_SetWindowRelativeMouseMode(window, !desktop);

	// Empty voice pools make Play a no-op. Never open a device on test runs.
	if (mute) return;
	// The loaded sound keeps the audio engine state alive after setup.
	simplegl::AudioEngine audio;
	gunshot.Load(audio, (asset_directory() + "sfx_gunshot.wav").c_str());
	for (unsigned i = 0; i < Impact::variants; ++i)
	{
		const auto suffix = std::to_string(i + 1) + ".wav";
		impacts[i].Load(audio, (asset_directory() + "sfx_bullet_impact_0" + suffix).c_str(), 8);
		hurts[i].Load(audio, (asset_directory() + "sfx_armymen_hurt_0" + suffix).c_str(), 8);
	}
	music = audio.load_sound((asset_directory() + "attack.flac").c_str(), {.streaming = true, .looping = true});
	music.set_volume(0.35f);
	music.play();
}

void Game::Run()
{
	while (Update())
	{
		Draw();
	}
}

bool Game::IsAiming() const
{
	return (!mission || !mission->Strategic()) && (gunner || (!vehicle && player.equipped_weapon != Weapon::None)) &&
		(SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0 &&
		(SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_RMASK) != 0;
}

bool Game::PollEvents()
{
	SDL_Event event;
	while (renderer.poll_event(event))
	{
		if (mission && MissionEvent(event)) continue;
		switch (event.type)
		{
		case SDL_EVENT_QUIT:
		case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
			return false;
		case SDL_EVENT_KEY_DOWN:
			if (event.key.scancode == SDL_SCANCODE_ESCAPE) return false;
			if (event.key.repeat || (!player.health && event.key.scancode != SDL_SCANCODE_F11)) break;
			if (event.key.scancode == SDL_SCANCODE_E)
			{
				if (vehicle) request = 0;
				else if (auto* nearby = Nearby()) RequestSeat(nearby->human_driver != 0);
				break;
			}
			if (event.key.scancode == SDL_SCANCODE_F1) { RequestSeat(false); break; }
			if (event.key.scancode == SDL_SCANCODE_F2) { RequestSeat(true); break; }
			if (event.key.scancode == SDL_SCANCODE_R) { Reload(); break; }
			if (vehicle && event.key.scancode != SDL_SCANCODE_F11) break;
			switch (event.key.scancode)
			{
			case SDL_SCANCODE_C: player.ToggleStance(Motion::Crouch); break;
			case SDL_SCANCODE_Z: player.ToggleStance(Motion::Prone); break;
			case SDL_SCANCODE_SPACE: player.RequestJump(); break;
			case SDL_SCANCODE_0: player.equipped_weapon = Weapon::None; break;
			case SDL_SCANCODE_1: player.equipped_weapon = Weapon::Rifle; break;
			case SDL_SCANCODE_F11:
			{
				const bool fullscreen = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
				SDL_SetWindowFullscreen(window, !fullscreen);
				break;
			}
			default: break;
			}
			break;
		case SDL_EVENT_MOUSE_MOTION:
			if ((!vehicle || gunner) && SDL_GetWindowRelativeMouseMode(window))
			{
				player.Look(event.motion.xrel, event.motion.yrel, IsAiming());
				if (gunner) player.pitch = std::clamp(player.pitch,vehicle->Airborne() ? -1.45f : -.32f,.95f);
			}
			break;
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
			if (event.button.button == SDL_BUTTON_LEFT && SDL_GetWindowRelativeMouseMode(window))
			{
				if (gunner) trigger_until = frame_start + 150'000'000;
				else if (!vehicle) shot_requested = true;
			}
			break;
		default: break;
		}
	}
	return true;
}

bool Game::Update()
{
	// Pace the next frame when the previous frame was presented without vsync.
	if (frame_start && !minimized && !renderer.vsync_enabled())
	{
		constexpr Uint64 frame_budget = 1'000'000'000 / 60;
		const auto spent = SDL_GetTicksNS() - frame_start;
		if (spent < frame_budget) SDL_DelayNS(frame_budget - spent);
	}

	const auto now = SDL_GetTicksNS();
	const Uint64 frame_elapsed_ns = frame_start ? now - frame_start : 0;
	frame_start = now;
	// Bound physics catch-up after a stall. FPS uses actual elapsed time.
	accumulated += std::min(static_cast<double>(frame_elapsed_ns) * 1e-9, 0.1);
	if (!PollEvents() || restart) return false;
	if (mission && mission->phase != Mission::Phase::Live) { accumulated = 0; return true; }

	const auto flags = SDL_GetWindowFlags(window);
	const bool was_minimized = minimized;
	minimized = (flags & SDL_WINDOW_MINIMIZED) != 0;
	if (minimized)
	{
		accumulated = 0.0;
		fps_elapsed_ns = 0;
		fps_frames = 0;
		controls = 0;
		player.ClearInput();
		shot_requested = false;
		UpdateMultiplayer();
		SDL_Delay(16);
		return true;
	}
	if (!was_minimized && frame_elapsed_ns > 0)
	{
		// Average completed frames over half a second to keep the readout steady.
		fps_elapsed_ns += frame_elapsed_ns;
		++fps_frames;
		if (fps_elapsed_ns >= 500'000'000)
		{
			fps = fps_frames * 1e9 / static_cast<double>(fps_elapsed_ns);
			fps_elapsed_ns = 0;
			fps_frames = 0;
		}
	}

	if ((flags & SDL_WINDOW_INPUT_FOCUS) && (!mission || !mission->Strategic()))
	{
		const bool* keys = SDL_GetKeyboardState(nullptr);
		const float advance = static_cast<float>(keys[SDL_SCANCODE_W]) - static_cast<float>(keys[SDL_SCANCODE_S]);
		const float strafe = static_cast<float>(keys[SDL_SCANCODE_D]) - static_cast<float>(keys[SDL_SCANCODE_A]);
		ReadControls(advance, strafe);
		if (!vehicle && player.health) player.Move(advance, strafe, keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]);
	}
	else
	{
		controls = 0;
		player.ClearInput();
	}

	if (mission && mission->Strategic() && (flags & SDL_WINDOW_INPUT_FOCUS))
	{
		const bool* keys = SDL_GetKeyboardState(nullptr);
		const float speed = std::min(float(frame_elapsed_ns)*1e-9f,0.1f)*zoom*0.85f;
		center.x = std::clamp(center.x + speed*float(keys[SDL_SCANCODE_D]-keys[SDL_SCANCODE_A]),-152.f,152.f);
		center.z = std::clamp(center.z + speed*float(keys[SDL_SCANCODE_S]-keys[SDL_SCANCODE_W]),-102.f,102.f);
	}

	// Advance the player and all map entities at the same fixed rate.
	while (accumulated >= physics_step)
	{
		constexpr float seconds = static_cast<float>(physics_step);
		if (mission)
		{
			MissionStep(seconds);
			accumulated -= physics_step;
			if (mission->phase != Mission::Phase::Live) { accumulated = 0; break; }
			continue;
		}
		const bool simulate_world = !multiplayer.IsClient() || !multiplayer.transport;
		player.Tick(seconds);
		if (simulate_world) UpdateCrew(seconds);
		std::array<Map::Target, Multiplayer::capacity> targets;
		std::size_t count = 0;
		const auto observe = [&](std::size_t slot, Team team, simplegl::Vec3 feet, Motion motion) {
			const float height = ArmyMen::StanceFor(motion).capsule.height;
			targets[count++] = {team, feet + simplegl::Vec3{0,height*0.55f,0},feet,slot,height};
		};
		for (std::size_t slot = 0; slot < remote_characters.size(); ++slot)
			if (remote_characters[slot])
				observe(slot,PlayerTeam(slot), remote_characters[slot]->feet(), network_view.players[slot].pose.motion);

		shot_effects.Update(map, seconds, simulate_world, player, std::span(targets).first(count));
		if (simulate_world)
		{
			for (auto& impact : std::span(shot_effects.impacts).first(shot_effects.impact_count))
			{
				impact.variant = std::uniform_int_distribution<unsigned>(0, Impact::variants - 1)(sound_random);
				PlayImpact(impact);
				multiplayer.SendImpact(impact);
			}
			if (!vehicle && player.health) observe(0,player.team, player.character.feet(), player.motion);
			map.Think(seconds, std::span(targets).first(count));
			for (const auto& shot : map.shots)
			{
				AddShot(shot);
				multiplayer.SendShot(shot);
			}
			for (const auto& entity : map.Entities()) entity->Update(seconds, random);
		}
		map.UpdateCollisions(simulate_world);
		if (!vehicle) player.Update(seconds, random);
		map.Step(player);
		accumulated -= physics_step;
	}
	UpdateMultiplayer();
	const bool held = SDL_GetWindowRelativeMouseMode(window) && (SDL_GetMouseState(nullptr,nullptr) & SDL_BUTTON_LMASK);
	if ((shot_requested || (held && Spec(player.equipped_weapon).automatic)) && (flags & SDL_WINDOW_INPUT_FOCUS)) Fire();
	shot_requested = false;
	return true;
}

PlayerView Game::Listener() const
{
	if (!mission || !mission->Strategic()) return Camera(1.f);
	// The orthographic camera is far outside the audible range of small arms.
	return {center,center+simplegl::Vec3{0,zoom*0.16f,0},{0,0,-1}};
}

void Game::PlayImpact(const Impact& impact)
{
	auto& sounds = impact.hurt ? hurts : impacts;
	sounds[impact.variant].Play(map.Physics(), Listener(), impact.position, impact.hurt ? 65.f : 90.f);
}

void Game::AddShot(const Shot& shot)
{
	shot_effects.Add(shot);
	gunshot.Play(map.Physics(), Listener(), shot.origin, shot.shell ? 300.f : 180.f);
}

void Game::Fire()
{
	if (vehicle || (mission && (mission->Strategic() || mission->phase != Mission::Phase::Live))) return;
	const auto feet = player.character.feet(float(accumulated / physics_step));
	const auto eye = feet + simplegl::Vec3{0, ArmyMen::StanceFor(player.motion).eye_height, 0};
	const auto aim = player.Forward()*std::cos(player.pitch) + simplegl::Vec3{0,std::sin(player.pitch),0};
	if (const auto shot = player.FireRifle(eye, aim*20.f, IsAiming(), random))
	{
		AddShot(*shot);
		multiplayer.SendShot(*shot);
	}
}

void Game::UpdateMultiplayer()
{
	if (!multiplayer.transport) return;
	const auto old_slot = multiplayer.local_slot;
	const auto entities = map.Entities();
	std::array<ActorPose, Multiplayer::actor_capacity> actors;
	std::size_t actor_count = 0;
	if (!multiplayer.IsClient())
	{
		if (entities.size() > actors.size()) throw std::logic_error("too many replicated map actors");
		for (const auto& entity : entities) actors[actor_count++] = entity->NetworkPose();
	}
	multiplayer.Update(Command(), std::span(actors).first(actor_count));
	for (const auto& shot : std::span(multiplayer.received_shots).first(multiplayer.received_shot_count))
		AddShot(shot);
	multiplayer.received_shot_count = 0;
	for (const auto& impact : std::span(multiplayer.received_impacts).first(multiplayer.received_impact_count))
	{
		PlayImpact(impact);
		if (impact.remote_slot && multiplayer.local_slot == impact.remote_slot)
			for (int i = 0; i < (impact.shell ? ArmyMen::full_health : 1); ++i) player.Hit();
	}
	multiplayer.received_impact_count = 0;
	if (multiplayer.IsClient() && multiplayer.local_slot && multiplayer.local_slot != old_slot)
	{
		const auto slot = *multiplayer.local_slot;
		player.team = PlayerTeam(slot);
		map.AssignTeams(multiplayer.base_teams);
		player.spawn = map.PlayerSpawn(slot);
		player.character.respawn(player.spawn);
	}
	network_view = multiplayer.Sample();
	// Remote players participate in local capsule sweeps at their latest LAN pose.
	for (std::size_t slot = 0; slot < network_view.players.size(); ++slot)
	{
		const auto& remote = network_view.players[slot];
		auto& character = remote_characters[slot];
		if (!multiplayer.transport || !remote.generation || (remote.pose.state & ArmyMen::dead_bit) || multiplayer.local_slot == slot || Occupied(unsigned(slot)+1))
		{
			if (character && remote.generation && (remote.pose.state & ArmyMen::dead_bit))
				map.Fall(character->feet(),-remote.pose.heading,remote.pose.motion,PlayerTeam(slot),{});
			character.reset();
			remote_animations[slot] = {};
			continue;
		}
		const auto capsule = ArmyMen::StanceFor(remote.pose.motion).capsule;
		if (!character)
		{
			character.emplace(map.Physics(), remote.pose.position, capsule);
			remote_animations[slot].phase_offset = static_cast<double>(slot) * 0.37;
		}
		character->set_external_position(remote.pose.position, capsule);
	}
	if (multiplayer.IsClient() && network_view.actor_count == entities.size())
	{
		for (std::size_t i = 0; i < entities.size(); ++i) entities[i]->SetNetworkPose(network_view.actors[i]);
		SyncSeat();
	}
	else if (multiplayer.IsClient() && !multiplayer.transport)
	{
		for (auto& body : map.tanks) body.actor->gunner = body.actor->human_driver = 0;
		SyncSeat();
		player.team = Team::Green;
	}
}

void Game::Draw()
{
	if (minimized) return;

	constexpr simplegl::Color sky{73, 89, 113};
	constexpr simplegl::DistanceFog fog{.color = sky, .start_distance = 125.0f, .end_distance = 150.0f};
	simplegl::PhongLighting plastic{
		.toward_light = {-0.65f, 0.80f, -0.55f},
		.light_color = {255, 244, 219},
		.ambient = 0.46f,
		.diffuse = 0.64f,
		.specular = 0.72f,
		.shininess = 12.0f
	};
	const float interpolation = static_cast<float>(accumulated / physics_step);
	const auto view = Camera(interpolation);
	const bool aiming = IsAiming();

	renderer.begin(sky);
	const auto size = renderer.framebuffer_size();
	const float aspect = static_cast<float>(size.width) / static_cast<float>(size.height);
	const bool command = mission && mission->Strategic();
	if (mission) plastic.specular = 0.30f;
	const auto view_projection = command ? CommandProjection() : simplegl::perspective(aiming ? 0.86f : 1.13f, aspect, 0.1f, fog.end_distance)
		* simplegl::look_at(view.eye, view.eye + view.direction);
	const DrawContext context{scene, view_projection, view.eye, plastic, interpolation, command ? std::nullopt : std::optional{fog}, player.weapon_view,
		static_cast<double>(frame_start) * 1e-9};
	map.Draw(context);
	player.Draw(context);
	for (const auto& entity : map.Entities())
	{
		if (mission && vehicle && entity.get()==vehicle && vehicle->kind != VehicleKind::Tank) continue;
		entity->Draw(context);
	}
	for (std::size_t slot = 0; slot < network_view.players.size(); ++slot)
	{
		const auto& remote = network_view.players[slot];
		if (!remote_characters[slot]) continue;
		const auto body = simplegl::translation(remote.pose.position) * simplegl::rotation_y(-remote.pose.heading);
		remote_animations[slot].Draw(context, map.soldier, body, TeamColor(PlayerTeam(slot)), remote.pose.equipped,
			remote.pose.motion, ArmyMen::RemoteKick(remote.pose.state));
	}
	shot_effects.Draw(context, map.cube);
	if (mission) DrawMission(context);
	if (!command && !vehicle) player.DrawFirstPerson(renderer, scene, aspect, aiming);
	if (mission)
	{
		DrawPanel(view_projection);
		renderer.end();
		return;
	}
	DrawHud(view.feet);
	DrawStatus();
	const float x = static_cast<float>(size.width) * 0.5f;
	const float y = static_cast<float>(size.height) * 0.5f;
	renderer.fill_rect({x - 2.5f, y - 2.5f, 5, 5}, {0, 0, 0, 180});
	renderer.fill_rect({x - 1.5f, y - 1.5f, 3, 3}, {255, 255, 255});
	renderer.end();
}

void Game::DrawOverview(simplegl::Vec3 feet)
{
	const auto& grid = map.navigation;
	const auto size = renderer.framebuffer_size();
	const float width = std::min(210.f, float(size.width)*0.21f);
	const float left = float(size.width)-width-12;
	const float scale = width / float(grid.width);
	renderer.draw(overview, {left,12,width,scale*float(grid.height)});
	const auto mark = [&](simplegl::Vec3 point, float diameter, simplegl::Color color) {
		const auto offset = (point-grid.origin)*(scale/grid.step);
		renderer.fill_rect({left+offset.x-diameter/2,12+offset.z-diameter/2,diameter,diameter},color);
	};
	for (auto* unit : map.units)
		if (unit->Active()) mark(unit->character.feet(), 3, TeamColor(unit->team));
	for (const auto& tank : map.tanks)
		if (tank.actor->armor) mark(tank.actor->patrol.position, 5, TeamColor(tank.actor->team));
	for (auto* flag : map.flags)
	{
		mark(flag->home, 9, TeamColor(flag->team));
		mark(flag->home, 6, {15,18,22});
		mark(flag->position, 5, TeamColor(flag->team));
	}
	mark(feet, 6, {255,255,255});
	mark(feet + Camera(1).direction*24, 3, {255,255,255});
}

void Game::DrawHud(simplegl::Vec3 feet)
{
	if (hud_feet != feet || hud_fps != fps)
	{
		hud_feet = feet;
		hud_fps = fps;
		std::snprintf(hud_text.data(), hud_text.size(), "X: %.2f  Y: %.2f  Z: %.2f\nFPS: %.0f",
			static_cast<double>(feet.x), static_cast<double>(feet.y), static_cast<double>(feet.z), fps);
	}
	renderer.set_blend(simplegl::Blend::alpha);
	hud_font.draw(renderer, hud_text.data(), {17, 17}, {0, 0, 0, 255});
	hud_font.draw(renderer, hud_text.data(), {16, 16});
	DrawOverview(feet);
	constexpr std::array labels{"GREEN", "TAN", "BLUE", "GRAY"};
	for (std::size_t i = 0; i < map.flags.size(); ++i)
	{
		char text[24];
		std::snprintf(text, sizeof(text), "%s %u", labels[i], unsigned(map.flags[i]->score));
		const float x = 16 + float(i)*142;
		const float y = 16 + 3*hud_font.line_height();
		renderer.fill_rect({x-4,y,138,hud_font.line_height()}, {10,15,22,185});
		hud_font.draw(renderer, text, {x+2,y+2}, {0,0,0,255});
		hud_font.draw(renderer, text, {x,y}, team_colors[i]);
	}
	if (multiplayer.status != Multiplayer::Status::Offline)
	{
		char statusLine[64];
		std::snprintf(statusLine, sizeof(statusLine), "%s %zu/%zu", multiplayer.StatusText(),
			multiplayer.PlayerCount(), Multiplayer::capacity);
		const float y = 16.0f + hud_font.line_height() * 2.0f;
		hud_font.draw(renderer, statusLine, {17, y + 1}, {0, 0, 0, 255});
		hud_font.draw(renderer, statusLine, {16, y});
	}
}
