#include <simplegl/mesh3d.hpp>
#include <simplegl/physics.hpp>

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>
#include <string>

constexpr float eye_height = 1.65f;
constexpr float walk_speed = 4.0f;
constexpr float mouse_sensitivity = 0.0028f;
constexpr float pitch_limit = 85.0f * std::numbers::pi_v<float> / 180.0f;

using Face = std::array<std::size_t, 3>;

simplegl::Mesh3D create_flat_mesh(simplegl::Renderer3D& scene,
	std::span<const simplegl::Vec3> points, std::span<const Face> faces)
{
	simplegl::MeshData data;
	data.vertices.reserve(3 * faces.size());
	data.indices.reserve(3 * faces.size());
	data.normals.reserve(3 * faces.size());
	for (const auto& [i, j, k] : faces)
	{
		const simplegl::Vec3 a = points[i];
		const simplegl::Vec3 b = points[j];
		const simplegl::Vec3 c = points[k];
		const simplegl::Vec3 normal = simplegl::cross(b - a, c - a);
		for (const simplegl::Vec3 point : {a, b, c})
		{
			data.indices.push_back(static_cast<std::uint32_t>(data.vertices.size()));
			data.vertices.push_back({point});
			data.normals.push_back(normal);
		}
	}
	return scene.create_mesh(data);
}

simplegl::Mesh3D create_box(simplegl::Renderer3D& scene, simplegl::Vec3 half_extent)
{
	const auto [x, y, z] = half_extent;
	const std::array<simplegl::Vec3, 8> points{{
		{-x, -y, -z}, {x, -y, -z}, {-x, -y, z}, {x, -y, z},
		{-x, y, -z}, {x, y, -z}, {-x, y, z}, {x, y, z}
	}};
	constexpr std::array<Face, 12> faces{{
		{0, 1, 3}, {0, 3, 2}, {4, 6, 7}, {4, 7, 5},
		{0, 4, 5}, {0, 5, 1}, {2, 3, 7}, {2, 7, 6},
		{0, 2, 6}, {0, 6, 4}, {1, 5, 7}, {1, 7, 3}
	}};
	return create_flat_mesh(scene, points, faces);
}

struct Level
{
	simplegl::Mesh3D map;
	simplegl::Mesh3D ramp;
	simplegl::Mesh3D lift;
	simplegl::PhysicsWorld physics;
};

Level load_level(simplegl::Renderer3D& scene)
{
	const std::string path = std::string(SDL_GetBasePath()) + "assets/map_001.glb";
	auto data = simplegl::load_gltf(path.c_str(), {.load_normals = true});

	// Give the untextured floor and walls different shades of molded plastic.
	for (std::size_t i = 0; i < data.vertices.size(); ++i)
		data.vertices[i].color = data.normals[i].y > 0.8f
			? simplegl::Color{122, 133, 104} : simplegl::Color{174, 183, 137};

	const simplegl::TrainingCourse course(data.bounds.min.y);
	constexpr std::array<Face, 8> ramp_faces{{
		{0, 4, 1}, {1, 4, 5}, {0, 1, 2}, {1, 3, 2},
		{0, 2, 4}, {1, 5, 3}, {2, 3, 4}, {3, 5, 4}
	}};
	const simplegl::Vec3 spawn{2.5f, data.bounds.min.y, -3.0f};
	return {scene.create_mesh(data), create_flat_mesh(scene, course.ramp, ramp_faces),
		create_box(scene, course.lift_half_extent), simplegl::PhysicsWorld(data, course, spawn)};
}

constexpr double physics_step = 1.0 / simplegl::PhysicsWorld::ticks_per_second;
constexpr float half_block = 0.30f;
constexpr simplegl::Vec3 block_extent{half_block, half_block, half_block};
constexpr std::size_t block_count = 5;

struct Game
{
	simplegl::Renderer renderer;
	simplegl::Renderer3D scene;
	Level level;
	simplegl::Mesh3D block_mesh;
	SDL_Window* window;
	std::array<std::size_t, block_count> blocks{};

	float yaw{};
	float pitch = -0.055f;
	simplegl::Vec3 forward{};
	Uint64 frame_start{};
	double accumulated{};
	bool jump_requested = false;
	bool minimized = false;

