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
	if (p.x < -200 || p.x >= 200 || p.z < -200 || p.z >= 200) return -1;
	return int((p.x+200)/20)+columns*int((p.z+200)/20);
}

Vec3 Mission::Center(int tile)
{
	return {float(tile%columns*20-190),0,float(tile/columns*20-190)};
}

bool Mission::Buy(int side, Vec3 p, bool preview)
{
	const int tile = Tile(p);
	if (tile<0 || (std::abs(Center(tile).x)<20 && std::abs(Center(tile).z)<20) || owners[unsigned(tile)] >= 0 || armies[unsigned(side)].plastik < 25) return false;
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

unsigned Mission::DepotCount(Vec3 point) const
{
	const int tile = Tile(point);
	return tile<0 ? 0 : depots[unsigned(tile)];
}

Vec3 Snap(Vec3 point, Structure type)
{
	// Snap the lower corner, keeping even footprints on grid intersections.
	const float half = HalfFootprint(type);
	const auto axis = [half](float value, float origin) {
		return origin+half+cellSize*std::floor((value-origin-half)/cellSize+.5f);
	};
	return {axis(point.x,-200),0,axis(point.z,-200)};
}

static bool Overlap(Vec3 a, float ra, Vec3 b, float rb)
{
	return std::abs(a.x-b.x)<ra+rb && std::abs(a.z-b.z)<ra+rb;
}

bool Mission::CanBuild(int side, Vec3 point, Structure type, const SquadMember* worker, unsigned turns) const
{
	const Vec3 p = map.yard.Surface(Snap(point,type));
	const auto& force = armies[unsigned(side)];
	if (force.eliminated) return false;
	const bool paid = worker && worker->work;
	if (!paid && force.plastik < Cost(type)) return false;
	if (type==Structure::HQ)
	{
		// The summit is neutral. Several rival dozers can race to pour a
		// foundation. Only the first completed post controls the clock.
		if (!Open() || hill>=0 || p.x!=0 || p.z!=0) return false;
		return !std::ranges::any_of(roster,[&](const auto& u) {
			return &u!=worker && u.work && u.work->type==Structure::HQ && int(u.soldier->team)==side;
		});
	}
	if (type==Structure::Depot && DepotCount(p)>=depotLimit) return false;
	const bool factory = type>=Structure::Garage;
	const float radius = HalfFootprint(type);
	if (factory && force.sites[unsigned(SiteType(type))].built) return false;
	const auto yard = p+Front(Facing(unsigned(side),turns))*14;
	if (factory && (Tile(yard)<0 || tracks.blocked[unsigned(tracks.Index(yard))])) return false;

	// Ownership is checked cell by cell, including footprints crossing plot seams.
	for (int x=0;x<Cells(type);++x) for (int z=0;z<Cells(type);++z)
	{
		const auto at = p+Vec3{float(x*cellSize+2)-radius,0,float(z*cellSize+2)-radius};
		const int tile = Tile(at);
		if (tile<0 || owners[unsigned(tile)]!=side || terrainCells[unsigned(tracks.Index(at))] ||
			std::abs(map.yard.Surface(at).y-p.y)>.85f) return false;
	}
	for (const auto& resource : map.yard.resources)
		if (resource.remaining && Overlap(p,radius,resource.point,std::max(resource.shape.half.x,resource.shape.half.z))) return false;
	for (const auto& army : armies)
		for (const auto& site : army.sites)
			if (site.built && (Overlap(site.yard,4,p,radius) || (factory && Range(site.yard,yard)<16))) return false;
	for (const auto& b : buildings)
		if (b.health && (Overlap(b.point,HalfFootprint(b.type),p,radius) ||
			(factory && Overlap(b.point,HalfFootprint(b.type),yard,4)))) return false;
	for (const auto& unit : roster)
		if (&unit!=worker && unit.Alive() && !unit.tank && Overlap(unit.Position(),.4f,p,radius)) return false;
	for (const auto& body : map.tanks)
	{
		const auto at = body.actor->patrol.position;
		if ((!worker || worker->tank!=body.actor) && body.actor->armor && at.y-p.y<4 && Overlap(at,body.actor->spec.clearance,p,radius)) return false;
	}
	unsigned pending = 0;
	for (const auto& other : roster)
	{
		if (&other==worker || !other.work) continue;
		const auto& job = *other.work;
		for (unsigned i=0;i<job.sections;++i)
		{
			const auto reserved = job.Section(unsigned(other.soldier->team),i);
			if (Overlap(p,radius,reserved,HalfFootprint(job.type))) return false;
			if (factory && Overlap(yard,4,reserved,HalfFootprint(job.type))) return false;
		}
		if (job.type>=Structure::Garage)
		{
			const auto exit = job.point+Front(Facing(unsigned(other.soldier->team),job.turns))*14;
			if (Overlap(p,radius,exit,4) || (factory && Range(yard,exit)<16)) return false;
		}
		if (job.type!=type || int(other.soldier->team)!=side) continue;
		if (factory) return false;
		if (Tile(p)==Tile(job.point)) ++pending;
	}
	return type!=Structure::Depot || DepotCount(p)+pending<depotLimit;
}

SquadMember* Mission::Builder(unsigned side, std::optional<std::uint64_t> mask)
{
	for (unsigned i=side*squad; i<(side+1)*squad; ++i)
	{
		auto& u = roster[i];
		const bool chosen = mask ? (*mask & (1ULL<<(i%squad)))!=0 : !Human(side) || u.selected;
		if (chosen && u.Alive() && u.tank && u.tank->Builder() && !u.work && !u.pilot)
			return &u;
	}
	return nullptr;
}

bool Mission::ApproachSite(SquadMember& worker, const Construction& job, bool preview)
{
	const auto start = worker.Position();
	const auto side = unsigned(worker.soldier->team);
	const auto face = Facing(side,job.turns);
	const float reach = HalfFootprint(job.type)+6;
	Vec3 approach{};
	float shortest = 1e6f;
	// Work along the face of a wall. Driving ahead of the first section
	// would trap the dozer behind its own work on the next segment.
	for (unsigned turn : {0u,2u,1u,3u})
	{
		if (turn%2 && job.type==Structure::Wall && job.sections>1) continue;
		const auto cell = tracks.Index(job.point+Front(face+turn)*reach);
		const auto at = tracks.Position(cell);
		const float distance = Range(start,at);
		if (distance>=shortest || tracks.blocked[unsigned(cell)] || Range(at,job.point)<reach-1.5f) continue;
		if (preview) return true;
		// A single field from the worker covers all approaches, including
		// alternate construction sites being considered by its commander.
		if (!tracks.ClearSegment(start,at) && tracks.Distances(tracks.Index(start))[unsigned(cell)]>10000) continue;
		approach = at;
		shortest = distance;
	}
	if (shortest==1e6f) return false;
	worker.order = {approach};
	worker.tank->patrol.target = start;
	return true;
}

bool Mission::Build(int side, Vec3 p, Structure type, bool preview, std::optional<std::uint64_t> mask,
	unsigned turns, unsigned sections)
{
	if (!sections || sections>Construction::wallLimit || (type!=Structure::Wall && sections!=1)) return false;
	auto* worker = Builder(unsigned(side),mask);
	const int price = Cost(type)*int(sections);
	auto& force = armies[unsigned(side)];
	if (!worker || force.plastik<price) return false;
	const Construction job{type,map.yard.Surface(Snap(p,type)),turns,0,sections};
	for (unsigned i=0;i<sections;++i)
		if (!CanBuild(side,job.Section(unsigned(side),i),type,worker,turns)) return false;
	if (!ApproachSite(*worker,job,preview)) return false;
	if (preview) return true;
	force.plastik -= price;
	worker->work = job;
	return true;
}

void Mission::CancelWork(SquadMember& member)
{
	if (!member.work) return;
	armies[unsigned(member.soldier->team)].plastik += Cost(member.work->type)*int(member.work->sections);
	member.work.reset();
	if (member.soldier->team==Team(Side())) Notify("Construction cancelled   /   PLASTIK returned");
}

void Mission::Work(SquadMember& member, float dt)
{
	auto& job = *member.work;
	const auto side = unsigned(member.soldier->team);
	if (job.type==Structure::HQ ? hill>=0 : owners[unsigned(Tile(job.point))]!=int(side))
	{
		CancelWork(member);
		return;
	}
	if (Range(member.Position(),member.order.goal)>1.1f) return;
	job.elapsed += dt;
	if (job.elapsed<job.Duration()) return;
	const auto turns = job.turns;
	if (!CanBuild(int(side),job.point,job.type,&member,turns)) { CancelWork(member); return; }
	Construct(side,job.type,job.point,turns);
	RefreshRoutes();
	if (--job.sections)
	{
		job.point = map.yard.Surface(job.Section(side,1));
		job.elapsed = 0;
		if (!ApproachSite(member,job,false)) CancelWork(member);
		return;
	}
	member.work.reset();
	sounds.push_back({SoundEvent::Complete,member.Position()});
	if (hill>=0 && buildings.size()==unsigned(hill)+1) Plan();
	else if (side==Side()) Notify("Construction complete");
}

void Mission::Construct(unsigned side, Structure type, Vec3 p, unsigned turns)
{
	p = map.yard.Surface(Snap(p,type));
	auto& force = armies[side];
	auto& building = buildings.emplace_back(p,int(side),type,Facing(side,turns));
	building.health = building.MaxHealth();
	const float h = building.Height()/2, r = building.Radius();
	Vec3 half{r,h,r};
	if (type==Structure::Wall) (building.facing%2 ? half.z : half.x) = .9f;
	building.body = map.physics.add_kinematic_box(p+Vec3{0,h,0},half);
	if (type==Structure::Depot)
	{
		++depots[unsigned(Tile(p))];
		++force.depotsBuilt;
	}
	if (building.OnHill())
	{
		hill = int(buildings.size())-1;
		holdTicks = 0;
		Notify(side==Side() ? "Hill HQ complete   /   Defend for 4 minutes" : "Enemy hill HQ   /   Destroy it to reset the clock");
		return;
	}
	if (!building.Production()) return;
	auto& site = force.Site(SiteType(type));
	site.built = true;
	site.building = buildings.size()-1;
	site.point = p;
	const auto direction = Front(building.facing);
	site.yard = p+direction*14;
	site.rally = Ground(site.yard+direction*19,true);
}

// Start with terrain only. Removing one building must preserve overlapping clearances.
void Mission::RefreshRoutes()
{
	map.navigation.blocked = terrainCells;
	tracks.blocked = vehicleCells;
	map.yard.Block(map.navigation,1.1f);
	map.yard.Block(tracks,5.1f);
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
	if (b.gunner) Release(*b.gunner);
	auto& force = armies[unsigned(b.side)];
	map.physics.remove_kinematic_box(b.body);
	map.Shatter(b.point,Team(b.side),b.type,b.facing,b.gun);
	const int tile = Tile(b.point);
	if (b.type==Structure::Depot)
	{
		--force.depotsBuilt;
		--depots[unsigned(tile)];
	}
	if (b.Production())
	{
		auto& site = force.Site(SiteType(b.type));
		for (const auto& order : site.queue) force.plastik += order.Cost();
		site = {};
	}
	if (b.OnHill())
	{
		hill = -1;
		holdTicks = 0;
		RefreshRoutes();
		Plan();
		Notify("Hill HQ destroyed   /   The summit is open");
		return;
	}
	if (b.type==Structure::HQ)
	{
		Eliminate(unsigned(b.side));
		return;
	}
	bool empty = false;
	for (int i=0;i<int(owners.size());++i)
	{
		if (owners[unsigned(i)]!=b.side || !Overlap(Center(i),10,b.point,HalfFootprint(b.type))) continue;
		const bool occupied = std::ranges::any_of(buildings,[i](const Building& other) {
			return other.health && Overlap(Center(i),10,other.point,HalfFootprint(other.type));
		});
		if (!occupied) { owners[unsigned(i)] = -1; empty = true; }
	}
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
	const auto home = Map::Home(side);
	const auto type = !force.sites[0].built ? Structure::Barracks :
		!force.depotsBuilt ? Structure::Depot : Structure::Clinic;
	if (type==Structure::Clinic) return;
	const auto preferred = type==Structure::Barracks ? Vec3{home.x<0 ? -127.f : 127.f,0,home.z<0 ? -99.f : 99.f} :
		Vec3{home.x<0 ? -154.f : 154.f,0,home.z<0 ? -100.f : 100.f};
	if (owners[unsigned(Tile(preferred))]<0) Buy(int(side),preferred);
	if (std::ranges::find(owners,int(side))==owners.end()) Buy(int(side),home);
	if (Build(int(side),preferred,type)) return;
	for (int tile=0;tile<int(owners.size());++tile)
		if (owners[unsigned(tile)]==int(side) && Build(int(side),Center(tile),type)) return;
}

// Losing the HQ retires the whole faction in one simulation step. Keep
// building and roster indices stable for in-flight orders and LAN replay.
void Mission::Eliminate(unsigned side)
{
	auto& force = armies[side];
	force.eliminated = true;
	for (auto& body : map.tanks)
		if (unsigned(body.actor->team)==side) body.actor->Damage(body.actor->armor);
	for (unsigned i=side*squad;i<(side+1)*squad;++i)
	{
		auto& member = roster[i];
		if (!member.enlisted) continue;
		if (member.pilot) Release(*member.pilot);
		auto& unit = *member.soldier;
		unit.Kill();
		unit.health = 0;
		unit.parked = true;
		member = {};
		member.soldier = &unit;
	}
	for (auto& b : buildings)
	{
		if (!b.health || unsigned(b.side)!=side) continue;
		b.health = 0;
		if (b.gunner) Release(*b.gunner);
		map.physics.remove_kinematic_box(b.body);
		map.Shatter(b.point,Team(side),b.type,b.facing,b.gun);
		if (b.type==Structure::Depot) --depots[unsigned(Tile(b.point))];
	}
	for (auto& owner : owners) if (owner==int(side)) owner = -1;
	if (King()==int(side)) { hill = -1; holdTicks = 0; }
	force.sites = {};
	force.sargeWait = force.boost = 0;
	force.strength = force.builders = force.purchases = force.depotsBuilt = force.plastik = 0;
	RefreshRoutes();
	Plan();
	Notify(side==Side() ? "HQ destroyed   /   Team eliminated" : "Enemy HQ destroyed   /   Team eliminated");
}
