#include "game.hpp"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <cstdio>
#include <string>

static constexpr double physics_step = 1.0 / simplegl::PhysicsWorld::ticks_per_second;

static std::string asset_directory()
{
	return std::string(SDL_GetBasePath()) + "assets/";
}

Game::Game() :
	renderer({.title = "Plastik Army", .size = {960, 640}, .batch_capacity = 64, .depth_buffer = true}),
	scene(renderer),
	map(scene, asset_directory()),
	player(map.Physics(), scene, (asset_directory() + "rifle.glb").c_str()),
	hud_font(renderer, (asset_directory() + "comic.ttf").c_str(),
		{.pixel_size = 42, .characters = U"XYZFPS:0123456789.-", .atlas_width = 128}),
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
			if (SDL_GetWindowRelativeMouseMode(window)) player.Look(event.motion.xrel, event.motion.yrel);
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
		player.Update(seconds, random);
		for (const auto& entity : map.Entities()) entity->Update(seconds, random);
		accumulated -= physics_step;
	}
	return true;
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

	renderer.begin(sky);
	const auto size = renderer.framebuffer_size();
	const float aspect = static_cast<float>(size.width) / static_cast<float>(size.height);
	const auto view_projection = simplegl::perspective(1.13f, aspect, 0.1f, fog.end_distance)
		* simplegl::look_at(view.eye, view.eye + view.direction);
	const DrawContext context{scene, view_projection, view.eye, plastic, interpolation, fog};
	map.Draw(context);
	player.Draw(context);
	for (const auto& entity : map.Entities()) entity->Draw(context);
	player.DrawFirstPerson(renderer, scene, aspect);
	DrawHud(view.feet);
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
}
