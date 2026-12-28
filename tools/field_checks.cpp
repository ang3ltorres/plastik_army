#include "game.hpp"
#include "plastik.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string_view>

using simplegl::Vec3;
static constexpr int tanStart = Mission::teamSize;

static void Stand(Mission& m, int index, Vec3 p)
{
	auto& member = m.roster[unsigned(index)];
	p = m.map.yard.Surface(p);
	member.Actor().character.respawn(p);
	member.soldier->brain = {};
	member.order = {p};
}

static void Advance(Game& game, int ticks)
{
	for (int i=0;i<ticks;++i) game.MissionStep(1.f/60);
}

static void DropSites(Game& game)
{
	auto& m = game.mission;
	Plastik ledger(m);
	m.ticks = FieldDrop::first-1;
	m.UpdateDrops();
	for (const auto& drop : m.drops) assert(!drop.Present(m.ticks));
	for (int wave=0;wave<12;++wave)
	{
		m.ticks = FieldDrop::first+wave*FieldDrop::interval;
		m.UpdateDrops();
		int arrivals = 0;
		for (const auto& drop : m.drops)
		{
			if (drop.arrival!=m.ticks+FieldDrop::fall) continue;
			++arrivals;
			assert(drop.Present(m.ticks) && !drop.Available(m.ticks));
			assert(!drop.Available(drop.arrival-1) && drop.Available(drop.arrival));
			assert(drop.Available(drop.arrival+FieldDrop::lifetime-1));
			assert(!drop.Present(drop.arrival+FieldDrop::lifetime));
			assert(drop.kind==Kit(wave%3));
			const auto cell = unsigned(m.tracks.Index(drop.point));
			assert(!m.tracks.blocked[cell] && !m.map.salvageBlocked[cell]);
			assert(m.map.yard.Contains(drop.point,6) && drop.point.y>=m.map.yard.waterline);
			for (const auto start : m.map.yard.homes)
				assert(std::hypot(start.x-drop.point.x,start.z-drop.point.z)>55);
			if (wave<6) std::printf("Wave %d   %-11s   %5.1f %5.1f\n",wave,Spec(drop.kind).name,drop.point.x,drop.point.z);
		}
		assert(arrivals==2);
		ledger.Check(m);
	}
}

static void Pickups(Game& game)
{
	auto& m = game.mission;
	Plastik ledger(m);
	auto& army = m.armies[0];
	auto& kits = army.supplies;
	auto& box = m.drops[0];
	const auto site = m.Ground({0,0,100},true);
	Stand(m,0,site+Vec3{1,0,0});
	Stand(m,tanStart,site-Vec3{1,0,0});
	m.ticks = 6;
	box = {site,Kit::DoubleTime,12};
	m.UpdateDrops();
	assert(!box.taken && !box.contested);
	m.ticks = 12;
	m.UpdateDrops();
	assert(!box.taken && box.contested && !kits.collected);
	Stand(m,tanStart,m.map.Home(1));
	// A barrier across a lane stops collection, even within the radius.
	Stand(m,0,site+Vec3{3.4f,0,0});
	auto& cell = m.map.navigation.blocked[unsigned(m.map.navigation.Index(site+Vec3{2,0,0}))];
	cell = 1;
	m.UpdateDrops();
	assert(!box.taken);
	cell = 0;
	m.UpdateDrops();
	assert(box.taken==12 && !box.contested && kits.collected==1);
	assert(kits.Rates(12).move==1.3f && kits.Rates(12).fire==1);
	assert(kits.Rates(12+FieldSupplies::duration-1).move==1.3f && kits.Rates(12+FieldSupplies::duration).move==1);
	m.UpdateDrops();
	assert(kits.collected==1 && m.armies[1].supplies.collected==0);
	game.Execute(0,{Action::Take,0});
	auto& player = m.Local();
	assert(player.controlled==0);
	auto& truck = *m.roster[3].tank;
	auto& hurt = m.roster[1].Actor();
	auto& enemy = m.roster[tanStart].Actor();
	hurt.health = player.health = enemy.health = truck.armor = 1;
	m.roster[1].clinicGoal = site;
	hurt.rounds = 2;
	auto& hq = m.buildings[army.Headquarters().building];
	m.DamageBuilding(army.Headquarters().building,1);
	const int hqHP = hq.health;
	box = {site,Kit::FirstAid,12};
	m.UpdateDrops();
	assert(kits.collected==2 && player.health==player.MaxHealth() && enemy.health==1);
	assert(hurt.health==hurt.MaxHealth() && hurt.rounds==2);
	assert(truck.armor==truck.spec.armor && hq.health==hqHP);
	ledger.Check(m);
	box = {site,Kit::RapidFire,12};
	m.UpdateDrops();
	player.cooldown = hurt.cooldown = truck.cooldown = 1;
	auto& rival = m.roster[tanStart+1].Actor();
	rival.cooldown = 1;
	Advance(game,30);
	for (float cooldown : {player.cooldown,hurt.cooldown,truck.cooldown}) assert(std::abs(cooldown-.325f)<.001f);
	assert(std::abs(rival.cooldown-.5f)<.001f);
	assert(!m.roster[1].clinicGoal);
	assert(player.rates.move==1.3f && hurt.rates.move==1.3f && truck.rates.move==1.3f && rival.rates.move==1);
	assert(kits.Rates(kits.rapidUntil).fire==1);
	ledger.Check(m);
}

