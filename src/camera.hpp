#pragma once

#include "armymen.hpp"
#include <simplegl/height_field.hpp>

// The ground under the screen center is the orbit pivot. Zoom is the
// vertical span (world units) at that depth, so pan speed scales with view.
struct StrategyCamera
{
	using Vec2 = simplegl::Vec2;
	using Vec3 = simplegl::Vec3;
	static constexpr float minPitch = .105f; // About 6 degrees above level.
	static constexpr float lens = 2.41421356f; // cot(45 degrees / 2)
	static constexpr float focal = 320* lens;
	const simplegl::HeightField* field{};
	Vec3 center{0,0,16}, velocity{};
	float extent = 200;
	float zoom = 290, targetZoom = zoom;
	float yaw{}, pitch = 1.065f;
	Vec2 anchor{};
	enum class Drag { None, Orbit, Pan };
	Drag drag{};
	bool rightDown{}, rightDragged{};
	Vec2 rightStart{};

	StrategyCamera();
	void Orbit(float horizontal, float vertical);
	void UpdateTilt();
	float Overview() const { return extent>200 ? 3.05f*extent : 420.f; }
	void Wheel(float steps, Vec2 cursor);
	void Update(float seconds, Vec2 movement);
	void Stop();
	void Clamp();
	void Grab(Vec2 from, Vec2 to);

	PlayerView View() const;
	simplegl::Mat4 Projection(float width) const;
	static constexpr float minDepth = 1.f;
	float Depth(Vec3 point) const;
	bool CanProject(Vec3 point) const { return Depth(point)>=minDepth; }
	float Scale(Vec3 point) const;
	Vec2 Project(Vec3 point, float width) const;
	Vec3 Ray(Vec2 offset) const { return direction*focal+right*offset.x-up*offset.y; }
	Vec3 Ground(Vec2 offset) const;
	Vec3 right, forward, direction, up;
};

// A single reversible timeline keeps rapid Tab presses continuous.
struct CameraFlight
{
	float progress{}, turn{}, duration = 1.15f;
	// Retarget a moving camera without detouring through the RTS orbit.
	std::optional<PlayerView> origin;
	float initialBlend{};
	PlayerView destination{};
	int actor = -1;
	std::optional<std::size_t> defense;

	bool Active() const { return progress>0 && progress<1; }
	void Update(float dt, const StrategyCamera& camera, int controlled, PlayerView view, std::optional<std::size_t> emplacement = {});
	PlayerView View(const StrategyCamera& camera) const;
	float Ease() const;
	float Blend() const { return std::lerp(initialBlend,1.f,Ease()); }
	float Lens(float directFov) const;
};
