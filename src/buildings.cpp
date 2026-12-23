#include "mission.hpp"

#include <algorithm>
#include <bit>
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

// Even the largest footprint spans at most two plots on each axis.
static bool OwnsFootprint(const Mission& m, unsigned side, Vec3 p, Structure type)
{
	const float offset = HalfFootprint(type)-2;
	for (float x : {-offset,offset}) for (float z : {-offset,offset})
	{
		const int tile = Mission::Tile(p+Vec3{x,0,z});
		if (tile<0 || m.owners[unsigned(tile)]!=int(side)) return false;
	}
	return true;
}

const char* Mission::FootprintError(int side, Vec3 point, Structure type,
	const Construction* paid) const
{
	const Vec3 p = map.yard.Surface(Snap(point,type));
	const auto& force = armies[unsigned(side)];
	if (force.eliminated) return "Team eliminated";
	if (!paid && force.plastik < Cost(type)) return "Not enough PLASTIK";
	if (type==Structure::HQ)
	{
		// The summit is neutral. Several rival dozers can race to pour a
		// foundation. Only the first completed post controls the clock.
		if (!Open()) return "The ramps are still closed";
		if (hill>=0) return "A hill HQ already stands";
		if (p.x!=0 || p.z!=0) return "Build the hill HQ at the summit";
		for (const auto& [id,job] : projects)
			if (&job!=paid && job.type==type && job.side==unsigned(side)) return "Hill HQ already ordered";
		return nullptr;
	}
	const float radius = HalfFootprint(type);

	if (!OwnsFootprint(*this,unsigned(side),p,type)) return "Buy all plots under the building first";
	for (int x=0;x<Cells(type);++x) for (int z=0;z<Cells(type);++z)
	{
		const auto at = p+Vec3{float(x*cellSize+2)-radius,0,float(z*cellSize+2)-radius};
		if (terrainCells[unsigned(tracks.Index(at))] ||
			std::abs(map.yard.Surface(at).y-p.y)>.85f) return "Terrain is too steep or blocked";
	}
	for (const auto& resource : map.yard.resources)
	{
		const auto& box = resource.shape;
		if (resource.remaining && std::abs(p.x-box.center.x)<radius+box.half.x &&
			std::abs(p.z-box.center.z)<radius+box.half.z) return "Collect the PLASTIK on this site first";
	}
	// Only real footprints reserve land. Units clear out when a dozer
	// starts the job and factories can use a different side for delivery.
	for (const auto& b : buildings)
		if (b.Ready() && Overlap(b.point,HalfFootprint(b.type),p,radius)) return "Building in the way";
	for (const auto& [id,job] : projects)
	{
		if (&job==paid) continue;
		for (unsigned i=0;i<job.sections;++i)
		{
			const auto reserved = job.Section(i);
			if (Overlap(p,radius,reserved,HalfFootprint(job.type))) return "Cells already reserved";
		}
	}
	return nullptr;
}

// Explicit LAN masks always win over local selection. AI development assigns
// one idle dozer at a time, leaving others available to contest the hill.
std::uint64_t Mission::Builders(unsigned side, std::optional<std::uint64_t> mask) const
{
	std::uint64_t chosen = 0;
	for (unsigned i=0;i<squad;++i)
	{
		const auto& u = roster[side*squad+i];
		const auto bit = std::uint64_t{1}<<i;
		if (!u.Alive() || !u.tank || !u.tank->Builder() || u.pilot) continue;
		if (!mask && !Human(side))
		{
			if (!u.work) return bit;
		}
		else if (mask ? (*mask & bit)!=0 : u.selected) chosen |= bit;
	}
	return chosen;
}

SquadMember* Mission::Builder(unsigned side, std::optional<std::uint64_t> mask)
{
	const auto chosen = Builders(side,mask);
	return chosen ? &roster[side*squad+unsigned(std::countr_zero(chosen))] : nullptr;
}

