#include "mission.hpp"

#include <algorithm>
#include <cmath>

using simplegl::Vec3;

static float Range(Vec3 a, Vec3 b)
{
	return std::hypot(a.x-b.x,a.z-b.z);
}

int Mission::Tile(Vec3 p)
{
	if (p.x < -160 || p.x >= 160 || p.z < -110 || p.z >= 110) return -1;
	return int((p.x+160)/20)+columns*int((p.z+110)/20);
}

Vec3 Mission::Center(int tile)
{
	return {float(tile%columns*20-150),0,float(tile/columns*20-100)};
}

bool Mission::Buy(int side, Vec3 p, bool preview)
{
	const int tile = Tile(p);
	if (tile < 0 || owners[unsigned(tile)] >= 0 || armies[unsigned(side)].plastik < 25) return false;
	// A team that lost its final plot can reclaim its original HQ tile.
	if (tile==Tile(map.flags[unsigned(side)].home) && std::ranges::find(owners,side)==owners.end())
	{
		if (!preview) { owners[unsigned(tile)] = side; armies[unsigned(side)].plastik -= 25; }
		return true;
	}
	for (int neighbor : {tile-1,tile+1,tile-columns,tile+columns})
	{
		if (neighbor < 0 || neighbor >= int(owners.size()) || std::abs(neighbor%columns-tile%columns)>1 ||
			owners[unsigned(neighbor)] != side) continue;
		if (preview) return true;
		owners[unsigned(tile)] = side;
		armies[unsigned(side)].plastik -= 25;
		return true;
	}
	return false;
}

unsigned Mission::GeneratorCount(Vec3 point) const
{
	const int tile = Tile(point);
	return tile<0 ? 0 : generators[unsigned(tile)];
}

bool Mission::CanBuild(int side, Vec3 p, Structure type, const SquadMember* worker) const
{
	auto& force = armies[unsigned(side)];
	const bool paid = worker && worker->work;
	if (!paid && force.plastik < Cost(type)) return false;
	// The plot containing the center owns the generator, even across a seam.
	if (type==Structure::Generator && GeneratorCount(p)>=generatorLimit) return false;
	const bool factory = type>=Structure::Garage;
	const float radius = type>=Structure::Barracks ? 6.f : factory ? 5.f : 2.f;
	const auto id = SiteType(type);
	if (factory && force.sites[unsigned(id)].built) return false;
	// The exit faces the center of the table, clear of the foundation.
	const float direction = p.x<0 ? 1.f : -1.f;
	const auto yard = p+Vec3{14*direction,0,0};
	if (factory && (Tile(yard)<0 || tracks.blocked[unsigned(tracks.Index(yard))])) return false;
	for (float x : {-radius,0.f,radius}) for (float z : {-radius,0.f,radius})
	{
		const auto at = p+Vec3{x,0,z};
		const int tile = Tile(at);
		if (tile < 0 || owners[unsigned(tile)] != side || map.navigation.blocked[unsigned(map.navigation.Index(at))]) return false;
	}
	for (auto& flag : map.flags)
		if (Range(flag.home,p)<radius+5) return false;
	for (auto& army : armies)
		for (unsigned i=0;i<army.sites.size();++i)
		{
			auto& site = army.sites[i];
			if (!site.built) continue;
			if (Range(site.point,p)<radius+6 || Range(site.yard,p)<radius+4) return false;
			if (factory && (Range(site.point,yard)<13 || Range(site.yard,yard)<16)) return false;
		}
	for (auto& plant : buildings)
	{
		if (!plant.health) continue;
		if (Range(plant.point,p)<radius+plant.Radius()+2 || (factory && Range(plant.point,yard)<10)) return false;
	}
	for (int i=0; i<int(roster.size()); ++i)
		if (&roster[unsigned(i)]!=worker && roster[unsigned(i)].Alive() && Range(Position(i),p)<radius+1) return false;
	for (auto& body : map.tanks)
	{
		const auto& path = body.actor->patrol;
		const float gap = body.actor->spec.clearance+radius+1;
		if (body.actor->armor && path.position.y<4 && Range(path.position,p)<gap) return false;
	}
	unsigned pending = 0;
	for (const auto& other : roster)
	{
		if (&other==worker || !other.work) continue;
		const auto& job = *other.work;
		if (Range(p,job.point)<radius+(job.type>=Structure::Garage ? 8 : 4)) return false;
		if (job.type!=type || int(other.soldier->team)!=side) continue;
		if (factory) return false;
		if (Tile(p)==Tile(job.point)) ++pending;
	}
	return type!=Structure::Generator || GeneratorCount(p)+pending<generatorLimit;
}

