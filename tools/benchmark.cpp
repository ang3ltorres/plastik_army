// Link with benchmark.py. Exercise real game objects with no presentation,
// audio device or frame cap. Desktop runs use an invisible SDL window.
#include "game.hpp"
#include "platform.hpp"

#include <GLES3/gl3.h>
#include <GLES2/gl2ext.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <sys/resource.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <numbers>
#include <numeric>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

static int width, height;

// Keep the desktop report pipe-friendly. Android has no terminal, so use
// the SDL application log consumed by benchmark_android.py.
static void Report(const char* format,...)
{
	va_list args;
	va_start(args,format);
	if (platform::mobile) SDL_LogMessageV(SDL_LOG_CATEGORY_APPLICATION,SDL_LOG_PRIORITY_INFO,format,args);
	else std::vprintf(format,args);
	va_end(args);
}

extern "C" SDL_Window* __real_SDL_CreateWindow(const char*,int,int,SDL_WindowFlags);
extern "C" SDL_Window* __wrap_SDL_CreateWindow(const char* title,int,int,SDL_WindowFlags flags)
{
	return __real_SDL_CreateWindow(title,width,height,platform::mobile ? flags : flags | SDL_WINDOW_HIDDEN);
}

extern "C" bool __wrap_SDL_GL_SwapWindow(SDL_Window*)
{
	return true;
}

struct Samples
{
	std::vector<double> values;

	void Print(const char* name)
	{
		if (values.empty()) return;
		std::ranges::sort(values);
		const auto n = values.size();
		const double sum = std::accumulate(values.begin(),values.end(),0.);
		Report("  %-13s avg %7.3f  median %7.3f  p95 %7.3f  p99 %7.3f  max %7.3f ms\n",
			name,sum/double(n),values[n/2],values[95*n/100],values[99*n/100],values.back());
	}
};

static double Milliseconds(clockid_t clock)
{
	timespec ts{};
	clock_gettime(clock,&ts);
	return double(ts.tv_sec)*1000 + double(ts.tv_nsec)*1e-6;
}

