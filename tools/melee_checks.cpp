// Use the real infantry, barriers, fog and 60 Hz mission. Keep the four
// commanders idle so they can't build an extra supply route during the test.
#include "game.hpp"
#include "plastik.hpp"
#include <SDL3/SDL.h>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string_view>

using simplegl::Vec3;
static constexpr int tanBase = Mission::teamSize;

static void Step(Game& game, int ticks)
{
	for (int i=0;i<ticks;++i) game.MissionStep(1.f/60);
}

static void Stand(Mission& m, int index, Vec3 point)
{
	auto& member = m.roster[unsigned(index)];
	point = m.map.yard.Surface(point);
	member.Actor().character.respawn(point);
	member.soldier->brain = {};
	member.order = {point};
}

static void Contact(Game& game)
{
	auto& m = game.mission;
	Stand(m,0,{0,0,106});
	Stand(m,tanBase,{0,0,104.75f});
	auto& target = m.roster[tanBase].Actor();
	auto& player = m.Local();
	game.Execute(0,{Action::Take,0});
	assert(player.controlled==0);
	player.yaw = 0;
	const int hp = target.health;
	player.rounds = 1;
	game.Execute(0,{Action::Reload});
	assert(player.reload>0 && player.magazines==3);
	const auto pending = player.reload;
	game.Execute(0,{Action::Melee});
	Step(game,Swing::contact-1);
	assert(!player.swing.Ready() && !player.swing.hit && target.health==hp && player.reload==pending);
	assert(!m.BeginSwing(0));
	game.Execute(0,{Action::Shoot});
	Step(game,1);
	assert(target.health==hp-2 && player.swing.hit && !player.rounds && player.reload==pending);
	Step(game,Swing::interval-Swing::contact);
	assert(player.swing.Ready() && target.health==hp-2 && player.reload<pending);
	// Leaving reach, turning away or attacking a teammate must miss.
	assert(m.BeginSwing(0));
	Stand(m,tanBase,{0,0,101});
	Step(game,Swing::interval);
	assert(target.health==hp-2);
	Stand(m,tanBase,{0,0,107.25f});
	assert(m.BeginSwing(0));
	Step(game,Swing::interval+60);
	assert(target.health==hp-2 && player.rounds==Spec(player.equipped_weapon).capacity && player.magazines==3);
	// Releasing control does not duplicate or cancel a pending strike.
	Stand(m,tanBase,{0,0,104.75f});
	assert(m.BeginSwing(0));
	Step(game,6);
	game.Execute(0,{Action::Release});
	Step(game,Swing::contact-6);
	assert(target.health==hp-4 && m.roster[0].soldier->swing.hit);
	Step(game,Swing::interval);
	assert(!m.swinging[0] && !m.BeginSwing(3) && !m.BeginSwing(-1));
	Stand(m,tanBase,{0,0,84});
	Stand(m,1,{0,0,104.75f});
	m.UpdateVision();
	assert(m.BeginSwing(0));
	Step(game,Swing::interval);
	assert(m.roster[1].Actor().health==4);
	std::puts("Melee contact, whiffs, reload, friendly fire and transfer passed.");
}