bool Mission::ApproachSite(SquadMember& worker, const Construction& job, bool preview, int id)
{
	const auto start = worker.Position();
	const auto face = Facing(job.side,job.turns);
	const float reach = HalfFootprint(job.type)+6;
	Vec3 approach{};
	float shortest = 1e6f;
	constexpr float occupied = 1000.f; // More than the diagonal of the map.
	bool sharing = false;
	// Prefer distinct positions along the nearest face. Keep a fallback for
	// tight plots where only one side is accessible.
	for (float offset : {0.f,6.f,-6.f})
	{
		if (offset && !sharing && shortest<occupied) break;
		for (unsigned turn : {0u,2u,1u,3u})
		{
			if (turn%2 && job.type==Structure::Wall && job.sections>1) continue;
			const auto cell = tracks.Index(job.point+Front(face+turn)*reach+Front(face+turn+1)*offset);
			const auto at = tracks.Position(cell);
			if (tracks.blocked[unsigned(cell)] || Range(at,job.point)<reach-1.5f) continue;
			if (preview) return true;
			float distance = Range(start,at);
			for (unsigned i=job.side*squad;i<(job.side+1)*squad;++i)
			{
				const auto& other = roster[i];
				if (&other==&worker || other.work!=id) continue;
				sharing = true;
				if (Range(other.order.goal,at)<5.9f) distance += occupied;
			}
			if (distance>=shortest) continue;
			if (!tracks.ClearSegment(start,at) && tracks.Distances(tracks.Index(Ground(start,true)))[unsigned(cell)]>10000) continue;
			approach = at;
			shortest = distance;
		}
	}
	if (shortest==1e6f) return false;
	worker.work = id;
	worker.order = {approach};
	worker.tank->patrol.target = start;
	return true;
}

bool Mission::Assign(unsigned side, int id, std::uint64_t mask, bool append)
{
	const auto found = projects.find(id);
	if (found==projects.end() || found->second.side!=side) return false;
	bool accepted = false;
	for (auto bits=Builders(side,mask);bits;bits &= bits-1)
	{
		auto& u = roster[side*squad+unsigned(std::countr_zero(bits))];
		if (append && u.work)
		{
			if (u.work!=id && std::ranges::find(u.buildQueue,id)==u.buildQueue.end())
				u.buildQueue.push_back(id);
		}
		else
		{
			if (u.work!=id && !ApproachSite(u,found->second,false,id)) continue;
			u.buildQueue.clear();
		}
		accepted = true;
	}
	return accepted;
}

bool Mission::Build(int side, Vec3 p, Structure type, bool preview, std::optional<std::uint64_t> mask,
	unsigned turns, unsigned sections, bool append)
{
	if (!sections || sections>Construction::mapCells || (type!=Structure::Wall && sections!=1)) return false;
	const auto team = unsigned(side);
	const auto builders = Builders(team,mask);
	if (!builders) return false;
	const Construction job{type,map.yard.Surface(Snap(p,type)),turns,0,sections,team};
	if (type==Structure::HQ && job.point.x==0 && job.point.z==0)
		for (const auto& [id,other] : projects)
			if (other.side==team && other.type==type)
				return preview || Assign(team,id,builders,append);
	auto& force = armies[team];
	if (force.plastik<job.Value()) return false;
	for (unsigned i=0;i<sections;++i)
		if (!CanBuild(side,job.Section(i),type)) return false;
	if (!ApproachSite(roster[team*squad+unsigned(std::countr_zero(builders))],job,true)) return false;
	if (preview) return true;
	projects.emplace(nextProject,job);
	if (!Assign(team,nextProject,builders,append))
	{
		projects.erase(nextProject);
		return false;
	}
	++nextProject;
	force.plastik -= job.Value();
	return true;
}

void Mission::AdvanceQueue(SquadMember& worker)
{
	worker.work = 0;
	if (!worker.Alive()) { worker.buildQueue.clear(); return; }
	worker.order = {worker.Position()};
	worker.tank->patrol.target = worker.Position();
	while (!worker.buildQueue.empty())
	{
		const int id = worker.buildQueue.front();
		worker.buildQueue.erase(worker.buildQueue.begin());
		if (ApproachSite(worker,projects.at(id),false,id)) return;
		if (unsigned(worker.soldier->team)==Side()) Notify("No route   /   Site paused");
	}
}