static void Populate(Game& game, std::string_view scene)
{
	auto& mission = game.mission;
	if (scene=="battle")
	{
		mission.debugMode = true; // The all-AI match uses the spectator's unobstructed view.
		mission.participants = 0;
		mission.difficulty = Difficulty::VeryHard;
		game.strategy.center = {};
		game.strategy.targetZoom = game.strategy.zoom = 300;
		return;
	}
	// Keep the commanders from spending or moving the fixture armies.
	mission.participants = (1u<<mission.armies.size())-1;
	for (auto& tank : game.map.tanks) tank.actor->haul.automatic = false;
	game.strategy.center = {};
	game.strategy.targetZoom = game.strategy.zoom = 300;
	if (scene=="workers")
	{
		// Test Range has room for a 408 m barrier with both ends open.
		// The smaller maps already have obstacles across the middle.
		if (game.session.level==Battlefield::Range)
		{
			for (int z=-202;z<=202;z+=cellSize)
				mission.Construct(0,Structure::Wall,{-2,0,float(z)});
			mission.RefreshRoutes();
		}
		for (int i=0;i<Mission::squadLimit;++i)
		{
			const auto point = mission.Ground({-150.f+float(i/8)*8,0,float(i%8)*8-28},true,VehicleAccess(Team::Green,VehicleKind::Bulldozer));
			if (!mission.Deploy(0,{VehicleKind::Bulldozer},point,point))
				throw std::runtime_error("benchmark worker deployment failed");
		}
		game.SelectGroup(7);
		if (game.Selection().Count()!=Mission::squadLimit) throw std::runtime_error("incomplete worker selection");
		mission.UpdateVision();
		return;
	}
	if (scene=="melee")
	{
		// Test Range has an open center. Split full rosters into
		// facing pairs, cycling through every rank except Sarge.
		constexpr int pairs = Mission::teamSize-4;
		game.strategy.targetZoom = game.strategy.zoom = 112;
		for (unsigned side=0;side<game.mission.armies.size();++side)
		for (int i=0;i<pairs;++i)
		{
			const int id = int(side/2)*pairs+i;
			const float dx = side%2 ? .64f : -.64f;
			const int kit = id%int(std::size(infantry)-1);
			const auto rank = Rank(kit+(kit>=int(Rank::Sarge)));
			const auto point = game.map.yard.Surface({(id%16-7.5f)*4+dx,0,(id/16-7.5f)*3.4f});
			auto* member = mission.Deploy(side,{.rank=rank},point,point);
			if (!member) throw std::runtime_error("benchmark melee deployment failed");
			member->Actor().rounds = member->Actor().magazines = 0;
		}
		mission.UpdateVision();
		return;
	}
	if (scene=="bursts")
	{
		game.strategy.center = {0,0,90};
		// Keep all 64 explosions visible regardless of the random home slot.
		const auto spotter = game.map.yard.Surface(game.strategy.center);
		if (!mission.Deploy(0,{},spotter,spotter)) throw std::runtime_error("benchmark observer deployment failed");
		mission.UpdateVision();
		game.strategy.targetZoom = game.strategy.zoom = 110;
		for (unsigned i=0;i<game.shot_effects.bursts.size();++i)
		{
			const auto at = game.map.yard.Surface({float(i%8)*9-31.5f,0,58.5f+float(i/8)*9});
			game.shot_effects.Explode({at+simplegl::Vec3{0,.04f,0},6,Explosion::Building});
		}
		return;
	}
	if (scene=="base" || scene=="close" || scene=="fp" || scene=="factory" || scene=="production" ||
		scene=="tools" || scene=="debug" || scene=="truck" || scene=="squads" || scene=="pause")
	{
		game.strategy.center = game.map.Home(0)+Front(game.map.Facing(0,0))*8;
		if (scene=="close") game.strategy.targetZoom = game.strategy.zoom = 70;
		if (scene=="factory") game.SelectProducers(Facility::HQ,false);
		if (scene=="production")
		{
			// Exercise both rows, progress bars and queue counts in a mixed selection.
			mission.Construct(0,Structure::Barracks,{-14,0,0});
			mission.Construct(0,Structure::Garage,{0,0,0});
			mission.Construct(0,Structure::Airfield,{14,0,0});
			for (auto& site : mission.armies[0].sites)
			{
				if (!site.built) continue;
				site.level = site.type==Facility::HQ ? 3 : 2;
				const auto order = site.type==Facility::HQ ? Recruitment{VehicleKind::Bulldozer} :
					site.type==Facility::Garage ? Recruitment{VehicleKind::Tank} :
					site.type==Facility::Airfield ? Recruitment{VehicleKind::Huey} : Recruitment{};
				site.queue.assign(3,order);
				site.production = .6f*float(order.Seconds());
				game.factories.push_back(&site);
			}
			if (ProductionMenu(game.factories).count<=11)
				throw std::runtime_error("benchmark mixed selection missing second row");
		}
		if (scene=="tools")
		{
			const auto at = game.map.yard.Surface(game.strategy.center);
			if (!mission.Deploy(0,{VehicleKind::Bulldozer},at,at))
				throw std::runtime_error("benchmark builder deployment failed");
			game.SelectGroup(7);
		}
		if (scene=="squads") game.touch.squads = true;
		if (scene=="debug") mission.debugMode = game.debug.open = true;
		if (scene=="pause") game.pauseOpen = true;
		if (scene=="fp" || scene=="truck")
		{
			game.Execute(0,{Action::Take,scene=="truck" ? 3 : 0});
			game.flight.progress = 1;
		}
		return;
	}
	for (unsigned side=0;side<game.mission.armies.size();++side)
	{
		const auto home = game.map.Home(side);
		const auto forward = Front(game.map.Facing(side,0)), right = Front(game.map.Facing(side,1));
		if (scene=="walls" || scene=="fort" || scene=="blueprint")
		{
			for (int row=0;row<4;++row)
				for (int x=-25;x<=25;++x)
				{
					const auto p = home+forward*(float(row)*16-18)+right*(float(x)*4+2);
					if (std::abs(x)>3 && mission.CanBuild(int(side),p,Structure::Wall))
						mission.Construct(side,Structure::Wall,p);
				}
			continue;
		}
		// Fill each team to the normal cap, counting the four starting units.
		for (int i=4;i<Mission::teamSize;++i)
		{
			const float row = float(i/10), column = float(i%10);
			auto point = home+forward*(26+row*3)+right*(3*(column-5));
			Recruitment order{};
			if (scene=="combat")
				point = {(side%2 ? 1.f : -1.f)*(9+row*2.5f),0,(side<2 ? 90.f : -90.f)+column*2};
			if (scene=="fleet")
			{
				constexpr VehicleKind kinds[]{VehicleKind::Jeep,VehicleKind::Tank,VehicleKind::Halftrack,VehicleKind::Medic};
				order.vehicle = kinds[i%4];
				point = home+forward*(22+row*7)+right*(9*(column-5));
			}
			point = game.map.yard.Surface(point);
			if (!mission.Deploy(side,order,point,point)) throw std::runtime_error("benchmark deployment failed");
		}
		if (scene=="loss") mission.KillSelected(side,~UnitMask{});
	}
	if (scene=="walls" || scene=="fort" || scene=="blueprint") mission.RefreshRoutes();
	if (scene=="blueprint")
	{
		// Stress validation, terrain projection, joins and the translucent
		// placement pass together, while the rest of the yard is fortified.
		const auto point = game.map.yard.Surface({-138,0,-66});
		if (!mission.Deploy(0,{.vehicle=VehicleKind::Bulldozer},point,point))
			throw std::runtime_error("benchmark builder deployment failed");
		// Give the wall a continuous strip of vision. A single hidden
		// section suppresses the entire preview in a real game.
		for (int i=1;i<=4;++i)
		{
			const auto scout = game.map.yard.Surface({-146.f+i*73,0,-70.f+i*35});
			if (!mission.Deploy(0,{},scout,scout)) throw std::runtime_error("benchmark scout deployment failed");
		}
		mission.UpdateVision();
		mission.armies[0].plastik = 2000;
		game.SelectGroup(7);
		game.placement = Structure::Wall;
		game.strategy.Orbit(-game.strategy.yaw,0);
		game.wallStart = Snap({-146,0,-70},Structure::Wall);
		game.mouse = game.Project(game.map.yard.Surface({146,0,70}));
		const auto plan = game.PlacementPlan(game.Unproject(game.mouse));
		for (unsigned i=0;i<plan.sections;++i)
			if (!mission.InView(plan.Section(game.map,i)))
				throw std::runtime_error("benchmark blueprint hidden by fog");
	}
	if (scene=="orders" || scene=="redirect") game.SelectGroup(0);
	if (scene=="fort")
	{
		game.strategy.targetZoom = game.strategy.zoom = 52;
		game.strategy.center = game.map.Home(0)+Front(game.map.Facing(0,1))*28;
	}
	if (scene=="zoom")
	{
		game.strategy.targetZoom = game.strategy.zoom = 55;
		game.strategy.center = game.map.Home(0)+Front(game.map.Facing(0,0))*42;
	}
}

