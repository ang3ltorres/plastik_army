#include "game.hpp"
#include "platform.hpp"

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
#include <utility>

static constexpr double physics_step = 1.0 / simplegl::PhysicsWorld::ticks_per_second;

GameSession::GameSession(const MultiplayerOptions& options, bool muted) :
	multiplayer(options), mute(muted),
	renderer({.title = "Plastik Army", .size = {960, 640}, .batch_capacity = 1024, .depth_buffer = true}),
	window(SDL_GetWindowFromID(renderer.window_id())),
	assets(platform::AssetRoot()),
	skin(renderer,assets.menu),
	label{assets.fonts,20},
	heading{assets.fonts,29}, wordmark{assets.fonts,86,"army_rust.ttf"}
{
	if (platform::mobile) SDL_SetWindowFullscreen(window,true);
	if (multiplayer.Online()) page = Page::Briefing;
	SDL_SetWindowRelativeMouseMode(window,false);
}

// Scope the image cache to loading a battlefield. Meshes keep the shared
// GPU textures, while the compressed lookup keys can go before play starts.
static Map LoadBattlefield(simplegl::Renderer3D& scene, const GameSession& host)
{
	const auto textures = scene.cache_textures();
	return Map(scene,host.assets,host.level,host.multiplayer.seed,host.LobbySettings());
}

Game::Game(GameSession& host) :
	session(host), multiplayer(host.multiplayer), renderer(host.renderer), scene(renderer),
	map(LoadBattlefield(scene,host)),
	minimap(renderer,scene,map.yard),
	mission(map,multiplayer.Online() ? Multiplayer::capacity : 1,host.LobbySettings(),multiplayer.connected,host.startingTeam,host.save.Snapshot()),
	label(host.label), hud_font(host.heading), small{host.assets.fonts,16}, window(host.window)
{
	const auto beacon = host.assets.models+"marker.glb";
	markerArrow = scene.create_mesh(simplegl::load_gltf(beacon.c_str(),{.root_node="Arrow"}));
	ringSource = simplegl::load_gltf(beacon.c_str(),{.root_node="Ring"});
	BakeConstructionIcons();
	mission.difficulty = host.difficulty;
	mission.localSlot = host.slot;
	debug.side = mission.Side();
	if (!mission.Strategic()) SyncControl();
	if (!host.save.Snapshot() && (host.slot || mission.Side()) && mission.Strategic())
	{
		for (auto& unit : mission.roster) unit.selected = false;
		SelectGroup(1);
	}
	if (!host.save.Snapshot()) debrief.Record(mission);
	strategy.extent = map.yard.extent;
	strategy.field = &map.yard.field;
	// Empty voice pools make Play a no-op. Never open a device on test runs.
	if (host.mute) return;
	// The loaded sound keeps the audio engine state alive after setup.
	simplegl::AudioEngine audio;
	LoadAudio(audio);
	ApplyVolume();
	music.play();
}

void Game::LoadAudio(simplegl::AudioEngine& audio)
{
	const auto& directory = session.assets.sound;
	battlefield.Load(audio,directory);
	for (unsigned i = 0; i < Impact::variants; ++i)
	{
		const auto suffix = std::to_string(i + 1) + ".wav";
		impacts[i].Load(audio, (directory + "sfx_bullet_impact_0" + suffix).c_str(), 8);
		hurts[i].Load(audio, (directory + "sfx_armymen_hurt_0" + suffix).c_str(), 8);
	}
	music = audio.load_sound((session.assets.music + "attack.flac").c_str(), {.streaming = true, .looping = true});
}