void Mission::RemoveFoundation(int index)
{
	auto& b = buildings[unsigned(index)];
	map.physics.remove_kinematic_box(b.body);
	b.health = b.project = 0;
	RefreshRoutes();
}

// Teams race on the same footprint. One collider belongs to the visible
// leader. A hit can give another team the lead without moving the box.
int Mission::LeadingClaim() const
{
	int leader = 0, best = -1;
	for (const auto& [id,job] : projects)
		if (job.type==Structure::HQ && job.progress>best)
		{
			leader = id;
			best = job.progress;
		}
	return leader;
}

void Mission::SyncHillSite()
{
	const int leader = LeadingClaim();
	if (!leader || !projects.at(leader).progress)
	{
		if (hillSite>=0) RemoveFoundation(hillSite);
		hillSite = -1;
		return;
	}
	const auto& job = projects.at(leader);
	if (hillSite<0)
	{
		hillSite = Place(job.side,job.type,job.point,job.turns);
		RefreshRoutes();
	}
	auto& b = buildings[unsigned(hillSite)];
	b.project = leader;
	b.side = int(job.side);
	b.facing = Facing(job.side,job.turns);
	b.health = job.Health();
}

void Mission::EndProject(int id, bool refund)
{
	const auto& job = projects.at(id);
	if (refund) armies[job.side].plastik += job.Value();
	if (job.building>=0) RemoveFoundation(job.building);
	// A teammate can finish a site before another crew even starts it.
	for (unsigned i=job.side*squad;i<(job.side+1)*squad;++i)
	{
		auto& u = roster[i];
		std::erase(u.buildQueue,id);
		if (u.work==id) AdvanceQueue(u);
	}
	projects.erase(id);
	if (hillSite>=0 && buildings[unsigned(hillSite)].project==id) SyncHillSite();
}

void Mission::NextSection(int id)
{
	auto& job = projects.at(id);
	--job.sections;
	job.point = map.yard.Surface(job.Section(1));
	job.progress = 0;
	job.builders = 0;
	for (auto& u : roster)
		if (u.work==id && u.Alive() && !ApproachSite(u,job,false,id)) AdvanceQueue(u);
}

// Pick a nearby open cell beyond the footprint. Prefer a straight walk and
// keep separate destinations for a group leaving together.
static std::optional<Vec3> StepAside(Mission& mission, const SquadMember& unit, const Construction& job)
{
	auto& grid = unit.tank ? mission.tracks : mission.map.navigation;
	const auto from = unit.Position();
	const float size = unit.tank ? unit.tank->spec.clearance : .4f;
	const float edge = HalfFootprint(job.type)+size+1.5f;
	const float start = std::ceil(edge/grid.step)*grid.step;
	// Search straight exits first. Only a boxed-in unit needs a route field.
	auto findExit = [&](std::span<const NavigationGrid::Distance> routes) {
		std::optional<Vec3> best;
		float score = 1e9f;
		for (float r=start;r<=start+8;r+=grid.step)
		{
			for (unsigned side=0;side<4;++side)
				for (float offset=-r;offset<r;offset+=grid.step)
				{
					const auto cell = grid.Index(job.point+Front(side)*r+Front(side+1)*offset);
					if (grid.blocked[unsigned(cell)]) continue;
					const auto point = grid.Position(cell);
					if (Overlap(point,size+1.f,job.point,HalfFootprint(job.type))) continue;
					const auto delta = point-from;
					float cost = simplegl::dot(delta,delta);
					if (cost>=score) continue;
					if (routes.empty())
					{
						if (!grid.ClearSegment(from,point)) continue;
					}
					else
					{
						const float distance = float(routes[unsigned(cell)])*grid.step;
						if (distance>60) continue;
						cost += distance*distance;
					}
					for (const auto& other : std::span(mission.roster).subspan(job.side*Mission::squad,Mission::squad))
					{
						if (&other==&unit || !other.Alive() || other.Passenger()) continue;
						const auto at = other.order.clearing ? other.order.yieldPoint :
							other.work ? other.order.goal : other.Position();
						if (Overlap(at,other.tank ? other.tank->spec.clearance : .6f,point,size+.6f))
							cost += 1000;
					}
					if (cost<score) { best = point; score = cost; }
				}
			if (score<1000) break;
		}
		return best;
	};
	if (auto direct = findExit({})) return direct;
	return findExit(grid.Distances(grid.Index(grid.NearestOpen(from))));
}