SquadMember* Mission::Builder(unsigned side, std::optional<unsigned> mask)
{
	for (unsigned i=side*squad; i<(side+1)*squad; ++i)
	{
		auto& u = roster[i];
		const bool chosen = mask ? (*mask & (1u<<(i%squad)))!=0 : !Human(side) || u.selected;
		if (chosen && u.Alive() && u.tank && u.tank->Builder() && !u.work && !u.pilot)
			return &u;
	}
	return nullptr;
}

bool Mission::Build(int side, Vec3 p, Structure type, bool preview, std::optional<unsigned> mask)
{
	auto* worker = Builder(unsigned(side),mask);
	if (!worker || !CanBuild(side,p,type,worker)) return false;
	// Work from the edge. Check connectivity once on confirmation, not every frame.
	const float reach = type>=Structure::Garage ? 12.f : 7.f;
	const auto start = worker->Position();
	Vec3 approach{};
	float shortest = 1e6f;
	for (Vec3 direction : {Vec3{1,0,0},Vec3{-1,0,0},Vec3{0,0,1},Vec3{0,0,-1}})
	{
		const auto cell = tracks.Index(p+direction*reach);
		const auto at = tracks.Position(cell);
		if (tracks.blocked[unsigned(cell)] || Range(at,p)<reach-1.5f) continue;
		if (!preview && tracks.Distances(cell)[unsigned(tracks.Index(start))]>10000) continue;
		if (Range(start,at)<shortest) { approach = at; shortest = Range(start,at); }
	}
	if (shortest==1e6f) return false;
	if (preview) return true;
	armies[unsigned(side)].plastik -= Cost(type);
	worker->work = Construction{type,p};
	worker->order = {approach};
	worker->tank->patrol.target = start;
	return true;
}

void Mission::CancelWork(SquadMember& member)
{
	if (!member.work) return;
	armies[unsigned(member.soldier->team)].plastik += Cost(member.work->type);
	member.work.reset();
	if (member.soldier->team==Team(Side())) Notify("Construction cancelled   /   PLASTIK returned");
}

void Mission::Work(SquadMember& member, float dt)
{
	auto& job = *member.work;
	const auto side = unsigned(member.soldier->team);
	if (owners[unsigned(Tile(job.point))]!=int(side)) { CancelWork(member); return; }
	if (Range(member.Position(),member.order.goal)>1.1f) return;
	job.elapsed += dt;
	if (job.elapsed<job.Duration()) return;
	if (!CanBuild(int(side),job.point,job.type,&member)) { CancelWork(member); return; }
	Construct(side,job.type,job.point);
	member.work.reset();
	RefreshRoutes();
	if (side==Side()) Notify("Construction complete");
}

void Mission::Construct(unsigned side, Structure type, Vec3 p)
{
	auto& force = armies[side];
	auto& building = buildings.emplace_back(p,int(side),type);
	building.health = building.MaxHealth();
	const float h = building.Height()/2, r = building.Radius();
	building.body = map.physics.add_kinematic_box(p+Vec3{0,h,0},{r,h,r});
	if (type==Structure::Generator)
	{
		++generators[unsigned(Tile(p))];
		++force.plants;
	}
	if (!building.Production()) return;
	auto& site = force.Site(SiteType(type));
	site.built = true;
	site.building = buildings.size()-1;
	site.point = p;
	const float direction = p.x<0 ? 1.f : -1.f;
	site.yard = p+Vec3{14*direction,0,0};
	site.rally = site.yard+Vec3{19*direction,0,0};
	if (type==Structure::Barracks)
	{
		// Move reserve and recovery positions with the new barracks.
		for (unsigned slot=0;slot<squad;++slot)
		{
			const float lane = slot==0 ? -10.f : slot==1 ? -1.f : slot==2 ? 8.f : -7.f+2.f*float((slot-3)%7);
			map.units[side*squad+slot]->spawn = p+Vec3{direction*(slot>=10 ? 10.f : 8.f),.05f,
				p.z<0 ? -lane : lane};
		}
		for (auto& player : pilots)
			if (player->controlled>=0 && player->team==Team(side))
				player->spawn = roster[unsigned(player->controlled)].soldier->spawn;
	}
}