static void CloseControls(Game& game)
{
	auto& m = game.mission;
	Stand(m,0,{0,0,106});
	Stand(m,tanBase,{0,0,104.8f});
	game.Execute(0,{Action::Take,0});
	auto& player = m.Local();
	auto& rival = m.roster[tanBase].Actor();
	const auto hp = rival.health;
	player.Equip(Weapon::Auto);
	player.rounds = player.magazines = 0;
	// Running out during a burst is different from clicking once dry.
	game.Execute(0,{Action::Input,Player::Fire});
	Step(game,10);
	assert(player.swing.Ready() && game.shot_effects.projectiles.empty());
	game.Execute(0,{Action::Input,0,-1,{},0,1.25f});
	game.Execute(0,{Action::Shoot});
	Step(game,1);
	assert(player.swing.Busy());
	Step(game,Swing::interval);
	assert(rival.health==hp && player.swing.Ready());
	game.Execute(0,{Action::Input,0});
	game.Execute(0,{Action::Shoot});
	Step(game,Swing::contact+1);
	assert(player.swing.hit && rival.health==hp-2 && !player.rounds && !player.magazines);
	Step(game,Swing::interval-Swing::contact);
	player.Equip(Weapon::None);
	game.Execute(0,{Action::Shoot});
	Step(game,Swing::interval+1);
	assert(rival.health==hp-4 && player.swing.Ready());
	// V repeats, including with a loaded weapon. Left click still fires
	// a real projectile when the soldier has ammunition.
	player.Equip(Weapon::Rifle);
	const int rounds = player.rounds;
	game.Execute(0,{Action::Input,Player::Melee});
	Step(game,2*Swing::interval);
	game.Execute(0,{Action::Input,0});
	assert(rival.health==hp-8 && player.rounds==rounds);
	Step(game,1);
	game.Execute(0,{Action::Shoot});
	Step(game,1);
	assert(player.rounds==rounds-1 && game.shot_effects.projectiles.size()==1);
	game.Execute(0,{Action::Release});
	game.Execute(0,{Action::Take,3});
	assert(player.mounted && player.controlled==3);
	game.Execute(0,{Action::Melee});
	Step(game,2);
	assert(player.swing.Ready() && !m.swinging[0]);
	std::puts("Dry and unarmed clicks, vertical aim, held V, firearm and vehicle controls passed.");
}

static void MeleeFeedback(Game& game)
{
	// Mix an actual attack at 48 kHz, in 60 Hz steps. No playback device.
	simplegl::AudioEngine mixer({.device=false});
	auto& bank = game.battlefield;
	bank.Load(mixer,game.session.assets.sound);
	auto& m = game.mission;
	auto& effects = game.shot_effects;
	Stand(m,0,{0,0,106});
	Stand(m,tanBase,{0,0,104.75f});
	game.Execute(0,{Action::Take,0});
	auto& player = m.Local();
	player.yaw = 0;
	const auto count = [&](Soundscape::Cue cue) {
		const auto& clip = bank.clips[cue];
		return clip.next_clear+clip.next_muffled;
	};
	auto attack = [&] {
		assert(m.BeginSwing(0));
		float peak = 0;
		std::array<float,1600> samples;
		for (int i=1;i<=Swing::interval;++i)
		{
			Step(game,1);
			mixer.render(samples);
			for (const float sample : samples)
			{
				assert(std::isfinite(sample));
				peak = std::max(peak,std::abs(sample));
			}
			if (m.ticks<=Swing::interval)
			{
				assert(count(Soundscape::Swish)==unsigned(i>=Swing::contact-7));
				assert(count(Soundscape::Thud)==unsigned(i>=Swing::contact));
				assert(m.blows.size()==unsigned(i==Swing::contact));
				if (i==Swing::contact)
				{
					assert(effects.nextClash==1 && effects.clashes[0].team==Team::Tan);
					assert(effects.clashes[0].point==m.blows[0].point);
					assert(m.roster[tanBase].Actor().animation.hitAt==double(i)/60);
				}
			}
		}
		assert(std::ranges::none_of(effects.clashes,[](auto c) { return c.life>0; }));
		return peak;
	};
	const float solid = attack();
	Stand(m,tanBase,{0,0,85});
	const float air = attack();
	assert(air>.001f && solid>air && solid<1 && effects.nextClash==1);
	assert(count(Soundscape::Swish)==2 && count(Soundscape::Thud)==1);
	m.Construct(1,Structure::WirePost,{2,0,98});
	Stand(m,0,{2,0,99.65f});
	const float firstKnock = attack();
	const float secondKnock = attack();
	assert(firstKnock>air && secondKnock>air && firstKnock<1 && secondKnock<1);
	assert(count(Soundscape::Clack)==1 && count(Soundscape::Knock)==1 && effects.nextClash==3);
	assert(m.buildings.back().health==16);
	std::printf("Melee peaks, swing %.3f body %.3f barricade %.3f / %.3f. Contact timing passed.\n",
		air,solid,firstKnock,secondKnock);
}