static void Tick(Game& game, std::string_view scene)
{
	const int tick = game.mission.ticks;
	if (scene=="workers" && tick%30==0)
	{
		const float z = float((tick/30)%9-4)*10;
		game.Formation(0,{Action::Move,-1,-1,game.Selection(),154,z});
	}
	// Rapidly reverse the same formations before they reach their goal.
	// This includes replanning, avoidance and visible order feedback.
	const int interval = scene=="redirect" ? 15 : 180;
	if ((scene=="orders" || scene=="redirect") && tick%interval==0)
	{
		const bool reverse = (tick/interval)%2!=0;
		// Mirror Q on a full army. Slot three belongs to the starting truck.
		UnitMask squads[2];
		for (unsigned i=0,n=0;i<Mission::teamSize;++i)
			if (i!=3) squads[n++/Mission::squadLimit].Add(i);
		for (unsigned side=0;side<game.mission.armies.size();++side)
		{
			const auto forward = Front(game.map.Facing(side,0)), right = Front(game.map.Facing(side,1));
			const auto at = game.map.Home(side)+forward*(reverse ? 20.f : 36.f)+right*(reverse ? -47.f : 20.f);
			game.Formation(int(side),{Action::Move,-1,-1,squads[0],at.x,at.z});
			const auto other = at+forward*23;
			game.Formation(int(side),{Action::Move,-1,-1,squads[1],other.x,other.z});
		}
	}
	game.MissionStep(1.f/simplegl::PhysicsWorld::ticks_per_second);
	// Restore only the sparring partners. Otherwise the first few blows
	// turn this sustained animation benchmark into a ragdoll benchmark.
	if (scene=="melee")
		for (const auto& blow : game.mission.blows)
			if (blow.victim>=0)
			{
				auto& actor = game.mission.roster[unsigned(blow.victim)].Actor();
				actor.health = actor.MaxHealth();
			}
}