void Mission::ClearFootprint(int id, Construction& job)
{
	using Blocker = Construction::Blocker;
	const float half = HalfFootprint(job.type);
	for (auto& unit : roster)
	{
		if (!unit.Alive() || unit.Passenger()) continue;
		const auto at = unit.Position();
		const auto* vehicle = unit.tank;
		if (vehicle && at.y-job.point.y>=4) continue;
		if (!Overlap(at,vehicle ? vehicle->spec.clearance : .4f,job.point,half)) continue;
		// Possessed allies keep their controls. A driver represents the whole
		// vehicle, so passengers never receive competing steering orders.
		if (unsigned(unit.soldier->team)!=job.side) { job.blocker = Blocker::Enemy; continue; }
		if (unit.pilot) { job.blocker = std::max(job.blocker,Blocker::Manual); continue; }
		job.blocker = std::max(job.blocker,Blocker::Ally);
		// A dozer already driving to an outside work position can keep going.
		if (unit.work && !Overlap(unit.order.goal,vehicle->spec.clearance,job.point,half)) continue;
		if (unit.order.clearing)
		{
			const auto& grid = vehicle ? tracks : map.navigation;
			if (!grid.blocked[unsigned(grid.Index(unit.order.yieldPoint))]) continue;
		}
		if (const auto exit = StepAside(*this,unit,job))
		{
			unit.order.yieldUntil = 0;
			unit.order.yieldPoint = *exit;
			unit.order.clearing = id;
		}
	}
	// A vehicle with no driver still occupies space. Remotely operated
	// dozers have their own roster slots and were already checked above.
	for (const auto& body : map.tanks)
	{
		const auto& tank = *body.actor;
		if (!tank.armor || tank.Builder() || tank.crew[0]) continue;
		const auto at = tank.patrol.position;
		if (at.y-job.point.y<4 && Overlap(at,tank.spec.clearance,job.point,half))
			job.blocker = std::max(job.blocker,unsigned(tank.team)==job.side ? Blocker::Manual : Blocker::Enemy);
	}
}

void Mission::Work()
{
	// Count arrivals before resolving any completions. Each dozer contributes
	// exactly one tick, even if the next queued site is within reach.
	for (auto& [id,job] : projects)
	{
		job.builders = 0;
		job.assigned = false;
		job.blocker = Construction::Blocker::None;
	}
	for (auto& u : roster)
	{
		if (!u.work || !u.Alive()) continue;
		auto& job = projects.at(u.work);
		job.assigned = true;
		if (u.order.clearing) continue;
		if (tracks.blocked[unsigned(tracks.Index(u.order.goal))])
		{
			if (!ApproachSite(u,job,false,u.work)) AdvanceQueue(u);
		}
		else if (Range(u.Position(),u.order.goal)<=1.1f) ++job.builders;
	}
	bool hillChanged = false;
	for (auto it=projects.begin();it!=projects.end();)
	{
		auto& [id,job] = *it++;
		if (!job.assigned || (job.type==Structure::HQ && hill>=0)) continue;
		if (!job.progress) ClearFootprint(id,job);
		if (job.blocker!=Construction::Blocker::None) job.builders = 0;
		if (!job.builders) continue;
		// Queued ghosts are reservations. Start blocking the footprint only
		// when the first dozer pours plastik, after crossing units are clear.
		if (!job.progress && job.type!=Structure::HQ)
		{
			if (FootprintError(int(job.side),job.point,job.type,&job)) continue;
			job.building = Place(job.side,job.type,job.point,job.turns);
			buildings[unsigned(job.building)].project = id;
			RefreshRoutes();
		}
		job.progress = std::min(job.Required(),job.progress+int(job.builders)*job.MaxHealth());
		if (job.type==Structure::HQ) hillChanged = true;
		else buildings[unsigned(job.building)].health = job.Health();
		if (job.progress<job.Required()) continue;
		// Keep the same body and target index across completion.
		if (job.type==Structure::HQ)
		{
			SyncHillSite();
			Activate(hillSite);
			hillSite = -1;
		}
		else
		{
			Activate(job.building);
			job.building = -1;
		}
		if (job.sections>1)
		{
			NextSection(id);
			continue;
		}
		sounds.push_back({SoundEvent::Complete,job.point});
		if (job.type==Structure::HQ) Plan();
		else if (job.side==Side()) Notify("Construction complete");
		EndProject(id,false);
	}
	if (!hillChanged) return;
	if (hill<0) SyncHillSite();
	else
		for (auto it=projects.begin();it!=projects.end();)
		{
			const auto& [id,job] = *it++;
			if (job.type==Structure::HQ) EndProject(id,true);
		}
}