static void KnifeEdge(Game& game)
{
	auto& m = game.mission;
	Stand(m,1,{0,0,106});
	Stand(m,tanBase+1,{0,0,104.75f});
	auto& a = *m.roster[1].soldier;
	auto& b = *m.roster[tanBase+1].soldier;
	b.rounds = b.magazines = 0;
	a.heading = b.heading = 0;
	m.UpdateVision();
	m.Act(1);
	m.Act(tanBase+1);
	assert(a.swing.Busy() && b.swing.Busy() && m.map.shots.empty());
	Step(game,Swing::contact);
	assert(a.health==2 && b.health==2 && a.rounds==ArmyMen::capacity && !b.rounds);
	Step(game,Swing::interval-Swing::contact);
	assert(a.swing.Ready() && b.swing.Ready());
	Plastik balance(m);
	assert(m.BeginSwing(1) && m.BeginSwing(tanBase+1));
	Step(game,Swing::contact);
	assert(!m.roster[1].Alive() && !m.roster[tanBase+1].Alive());
	assert(m.armies[0].kills==1 && m.armies[1].kills==1);
	balance.Check(m);
	Step(game,2);
	assert(!m.swinging[0] && !m.swinging[1]);
	std::puts("Loaded and dry close combat, simultaneous KOs and material passed.");
}

static void StepIn(Game& game)
{
	auto& m = game.mission;
	const Vec3 start{0,0,106};
	// Keep the other Grunt from shooting the target during the wind-up.
	m.roster[2].Actor().rounds = m.roster[2].Actor().magazines = 0;
	Stand(m,1,start);
	Stand(m,tanBase,{0,0,103.88f});
	auto& guard = m.roster[1];
	auto& a = guard.Actor();
	auto& b = m.roster[tanBase].Actor();
	const auto hp = b.health;
	m.UpdateVision();
	m.Act(1);
	assert(a.swing.Busy() && a.motion==Motion::Walking);
	Step(game,Swing::contact-1);
	assert(b.health==hp && a.rounds==ArmyMen::capacity && m.map.shots.empty());
	Step(game,1);
	const auto foot = guard.Position();
	assert(start.z-foot.z>.57f && start.z-foot.z<.7f);
	assert(b.health==hp-2 && a.swing.hit && a.motion==Motion::Standing);
	assert(a.rounds==ArmyMen::capacity && guard.order.goal.z==start.z);
	// A fast escape during wind-up misses. The short step ends at
	// contact even when the opponent is no longer in front of us.
	Stand(m,tanBase,{0,0,60});
	Step(game,Swing::interval-Swing::contact);
	Stand(m,1,start);
	Stand(m,tanBase,{0,0,104});
	m.UpdateVision();
	m.Act(1);
	assert(a.swing.Busy());
	Step(game,8);
	Stand(m,tanBase,{0,0,100});
	Step(game,Swing::contact-8);
	assert(!a.swing.hit && b.health==hp-2 && guard.Position().z>105.30f);
	assert(guard.soldier->brain.velocity==Vec3{});
	Stand(m,tanBase,{0,0,60});
	Step(game,Swing::interval-Swing::contact);
	// Hold still allows close defense but never walks the guard off post.
	Stand(m,1,start);
	Stand(m,tanBase,{0,0,104});
	guard.order.hold = true;
	a.rounds = a.magazines = 0;
	m.UpdateVision();
	Step(game,30);
	assert(a.swing.Ready() && guard.Position().z==start.z);
	Stand(m,tanBase,{0,0,104.7f});
	Step(game,Swing::contact+6);
	assert(a.swing.hit && guard.Position().z==start.z && b.health==hp-4);
	// Two opponents meeting in the middle need just one short step.
	Stand(m,tanBase,{0,0,60});
	Step(game,Swing::interval);
	Stand(m,1,{-22,0,106});
	Stand(m,tanBase+1,{-22,0,104});
	auto& enemy = m.roster[tanBase+1];
	m.UpdateVision();
	m.Act(1);
	m.Act(tanBase+1);
	assert(a.swing.Busy() && enemy.Actor().swing.Busy());
	Step(game,Swing::contact);
	const float gap = guard.Position().z-enemy.Position().z;
	assert(gap>1.25f && gap<=Swing::reach && a.swing.hit && enemy.Actor().swing.hit);
	std::puts("One-step melee approach, dodge, hold and physical reach passed.");
}

