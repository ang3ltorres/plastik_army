#include "camera.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using simplegl::Vec2;
using simplegl::Vec3;

simplegl::Mat4 PlayerView::Projection(float fov, float aspect, float farPlane) const
{
	auto lens = simplegl::perspective(fov,aspect,.1f,farPlane);
	// Offset the lens as the camera moves out beside the aircraft.
	lens.values[8] = lens.values[0]*horizontalShift;
	auto view = simplegl::look_at(eye,eye+direction);
	if (bank!=0)
	{
		const float c = std::cos(bank), s = std::sin(bank);
		const simplegl::Mat4 roll{{c,-s,0,0,s,c,0,0,0,0,1,0,0,0,0,1}};
		view = roll*view;
	}
	return lens*view;
}

StrategyCamera::StrategyCamera()
{
	Orbit(0,0);
}

void StrategyCamera::Orbit(float horizontal, float vertical)
{
	yaw = std::remainder(yaw+horizontal,2*std::numbers::pi_v<float>);
	pitch = std::clamp(pitch+vertical,minPitch,1.47f);
	right = {std::cos(yaw),0,std::sin(yaw)};
	forward = {right.z,0,-right.x};
	UpdateTilt();
}

void StrategyCamera::UpdateTilt()
{
	// Keep the requested angle when crossing a slope. Lift the view just
	// enough to see over terrain between the pivot and the camera.
	float tilt = pitch;
	if (field && pitch<.54f)
	{
		const float radius = zoom*lens*.5f;
		const float reach = radius*std::cos(pitch);
		const int steps = std::min(64,int(std::ceil(reach/2)));
		float slope = 0;
		for (int i=1;i<=steps;++i)
		{
			const float distance = reach*float(i)/float(steps);
			const auto p = center-forward*distance;
			slope = std::max(slope,(field->height(p.x,p.z)-center.y)/distance);
		}
		tilt = std::max(pitch,std::atan(slope+1.4f/reach));
	}
	direction = forward*std::cos(tilt)-Vec3{0,std::sin(tilt),0};
	up = simplegl::cross(right,direction);
}

PlayerView StrategyCamera::View() const
{
	return {center,center-direction*(zoom*lens*.5f),direction};
}

simplegl::Mat4 StrategyCamera::Projection(float width) const
{
	// Preserve depth precision for the ground markings in the overview.
	const float nearPlane = std::max(1.f,zoom*.01f);
	return simplegl::perspective(std::numbers::pi_v<float>/4,width/640,nearPlane,5*extent)
		* simplegl::look_at(View().eye,center);
}

float StrategyCamera::Depth(Vec3 point) const
{
	return zoom*lens*.5f+simplegl::dot(point-center,direction);
}

float StrategyCamera::Scale(Vec3 point) const
{
	const auto depth = Depth(point);
	return depth>=minDepth ? focal/depth : 0;
}

Vec2 StrategyCamera::Project(Vec3 point, float width) const
{
	const float scale = Scale(point);
	if (scale==0) return {-100000,-100000};
	const auto delta = point-center;
	return {width*.5f+simplegl::dot(delta,right)*scale,320-simplegl::dot(delta,up)*scale};
}

// Screen offsets use the HUD's 640-unit height, relative to the viewport center.
Vec3 StrategyCamera::Ground(Vec2 offset) const
{
	const auto ray = Ray(offset);
	const auto eye = View().eye;
	if (field)
		if (auto fraction = field->cast_ray(eye,ray*8)) return eye+ray*(8 * *fraction);
	// A ray above the horizon has no ground intercept. Bound the minimap
	// footprint by the far plane even when the ray is nearly horizontal.
	const float farPlane = 5*extent;
	const float distance = ray.y<0 ? std::clamp(-eye.y/ray.y,0.f,farPlane/focal) : farPlane/focal;
	const auto hit = eye+ray*distance;
	return {hit.x,0,hit.z};
}

void StrategyCamera::Clamp()
{
	center.x = std::clamp(center.x,6-extent,extent-6);
	center.z = std::clamp(center.z,6-extent,extent-6);
	center.y = field ? field->height(center.x,center.z) : 0;
	if (field && pitch<.54f) UpdateTilt();
}

void StrategyCamera::Grab(Vec2 from, Vec2 to)
{
	// Near the horizon a pixel of drag can span the whole map. Pan at
	// the pivot scale there, including when both rays point into the sky.
	if (Ray(from).y>-.08f*focal || Ray(to).y>-.08f*focal)
		center = center+(right*(from.x-to.x)+forward*(to.y-from.y))*(zoom/640);
	else
		center = center+(Ground(from)-Ground(to));
	Clamp();
}

