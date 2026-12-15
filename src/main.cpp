#include <simplegl/audio.hpp>
#include <simplegl/font.hpp>
#include <simplegl/mesh3d.hpp>
#include <simplegl/physics.hpp>

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string>

using namespace simplegl;

constexpr float eye_height = 1.65f;
constexpr float walk_speed = 4.0f;
constexpr float run_speed = walk_speed * 5.0f;
constexpr float mouse_sensitivity = 0.0028f;
constexpr float pitch_limit = 85.0f * std::numbers::pi_v<float> / 180.0f;

struct Level
{
	Mesh3D map;
	PhysicsWorld physics;
};

Level load_level(Renderer3D& scene)
{
	const std::string path = std::string(SDL_GetBasePath()) + "assets/map_002.glb";
	const auto map = load_gltf(path.c_str(), {.load_normals = true, .load_textures = true});
	// Start on the main road, facing down it.
	constexpr Vec3 spawn{0.0f, -1.0f, 10.0f};
	return {scene.create_mesh(map), PhysicsWorld(map, spawn)};
}

constexpr double physics_step = 1.0 / PhysicsWorld::ticks_per_second;

struct Game
{
	Renderer renderer;
	Renderer3D scene;
	Level level;
	Font hud_font;
	SDL_Window* window;
	Sound music;

	float yaw{};
	float pitch = -0.055f;
	Vec3 forward{};
	Uint64 frame_start{};
	Uint64 fps_elapsed_ns{};
	unsigned fps_frames{};
	double fps{};
	double accumulated{};
	bool jump_requested = false;
	bool minimized = false;

	Game() :
		renderer({.title = "Plastik Army", .size = {960, 640}, .batch_capacity = 64, .depth_buffer = true}),
		scene(renderer),
		level(load_level(scene)),
		hud_font(renderer, (std::string(SDL_GetBasePath()) + "assets/comic.ttf").c_str(),
			{.pixel_size = 42, .characters = U"XYZFPS:0123456789.-", .atlas_width = 128}),
		window(SDL_GetWindowFromID(renderer.window_id()))
	{
		SDL_SetWindowRelativeMouseMode(window, true);

		AudioEngine audio;
		const std::string music_path = std::string(SDL_GetBasePath()) + "assets/attack.mp3";
		music = audio.load_sound(music_path.c_str(), {.streaming = true, .looping = true});
		music.set_volume(0.35f);
		music.play();
	}
};