// Queue both timestamps on the GL stream. Read results only after the final
// frame so a blocking query never serializes the next frame with the GPU.
static void Run(Game& game, std::string_view mode, std::string_view scene, int count, bool orbit)
{
	const bool draw = mode!="sim", simulate = mode!="draw";
	const auto stamp = reinterpret_cast<PFNGLQUERYCOUNTEREXTPROC>(SDL_GL_GetProcAddress("glQueryCounterEXT"));
	const auto read = reinterpret_cast<PFNGLGETQUERYOBJECTUI64VEXTPROC>(SDL_GL_GetProcAddress("glGetQueryObjectui64vEXT"));
	// EXT permits devices to implement elapsed queries without timestamps.
	GLint timestampBits = 0;
	if (draw && stamp && read && SDL_GL_ExtensionSupported("GL_EXT_disjoint_timer_query"))
		glGetQueryiv(GL_TIMESTAMP_EXT,GL_QUERY_COUNTER_BITS_EXT,&timestampBits);
	const bool timed = timestampBits>0;
	std::vector<GLuint> queries(timed ? 2*unsigned(count) : 0);
	GLint disjoint = 0;
	if (draw)
	{
		const int settle = simulate ? 0 : scene=="battle" ? 13500 : scene=="combat" ? 55 : scene=="melee" ? 26 : 10;
		for (int i=0;i<settle;++i) Tick(game,scene);
		game.accumulated = 1./simplegl::PhysicsWorld::ticks_per_second;
		game.frame_start = 1000000000;
		for (int i=0;i<24;++i) game.Draw();
		glFinish();
		if (timed)
		{
			glGenQueries(GLsizei(queries.size()),queries.data());
			glGetIntegerv(GL_GPU_DISJOINT_EXT,&disjoint);
		}
	}
	Samples tick, submit, gpu;
	if (draw) submit.values.reserve(unsigned(count));
	if (simulate) tick.values.reserve(unsigned(count));
	std::uint64_t calls = 0, triangles = 0;
	const double process = Milliseconds(CLOCK_PROCESS_CPUTIME_ID);
	const double start = Milliseconds(CLOCK_MONOTONIC);
	unsigned contacts = 0;
	int frames = 0;
	for (;frames<count && (!simulate || !game.mission.Finished());++frames)
	{
		if (simulate)
		{
			const double at = Milliseconds(CLOCK_MONOTONIC);
			Tick(game,scene);
			tick.values.push_back(Milliseconds(CLOCK_MONOTONIC)-at);
			contacts += unsigned(game.mission.blows.size());
		}
		if (!draw) continue;
		game.frame_start = Uint64{1000000000}+Uint64(frames)*Uint64{16666667};
		if (orbit) game.strategy.Orbit(2*std::numbers::pi_v<float>/float(count),0);
		if (timed) stamp(queries[2*unsigned(frames)],GL_TIMESTAMP_EXT);
		const double at = Milliseconds(CLOCK_THREAD_CPUTIME_ID);
		game.Draw();
		submit.values.push_back(Milliseconds(CLOCK_THREAD_CPUTIME_ID)-at);
		if (timed) stamp(queries[2*unsigned(frames)+1],GL_TIMESTAMP_EXT);
		const auto& stats = game.renderer.stats();
		calls += stats.draw_calls;
		triangles += stats.triangles;
	}
	if (draw) glFinish();
	const double elapsed = Milliseconds(CLOCK_MONOTONIC)-start;
	const double cpu = Milliseconds(CLOCK_PROCESS_CPUTIME_ID)-process;
	if (!frames) throw std::runtime_error("no measured samples");
	Report("%s %s  samples %d  mean wall %.3f ms  process CPU %.3f ms/sample\n",
		mode.data(),scene.data(),frames,elapsed/frames,cpu/frames);
	if (timed)
	{
		glGetIntegerv(GL_GPU_DISJOINT_EXT,&disjoint);
		for (unsigned i=0;!disjoint && i<unsigned(frames);++i)
		{
			GLuint64 from = 0, to = 0;
			read(queries[2*i],GL_QUERY_RESULT,&from);
			read(queries[2*i+1],GL_QUERY_RESULT,&to);
			// A narrow counter may wrap between timestamps.
			const GLuint64 mask = timestampBits>=64 ? ~GLuint64{0} : (GLuint64{1}<<timestampBits)-1;
			gpu.values.push_back(double((to-from)&mask)*1e-6);
		}
		glDeleteQueries(GLsizei(queries.size()),queries.data());
	}
	if (!tick.values.empty())
	{
		// Report the one-based mission tick before sorting the distribution.
		// A short pathfinding or destruction spike can disappear even at p99.
		constexpr double budget = 1000./simplegl::PhysicsWorld::ticks_per_second;
		const auto worst = std::ranges::max_element(tick.values);
		const auto late = std::ranges::count_if(tick.values,[](double ms) { return ms>budget; });
		Report("  Slowest tick %td  ticks over %.3f ms %td/%zu\n",
			worst-tick.values.begin()+1,budget,late,tick.values.size());
	}
	// Compare the same authoritative state that LAN peers check, outside timing.
	if (simulate) Report("  Mission checksum %08x\n",Multiplayer::Checksum(game));
	if (scene=="melee" && simulate) Report("  %u melee contacts\n",contacts);
	tick.Print("Tick wall");
	submit.Print("Draw CPU");
	gpu.Print("GPU elapsed");
	if (draw)
	{
		if (glGetError()!=GL_NO_ERROR) throw std::runtime_error("GL error in benchmark");
		if (gpu.values.empty()) Report("  GPU timer unavailable or disjoint\n");
		const auto size = game.renderer.framebuffer_size();
		Report("  %.1f calls  %.0f triangles/frame  %dx%d  %s\n",
			double(calls)/frames,double(triangles)/frames,size.width,size.height,game.renderer.gpu_name());
	}
}