void Mission::Construct(unsigned side, Structure type, Vec3 p, unsigned turns)
{
	Activate(Place(side,type,map.yard.Surface(Snap(p,type)),turns));
}

int Mission::Place(unsigned side, Structure type, Vec3 p, unsigned turns)
{
	auto& building = buildings.emplace_back(p,int(side),type,Facing(side,turns));
	building.health = building.MaxHealth();
	const float h = building.Height()/2, r = building.Radius();
	Vec3 half{r,h,r};
	if (type==Structure::Wall) (building.facing%2 ? half.z : half.x) = .9f;
	// The tent entrances follow local -Z. Rotate the narrow side with the ghost.
	if (type==Structure::Clinic) (building.facing%2 ? half.x : half.z) = 2.7f;
	if (type==Structure::AmmoTent) (building.facing%2 ? half.x : half.z) = 1.6f;
	building.body = map.physics.add_kinematic_box(p+Vec3{0,h,0},half);
	return int(buildings.size())-1;
}

void Mission::Activate(int index)
{
	auto& building = buildings[unsigned(index)];
	building.project = 0;
	const auto type = building.type;
	const auto side = unsigned(building.side);
	const auto p = building.point;
	auto& force = armies[side];
	// The foundation already changed the navigation grid. Completion
	// adds a supply destination even though its collision stays the same.
	if (type==Structure::AmmoTent)
	{
		force.footAmmo.version = 0;
		force.groundAmmo.version = 0;
	}
	if (type==Structure::Depot)
	{
		++depots[unsigned(Tile(p))];
		++force.depotsBuilt;
	}
	if (building.OnHill())
	{
		hill = index;
		holdTicks = 0;
		Notify(side==Side() ? "Hill HQ complete   /   Defend for 4 minutes" : "Enemy hill HQ   /   Destroy it to reset the clock");
		return;
	}
	if (!building.Production()) return;
	auto& site = force.OpenSite(SiteType(type));
	site.built = true;
	site.building = unsigned(index);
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
	++map.navigation.version;
	++tracks.version;
	map.navigation.fields.clear();
	tracks.fields.clear();
	for (auto& army : armies)
		for (auto& site : army.sites)
			if (site.built) site.rally = Ground(site.rally,true);
}