bool Game::IsAiming() const
{
	const auto& player = mission.Local();
	return !pauseOpen && !mission.Strategic() &&
		(vehicle || player.defense || (!player.swing.Busy() && player.equipped_weapon!=Weapon::None)) &&
		(SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0 &&
		(touch.aim || (SDL_GetMouseState(nullptr, nullptr) & SDL_BUTTON_RMASK) != 0);
}

void Game::Look(float dx, float dy)
{
	const float speed = .0028f*(IsAiming() ? .7f : 1.f);
	lookYaw = std::remainder(lookYaw+dx*speed,6.2831853f);
	const auto& player = mission.Local();
	const bool door = vehicle && mission.roster[unsigned(player.controlled)].Seat()>=2;
	const float low = player.defense || door ? -1.45f : vehicle ? vehicle->MinPitch() : -1.4835f;
	const float high = player.defense ? 1.45f : vehicle ? vehicle->MaxPitch() : 1.4835f;
	lookPitch = std::clamp(lookPitch-dy*speed,low,high);
}

bool GameSession::PollEvent(SDL_Event& event, bool inWorld)
{
	while (renderer.poll_event(event))
	{
		// SDL queues the first finger's synthetic mouse down before the
		// real touch. Start and Resume can switch screens between them.
		// A tap handled by the menu must never press the HUD underneath.
		if (event.type==SDL_EVENT_MOUSE_BUTTON_DOWN && event.button.which==SDL_TOUCH_MOUSEID)
			menuFingerPending = !inWorld;
		if (event.type==SDL_EVENT_FINGER_DOWN && std::exchange(menuFingerPending,false))
			continue;
		if (event.type==SDL_EVENT_WINDOW_FOCUS_LOST || event.type==SDL_EVENT_FINGER_CANCELED ||
			(event.type==SDL_EVENT_MOUSE_BUTTON_UP && event.button.which==SDL_TOUCH_MOUSEID))
			menuFingerPending = false;

		if (event.type==SDL_EVENT_KEY_DOWN && event.key.scancode==SDL_SCANCODE_AC_BACK)
			event.key.scancode = SDL_SCANCODE_ESCAPE;
		if (event.type==SDL_EVENT_WINDOW_RESTORED || event.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
			presentAgain = true;
		return true;
	}
	return false;
}

bool Game::PollEvents()
{
	SDL_Event event;
	while (session.PollEvent(event,!pauseOpen && !mission.Finished()))
	{
		if (Replaying() && event.type!=SDL_EVENT_QUIT && event.type!=SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
			!(event.type==SDL_EVENT_KEY_DOWN && event.key.scancode==SDL_SCANCODE_ESCAPE)) continue;
		if (event.type==SDL_EVENT_WINDOW_FOCUS_LOST) touch = {};
		if (platform::mobile && !pauseOpen && !mission.Finished() && touch.Event(*this,event)) continue;
		if (MissionEvent(event))
		{
			if (disconnect || exitRequested || restart) break;
			continue;
		}
		switch (event.type)
		{
		case SDL_EVENT_QUIT:
		case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
			return false;
		case SDL_EVENT_KEY_DOWN:
			if (event.key.repeat) break;
			if (event.key.scancode == SDL_SCANCODE_ESCAPE) return false;
			switch (event.key.scancode)
			{
			case SDL_SCANCODE_V: Submit({Action::Melee}); break;
			case SDL_SCANCODE_R: Submit({Action::Reload}); break;
			case SDL_SCANCODE_C: Submit({Action::Crouch}); break;
			case SDL_SCANCODE_Z: Submit({Action::Prone}); break;
			case SDL_SCANCODE_SPACE: Submit({Action::Jump}); break;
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
			if (SDL_GetWindowRelativeMouseMode(window))
			{
				Look(event.motion.xrel,event.motion.yrel);
			}
			break;
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
			if (event.button.button==SDL_BUTTON_LEFT && SDL_GetWindowRelativeMouseMode(window))
				shotRequested = true;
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
	multiplayer.Poll(session,&mission);
	if (multiplayer.hostLeft) disconnect = true;
	if (!PollEvents() || restart || disconnect || exitRequested) return false;
	const auto flags = SDL_GetWindowFlags(window);
	minimized = flags & SDL_WINDOW_MINIMIZED;
	if (minimized) SDL_Delay(16);
	if (mission.phase!=Mission::Phase::Live)
	{
		// Keep the fractional tick so pausing freezes the frame on screen.
		// frame_start still advances, so resuming adds no time spent paused.
		multiplayer.Publish(session,unsigned(mission.ticks));
		return true;
	}
	const auto elapsed = std::min(double(frame_elapsed_ns)*1e-9,.1);
	if (blockFire && !(SDL_GetMouseState(nullptr,nullptr)&SDL_BUTTON_LMASK)) blockFire = false;
	const bool focused = !pauseOpen && (flags & SDL_WINDOW_INPUT_FOCUS);
	const bool capture = !platform::mobile && focused && (!mission.Strategic() || strategy.drag==StrategyCamera::Drag::Orbit) && !Replaying();
	if (SDL_GetWindowRelativeMouseMode(window)!=capture) SDL_SetWindowRelativeMouseMode(window,capture);
	if (platform::mobile && focused && !Replaying() && mission.Strategic() && !flight.Active())
		touch.Update(*this,now/1'000'000);
	if (!mission.Strategic() && !Replaying()) ReadInput(focused);
	else if (focused && !Replaying() && !flight.Active()) UpdateCamera(float(elapsed));

	AdvanceSimulation(elapsed);
	if (!Replaying()) flight.Update(float(elapsed),strategy,mission.Local().controlled,Camera(1),mission.Local().defense);
	multiplayer.Publish(session,unsigned(mission.ticks));
	return true;
}

void Game::AdvanceSimulation(double elapsed)
{
	// Speed changes tick frequency in real time. Every simulation step
	// still lasts 1/60 s, and camera movement stays on the real clock.
	// Clients consume only committed ticks. Bound catch-up so SDL and ENet
	// still get serviced when a loading client falls behind.
	accumulated += elapsed*GameSpeed();
	const bool client = multiplayer.Client();
	if (client)
	{
		// Pace movement by local frame time. The host sets the last safe
		// tick. Keep up to one extra step of interpolation so a stalled
		// connection stops exactly at the last confirmed pose.
		const double available = (double(multiplayer.through)-mission.ticks)*physics_step;
		accumulated = std::min(accumulated,available+physics_step);
		// Let ordinary packet jitter settle into a small cushion. Trim a
		// longer queue gradually, or catch up promptly after a long stall.
		const double excess = available-accumulated-physics_step;
		if (excess>0)
			accumulated += excess>4*physics_step ? excess : std::min(excess,elapsed*.05);
	}
	for (int steps=0;steps<120 && accumulated>=physics_step && !mission.Finished();++steps)
	{
		if (client && unsigned(mission.ticks)>=multiplayer.through) break;
		multiplayer.Step(*this);
		MissionStep(float(physics_step));
		accumulated -= physics_step;
	}
}

void Game::ReadInput(bool focused)
{
	const auto* keys = SDL_GetKeyboardState(nullptr);
	unsigned buttons = 0;
	if (focused)
	{
		if (keys[SDL_SCANCODE_W]) buttons |= Player::ForwardKey;
		if (keys[SDL_SCANCODE_S]) buttons |= Player::Back;
		if (keys[SDL_SCANCODE_A]) buttons |= Player::Left;
		if (keys[SDL_SCANCODE_D]) buttons |= Player::Right;
		if (keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]) buttons |= Player::Sprint;
		if (keys[SDL_SCANCODE_SPACE]) buttons |= Player::Climb;
		if (keys[SDL_SCANCODE_LCTRL]) buttons |= Player::Land;
		if (keys[SDL_SCANCODE_V]) buttons |= Player::Melee;
		if (IsAiming()) buttons |= Player::Aim;
		if (platform::mobile) buttons |= touch.Buttons(vehicle!=nullptr);
		else if (!blockFire && (SDL_GetMouseState(nullptr,nullptr)&SDL_BUTTON_LMASK)) buttons |= Player::Fire;
	}
	if (lastInput.arg!=int(buttons) || lastInput.x!=lookYaw || lastInput.z!=lookPitch)
	{
		lastInput = {Action::Input,int(buttons),-1,0,lookYaw,lookPitch};
		Submit(lastInput);
	}
	if (focused && shotRequested) Submit({Action::Shoot});
	shotRequested = false;
}

PlayerView Game::Listener() const
{
	if (!mission.Strategic()) return Camera(1.f);
	// The command camera is far outside the audible range of small arms.
	return {strategy.center,strategy.center+simplegl::Vec3{0,strategy.zoom*.16f,0},strategy.forward};
}

void Game::Fire(Player& player, bool aiming)
{
	if (player.swing.Busy()) return;
	const auto eye = player.character.feet()+simplegl::Vec3{0,ArmyMen::StanceFor(player.motion).eye_height,0};
	const auto aim = player.Forward()*std::cos(player.pitch)+simplegl::Vec3{0,std::sin(player.pitch),0};
	if (player.rank==Rank::Radio)
	{
		// Direct control is simulated on every peer. Use the same view ray
		// and the same visibility and cost checks as the overhead command.
		const auto* call = mission.armies[unsigned(player.team)].PendingCall(player.controlled);
		const auto reach = aim*(3*map.yard.extent);
		const auto hit = map.physics.cast_ray(eye,reach);
		const char* feedback = !call ? "Request support with 1, 2 or 3" : !hit ? "Aim at visible ground" :
			mission.LaunchCall(player.controlled,call->power,eye+reach*(*hit));
		if (&player==&mission.Local()) mission.Notify(feedback ? feedback : "Support inbound");
		return;
	}
	const bool lob = aiming && Spec(player.equipped_weapon).gravity>0;
	const auto target = lob ? player.ArcTarget(mission)-eye : aim*20.f;
	if (auto shot = player.FireRifle(eye,target,aiming,random,lob)) AddShot(*shot);
}

void Game::Draw()
{
	if (minimized) return;

	simplegl::PhongLighting plastic{
		.toward_light = {-0.65f, 0.80f, -0.55f},
		.light_color = {255, 244, 219},
		.ambient = 0.46f,
		.diffuse = 0.64f,
		.specular = 0.30f,
		.shininess = 12.0f
	};
	const float interpolation = float(std::min(1.,accumulated / physics_step));
	auto& player = mission.Local();
	const bool flying = flight.Active() && mission.phase==Mission::Phase::Live;
	const auto view = flying ? flight.View(strategy) : Camera(interpolation);
	const bool aiming = IsAiming();

	// The sky and opaque fog match at every orbit angle. Only possession
	// changes their color, along the same reversible curve as the camera.
	const bool command = mission.Strategic();
	const float directView = flying ? flight.Blend() : command ? 0.f : 1.f;
	const auto channel = [directView](float value) { return std::uint8_t(value*directView); };
	const simplegl::Color background{channel(146),channel(191),channel(207)};
	simplegl::DistanceFog fog{.color = background, .start_distance = 125.0f, .end_distance = 150.0f};
	renderer.begin(background);
	const auto size = renderer.framebuffer_size();
	const float density = float(size.height)/640;
	const bool results = mission.Finished() && !Replaying();
	if (!results)
	{
		label.Resize(renderer,density);
		hud_font.Resize(renderer,density);
		small.Resize(renderer,density);
	}
	const float aspect = static_cast<float>(size.width) / static_cast<float>(size.height);

	const bool optic = !flying && UsingOptic();
	const float fov = optic ? .614f : !vehicle && aiming ? .86f : 1.13f;
	if (flying)
	{
		const float lift = 1-directView;
		fog.start_distance += (5*strategy.extent-150)*lift*lift;
		fog.end_distance += (5*strategy.extent-150)*lift*lift;
	}
	const auto view_projection = command && !flying ? strategy.Projection(Width()) :
		view.Projection(flying ? flight.Lens(fov) : fov,aspect,fog.end_distance);
	// Model animations share the same interpolated tick as the actors.
	DrawContext context{scene, view_projection, view.eye, plastic, interpolation, command && !flying ? std::nullopt : std::optional{fog},
		std::max(0.,double(mission.ticks)-1+interpolation)*physics_step};
	context.sight = mission.Viewer();
	const float extent = map.yard.extent+2*FogLayer::border;
	simplegl::PlanarOverlay overlay{fogLayer.mask,{-extent,-extent,2*extent,2*extent},background};
	if (context.sight)
	{
		fogLayer.Update(renderer,*context.sight);
		overlay.draw_bounds = context.sight->DrawBounds();
		context.overlay = &overlay;
	}
	map.Draw(context);
	player.Draw(context);
	auto batched = context;
	batched.groups = &unitGroups;
	for (const auto& entity : map.Entities())
	{
		if (optic && entity.get()==vehicle) continue;
		if (flying && command && flight.actor>=0 && flight.progress>.86f && entity.get()==mission.roster[unsigned(flight.actor)].soldier) continue;
		entity->Draw(batched);
	}
	batched.Flush();
	for (auto& pilot : mission.pilots)
	{
		if ((pilot.get()==&player && (!flying || flight.progress>.86f)) || pilot->mounted || !pilot->health) continue;
		const auto feet = pilot->character.feet(interpolation);
		if (!context.Seen(feet)) continue;
		auto body = simplegl::translation(feet)*simplegl::rotation_y(-pilot->yaw);
		const auto pose = pilot->buttons&Player::Aim ? SoldierAnimation::View::Aiming : SoldierAnimation::View::World;
		pilot->animation.Draw(context,map.soldier,body,TeamColor(pilot->team),pilot->equipped_weapon,pilot->motion,pilot->rank,pilot->shotAge,pose,pilot->swing);
	}
	DrawMission(context);
	map.industry.Draw(context,mission);
	shot_effects.Draw(batched,map.ordnance);
	if (!results && !flying) DrawMarker(context,view);
	if (!flying && player.controlled>=0 && !vehicle && player.health)
	{
		const auto forward = simplegl::Vec3{std::sin(lookYaw),0,-std::cos(lookYaw)};
		const auto body = simplegl::translation(view.feet-forward*.27f)*simplegl::rotation_y(-lookYaw);
		player.animation.Draw(context,map.soldier,body,TeamColor(player.team),player.equipped_weapon,player.motion,
			player.rank,player.shotAge,SoldierAnimation::View::FirstPerson);
		player.DrawFirstPerson(map.soldier,renderer,scene,aspect,aiming,interpolation);
	}
	if (results) debrief.Draw(*this);
	else if (!flying)
	{
		DrawPanel(context);
		if (platform::mobile && !pauseOpen) touch.Draw(*this);
	}
	renderer.end();
}