static void Prepare(const GameSession& session)
{
	if (!platform::PrepareMap(battlefields[unsigned(session.level)].asset,true))
		throw std::runtime_error("benchmark map unavailable");
}

// Both benchmark platforms report the lifetime process high-water mark
// in KiB. Record preparation separately from game and graphics allocations.
static long PeakKiB()
{
	rusage usage{};
	return getrusage(RUSAGE_SELF,&usage)==0 ? usage.ru_maxrss : -1;
}

// Drain each stage so first-use costs don't migrate into the next one.
static void Startup(GameSession& session, double loadStart, unsigned seed, std::string_view scene)
{
	glFinish();
	Report("startup %s  %s  load %.3f ms\n",scene.data(),session.renderer.gpu_name(),
		Milliseconds(CLOCK_MONOTONIC)-loadStart);
	const auto frame = [&](const char* label, auto draw) {
		const double start = Milliseconds(CLOCK_MONOTONIC);
		const double submit = Milliseconds(CLOCK_THREAD_CPUTIME_ID);
		draw();
		const double cpu = Milliseconds(CLOCK_THREAD_CPUTIME_ID)-submit;
		glFinish();
		Report("  %-16s wall %7.3f ms  draw CPU %7.3f ms\n",label,Milliseconds(CLOCK_MONOTONIC)-start,cpu);
	};
	const auto menu = [&]{ session.DrawMenu(); };
	frame("Main menu",menu);
	session.Show(GameSession::Page::Briefing);
	frame("First briefing",menu);
	frame("Repeat briefing",menu);
	session.previews = {};
	const long menuPeak = PeakKiB();
	const double start = Milliseconds(CLOCK_MONOTONIC);
	Prepare(session);
	const double prepared = Milliseconds(CLOCK_MONOTONIC);
	const long assetsPeak = PeakKiB();
	session.multiplayer.seed = seed;
	Game game(session);
	game.frame_start = 1000000000;
	game.Start(seed);
	glFinish();
	Report("  Mission setup    wall %7.3f ms  including %.3f ms preparing assets, %zu roster slots\n",
		Milliseconds(CLOCK_MONOTONIC)-start,prepared-start,game.mission.roster.size());
	Populate(game,scene);
	game.accumulated = 1./simplegl::PhysicsWorld::ticks_per_second;
	glFinish();
	const auto draw = [&]{ game.Draw(); };
	frame("First scene",draw);
	frame("Repeat scene",draw);
	Tick(game,scene);
	frame("After one tick",draw);
	Report("  Peak RSS KiB     menu %ld  assets %ld  scene %ld\n",menuPeak,assetsPeak,PeakKiB());
	if (glGetError()!=GL_NO_ERROR) throw std::runtime_error("GL error at startup");
}

