#include "archive.hpp"

namespace savegame
{
// Corner links are historical. If a wall is destroyed the two sides of a
// breach must stay separate even if the remaining tips touch diagonally.
static void Walls(Archive& a, WallGrid& grid, unsigned teams)
{
	static_assert(sizeof(WallGrid::Cell)==3);
	a.Bytes(grid.cells.data(),grid.cells.size()*sizeof(WallGrid::Cell));
	if (!a.reading) return;
	for (unsigned i=0;i<grid.cells.size();++i)
	{
		const auto cell = grid.cells[i];
		if (!cell.owner) { Require(!cell.links); continue; }
		Require(cell.owner<=teams && std::popcount(cell.links)<=4);
		for (unsigned d=0;d<8;++d)
		{
			if (!(cell.links & (1u<<d))) continue;
			const int x = int(i)%grid.width+int(WallGrid::step[d].x);
			const int z = int(i)/grid.width+int(WallGrid::step[d].z);
			Require(x>=0 && z>=0 && x<grid.width && z<grid.width);
			const auto neighbor = grid.cells[unsigned(z*grid.width+x)];
			Require(neighbor.owner==cell.owner && (neighbor.links & (1u<<((d+4)%8))));
		}
	}
}

static void Projects(Archive& a, Mission& m, unsigned sites)
{
	a(m.nextProject);
	const auto count = a.Count(m.projects.size(),65536,sizeof(Construction));
	auto it = m.projects.begin();
	for (unsigned i=0;i<count;++i)
	{
		int id = a.reading ? 0 : it->first;
		a(id);
		Require(id>0 && id<m.nextProject && (!a.reading || !m.projects.contains(id)));
		auto& plan = a.reading ? m.projects[id] : (it++)->second;
		a(plan.type,plan.point,plan.turns,plan.progress,plan.sections,plan.side,plan.setup,plan.building,
			plan.blocker,plan.assigned,plan.missing,plan.wear,plan.doorSite.axis,plan.doorSite.sections);
		a.Vector(plan.wallPath,65536);
		Require(plan.side<m.armies.size() && plan.turns<4 && plan.sections>0 && plan.sections<=65536 &&
			(plan.sections==1 || plan.type==Structure::Wall || plan.type==Structure::WirePost) &&
			(plan.Started() && plan.type!=Structure::Door ? unsigned(plan.building)<sites : plan.building==-1) &&
			(plan.wallPath.empty() || plan.sections<=plan.wallPath.size()) &&
			plan.progress>=0 && plan.progress<=plan.Required());
		if (plan.type==Structure::Door)
		{
			Require(plan.doorSite.axis<4);
			for (auto index : plan.doorSite.sections) Require(index<sites);
		}
	}
}

static void StructureState(Archive& a, Mission& m, unsigned index, Colliders& bodies)
{
	auto& b = m.buildings[index];
	auto& lane = b.passage;
	a(b.point,b.side,b.type,b.facing,b.health,b.body,b.gun,b.nextShot,b.fireTarget,b.installedEnergy,
		b.meltUntil,b.meltUpgrade,b.project,lane.slot,lane.tick,lane.start,lane.end,lane.heading,
		b.wall,b.retrofit,b.delivered,b.deliveredEnergy,b.lastDelivery);
	Require(unsigned(b.side)<m.armies.size() && b.facing<4 && b.health>=0 && b.health<=b.MaxHealth());
	if (!b.health) return;
	Require((!b.project || m.projects.contains(b.project)) &&
		(lane.slot==-1 || unsigned(lane.slot)<m.roster.size()) && m.map.yard.Contains(b.point));
	const auto saved = b.body;
	if (b.type==Structure::Door)
	{
		if (a.reading) b.door = &m.doors[index];
		auto& door = *b.door;
		a(door.access,door.previous,door.tick,door.hold);
		Require(door.tick>=0 && door.tick<=Door::duration);
		if (a.reading)
		{
			const auto access = door.access;
			m.AddDoorCollider(b);
			bodies.Add(b.body,saved);
			bodies.Add(door.access,access);
		}
	}
	else if (a.reading)
	{
		if (b.type==Structure::Wall) Require(m.walls.Friendly(b.point,unsigned(b.side)));
		m.AddBuildingCollider(b);
		bodies.Add(b.body,saved);
	}
}

static void Army(Archive& a, Mission& m, Force& f)
{
	auto& s = f.supplies;
	a(s.speedUntil,s.rapidUntil,s.lastClaim,s.collected,s.runner,s.destination,s.deadline,
		f.plastik,f.energy,f.spentEnergy,f.kills,f.delivered,f.deliveredEnergy,f.recycled,f.trips,
		f.lastPlastikDelivery,f.eliminated,f.trained,f.mineAlert,f.deployments,f.sargeWait,
		f.strength,f.depotsBuilt,f.purchases,f.builders);
	Require(f.strength>=0 && f.strength<=Mission::teamSize);
	const unsigned count = a.Count(f.sites.size(),65536,sizeof(ProductionSite));
	Require(count>=4);
	if (a.reading) f.sites.resize(count,ProductionSite(Facility::Barracks));
	for (auto& site : f.sites)
	{
		a(site.type,site.built,site.level,site.building,site.point,site.yard,site.rally,site.rallyLeader,
			site.attackRally,site.production);
		Require(site.level>=1 && site.level<=3 && (!site.built || site.building<m.buildings.size()));
		a.ListOf(site.queue,1024,[&](Recruitment& order) {
			a(order.vehicle,order.rank,order.upgrade,order.upgradeSite,order.hqLevel);
			Require(order.hqLevel>=0 && order.hqLevel<=3);
		});
	}
	a.ListOf(f.calls,1024,[&](RadioCall& call) {
		a(call.power,call.caller,call.ready,call.launch,call.delivered,call.target,call.forward,call.drops);
		Require(call.delivered>=0 && call.delivered<=Spec(call.power).count);
	});
}

void Structures(Archive& a, Mission& m, Colliders& bodies)
{
	// Fixed yard geometry already exists in a freshly loaded map. Remove
	// spent deposits before reconstructing driving lanes and sight lines.
	const auto resources = a.Count(m.map.yard.resources.size(),65536);
	Require(resources==m.map.yard.resources.size());
	for (auto& stock : m.map.yard.resources)
	{
		a(stock.remaining);
		Require(stock.remaining>=0);
		if (a.reading && !stock.remaining) m.map.physics.remove_kinematic_box(stock.body);
	}
	Walls(a,m.walls,unsigned(m.armies.size()));
	const unsigned sites = a.Count(m.buildings.size(),1u<<18,sizeof(Building));
	Projects(a,m,sites);
	if (a.reading) m.buildings.resize(sites);
	for (unsigned i=0;i<sites;++i) StructureState(a,m,i,bodies);
	// Rebuild the two shared navigation grids once. Do this before reading
	// factory rallies so a load never snaps them to a different cell.
	if (a.reading) m.RefreshRoutes();
	a(m.map.navigation.version,m.tracks.version);
	const auto wires = a.Count(m.wires.size(),65536);
	Require(wires==m.wires.size());
	for (auto& link : m.wires)
	{
		const auto index = link.body;
		a(link.body);
		if (a.reading) bodies.Add(index,link.body);
	}
	if (a.reading)
		for (auto& b : m.buildings)
			if (b.health)
			{
				b.body = bodies.handles.at(b.body);
				if (b.door) b.door->access = bodies.handles.at(b.door->access);
			}
	for (auto& f : m.armies) Army(a,m,f);
}
}