	Game() :
		renderer({.title = "Plastik Army", .size = {960, 640}, .batch_capacity = 1, .depth_buffer = true}),
		scene(renderer),
		level(load_level(scene)),
		block_mesh(create_box(scene, block_extent)),
		window(SDL_GetWindowFromID(renderer.window_id()))
	{
		SDL_SetWindowRelativeMouseMode(window, true);

		const auto spawn = level.physics.pose(1).feet;
		for (std::size_t i = 0; i < blocks.size(); ++i)
		{
			const float center_y = spawn.y + half_block + 2 * half_block * static_cast<float>(i);
			blocks[i] = level.physics.add_dynamic_box({0, center_y, 0}, block_extent, 3.0f);
		}

		// Face the tower at the center of the room so W walks straight into it.
		yaw = std::atan2(-spawn.x, spawn.z);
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
	if (game.frame_start)
	{
		// Bound the number of simulation steps after a stall.
		game.accumulated += std::min(static_cast<double>(now - game.frame_start) * 1e-9, 0.1);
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
		if (event.type == SDL_EVENT_MOUSE_MOTION && SDL_GetWindowRelativeMouseMode(game.window))
		{
			game.yaw = std::remainder(game.yaw + event.motion.xrel * mouse_sensitivity,
				2.0f * std::numbers::pi_v<float>);
			game.pitch = std::clamp(game.pitch - event.motion.yrel * mouse_sensitivity, -pitch_limit, pitch_limit);
		}
	}

	const auto flags = SDL_GetWindowFlags(game.window);
	game.minimized = (flags & SDL_WINDOW_MINIMIZED) != 0;
	if (game.minimized)
	{
		game.accumulated = 0.0;
		game.jump_requested = false;
		SDL_Delay(16);
		return true;
	}

	game.forward = {std::sin(game.yaw), 0, -std::cos(game.yaw)};
	simplegl::Vec3 walk_velocity{};
	if (flags & SDL_WINDOW_INPUT_FOCUS)
	{
		const bool* keys = SDL_GetKeyboardState(nullptr);
		const float advance = static_cast<float>(keys[SDL_SCANCODE_W]) - static_cast<float>(keys[SDL_SCANCODE_S]);
		const float strafe = static_cast<float>(keys[SDL_SCANCODE_D]) - static_cast<float>(keys[SDL_SCANCODE_A]);
		const simplegl::Vec3 right{-game.forward.z, 0, game.forward.x};
		const simplegl::Vec3 direction = game.forward * advance + right * strafe;
		const float length_squared = simplegl::dot(direction, direction);
		if (length_squared > 0)
		{
			walk_velocity = direction * (walk_speed / std::sqrt(length_squared));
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

	constexpr simplegl::PhongLighting plastic{
		.toward_light = {-0.65f, 0.80f, -0.55f},
		.light_color = {255, 244, 219},
		.ambient = 0.46f,
		.diffuse = 0.64f,
		.specular = 0.72f,
		.shininess = 12.0f
	};
	constexpr std::array<simplegl::Color, block_count> block_colors{{
		{172, 102, 67}, {210, 168, 86}, {113, 151, 153}, {210, 168, 86}, {172, 102, 67}
	}};

	const auto& level = game.level;
	// Sample the player, lift, and blocks at the same point between physics ticks.
	const float interpolation = static_cast<float>(game.accumulated / physics_step);
	const auto [feet, lift_center] = level.physics.pose(interpolation);
	const simplegl::Vec3 eye = feet + simplegl::Vec3{0, eye_height, 0};
	const simplegl::Vec3 look = game.forward * std::cos(game.pitch) + simplegl::Vec3{0, std::sin(game.pitch), 0};

	game.renderer.begin({73, 89, 113});
	const auto size = game.renderer.framebuffer_size();
	const float aspect = static_cast<float>(size.width) / static_cast<float>(size.height);
	const auto view_projection = simplegl::perspective(1.13f, aspect, 0.05f, 100.0f)
		* simplegl::look_at(eye, eye + look);
	game.scene.draw_lit(level.map, {}, view_projection, eye, plastic);
	game.scene.draw_lit(level.ramp, {}, view_projection, eye, plastic, {166, 151, 94}, true);
	game.scene.draw_lit(level.lift, simplegl::translation(lift_center), view_projection, eye, plastic, {181, 103, 61}, true);
	for (std::size_t i = 0; i < game.blocks.size(); ++i)
	{
		const auto model = level.physics.box_transform(game.blocks[i], interpolation);
		game.scene.draw_lit(game.block_mesh, model, view_projection, eye, plastic, block_colors[i], true);
	}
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
