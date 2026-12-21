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

Game::Game(const MultiplayerOptions& options) :
	multiplayer(options),
	renderer({.title = "Plastik Army", .size = {960, 640}, .batch_capacity = 64, .depth_buffer = true}),
	scene(renderer),
	map(scene, asset_directory()),
	player(map.Physics(), scene, (asset_directory() + "rifle.glb").c_str()),
	hud_font(renderer, (asset_directory() + "comic.ttf").c_str(),
		{.pixel_size = 42, .characters = U"ABCDEFGHIJKLMNOPQRSTUVWXYZ:0123456789./-", .atlas_width = 256}),
	window(SDL_GetWindowFromID(renderer.window_id()))
{
	SDL_SetWindowRelativeMouseMode(window, true);

	// The loaded sound keeps the audio engine state alive after setup.
	simplegl::AudioEngine audio;
	music = audio.load_sound((asset_directory() + "attack.mp3").c_str(), {.streaming = true, .looping = true});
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
	return player.equipped_weapon == Weapon::Rifle &&
		(SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0 &&
		(SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_RMASK) != 0;
}

bool Game::PollEvents()
{
	SDL_Event event;
	while (renderer.poll_event(event))
	{
		switch (event.type)
		{
		case SDL_EVENT_QUIT:
		case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
			return false;
		case SDL_EVENT_KEY_DOWN:
			if (event.key.scancode == SDL_SCANCODE_ESCAPE) return false;
			if (event.key.repeat) break;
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
			if (SDL_GetWindowRelativeMouseMode(window)) player.Look(event.motion.xrel, event.motion.yrel, IsAiming());
			break;
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
			if (event.button.button == SDL_BUTTON_LEFT && SDL_GetWindowRelativeMouseMode(window))
				shot_requested = true;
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
	if (!PollEvents()) return false;

	const auto flags = SDL_GetWindowFlags(window);
	const bool was_minimized = minimized;
	minimized = (flags & SDL_WINDOW_MINIMIZED) != 0;
	if (minimized)
	{
		accumulated = 0.0;
		fps_elapsed_ns = 0;
		fps_frames = 0;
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

	if (flags & SDL_WINDOW_INPUT_FOCUS)
	{
		const bool* keys = SDL_GetKeyboardState(nullptr);
		const float advance = static_cast<float>(keys[SDL_SCANCODE_W]) - static_cast<float>(keys[SDL_SCANCODE_S]);
		const float strafe = static_cast<float>(keys[SDL_SCANCODE_D]) - static_cast<float>(keys[SDL_SCANCODE_A]);
		player.Move(advance, strafe, keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]);
	}
	else
	{
		player.ClearInput();
	}

	// Advance the player and all map entities at the same fixed rate.
	while (accumulated >= physics_step)
	{
		constexpr float seconds = static_cast<float>(physics_step);
		const bool simulate_world = !multiplayer.IsClient() || !multiplayer.transport;
		shot_effects.Update(map, seconds, simulate_world);
		if (simulate_world)
		{
			for (const auto& entity : map.Entities()) entity->Update(seconds, random);
		}
		map.UpdateCollisions(simulate_world);
		player.Update(seconds, random);
		map.Physics().step();
		accumulated -= physics_step;
	}
	UpdateMultiplayer();
	if (shot_requested && (flags & SDL_WINDOW_INPUT_FOCUS)) Fire();
	shot_requested = false;
	return true;
}

void Game::Fire()
{
	if (player.equipped_weapon != Weapon::Rifle || frame_start < next_shot) return;
	next_shot = frame_start + 100'000'000;
	const auto view = player.View(static_cast<float>(accumulated / physics_step));
	const auto forward = player.Forward();
	const simplegl::Vec3 right{-forward.z, 0, forward.x};
	const auto origin = view.eye + forward * 0.12f + right * 0.23f - simplegl::Vec3{0, 0.25f, 0};
	const auto aim = view.eye + view.direction * 20.0f - origin;
	const Shot shot{origin, aim * (1.0f / std::sqrt(simplegl::dot(aim, aim)))};
	shot_effects.Add(shot);
	multiplayer.SendShot(shot);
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
	multiplayer.Update({.position = player.character.feet(), .heading = player.yaw,
		.equipped = player.equipped_weapon, .motion = player.motion}, std::span(actors).first(actor_count));
	for (const auto& shot : std::span(multiplayer.received_shots).first(multiplayer.received_shot_count))
		shot_effects.Add(shot);
	multiplayer.received_shot_count = 0;
	if (multiplayer.IsClient() && multiplayer.local_slot && multiplayer.local_slot != old_slot)
	{
		const auto slot = *multiplayer.local_slot;
		// Give each joining player a start along the barracks aisle.
		player.character.respawn({slot % 2 == 0 ? -0.55f : 0.55f, -1.0f, 10.0f - 1.65f * static_cast<float>(slot)});
	}
	network_view = multiplayer.Sample();
	// Remote players participate in local capsule sweeps at their latest LAN pose.
	for (std::size_t slot = 0; slot < network_view.players.size(); ++slot)
	{
		const auto& remote = network_view.players[slot];
		auto& character = remote_characters[slot];
		if (!multiplayer.transport || !remote.generation || multiplayer.local_slot == slot)
		{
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
	}
}

void Game::Draw()
{
	if (minimized) return;

	constexpr simplegl::Color sky{73, 89, 113};
	constexpr simplegl::DistanceFog fog{.color = sky, .start_distance = 125.0f, .end_distance = 150.0f};
	constexpr simplegl::PhongLighting plastic{
		.toward_light = {-0.65f, 0.80f, -0.55f},
		.light_color = {255, 244, 219},
		.ambient = 0.46f,
		.diffuse = 0.64f,
		.specular = 0.72f,
		.shininess = 12.0f
	};
	const float interpolation = static_cast<float>(accumulated / physics_step);
	const auto view = player.View(interpolation);
	const bool aiming = IsAiming();

	renderer.begin(sky);
	const auto size = renderer.framebuffer_size();
	const float aspect = static_cast<float>(size.width) / static_cast<float>(size.height);
	const auto view_projection = simplegl::perspective(aiming ? 0.86f : 1.13f, aspect, 0.1f, fog.end_distance)
		* simplegl::look_at(view.eye, view.eye + view.direction);
	const DrawContext context{scene, view_projection, view.eye, plastic, interpolation, fog, player.weapon_view,
		static_cast<double>(frame_start) * 1e-9};
	map.Draw(context);
	player.Draw(context);
	for (const auto& entity : map.Entities()) entity->Draw(context);
	for (std::size_t slot = 0; slot < network_view.players.size(); ++slot)
	{
		const auto& remote = network_view.players[slot];
		if (!remote_characters[slot]) continue;
		const auto body = simplegl::translation(remote.pose.position) * simplegl::rotation_y(-remote.pose.heading);
		remote_animations[slot].Draw(context, map.soldier, body, {6, 100, 206}, remote.pose.equipped, remote.pose.motion);
	}
	shot_effects.Draw(context, map.cube);
	player.DrawFirstPerson(renderer, scene, aspect, aiming);
	DrawHud(view.feet);
	const float x = static_cast<float>(size.width) * 0.5f;
	const float y = static_cast<float>(size.height) * 0.5f;
	renderer.fill_rect({x - 2.5f, y - 2.5f, 5, 5}, {0, 0, 0, 180});
	renderer.fill_rect({x - 1.5f, y - 1.5f, 3, 3}, {255, 255, 255});
	renderer.end();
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
	if (multiplayer.status != Multiplayer::Status::Offline)
	{
		char label[64];
		std::snprintf(label, sizeof(label), "%s %zu/%zu", multiplayer.StatusText(),
			multiplayer.PlayerCount(), Multiplayer::capacity);
		const float y = 16.0f + hud_font.line_height() * 2.0f;
		hud_font.draw(renderer, label, {17, y + 1}, {0, 0, 0, 255});
		hud_font.draw(renderer, label, {16, y});
	}
}