void Mission::DamageBuilding(std::size_t index, int damage)
{
	auto& b = buildings[index];
	if (!b.health || damage<=0) return;
	if (b.project)
	{
		const int id = b.project;
		auto& job = projects.at(id);
		job.progress = std::max(0,job.progress-std::min(damage,b.health)*job.Duration());
		if (job.progress)
		{
			b.health = job.Health();
			if (b.OnHill()) SyncHillSite();
			return;
		}
		// Only the section under fire is lost. No refund, completed-building
		// debris or production teardown for an unfinished foundation.
		map.explosions.push_back({b.point,b.type==Structure::Wall ? 2.f : 3.f});
		if (job.side==Side()) Notify("Construction site destroyed");
		if (job.sections==1) EndProject(id,false);
		else
		{
			RemoveFoundation(job.building);
			job.building = -1;
			NextSection(id);
		}
		return;
	}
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
		auto& site = *force.FindSite(index);
		for (const auto& order : site.queue) force.plastik += order.Cost();
		site = {site.type};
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
			return other.Ready() && Overlap(Center(i),10,other.point,HalfFootprint(other.type));
		});
		if (!occupied) { owners[unsigned(i)] = -1; empty = true; }
	}
	RefreshRoutes();
	// Losing any reserved plot invalidates the unfinished part of a project.
	if (empty)
		for (auto it=projects.begin();it!=projects.end();)
		{
			const auto& [id,job] = *it++;
			if (job.side!=unsigned(b.side) || job.type==Structure::HQ) continue;
			for (unsigned n=0;n<job.sections;++n)
				if (!OwnsFootprint(*this,job.side,job.Section(n),job.type))
				{
					EndProject(id,true);
					break;
				}
		}
	if (unsigned(b.side)==Side()) Notify(empty ? "Building lost   /   Plot now neutral" : "Building lost");
}

void Mission::Warn(unsigned side, Alarm::Kind kind, Vec3 point)
{
	if (side!=Side() || armies[side].eliminated) return;
	if (alarm.until>ticks && kind<alarm.kind) return;
	if (ticks>=alarm.nextRadio || (kind==Alarm::Home && alarm.kind<Alarm::Hill))
	{
		alarm.call = true;
		alarm.nextRadio = ticks+12*60;
	}
	alarm.kind = kind;
	alarm.point = point;
	alarm.until = ticks+8*60;
}

void Mission::Strike(Team attacker, std::optional<std::size_t> body, Vec3 hit, int damage, float blast)
{
	for (std::size_t i=0;i<buildings.size();++i)
	{
		const auto& b = buildings[i];
		if (!b.health || Team(b.side)==attacker) continue;
		const auto strike = [&](int amount) {
			Warn(unsigned(b.side),b.OnHill() ? Alarm::Hill : b.type==Structure::HQ ? Alarm::Home : Alarm::Base,b.point);
			DamageBuilding(i,amount);
		};
		if (body==b.body) { strike(damage); continue; }
		if (blast<2) continue;
		// Measure splash from the nearest wall, not the center of a large factory.
		const auto local = hit-b.point;
		const float r = b.Radius();
		const Vec3 delta = Vec3{std::clamp(local.x,-r,r),std::clamp(local.y,0.f,b.Height()),std::clamp(local.z,-r,r)}-local;
		const float d2 = simplegl::dot(delta,delta);
		if (d2>blast*blast) continue;
		std::optional<std::size_t> blocker;
		if (d2>.001f && map.physics.cast_ray(hit,delta,&blocker) && blocker!=b.body) continue;
		strike(6);
	}
}

// Losing the HQ retires the whole faction in one simulation step. Keep
// building and roster indices stable for in-flight orders and LAN replay.
void Mission::Eliminate(unsigned side)
{
	auto& force = armies[side];
	force.eliminated = true;
	std::erase_if(projects,[side](const auto& item){ return item.second.side==side; });
	if (hillSite>=0) SyncHillSite();
	std::erase_if(mines,[side](const Mine& mine) { return mine.side==side; });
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
		if (b.project) { b.project = 0; continue; }
		map.Shatter(b.point,Team(side),b.type,b.facing,b.gun);
		if (b.type==Structure::Depot) --depots[unsigned(Tile(b.point))];
	}
	for (auto& owner : owners) if (owner==int(side)) owner = -1;
	if (King()==int(side)) { hill = -1; holdTicks = 0; }
	for (auto& site : force.sites) site = {site.type};
	force.sargeWait = 0;
	force.strength = force.builders = force.purchases = force.depotsBuilt = force.plastik = 0;
	RefreshRoutes();
	Plan();
	Notify(side==Side() ? "HQ destroyed   /   Team eliminated" : "Enemy HQ destroyed   /   Team eliminated");
}