static void CutWire(Game& game)
{
	auto& m = game.mission;
	for (auto& body : m.map.tanks) body.actor->haul.automatic = false;
	const auto first = m.buildings.size();
	for (float z : {142.f,158.f})
		for (float x : {-70.f,-54.f}) m.Construct(1,Structure::WirePost,{x,0,z});
	assert(m.wires.size()==4);
	auto& soldier = m.roster[1];
	auto& actor = soldier.Actor();
	const auto weak = first+3;
	Stand(m,1,{-66,0,147});
	actor.rounds = actor.magazines = 0;
	m.Construct(0,Structure::AmmoTent,{-30,0,154});
	m.RefreshRoutes();
	Plastik balance(m);
	m.DamageBuilding(weak,6);
	const auto guard = soldier.order.goal;
	m.UpdateVision();
	m.Act(1);
	assert(!soldier.ammoGoal && soldier.breach.barrier==int(weak));
	int hits = 0;
	for (int i=0;i<1600 && !actor.rounds;++i)
	{
		const int hp = m.buildings[weak].health;
		Step(game,1);
		if (hp!=m.buildings[weak].health)
		{
			assert(hp-m.buildings[weak].health==2);
			++hits;
			balance.Check(m);
		}
		assert(soldier.order.goal==guard);
	}
	assert(hits==7 && !m.buildings[weak].health && m.wires.size()==2);
	assert(actor.rounds==actor.capacity && !soldier.breach.retry);
	for (auto id=first;id<weak;++id) assert(m.buildings[id].health==20);
	Step(game,950);
	assert(!soldier.ammoGoal && std::abs(soldier.Position().x-guard.x)<1.5f);
	balance.Check(m);
	std::puts("Trapped dry soldier broke the weak post, rearmed and returned to guard.");
}

static void Pockets(Game& game)
{
	auto& m = game.mission;
	// One free infantry node between four corner stacks, a small yard
	// with equal-cost corners and sides, and a diagonal wire enclosure.
	const Vec3 narrow{-80,0,-152}, square{-42,0,-150}, diamond{62,0,-150};
	for (float x : {-2.f,2.f}) for (float z : {-2.f,2.f})
		m.Construct(1,Structure::Wall,narrow+Vec3{x,0,z});
	for (auto d : WallGrid::step) m.Construct(1,Structure::Wall,square+d*4);
	for (int i=0;i<8;i+=2) m.Construct(1,Structure::WirePost,diamond+WallGrid::step[unsigned(i)]*8);
	m.RefreshRoutes();
	const auto green = Access(Team::Green);
	assert(!m.map.navigation.Blocked(unsigned(m.map.navigation.Index(narrow)),green));
	assert(m.tracks.Blocked(unsigned(m.tracks.Index(narrow)),green) && m.wires.size()==4);
	auto& lone = m.roster[1];
	auto& guard = m.roster[2];
	Stand(m,1,narrow);
	Stand(m,2,square);
	for (auto* member : {&lone,&guard})
	{
		member->Actor().rounds = member->Actor().magazines = 0;
		member->order.goal.x += 20;
	}
	std::array<SquadMember*,4> squad;
	for (unsigned i=0;i<squad.size();++i)
	{
		const auto p = diamond+WallGrid::step[2*i];
		auto* member = m.Deploy(0,{},p,p+Vec3{0,0,-22});
		assert(member);
		member->Actor().rounds = member->Actor().magazines = 0;
		squad[i] = member;
	}
	m.UpdateVision();
	Plastik balance(m);
	Step(game,12);
	assert(lone.breach.barrier>=0 && guard.breach.barrier>=0);
	const auto opening = m.buildings[unsigned(guard.breach.barrier)].point-square;
	assert(!opening.x || !opening.z);
	int hits = 0;
	for (int i=0;i<1700;++i)
	{
		Step(game,1);
		hits += int(m.blows.size());
	}
	// One hole is enough. A squadmate still winding up must not keep
	// battering a second post once the original move is reachable.
	assert(lone.Position().x>narrow.x+17 && guard.Position().x>square.x+17);
	for (auto* member : squad)
		assert(!member->Actor().rounds && member->Position().z<diamond.z-18);
	assert(m.wires.size()==2 && hits<2*16+4*10);
	balance.Check(m);
	std::puts("Narrow, straight and diagonal squad escapes passed.");
}