static void Runners(Game& game)
{
	auto& m = game.mission;
	Plastik ledger(m);
	auto& army = m.armies[0];
	auto& box = m.drops[0];
	const auto site = m.Ground({0,0,100},true);
	m.ticks = 60;
	box = {site,Kit::RapidFire,60};
	m.participants = 14;
	m.commanders[0].nextThink = 2000;
	assert(!m.vision[0].Visible(site));
	m.FindRunner(0);
	assert(army.supplies.runner<0);
	Stand(m,1,site+Vec3{12,0,0});
	Stand(m,2,site+Vec3{14,0,0});
	auto& unit = m.roster[1];
	const auto original = unit.order.goal = site+Vec3{28,0,0};
	// The stale vision mask must forbid even a nearby AI soldier.
	m.FindRunner(0);
	assert(army.supplies.runner<0);
	m.UpdateVision();
	m.FindRunner(0);
	assert(army.supplies.runner==1 && m.Detour(1)==site && !m.Detour(2));
	m.SetParticipants(15);
	assert(!m.Detour(1));
	m.SetParticipants(14);
	m.FindRunner(0);
	assert(m.Detour(1)==site);
	for (int i=0;i<650 && !box.taken;++i) game.MissionStep(1.f/60);
	assert(box.taken && army.supplies.collected==1 && !m.Detour(1));
	assert(unit.order.goal==original);
	Advance(game,180);
	assert(unit.Position().x>site.x+4 && unit.order.goal==original);
	ledger.Check(m);
}

static void Signals(Game& game)
{
	auto& m = game.mission;
	auto& box = m.drops[0];
	const auto site = m.Ground({0,0,100},true);
	m.ticks = 120;
	box = {site,Kit::DoubleTime,120};
	game.strategy.center = site;
	game.strategy.zoom = game.strategy.targetZoom = 110;
	game.strategy.Clamp();
	const auto eye = game.strategy.View().eye;
	const auto vp = game.strategy.Projection(game.Width());
	const simplegl::PhongLighting flat{.ambient=1,.diffuse=0,.specular=0};
	DrawContext context{game.scene,vp,eye,flat,1,{},2};
	context.sight = &m.vision[0];
	// Opening the fog switches field picking, minimap targeting and the
	// actual GLES draw together. Scouting never leaves a stale pin.
	const auto check = [&](bool visible) {
		m.UpdateVision();
		assert(bool(game.PickKit(game.Project(site)))==visible);
		assert(bool(m.DropAt(0,site))==visible);
		game.renderer.begin({0,0,0});
		game.map.DrawKits(context,m.drops,m.ticks);
		game.renderer.end();
		assert((game.renderer.stats().triangles>0)==visible);
	};
	check(false);
	const auto start = m.roster[1].Position();
	Stand(m,1,site+Vec3{8,0,0});
	check(true);
	Stand(m,1,start);
	check(false);

	simplegl::AudioEngine mixer({.device=false});
	game.battlefield.Load(mixer,game.session.assets.sound);
	std::array<float,38400> samples;
	const auto signal = [&](unsigned side, int volume, bool replay) {
		game.session.volume.sfx = volume;
		game.ApplyVolume();
		game.multiplayer.joinTick = replay ? 1000 : 0;
		box = {site,Kit::DoubleTime,++m.ticks};
		m.Claim(box,side);
		game.PlayEvents();
		mixer.render(samples);
		float peak = 0;
		for (float value : samples)
		{
			assert(std::isfinite(value));
			peak = std::max(peak,std::abs(value));
		}
		return peak;
	};
	assert(signal(1,100,false)==0 && signal(0,100,true)==0);
	assert(signal(0,0,false)==0);
	const auto peak = signal(0,100,false);
	assert(peak>.12f && peak<.7f);
	assert(std::abs(signal(0,25,false)-peak*.25f)<.01f);
}

static void Convoy(Game& game)
{
	auto& m = game.mission;
	auto& box = m.drops[0];
	const auto site = m.Ground({0,0,100},true);
	m.ticks = 120;
	box = {site,Kit::RapidFire,120};
	for (auto& u : m.roster) u.selected = false;
	for (int i=0;i<2;++i)
	{
		const auto at = site+Vec3{20.f,0,float(i*12)};
		auto* v = m.Deploy(0,{VehicleKind::Jeep},at,at);
		assert(v && v->tank);
		v->selected = true;
	}
	m.UpdateVision();
	game.ChartOrder(game.minimap.Plot(site));
	assert(std::ranges::count_if(m.roster,[&](const auto& unit){
		return unit.selected && unit.tank && unit.order.goal==site;
	})==1);
	Plastik ledger(m);
	for (int i=0;i<480 && !box.taken;++i) game.MissionStep(1.f/60);
	assert(box.taken && m.armies[0].supplies.collected==1);
	ledger.Check(m);
}

bool FieldCheck(Game& game, std::string_view name)
{
	if (name=="drops") DropSites(game);
	else if (name=="kits") Pickups(game);
	else if (name=="kitsignals") Signals(game);
	else if (name=="kitconvoy") Convoy(game);
	else if (name=="runners") Runners(game);
	else return false;
	std::printf("Field exercise %s passed.\n",name.data());
	return true;
}
