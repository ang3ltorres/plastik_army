#include "archive.hpp"

namespace savegame
{
static void AI(Archive& a, Commander& c, unsigned teams)
{
	auto& r = c.raid;
	a(r.units,r.start,r.gather,r.end,r.next,r.strength,r.initialHealth,r.strikers,r.depot,r.rejoin);
	for (auto& post : c.posts) a(post.depot,post.units);
	a(c.rally.minimum,c.rally.until,c.rally.failures,c.rally.start,c.rally.road,
		c.watch.holdUntil,c.watch.coverUntil,c.watch.flank,c.watch.air);
	auto& t = c.contact;
	a(t.origin,t.impact,t.enemy,t.hits,t.last,t.seen,t.ready,t.until,t.next,t.source,
		t.home,t.building,t.heavy,t.direct,t.confirmed,t.directLine,t.screened,t.units);
	for (auto& guard : t.guards) a(guard.slot,guard.goal,guard.post,guard.sight,guard.vantage);
	a(c.nextThink,c.nextSquads,c.nextBuild,c.nextRecruit,c.nextVehicle,c.nextTrap,c.nextSurvey,
		c.nextOutpost,c.supplyReserve,c.infantryOrders,c.vehicleOrders,c.doctrine,c.layout);
	Require((r.start<0 || unsigned(r.start)<teams) &&
		(c.rally.road==-1 || unsigned(c.rally.road)<teams) &&
		(t.enemy==-1 || t.enemy==Commander::Contact::unknown || unsigned(t.enemy)<teams));
}

static void Pile(Archive& a, Deposit& d)
{
	a(d.scrapId,d.worth,d.origin,d.tint,d.kind);
	Require(d.scrapId<0 && d.worth>=0);
}

static void Sight(Archive& a, TeamVision& v, const Map& map)
{
	// Encode the last observed discs, not a fresh scan at load time. Scanning
	// early would reveal opponents who moved after the latest vision update.
	a.ListOf(a.reading ? v.sources : v.previous,65536,[&](Vision::Source& s) {
		a(s.x,s.z,s.radius);
		Require(unsigned(s.x)<v.width && unsigned(s.z)<v.width && unsigned(s.radius)<=v.width);
	});
	if (a.reading) v.Resolve();
	for (auto& b : v.bases)
	{
		a(b.team,b.health,b.tower);
		Require(b.team==-1 || unsigned(b.team)<v.bases.size());
	}
	a.Vector(v.scoutStops,65536);
	a.Vector(v.stock,65536);
	Require(v.stock.empty() || v.stock.size()==map.yard.resources.size());
	a.ListOf(v.salvage,1u<<18,[&](Deposit& d) { Pile(a,d); });
}

static void ShotState(Archive& a, Shot& shot, const Mission& m)
{
	a(shot.origin,shot.direction,shot.team,shot.shell,shot.weapon,shot.source.bodies,shot.source.count,
		shot.tower,shot.control,shot.targetDistance,shot.witnesses);
	Require(shot.source.count<=shot.source.bodies.size() && unsigned(shot.team)<m.armies.size());
}

static void Effects(Archive& a, Game& game)
{
	auto& e = game.shot_effects;
	const auto explosion = [&](Explosion& x) { a(x.point,x.radius,x.kind,x.source); };
	a.ListOf(game.map.shots,65536,[&](Shot& s) { ShotState(a,s,game.mission); });
	a.ListOf(game.map.explosions,65536,explosion);
	a.ListOf(e.projectiles,1u<<18,[&](ShotEffects::Projectile& p) {
		ShotState(a,p,game.mission);
		a(p.previous,p.position,p.remaining,p.age);
	});
	a(e.nextClash,e.nextMark,e.nextFlash,e.nextBurst);
	Require(e.nextClash<e.clashes.size() && e.nextMark<e.marks.size() &&
		e.nextFlash<e.flashes.size() && e.nextBurst<e.bursts.size());
	for (auto& c : e.clashes) a(c.point,c.direction,c.team,c.life,c.phase);
	for (auto& f : e.flashes) a(f.point,f.life,f.size);
	for (auto& s : e.marks) a(s.point,s.radius,s.life);
	for (auto& b : e.bursts)
	{
		explosion(b.blast);
		a(b.age,b.angle);
	}
}

// Wrecks reference an existing mesh. Bind it by its catalog position and
// capture the handful of moving parts, never the mesh, skin or textures.
static void Wrecks(Archive& a, Map& map)
{
	std::array<const TankModel*,std::size(fleet)> vehicles{&map.tank};
	for (unsigned i=1;i<vehicles.size();++i) vehicles[i] = &*map.models[i-1];
	std::vector<const BuildingModel*> buildings;
	for (auto& model : map.structures) buildings.push_back(&model);
	for (auto& model : map.upgradedHQ) buildings.push_back(&model);
	for (auto& model : map.junctions) buildings.push_back(&model);

	a.ListOf(map.remains,16384,[&](Remains& e) {
		const auto model = [&](const auto& catalog, auto& mesh) {
			int id = mesh ? int(std::ranges::find(catalog,mesh)-catalog.begin()) : -1;
			a(id);
			Require(id==-1 || unsigned(id)<catalog.size());
			if (a.reading && id>=0) mesh = catalog[unsigned(id)];
		};
		model(vehicles,e.vehicle);
		model(buildings,e.building);
		a(e.age,e.worth,e.energyCargo,e.rank,e.partCount,e.tint,e.origin);
		a.Vector(e.attachments,BuildingModel::maxJoints);
		Require(e.partCount && e.partCount<=e.transforms.size() && e.age>=0 && e.worth>=0 && e.energyCargo>=0);
		if (e.building)
		{
			Require(!e.vehicle && e.attachments.size()==e.building->attachments.size() &&
				(e.partCount==e.building->islands || (e.building->upgrade && e.partCount==e.building->islands+1)));
		}
		else if (e.vehicle) Require(e.partCount==3 && e.attachments.size()<=3);
		else Require(e.partCount==10);
		std::array<simplegl::DebrisPart,10> parts;
		auto active = std::span(parts).first(e.partCount);
		if (!a.reading) e.bodies->capture(active);
		for (unsigned i=0;i<e.partCount;++i)
		{
			auto& p = parts[i];
			a(e.transforms[i],p.pose,p.half_extent,p.velocity,p.spin,p.mass,p.parent,p.pivot,p.swing,p.twist,p.sleeping);
			a.Optional(p.frames,[&](auto& frames) {
				for (auto& frame : frames) a(frame.pivot,frame.twist_axis,frame.plane_axis);
			});
		}
		if (a.reading) e.bodies = std::make_unique<simplegl::Debris>(map.physics,active);
	});
}

void Battle(Archive& a, Game& game)
{
	auto& m = game.mission;
	auto& map = m.map;
	a(map.nextScrap,m.swinging);
	a.ListOf(map.deposits,1u<<18,[&](Deposit& d){ Pile(a,d); });
	a.ListOf(map.clumps,1u<<18,[&](FlyingClump& p) {
		a(p.previous,p.position,p.velocity,p.tint,p.size,p.spin,p.worth,p.age,p.bounced);
	});
	Wrecks(a,map);
	for (auto& bot : m.commanders) AI(a,bot,unsigned(m.armies.size()));
	for (auto& sight : m.vision) Sight(a,sight,map);
	for (auto& drop : m.drops) a(drop.point,drop.kind,drop.arrival,drop.taken,drop.contested);
	a.ListOf(m.mines,65536,[&](Mine& mine) {
		a(mine.point,mine.side,mine.seen,mine.armed,mine.kind);
		Require(mine.side<m.armies.size());
	});
	Effects(a,game);
	auto& report = game.debrief;
	a(report.interval,report.lostAt);
	Require(report.interval>0);
	a.ListOf(report.samples,512,[&](Debrief::Sample& sample) { a(sample.tick,sample.values); });
}
}