static void Layers(Game& game)
{
	auto& m = game.mission;
	// A solid three-row wall and a wire fence inside a separate wall.
	// None of the sections facing the soldiers leads directly to supplies.
	const Vec3 yard{2,0,98}, cage{-78,0,98};
	for (float x=-12;x<=12;x+=4)
	for (float z=-12;z<=12;z+=4)
	{
		const auto offset = Vec3{x,0,z};
		if (x || z) m.Place(1,Structure::Wall,yard+offset,0);
		if (std::max(std::abs(x),std::abs(z))==12) m.Place(1,Structure::Wall,cage+offset,0);
		if (std::abs(x)==4 && std::abs(z)==4) m.Place(1,Structure::WirePost,cage+offset,0);
	}
	m.Construct(0,Structure::AmmoTent,{-38,0,102});
	Stand(m,1,yard);
	Stand(m,2,cage);
	for (unsigned i : {1u,2u})
	{
		auto& unit = *m.roster[i].soldier;
		unit.rounds = unit.magazines = 0;
		unit.heading = 0;
	}
	m.RefreshRoutes();
	m.UpdateVision();
	Plastik balance(m);
	int hits[3]{};
	for (int i=0;i<5000;++i)
	{
		Step(game,1);
		for (auto hit : m.blows)
		{
			assert(hit.source==1 || hit.source==2);
			++hits[hit.source];
		}
		if (m.roster[1].Actor().rounds && m.roster[2].Actor().rounds) break;
	}
	assert(hits[1]==3*16 && hits[2]==10+16);
	assert(m.roster[1].Actor().rounds && m.roster[2].Actor().rounds);
	balance.Check(m);
	std::puts("Trapped soldiers cut one opening per layer and rearmed.");
}

static void BashGate(Game& game)
{
	auto& m = game.mission;
	Stand(m,1,{2,0,93});
	auto& soldier = m.roster[1];
	auto& unit = soldier.Actor();
	unit.rounds = unit.magazines = 0;
	const auto first = m.buildings.size();
	for (int x=-6;x<=10;x+=4) m.Construct(1,Structure::Wall,{float(x),0,102});
	m.Construct(1,Structure::Door,{2,0,102});
	m.RefreshRoutes();
	auto& gate = m.buildings[first+2];
	assert(gate.door && gate.health==125);
	soldier.order.structure = int(first)+2;
	m.UpdateVision();
	Plastik balance(m);
	int hits = 0;
	for (int i=0;i<2000 && gate.health;++i)
	{
		const int hp = gate.health;
		Step(game,1);
		if (hp!=gate.health)
		{
			assert(hp-gate.health==5);
			++hits;
		}
	}
	assert(hits==25 && !gate.health);
	soldier.order.structure = int(first);
	Step(game,1500);
	assert(!m.buildings[first].health);
	balance.Check(m);
	std::puts("Dry attack orders opened the solid gate in 25 blows and broke the wall.");
}