bool update(Game& game)
{
	// Pace the next frame when the previous frame was presented without vsync.
	if (game.frame_start && !game.minimized && !game.renderer.vsync_enabled())
	{
		constexpr Uint64 frame_budget = 1'000'000'000 / 60;
		const auto spent = SDL_GetTicksNS() - game.frame_start;
		if (spent < frame_budget) SDL_DelayNS(frame_budget - spent);
	}

	const auto now = SDL_GetTicksNS();
	const Uint64 frame_elapsed_ns = game.frame_start ? now - game.frame_start : 0;
	if (game.frame_start)
	{
		// Bound the number of simulation steps after a stall.
		game.accumulated += std::min(static_cast<double>(frame_elapsed_ns) * 1e-9, 0.1);
	}
	game.frame_start = now;

	SDL_Event event;
	while (game.renderer.poll_event(event))
	{
		if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED ||
			(event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_ESCAPE))
		{
			return false;
		}
		if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_SPACE && !event.key.repeat)
		{
			game.jump_requested = true;
		}
		if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_F11 && !event.key.repeat)
		{
			const bool fullscreen = (SDL_GetWindowFlags(game.window) & SDL_WINDOW_FULLSCREEN) != 0;
			SDL_SetWindowFullscreen(game.window, !fullscreen);
		}
		if (event.type == SDL_EVENT_MOUSE_MOTION && SDL_GetWindowRelativeMouseMode(game.window))
		{
			game.yaw = std::remainder(game.yaw + event.motion.xrel * mouse_sensitivity,
				2.0f * std::numbers::pi_v<float>);
			game.pitch = std::clamp(game.pitch - event.motion.yrel * mouse_sensitivity, -pitch_limit, pitch_limit);
		}
	}

	const auto flags = SDL_GetWindowFlags(game.window);
	const bool was_minimized = game.minimized;
	game.minimized = (flags & SDL_WINDOW_MINIMIZED) != 0;
	if (game.minimized)
	{
		game.accumulated = 0.0;
		game.jump_requested = false;
		game.fps_elapsed_ns = 0;
		game.fps_frames = 0;
		SDL_Delay(16);
		return true;
	}
	if (!was_minimized && frame_elapsed_ns > 0)
	{
		// Average completed frames over half a second to keep the readout steady.
		game.fps_elapsed_ns += frame_elapsed_ns;
		++game.fps_frames;
		if (game.fps_elapsed_ns >= 500'000'000)
		{
			game.fps = game.fps_frames * 1e9 / static_cast<double>(game.fps_elapsed_ns);
			game.fps_elapsed_ns = 0;
			game.fps_frames = 0;
		}
	}

	game.forward = {std::sin(game.yaw), 0, -std::cos(game.yaw)};
	Vec3 walk_velocity{};
	if (flags & SDL_WINDOW_INPUT_FOCUS)
	{
		const bool* keys = SDL_GetKeyboardState(nullptr);
		const float advance = static_cast<float>(keys[SDL_SCANCODE_W]) - static_cast<float>(keys[SDL_SCANCODE_S]);
		const float strafe = static_cast<float>(keys[SDL_SCANCODE_D]) - static_cast<float>(keys[SDL_SCANCODE_A]);
		const Vec3 right{-game.forward.z, 0, game.forward.x};
		const Vec3 direction = game.forward * advance + right * strafe;
		const float length_squared = dot(direction, direction);
		if (length_squared > 0)
		{
			const bool running = keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
			const float speed = running ? run_speed : walk_speed;
			walk_velocity = direction * (speed / std::sqrt(length_squared));
		}
	}
	else
	{
		game.jump_requested = false;
	}

	while (game.accumulated >= physics_step)
	{
		game.level.physics.step(walk_velocity, game.jump_requested);
		game.jump_requested = false;
		game.accumulated -= physics_step;
	}
	return true;
}

void draw(Game& game)
{
	if (game.minimized) return;

	constexpr PhongLighting plastic{
		.toward_light = {-0.65f, 0.80f, -0.55f},
		.light_color = {255, 244, 219},
		.ambient = 0.46f,
		.diffuse = 0.64f,
		.specular = 0.72f,
		.shininess = 12.0f
	};
	const float interpolation = static_cast<float>(game.accumulated / physics_step);
	const Vec3 feet = game.level.physics.pose(interpolation).feet;
	const Vec3 eye = feet + Vec3{0, eye_height, 0};
	const Vec3 look = game.forward * std::cos(game.pitch) + Vec3{0, std::sin(game.pitch), 0};

	game.renderer.begin({73, 89, 113});
	const auto size = game.renderer.framebuffer_size();
	const float aspect = static_cast<float>(size.width) / static_cast<float>(size.height);
	const auto view_projection = perspective(1.13f, aspect, 0.1f, 900.0f)
		* look_at(eye, eye + look);
	game.scene.draw_lit(game.level.map, {}, view_projection, eye, plastic, {}, true);

	char hud[160];
	std::snprintf(hud, sizeof(hud), "X: %.2f  Y: %.2f  Z: %.2f\nFPS: %.0f",
		static_cast<double>(feet.x), static_cast<double>(feet.y), static_cast<double>(feet.z), game.fps);
	game.renderer.set_blend(Blend::alpha);
	game.hud_font.draw(game.renderer, hud, {17, 17}, {0, 0, 0, 255});
	game.hud_font.draw(game.renderer, hud, {16, 16});
	game.renderer.end();
}

int main()
{
	Game game;
	while (update(game))
	{
		draw(game);
	}
}