// Capture after all timers and GPU queries. Android always writes to the
// benchmark app's private directory, regardless of the launch arguments.
static void Capture(simplegl::Renderer& renderer, const char* name)
{
	std::string path(name);
	if (platform::mobile)
	{
		auto* directory = SDL_GetPrefPath("PlastikArmy","Benchmark");
		if (!directory) throw std::runtime_error(SDL_GetError());
		path = std::string(directory)+"frame.bmp";
		SDL_free(directory);
	}
	const auto size = renderer.framebuffer_size();
	std::vector<simplegl::Color> pixels(unsigned(size.width)*unsigned(size.height));
	// Swap is wrapped, so the completed back buffer is still current.
	glReadPixels(0,0,size.width,size.height,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
	if (glGetError()!=GL_NO_ERROR) throw std::runtime_error("cannot read the benchmark frame");
	auto* frame = SDL_CreateSurfaceFrom(size.width,size.height,SDL_PIXELFORMAT_RGBA32,pixels.data(),4*size.width);
	if (!frame) throw std::runtime_error(SDL_GetError());
	const bool saved = SDL_FlipSurface(frame,SDL_FLIP_VERTICAL) && SDL_SaveBMP(frame,path.c_str());
	SDL_DestroySurface(frame);
	if (!saved) throw std::runtime_error(SDL_GetError());
}

static void Measure(int argc, char** argv)
{
	width = std::atoi(argv[4]);
	height = std::atoi(argv[5]);
	const auto seed = unsigned(std::atoi(argv[6]));
	const double loadStart = Milliseconds(CLOCK_MONOTONIC);
	GameSession session({},true);
	if (argc>=9)
	{
		const auto map = std::ranges::find(battlefields,std::string_view(argv[8]),&MapInfo::asset);
		if (map==std::end(battlefields)) throw std::runtime_error("unknown benchmark map");
		session.level = Battlefield(map-std::begin(battlefields));
	}
	if (std::string_view(argv[1])=="textures")
	{
		Prepare(session);
		simplegl::Renderer3D scene(session.renderer);
		const auto batch = scene.cache_textures();
		Map world(scene,session.assets,session.level,seed,session.LobbySettings());
		Report("textures %s  %zu uploads  %zu reused  %zu RGBA bytes saved before mipmaps\n",
			battlefields[unsigned(session.level)].asset,batch.uploads(),batch.reused(),batch.bytes_saved());
		if (glGetError()!=GL_NO_ERROR) throw std::runtime_error("GL error during texture upload");
		return;
	}
	if (std::string_view(argv[1])=="startup")
	{
		Startup(session,loadStart,seed,argv[2]);
		return;
	}
	Prepare(session);
	session.multiplayer.seed = seed;
	Game game(session);
	game.Start(seed);
	Populate(game,argv[2]);
	Run(game,argv[1],argv[2],std::atoi(argv[3]),std::atoi(argv[7])!=0);
	if (argc==10) Capture(game.renderer,argv[9]);
}

int main(int argc, char** argv)
{
	if (argc<8 || argc>10) return 2;
	const auto count = std::atoi(argv[3]);
	if (count<1 || count>(std::string_view(argv[1])=="sim" ? 1'000'000 : 10'000)) return 2;
	try
	{
		SDL_SetHint(SDL_HINT_ORIENTATIONS,"LandscapeLeft LandscapeRight");
		Measure(argc,argv);
		if (platform::mobile) SDL_Log("BENCH DONE");
		return 0;
	}
	catch (const std::exception& error)
	{
		Report("BENCH ERROR %s\n",error.what());
		return 1;
	}
}