// A thin strand is transparent to bullets but still separates the troops.
// An ordinary building and a friendly barrier are both ineligible.
static void Brawl(Game& game)
{
	auto& m = game.mission;
	const auto post = m.buildings.size();
	m.Construct(1,Structure::WirePost,{-6,0,106});
	m.Construct(1,Structure::WirePost,{10,0,106});
	m.Construct(1,Structure::Clinic,{10,0,94});
	m.Construct(0,Structure::Wall,{-6,0,94});
	m.RefreshRoutes();
	assert(m.wires.size()==1);
	Stand(m,0,{0,0,106.65f});
	Stand(m,tanBase,{0,0,105.35f});
	game.Execute(0,{Action::Take,0});
	auto& player = m.Local();
	player.yaw = 0;
	const auto miss = [&] {
		assert(m.BeginSwing(0));
		Step(game,Swing::contact);
		assert(!player.swing.hit);
		Step(game,Swing::interval-Swing::contact);
	};
	miss();
	assert(m.roster[tanBase].Actor().health==Spec(Rank::Sarge).health);
	for (auto& b : m.buildings)
	{
		if (b.type!=Structure::Clinic && b.type!=Structure::Wall) continue;
		Stand(m,0,b.point+Vec3{0,0,b.type==Structure::Wall ? 1.4f : b.Radius()+.5f});
		miss();
		assert(b.health==b.MaxHealth());
	}
	// Removing the link exposes the target again. Neither the victim nor
	// the shooter was allowed a free hit through it.
	m.DamageBuilding(post,999);
	assert(m.wires.empty());
	Stand(m,0,{0,0,106.65f});
	player.glue.ticks = Glue::duration;
	assert(!m.BeginSwing(0));
	player.glue = {};
	assert(m.BeginSwing(0));
	Step(game,Swing::contact);
	assert(player.swing.hit && m.roster[tanBase].Actor().health==Spec(Rank::Sarge).health-2);
	std::puts("Melee respects wire, team ownership, protected buildings and glue.");
}

static void Disengage(Game& game)
{
	auto& m = game.mission;
	const auto first = m.buildings.size();
	for (float z : {90.f,106.f})
		for (float x : {-6.f,10.f}) m.Construct(1,Structure::WirePost,{x,0,z});
	Stand(m,1,{2,0,98});
	auto& member = m.roster[1];
	auto& actor = member.Actor();
	actor.rounds = actor.magazines = 0;
	m.UpdateVision();
	m.Act(1);
	assert(!member.ServiceGoal() && member.breach.barrier>=0);
	const auto target = unsigned(member.breach.barrier);
	assert(game.OrderTarget(member)==m.buildings[target].point);
	// A squadmate makes a different opening while the swing winds up.
	for (int i=0;i<600 && !actor.swing.Busy();++i) Step(game,1);
	assert(actor.swing.Busy());
	m.DamageBuilding(first+(target==first),1000);
	Step(game,180);
	assert(member.breach.barrier<0 && actor.swing.Ready() && m.buildings[target].health==20);
	// The same enclosure on our own team needs no opening.
	const Vec3 hub{42,0,98};
	for (float z : {-8.f,8.f}) for (float x : {-8.f,8.f})
		m.Construct(0,Structure::WirePost,hub+Vec3{x,0,z});
	Stand(m,1,hub);
	m.UpdateVision();
	Step(game,90);
	assert(member.breach.barrier<0 && actor.swing.Ready());
	std::puts("Dry exit without a tent, alternative opening and friendly wire passed.");
}