// Start with terrain only. Removing one building must preserve overlapping clearances.
void Mission::RefreshRoutes()
{
	map.navigation.blocked = terrainCells;
	tracks.blocked = vehicleCells;
	for (const auto& building : buildings)
	{
		if (!building.health) continue;
		const float radius = building.Radius()+.9f;
		const int center = tracks.Index(building.point);
		const int span = int(std::ceil((radius+4)/tracks.step));
		for (int z=-span; z<=span; ++z)
			for (int x=-span; x<=span; ++x)
			{
				const unsigned cell = unsigned(center+x+z*tracks.width);
				if (cell>=tracks.blocked.size()) continue;
				const auto offset = tracks.Position(int(cell))-building.point;
				const float d = std::max(std::abs(offset.x),std::abs(offset.z));
				if (d<radius) map.navigation.blocked[cell]=1;
				if (d<radius+4) tracks.blocked[cell]=1;
			}
	}
	map.navigation.fields.clear();
	tracks.fields.clear();
	for (auto& army : armies)
		for (auto& site : army.sites)
			if (site.built) site.rally = Ground(site.rally,true);
}

void Mission::DamageBuilding(std::size_t index, int damage)
{
	auto& b = buildings[index];
	if (!b.health) return;
	b.health = std::max(0,b.health-damage);
	if (b.health) return;
	auto& force = armies[unsigned(b.side)];
	map.physics.remove_kinematic_box(b.body);
	map.Shatter(b.point,Team(b.side),b.type,ticks);
	const int tile = Tile(b.point);
	if (b.type==Structure::Generator)
	{
		--force.plants;
		--generators[unsigned(tile)];
	}
	if (b.Production())
	{
		auto& site = force.Site(SiteType(b.type));
		for (const auto& order : site.queue) force.plastik += order.Cost();
		site = {};
	}
	const bool empty = std::ranges::none_of(buildings,[tile](const Building& other) {
		return other.health && Tile(other.point)==tile;
	});
	if (empty) owners[unsigned(tile)] = -1;
	RefreshRoutes();
	if (unsigned(b.side)==Side()) Notify(empty ? "Building lost   /   Plot now neutral" : "Building lost");
}

void Mission::Strike(Team attacker, std::optional<std::size_t> body, Vec3 hit, int damage, float blast)
{
	for (std::size_t i=0;i<buildings.size();++i)
	{
		const auto& b = buildings[i];
		if (!b.health || Team(b.side)==attacker) continue;
		if (body==b.body) { DamageBuilding(i,damage); continue; }
		if (blast<2) continue;
		// Measure splash from the nearest wall, not the center of a large factory.
		const auto local = hit-b.point;
		const float r = b.Radius();
		const Vec3 delta = Vec3{std::clamp(local.x,-r,r),std::clamp(local.y,0.f,b.Height()),std::clamp(local.z,-r,r)}-local;
		const float d2 = simplegl::dot(delta,delta);
		if (d2>blast*blast) continue;
		std::optional<std::size_t> blocker;
		if (d2>.001f && map.physics.cast_ray(hit,delta,&blocker) && blocker!=b.body) continue;
		DamageBuilding(i,6);
	}
}

void Mission::Rebuild(unsigned side)
{
	auto& force = armies[side];
	auto& hq = force.Site(Facility::HQ);
	if (hq.built && !force.builders && hq.queue.empty())
	{
		Purchase(int(side),VehicleKind::Bulldozer,hq.rally);
		return;
	}
	if (!Builder(side)) return;
	const auto home = map.flags[side].home;
	const auto type = !hq.built ? Structure::HQ : !force.sites[0].built ? Structure::Barracks :
		!force.plants ? Structure::Generator : Structure::Depot;
	if (type==Structure::Depot) return;
	const auto preferred = type==Structure::HQ ? Map::Headquarters(Team(side)) :
		type==Structure::Barracks ? Vec3{home.x<0 ? -127.f : 127.f,0,home.z<0 ? -99.f : 99.f} :
		Vec3{home.x<0 ? -152.f : 152.f,0,home.z<0 ? -100.f : 100.f};
	if (owners[unsigned(Tile(preferred))]<0) Buy(int(side),preferred);
	if (std::ranges::find(owners,int(side))==owners.end()) Buy(int(side),home);
	if (Build(int(side),preferred,type)) return;
	for (int tile=0;tile<int(owners.size());++tile)
		if (owners[unsigned(tile)]==int(side) && Build(int(side),Center(tile),type)) return;
}