void StrategyCamera::Wheel(float steps, Vec2 cursor)
{
	anchor = Ray(cursor).y>-.08f*focal ? Vec2{} : cursor;
	// Keep the existing zoom on the original yards. Fit the distant
	// corners above the command bar when inspecting the larger field.
	targetZoom = std::clamp(targetZoom*std::pow(.83f,steps),16.f,Overview());
}

void StrategyCamera::Stop()
{
	drag = Drag::None;
	rightDown = rightDragged = false;
	velocity = {};
	targetZoom = zoom;
}

void StrategyCamera::Update(float dt, Vec2 movement)
{
	if (zoom!=targetZoom)
	{
		// Preserve the world point under the wheel for every intermediate frame.
		const auto before = Ground(anchor);
		zoom += (targetZoom-zoom)*(1-std::exp(-16*dt));
		if (std::abs(targetZoom-zoom)<.01f) zoom = targetZoom;
		center = center+(before-Ground(anchor));
	}
	const auto target = (right*movement.x+forward*movement.y)
		*(zoom*.85f/std::max(1.f,std::hypot(movement.x,movement.y)));
	const auto change = (target-velocity)*(1-std::exp(-18*dt));
	center = center+target*dt-change*(1.f/18);
	velocity = velocity+change;
	Clamp();
}

// Zero velocity and acceleration at both ends of the transition.
float CameraFlight::Ease() const
{
	const float t = std::clamp(progress,0.f,1.f);
	return std::clamp(t*t*t*(10+t*(6*t-15)),0.f,1.f);
}

void CameraFlight::Update(float dt, const StrategyCamera& camera, int controlled, PlayerView view, std::optional<std::size_t> emplacement)
{
	const auto yaw = [](const PlayerView& v) { return std::atan2(v.direction.x,-v.direction.z); };
	constexpr float circle = 2*std::numbers::pi_v<float>;
	if (controlled<0 && !emplacement)
	{
		if (origin)
		{
			// Tab during a handoff returns from the current eye position.
			destination = View(camera);
			origin.reset();
			initialBlend = 0;
			turn = std::remainder(yaw(destination)-camera.yaw,circle);
			progress = 1;
		}
		progress = std::max(0.f,progress-dt/.9f);
		return;
	}
	if (progress==0 || actor!=controlled || defense!=emplacement)
	{
		if (progress>0)
		{
			const auto current = View(camera);
			initialBlend = Blend();
			origin = current;
		}
		const auto delta = view.eye-(origin ? origin->eye : camera.View().eye);
		const float distance = std::sqrt(dot(delta,delta));
		// Measure once. Tracking a moving target must not stretch the flight.
		duration = .18f+.97f*distance/(distance+55.f);
		progress = turn = 0;
	}
	destination = view;
	actor = controlled;
	defense = emplacement;
	const float startYaw = origin ? yaw(*origin) : camera.yaw;
	if (progress==1) turn = 0;
	turn += std::remainder(yaw(view)-startYaw-turn,circle);
	progress = std::min(1.f,progress+dt/duration);
}

PlayerView CameraFlight::View(const StrategyCamera& camera) const
{
	if (progress==1) return destination;
	const auto start = origin ? *origin : camera.View();
	const float t = Ease();
	// Travel straight from the current orbit, tracking a moving destination.
	// Only intervening terrain can lift the eye off that line.
	auto eye = start.eye+(destination.eye-start.eye)*t;
	if (camera.field && Active())
		eye.y = std::max(eye.y,camera.field->height(eye.x,eye.z)+.35f);

	const float yaw = (origin ? std::atan2(start.direction.x,-start.direction.z) : camera.yaw)+turn*t;
	const float pitch = std::lerp(std::asin(start.direction.y),
		std::asin(std::clamp(destination.direction.y,-1.f,1.f)),t);
	const Vec3 direction{std::sin(yaw)*std::cos(pitch),std::sin(pitch),-std::cos(yaw)*std::cos(pitch)};
	return {start.feet+(destination.feet-start.feet)*t,eye,direction,
		std::lerp(start.horizontalShift,destination.horizontalShift,t),std::lerp(start.bank,destination.bank,t)};
}

float CameraFlight::Lens(float directFov) const
{
	return std::lerp(std::numbers::pi_v<float>/4,directFov,Blend());
}