// Validate the actual meshes, first-person view and world pose, including
// the operator, detector, paratrooper and every one of Sarge's loadouts.
static void MeleeRigs(Game& game)
{
	using namespace simplegl;
	auto& m = game.mission;
	Stand(m,0,{0,0,106});
	game.Execute(0,{Action::Take,0});
	auto& player = m.Local();
	const auto& model = game.map.soldier;
	auto& renderer = game.renderer;
	const auto size = renderer.framebuffer_size();
	const float aspect = float(size.width)/float(size.height);
	const Vec3 eye{2.5f,1.3f,-.5f};
	const auto vp = perspective(.95f,aspect,.05f,7)*look_at(eye,{0,1,-.25f});
	const PhongLighting light{.ambient=.8f};
	const auto picture = [&](bool direct, int age, Motion motion, bool second=false) {
		player.swing = {.age=age,.second=second};
		player.motion = motion;
		player.animation = {.current=motion};
		renderer.begin({0,0,0});
		if (direct) player.DrawFirstPerson(model,renderer,game.scene,aspect,false);
		else player.animation.Draw({game.scene,vp,eye,light,1,{},10},model,{},TeamColor(player.team),
			player.equipped_weapon,motion,player.rank,10,SoldierAnimation::View::World,player.swing);
		std::vector<Color> pixels(std::size_t(size.width)*size.height);
		renderer.read_pixels(pixels);
		renderer.end();
		return pixels;
	};
	const auto check = [&](Rank rank, Weapon weapon) {
		player.rank = rank;
		player.equipped_weapon = weapon;
		const auto& kit = model.uniforms[SoldierModel::Equipment(rank,weapon)];
		for (bool second : {false,true})
		{
			const auto& action = kit.Strike(weapon,second);
			assert(action.joint_count==kit.rest.joint_count && std::abs(action.duration-.7f)<.001f);
			for (const auto& frame : action.frames)
				for (float value : frame.values) assert(std::isfinite(value));
		}
		for (const bool direct : {false,true})
		{
			const auto rest = picture(direct,Swing::interval,Motion::Standing);
			const auto windup = picture(direct,10,Motion::Standing);
			const auto impact = picture(direct,Swing::contact,Motion::Standing);
			const auto second = picture(direct,Swing::contact,Motion::Standing,true);
			assert(rest!=windup && windup!=impact && impact!=rest && impact!=second && second!=rest);
			assert(std::ranges::count_if(second,[](Color c){return c.g>30;})>1000);
			assert(std::ranges::count_if(impact,[](Color c){return c.g>30;})>1000);
			assert(picture(direct,Swing::duration,Motion::Standing)==rest);
		}
		for (const auto state : {Motion::Running,Motion::Crouch,Motion::Prone})
			assert(picture(false,0,state)!=picture(false,Swing::contact,state));
	};
	for (unsigned i=0;i<std::size(infantry);++i) check(Rank(i),infantry[i].weapon);
	for (unsigned i=0;i<std::size(arsenal);++i) check(Rank::Sarge,Weapon(i));
	assert((Swing{Swing::contact,true}.Time(1)==Swing{Swing::contact+2,true}.Time(1)));
	assert((Swing{Swing::contact+2,false}.Time(1)>Swing{Swing::contact,true}.Time(1)));
	// Use the regular SDL key path, including tap and press repeat handling.
	player.motion = Motion::Standing;
	player.swing = {};
	SDL_Event press{};
	press.type = SDL_EVENT_KEY_DOWN;
	press.key.scancode = SDL_SCANCODE_V;
	assert(SDL_PushEvent(&press) && game.PollEvents());
	assert(player.swing.Busy());
	Step(game,10);
	press.key.repeat = true;
	assert(SDL_PushEvent(&press) && game.PollEvents() && player.swing.age==10);
	std::puts("Melee clips, first-person hands, world poses, hit hold and SDL input passed.");
}

bool MeleeCheck(Game& game, std::string_view name)
{
	if (name=="melee") Contact(game);
	else if (name=="closecontrols") CloseControls(game);
	else if (name=="meleesfx") MeleeFeedback(game);
	else if (name=="meleerigs") MeleeRigs(game);
	else if (name=="knifeedge") KnifeEdge(game);
	else if (name=="stepin") StepIn(game);
	else if (name=="pockets") Pockets(game);
	else if (name=="layers") Layers(game);
	else if (name=="cutwire") CutWire(game);
	else if (name=="bashgate") BashGate(game);
	else if (name=="disengage") Disengage(game);
	else if (name=="brawl") Brawl(game);
	else return false;
	return true;
}
