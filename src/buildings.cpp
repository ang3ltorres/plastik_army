#include "logistics.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <ranges>

using simplegl::Vec3;

Vec3 Snap(Vec3 point, Structure type)
{
	// Snap the lower corner, keeping even footprints on grid intersections.
	const float half = HalfFootprint(type);
	// Every map edge is a multiple of cellSize, so the origin is shared.
	const auto axis = [half](float value) {
		return half+cellSize*std::floor((value-half)/cellSize+.5f);
	};
	return {axis(point.x),0,axis(point.z)};
}

static bool Overlap(Vec3 a, float ra, Vec3 b, float rb)
{
	return std::abs(a.x-b.x)<ra+rb && std::abs(a.z-b.z)<ra+rb;
}

const char* Mission::FootprintError(int side, Vec3 point, Structure type,
	const Construction* paid) const
{
	const Vec3 p = map.yard.Surface(Snap(point,type));
	const auto& force = armies[unsigned(side)];
	if (force.eliminated) return "Team eliminated";
	if (!paid)
	{
		if (const auto* lock = force.Requirement(type)) return lock;
		if (force.plastik<Cost(type)) return "Not enough PLASTIK";
		if (force.energy<BlueprintFor(type).energy) return "Not enough energy";
	}
	// Validate before probing terrain or other teams' footprints. A paid
	// project stays reserved when the original spotter moves away.
	if (!paid && !vision[unsigned(side)].Covers(p,HalfFootprint(type)))
		return "Scout the whole footprint first";
	if (type==Structure::Door)
		return FindDoorSite(unsigned(side),p,paid) ? nullptr : "Choose three straight, finished friendly wall sections";
	if (type==Structure::HQ) return "Each team has one headquarters";
	const float radius = HalfFootprint(type);

	if (!map.yard.Contains(p,radius)) return "Outside the map";
	for (int x=0;x<Cells(type);++x) for (int z=0;z<Cells(type);++z)
	{
		const auto at = p+Vec3{float(x*cellSize+2)-radius,0,float(z*cellSize+2)-radius};
		const auto cell = unsigned(tracks.Index(at));
		if (tracks.elevation[cell]<map.yard.waterline) return "Build on dry ground";
		if (terrainCells[cell] ||
			std::abs(map.yard.Surface(at).y-p.y)>.85f) return "Terrain is too steep or blocked";
	}
	// A raised railway leaves a road under the deck, but no room for a factory.
	for (const auto& box : map.yard.overhead)
		if (std::abs(p.x-box.center.x)<radius+box.half.x && std::abs(p.z-box.center.z)<radius+box.half.z)
			return "Not enough overhead clearance";
	for (const auto& resource : map.yard.resources)
	{
		const auto& box = resource.shape;
		if (resource.remaining && std::abs(p.x-box.center.x)<radius+box.half.x &&
			std::abs(p.z-box.center.z)<radius+box.half.z) return "Collect the resource on this site first";
	}
	// Only real footprints reserve cells. Units clear out when a dozer
	// starts the job and factories can use a different side for delivery.
	for (const auto& b : buildings)
	{
		if (!b.Ready()) continue;
		if (Overlap(b.point,HalfFootprint(b.type),p,radius)) return "Building in the way";
		if (!b.door) continue;
		const auto step = WallGrid::step[b.facing]*cellSize;
		for (float sign : {-1.f,1.f})
			if (Overlap(b.point+step*sign,cellSize*.5f,p,radius)) return "Door in the way";
	}
	for (const auto& [id,job] : projects)
	{
		if (&job==paid) continue;
		for (unsigned i=0;i<job.sections;++i)
		{
			const auto reserved = job.Section(map,i);
			if (Overlap(p,radius,reserved,HalfFootprint(job.type))) return "Cells already reserved";
		}
	}
	return nullptr;
}

struct WorkSpots
{
	std::array<NavigationGrid::Stop,12> spots{};
	unsigned count{};
	std::span<const NavigationGrid::Stop> Points() const { return std::span(spots).first(count); }
};

static WorkSpots SiteStops(const Mission& m, const Construction& job, bool preview,
	const SquadMember* worker = nullptr, int repair = -1)
{
	const auto& map = m.map;
	const auto& tracks = m.tracks;
	const auto face = map.Facing(job.side,job.turns);
	const bool door = job.type==Structure::Door;
	const float reach = door ? 11.f : HalfFootprint(job.type)+6;
	const auto pass = VehicleAccess(Team(job.side),VehicleKind::Bulldozer);
	WorkSpots result;
	constexpr float occupied = 3*Yard::maxExtent; // More than the diagonal of the map.
	// A worker repairing the front face can soak up the next rocket.
	// Prefer a reachable side or rear position under direct fire.
	const auto& clue = m.commanders[job.side].contact;
	const bool exposed = !preview && !m.Human(job.side) && (repair>=0 || job.type==Structure::Wall) &&
		clue.ThreatensSite(m.ticks,job.point);
	// End a defensive wall beside the gun's lane. A dozer parked in
	// front of the last section can block its own tower after completion.
	const Building* gun = nullptr;
	if (!preview && job.type==Structure::Wall)
	{
		float nearest = 24;
		for (const auto& b : m.buildings)
		{
			if (b.side!=int(job.side) || !b.Ready() || !Defense(b.type)) continue;
			const float distance = GroundDistance(b.point,job.point);
			if (distance<nearest) { nearest = distance; gun = &b; }
		}
	}
	// Compare reachable faces and flanks in a single route search. A nearby
	// midpoint can be on the other side of a long fence or a river.
	for (float offset : {0.f,6.f,-6.f})
		for (unsigned turn : {0u,2u,1u,3u})
		{
			if (door && turn%2) continue;
			const auto outward = door ? WallGrid::Direction((job.turns+2+turn*2)%8) : Front(face+turn);
			const auto cell = tracks.Index(job.point+outward*reach+Vec3{-outward.z,0,outward.x}*offset);
			const auto at = tracks.Position(cell);
			if (tracks.Blocked(unsigned(cell),pass) || GroundDistance(at,job.point)<reach-1.5f) continue;
			if (preview) { result.spots[result.count++] = {at}; return result; }
			float extra = offset!=0 ? tracks.step : 0;
			if (exposed && clue.InFiringLane(at)) extra += 60;
			if (gun && dot(at-gun->point,Front(gun->facing))>0 &&
				std::abs(dot(at-gun->point,Front(gun->facing+1)))<5) extra += 12;
			// Prefer working alongside a run over parking on the next pour.
			if (job.sections>1 && GroundDistance(at,job.Section(map,1))<reach) extra += reach;
			if (worker)
			{
				const auto team = std::span(m.roster).subspan(job.side*Mission::teamSize,Mission::teamSize);
				for (const auto& other : team)
				{
					// Adjacent projects can share a work face. Reserve it for
					// the first crew even if the two project IDs differ.
					if (&other==worker || !other.tank) continue;
					if (!other.order.clearing && !other.work && other.order.repair<0) continue;
					const auto reserved = other.order.clearing ? other.order.yieldPoint : other.order.goal;
					if (GroundDistance(reserved,at)<3+other.tank->spec.clearance) { extra += occupied; break; }
				}
			}
			result.spots[result.count++] = {at,extra};
		}
	// Keep the last stop out of the delivery lane so parked dozers
	// do not force arriving trucks to back out.
	if (result.count>1 && m.armies[job.side].depotsBuilt)
		for (const auto& depot : m.buildings)
		{
			if (!depot.AcceptsCargo(job.side)) continue;
			for (auto& spot : std::span(result.spots).first(result.count))
				if (InDepotLane(depot,spot.point)) spot.extra += 32;
		}
	return result;
}

// Explicit LAN masks always win over local selection. Return all
// eligible AI crews so a job can compare their actual driving routes.
UnitMask Mission::Builders(unsigned side, std::optional<UnitMask> mask) const
{
	UnitMask chosen;
	for (unsigned i=0;i<teamSize;++i)
	{
		const auto& u = roster[side*teamSize+i];
		if (!u.Alive() || !u.tank || !u.tank->Builder() || u.pilot) continue;
		if (!mask && !Human(side))
		{
			if (u.work || u.clinicGoal || u.soldier->facility>=0) continue;
		}
		else if (!(mask ? mask->Contains(i) : u.selected)) continue;
		chosen.Add(i);
	}
	return chosen;
}

SquadMember* Mission::Builder(unsigned side, std::optional<UnitMask> mask)
{
	const auto chosen = Builders(side,mask);
	if (!mask && !Human(side))
		for (auto bits=chosen;bits;bits.DropFirst())
		{
			auto& u = roster[side*teamSize+bits.First()];
			if (u.order.repair<0) return &u;
		}
	return chosen ? &roster[side*teamSize+chosen.First()] : nullptr;
}

UnitMask Mission::BuildCrew(const Construction& job, std::optional<UnitMask> mask)
{
	auto candidates = Builders(job.side,mask);
	if (mask || Human(job.side) || candidates.Count()<2) return candidates;

	// A nearby crew may be on the wrong bank. Compare routes to the same
	// work faces, only recalling repairers if no idle dozer can get there.
	const auto spots = SiteStops(*this,job,false);
	UnitMask chosen;
	float nearest = 1e9f;
	bool repairing = true;
	for (;candidates;candidates.DropFirst())
	{
		const auto slot = candidates.First();
		const auto& u = roster[job.side*teamSize+slot];
		const bool busy = u.order.repair>=0;
		if (busy && !repairing) continue;
		const auto trip = tracks.PlanRoad(u.Position(),spots.Points(),u.tank->RoutePass());
		if (!trip || (busy==repairing && trip->length>=nearest)) continue;
		chosen = UnitMask::One(slot);
		repairing = busy;
		nearest = trip->length;
	}
	return chosen;
}

bool Mission::ApproachSite(SquadMember& worker, Construction& job, int id, int repair)
{
	const auto start = worker.Position();
	const auto spots = SiteStops(*this,job,false,&worker,repair);
	auto& tank = *worker.tank;
	const auto route = tracks.PlanRoad(start,spots.Points(),tank.RoutePass(),&tank.bends);
	if (!route)
	{
		// A rejected assignment must let the previous order resume.
		tank.roadVersion = 0;
		return false;
	}
	tank.bladeCycle = 0;
	job.assigned = true;
	worker.work = id;
	worker.order = {route->goal};
	worker.order.repair = repair;
	tank.patrol.target = start;
	tank.patrol.routeGoal = route->goal;
	tank.roadVersion = tracks.version;
	return true;
}

int Mission::RepairBudget(const Building& site) const
{
	const unsigned side = unsigned(site.side);
	const auto& force = armies[side];
	if (Human(side)) return force.plastik;
	// Saving the HQ or the only unloading platform can justify dipping
	// into savings. Always leave enough for a replacement truck.
	constexpr int truck = fleet[unsigned(VehicleKind::Truck)].price;
	const bool critical = site.type==Structure::HQ || (site.type==Structure::Depot && force.depotsBuilt==1);
	if (critical && force.depotsBuilt) return force.plastik-truck;
	const int minimum = force.depotsBuilt ? truck : Cost(Structure::Depot);
	return force.plastik-std::max(minimum,commanders[side].supplyReserve);
}

// Completed buildings keep their collider, production and weapons during repairs.
// A repair order only borrows the construction approach search, never a project.
bool Mission::SendToRepair(SquadMember& worker, int index)
{
	const auto& b = buildings[unsigned(index)];
	const auto side = unsigned(worker.soldier->team);
	if (b.side!=int(side) || !b.Ready() || b.health>=b.MaxHealth()) return false;
	Construction site{b.type,b.point,b.door ? b.facing : (b.facing+4-map.Facing(side,0))%4,0,1,side};
	return ApproachSite(worker,site,0,index);
}

void Mission::Repair(SquadMember& worker)
{
	auto& order = worker.order;
	const auto side = unsigned(worker.soldier->team);
	const auto here = worker.Position();
	const auto damaged = [&](const Building& b) {
		return b.side==int(side) && b.Ready() && b.health<b.MaxHealth();
	};
	if (order.repair>=0)
	{
		auto& b = buildings[unsigned(order.repair)];
		if (!damaged(b)) { worker.StopRepair(); return; }
		if (tracks.Blocked(unsigned(tracks.Index(order.goal)),worker.tank->RoutePass()))
		{
			if (!SendToRepair(worker,order.repair)) worker.StopRepair();
			return;
		}
		if (GroundDistance(here,order.goal)>1.1f) return;

		// Reverse damage accounting exactly. Each worker reads the HP left by
		// the previous worker, including fractional-value rounding boundaries.
		const int price = b.RepairCost();
		if (RepairBudget(b)<price)
		{
			if (!Human(side)) worker.StopRepair();
			return;
		}
		armies[side].plastik -= price;
		++b.health;
		if (b.health==b.MaxHealth()) worker.StopRepair();
		return;
	}

	// Wait for the current move (including a factory rally) to finish.
	if (order.hold || order.patrol || !order.waypoints.empty() || order.focus>=0 || order.structure>=0 ||
		order.escort>=0 || GroundDistance(here,order.goal)>1.1f) return;
	constexpr float radius = 8*cellSize;
	std::vector<std::pair<float,int>> candidates;
	for (unsigned i=0;i<buildings.size();++i)
	{
		const auto& b = buildings[i];
		if (!damaged(b) || (!Human(side) && RepairBudget(b)<b.RepairCost())) continue;
		const auto d = b.point-here;
		const float distance = d.x*d.x+d.z*d.z;
		if (distance<=radius*radius) candidates.emplace_back(distance,int(i));
	}
	std::ranges::sort(candidates);
	for (const auto& [distance,index] : candidates)
		if (SendToRepair(worker,index)) return;
}

bool Mission::Assign(unsigned side, int id, UnitMask mask, bool append)
{
	const auto found = projects.find(id);
	if (found==projects.end() || found->second.side!=side || found->second.Started()) return false;
	bool accepted = false;
	for (auto bits=Builders(side,mask);bits;bits.DropFirst())
	{
		auto& u = roster[side*teamSize+bits.First()];
		if (append && u.work)
		{
			if (u.work!=id && std::ranges::find(u.buildQueue,id)==u.buildQueue.end())
				u.buildQueue.push_back(id);
		}
		else
		{
			if (u.work!=id && !ApproachSite(u,found->second,id)) continue;
			u.buildQueue.clear();
		}
		accepted = true;
	}
	return accepted;
}

bool Mission::Build(int side, Vec3 p, Structure type, bool preview, std::optional<UnitMask> mask,
	unsigned turns, unsigned sections, bool append)
{
	if (type==Structure::Door) return sections==1 && Build(PlanDoor(unsigned(side),p),preview,mask,append);
	return Build({type,map.yard.Surface(Snap(p,type)),turns,0,sections,unsigned(side)},preview,mask,append);
}

bool Mission::Build(const Construction& job, bool preview, std::optional<UnitMask> mask, bool append)
{
	const auto type = job.type;
	const auto sections = job.sections, team = job.side;
	if (!sections || sections>unsigned(walls.width) || (type!=Structure::Wall && type!=Structure::WirePost && sections!=1)) return false;
	std::optional<DoorSite> retrofit;
	if (type==Structure::Door)
	{
		retrofit = FindDoorSite(team,job.point);
		if (!retrofit || retrofit->axis!=job.turns) return false;
	}
	auto& force = armies[team];
	if (force.plastik<job.Value() || force.energy<BlueprintFor(type).energy || force.Requirement(type)) return false;
	for (unsigned i=0;!retrofit && i<sections;++i)
		if (!CanBuild(int(team),job.Section(map,i),type)) return false;
	const auto builders = preview ? Builders(team,mask) : BuildCrew(job,mask);
	if (!builders) return false;
	// Queued orders can start from a different position. Validate the
	// availability of a work spot now and plan the drive at handoff.
	if ((preview || append) && !SiteStops(*this,job,true).count) return false;
	if (preview) return true;
	projects.emplace(nextProject,job);
	if (!Assign(team,nextProject,builders,append))
	{
		projects.erase(nextProject);
		return false;
	}
	if (retrofit)
	{
		projects.at(nextProject).doorSite = *retrofit;
		for (auto i : retrofit->sections) buildings[i].retrofit = nextProject;
	}
	++nextProject;
	force.plastik -= job.Value();
	force.energy -= BlueprintFor(type).energy;
	return true;
}

void Mission::AdvanceQueue(SquadMember& worker)
{
	if (worker.tank) worker.tank->bladeCycle = 0;
	worker.work = 0;
	if (!worker.Alive()) { worker.buildQueue.clear(); return; }
	worker.order = {worker.Position()};
	worker.tank->patrol.target = worker.Position();
	while (!worker.buildQueue.empty())
	{
		const int id = worker.buildQueue.front();
		worker.buildQueue.erase(worker.buildQueue.begin());
		auto& next = projects.at(id);
		if (next.Started()) continue;
		if (ApproachSite(worker,next,id)) return;
		if (unsigned(worker.soldier->team)==Side()) Notify("No route   /   Site paused");
	}
}

void Mission::RemoveFoundation(int index)
{
	auto& b = buildings[unsigned(index)];
	if (b.type==Structure::Wall) walls.Remove(b.point);
	if (b.door) RemoveDoor(b);
	map.physics.remove_kinematic_box(b.body);
	b.health = b.project = 0;
	RefreshRoutes();
}

// Search only at handoff. Favor unattended plans and break distance
// ties by project ID on every LAN peer.
static void HelpNearby(Mission& mission, SquadMember& worker, unsigned side)
{
	constexpr float radius = 8*cellSize;
	const auto start = worker.Position();
	std::vector<std::pair<float,int>> nearby;
	for (const auto& [id,job] : mission.projects)
	{
		if (job.side!=side || job.Started() || job.assigned) continue;
		const float distance = GroundDistance(start,job.point);
		if (distance<=radius) nearby.emplace_back(distance,id);
	}
	std::ranges::sort(nearby);
	for (const auto& [distance,id] : nearby)
		if (mission.ApproachSite(worker,mission.projects.at(id),id)) return;
}

void Mission::EndProject(int id, ProjectEnd reason)
{
	// Remove this site before its crew looks for the next one.
	const auto ended = projects.extract(id);
	const auto& job = ended.mapped();
	if (job.type==Structure::Door)
		for (auto i : job.doorSite.sections) buildings[i].retrofit = 0;
	if (reason==ProjectEnd::Cancelled)
	{
		armies[job.side].plastik += job.Value();
		armies[job.side].energy += BlueprintFor(job.type).energy;
	}
	else armies[job.side].spentEnergy += BlueprintFor(job.type).energy;
	if (job.building>=0) RemoveFoundation(job.building);
	if (!job.Started()) ReleaseBuilders(id,job.side,false);
}

void Mission::ReleaseBuilders(int id, unsigned side, bool lookNearby)
{
	// A teammate may have started the site while it was still in another
	// dozer's queue. Never interrupt that dozer's current assignment.
	for (auto& worker : std::span(roster).subspan(side*teamSize,teamSize))
	{
		std::erase(worker.buildQueue,id);
		if (worker.work!=id) continue;
		AdvanceQueue(worker);
		if (lookNearby && !worker.work && worker.Alive() && !worker.pilot)
			HelpNearby(*this,worker,side);
	}
}

void Mission::HandOffSite(int id)
{
	auto& job = projects.at(id);
	job.setup = 0;
	job.installer = -1;
	job.assigned = false;
	if (job.sections==1)
	{
		ReleaseBuilders(id,job.side,true);
		return;
	}

	// A wall or wire drag keeps its order ID and remaining path. Give
	// the poured cell its own target, clock and share of the reservation.
	auto& site = projects[nextProject];
	site.type = job.type;
	site.side = job.side;
	site.point = job.point;
	site.turns = job.turns;
	site.progress = job.progress;
	site.building = job.building;
	site.missing = job.missing;
	site.wear = job.wear;
	buildings[unsigned(site.building)].project = nextProject++;

	job.point = map.yard.Surface(job.Section(map,1));
	--job.sections;
	job.building = -1;
	job.progress = job.missing = job.wear = 0;
	job.blocker = Construction::Blocker::None;
	for (auto& worker : std::span(roster).subspan(job.side*teamSize,teamSize))
	{
		if (worker.work!=id) continue;
		if (!worker.Alive() || !ApproachSite(worker,job,id)) AdvanceQueue(worker);
	}
}

// A truck that stops outside the footprint can still block the only way
// in. Check the dozer's planned approach, including the last corner.
static bool BlocksBuilder(const SquadMember& builder, Vec3 point, float radius)
{
	auto from = builder.Position();
	for (const auto& end : std::views::reverse(builder.tank->bends))
	{
		const auto leg = end-from;
		const auto fraction = std::clamp(dot(point-from,leg)/std::max(.01f,dot(leg,leg)),0.f,1.f);
		if (GroundDistance(point,from+leg*fraction)<radius) return true;
		from = end;
	}
	return false;
}

// Pick a nearby open cell beyond the footprint. Prefer a straight walk and
// keep separate destinations for a group leaving together.
static std::optional<Vec3> StepAside(Mission& mission, const SquadMember& unit, const Construction& job)
{
	auto& grid = unit.tank ? mission.tracks : mission.map.navigation;
	const auto pass = unit.RoutePass();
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
					if (grid.Blocked(unsigned(cell),pass)) continue;
					const auto point = grid.Position(cell);
					if (Overlap(point,size+1.f,job.point,HalfFootprint(job.type))) continue;
					const auto delta = point-from;
					float cost = simplegl::dot(delta,delta);
					if (grid.blocked[unsigned(cell)] & narrowRoad) cost += 1000;
					if (cost>=score) continue;
					if (routes.empty())
					{
						if (!grid.ClearSegment(from,point,pass)) continue;
					}
					else
					{
						const float distance = float(routes[unsigned(cell)])*grid.step;
						if (distance>60) continue;
						cost += distance*distance;
					}
					for (const auto& other : std::span(mission.roster).subspan(job.side*Mission::teamSize,Mission::teamSize))
					{
						if (&other==&unit || !other.Alive() || other.Passenger()) continue;
						const auto at = other.order.clearing ? other.order.yieldPoint :
							other.work ? other.order.goal : other.Position();
						if (Overlap(at,other.tank ? other.tank->spec.clearance : .6f,point,size+.6f) ||
							(unit.tank && other.work && BlocksBuilder(other,point,size+other.tank->spec.clearance)))
							cost += 1000;
					}
					if (cost<score) { best = point; score = cost; }
				}
			if (score<1000) break;
		}
		return best;
	};
	if (auto direct = findExit({})) return direct;
	return findExit(grid.Distances(grid.Index(grid.NearestOpen(from,pass)),pass));
}

static bool Occupies(Vec3 at, const Tank* vehicle, Vec3 point, float half)
{
	if (vehicle && at.y-point.y>=4) return false;
	return Overlap(at,vehicle ? vehicle->spec.clearance : .4f,point,half);
}

const char* Mission::InstantBuildError(const Construction& plan) const
{
	if (!plan.sections) return "Choose an open cell or extend a friendly wall";
	// Debug sites are fully funded. A wall drag must pass as a whole
	// before any section changes the world or the navigation grids.
	for (unsigned i=0;i<plan.sections;++i)
	{
		const auto p = map.yard.Surface(plan.Section(map,i));
		if (const auto* reason = FootprintError(int(plan.side),p,plan.type,&plan)) return reason;
		// There is no dozer to clear a site when placing instantly. Include
		// empty vehicles and ignore aircraft already clear of the ground.
		const float half = HalfFootprint(plan.type);
		for (const auto& unit : roster)
			if (unit.Alive() && !unit.tank && !unit.Passenger() && Occupies(unit.Position(),nullptr,p,half))
				return "Move units clear of this site";
		for (const auto& body : map.tanks)
		{
			const auto& tank = *body.actor;
			if (tank.armor && Occupies(tank.patrol.position,&tank,p,half)) return "Move vehicles clear of this site";
		}
	}
	return nullptr;
}

void Mission::ClearFootprint(int id, Construction& job)
{
	using Blocker = Construction::Blocker;
	const float half = HalfFootprint(job.type);
	for (auto& unit : roster)
	{
		if (!unit.Alive() || unit.Passenger()) continue;
		const auto* vehicle = unit.tank;
		if (!Occupies(unit.Position(),vehicle,job.point,half)) continue;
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
			const auto pass = unit.RoutePass();
			// A wall run keeps the same ID as its footprint advances. A spot
			// clear of the last section may be inside the next one. Include
			// the metre within which a driver considers itself parked.
			const auto stop = unit.order.yieldPoint;
			if (!grid.Blocked(unsigned(grid.Index(stop)),pass) &&
				(unit.order.clearing!=id || !Occupies(stop,vehicle,job.point,half+1))) continue;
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
		if (!tank.armor || tank.Remote() || tank.crew[0]) continue;
		if (Occupies(tank.patrol.position,&tank,job.point,half))
			job.blocker = std::max(job.blocker,unsigned(tank.team)==job.side ? Blocker::Manual : Blocker::Enemy);
	}
}

void Construction::Advance(int& plastik, int reserve)
{
	// The initial price is prepaid. Replace at most one lost unit per tick,
	// even if several dozers reached the site at the same time.
	if (missing)
	{
		if (plastik<=reserve)
		{
			blocker = Blocker::Funds;
			return;
		}
		--plastik;
		--missing;
	}
	progress = std::min(Required(),progress+MaxHealth());
}

void Mission::GatherBuilders()
{
	// Sample arrivals before any handoff. Even two adjacent sites need
	// separate visits, and a queued order cannot start twice on one tick.
	bool pending = false;
	for (auto& [id,job] : projects)
	{
		job.blocker = Construction::Blocker::None;
		if (job.Started()) continue;
		pending = true;
		job.installer = -1;
		job.assigned = false;
	}
	if (!pending) return;
	for (unsigned i=0;i<roster.size();++i)
	{
		auto& u = roster[i];
		if (!u.work || !u.Alive()) continue;
		auto& job = projects.at(u.work);
		job.assigned = true;
		u.tank->bladeCycle = 0;
		if (u.order.Yielding() || u.clinicGoal || u.pilot || job.installer>=0) continue;
		if (tracks.Blocked(unsigned(tracks.Index(u.order.goal)),u.tank->RoutePass()))
		{
			if (!ApproachSite(u,job,u.work)) AdvanceQueue(u);
		}
		else if (GroundDistance(u.Position(),u.order.goal)<=1.1f)
			job.installer = int(i);
	}

	// Take the same snapshot for traffic. An order picked up during a
	// handoff must not displace units until the next tick, in either ID order.
	for (auto& [id,job] : projects)
		if (job.assigned && job.type!=Structure::Door) ClearFootprint(id,job);
}

bool Mission::PrepareSite(int id, Construction& job)
{
	if (job.installer<0 || job.blocker!=Construction::Blocker::None)
	{
		job.setup = 0;
		return false;
	}

	// Keep the ghost passable until a dozer finishes its stroke.
	// Interrupting setup preserves the reservation and its queue.
	if (++job.setup<job.SetupTicks())
	{
		roster[unsigned(job.installer)].tank->bladeCycle = job.SetupFraction();
		return false;
	}
	if (job.type==Structure::Door) return true;
	if (FootprintError(int(job.side),job.point,job.type,&job))
	{
		job.setup = 0;
		return false;
	}
	job.building = Place(job.side,job.type,job.point,job.turns);
	buildings[unsigned(job.building)].project = id;
	RefreshRoutes();
	return true;
}

void Mission::Work()
{
	GatherBuilders();
	// A freshly detached wall section has already received its first tick.
	const int end = nextProject;
	for (auto it=projects.begin();it!=projects.end() && it->first<end;)
	{
		auto& [id,job] = *it++;
		const bool door = job.type==Structure::Door;
		if (door)
		{
			// A retrofit keeps the three original wall targets until it opens.
			const auto& site = job.doorSite;
			if (std::ranges::any_of(site.sections,[&](unsigned i) {
				const auto& b = buildings[i];
				return !b.Ready() || b.wall!=(0x11u<<site.axis);
			}))
			{
				if (job.side==Side()) Notify("Door cancelled   /   Wall changed   /   PLASTIK refunded");
				EndProject(id,ProjectEnd::Cancelled);
				continue;
			}
		}

		const bool starting = !job.Started();
		if (starting && !PrepareSite(id,job)) continue;
		const int reserve = job.type==Structure::Depot || Human(job.side) ? 0 : commanders[job.side].supplyReserve;
		job.Advance(armies[job.side].plastik,reserve);
		if (!door) buildings[unsigned(job.building)].health = job.Health();
		if (starting)
		{
			HandOffSite(id);
			continue;
		}
		if (job.progress<job.Required()) continue;
		if (door)
		{
			InstallDoor(job.doorSite);
			RefreshRoutes();
		}
		else
		{
			// Keep the same body and target index across completion.
			buildings[unsigned(job.building)].installedEnergy = BlueprintFor(job.type).energy;
			Activate(job.building);
			job.building = -1;
		}
		sounds.push_back({SoundEvent::Complete,job.point});
		if (job.side==Side()) Notify(door ? "Door ready   /   Friendly access only" : "Construction complete");
		EndProject(id,ProjectEnd::Completed);
	}
}

void Mission::Construct(unsigned side, Structure type, Vec3 p, unsigned turns)
{
	if (type==Structure::Door)
	{
		if (const auto site = FindDoorSite(side,PlanDoor(side,p).point)) InstallDoor(*site);
		return;
	}
	Activate(Place(side,type,map.yard.Surface(Snap(p,type)),turns));
}

// Buildings rotate in quarter turns, so the world-space collision box
// is still axis aligned even when its center is offset from the pivot.
static Obstacle Platform(const Building& b, float x, float z, float width, float depth, float h)
{
	const auto center = b.point+Front(b.facing+1)*x+Front(b.facing)*z+Vec3{0,h,0};
	return {center,b.facing%2 ? Vec3{width,h,depth} : Vec3{depth,h,width}};
}

std::array<Obstacle,3> Building::DepotParts() const
{
	// Blender and support posts. The strip below the chute stays drivable.
	return {Platform(*this,-.13f,-1.66f,3.16f,3.02f,Height()*.5f),
		Platform(*this,-5.1f,1.4f,.22f,.27f,3.5f),Platform(*this,5.14f,1.4f,.22f,.27f,3.5f)};
}

int Mission::Place(unsigned side, Structure type, Vec3 p, unsigned turns)
{
	auto& building = buildings.emplace_back(p,int(side),type,map.Facing(side,turns));
	building.health = building.MaxHealth();
	if (type==Structure::Wall) walls.Add(p,side);
	AddBuildingCollider(building);
	return int(buildings.size())-1;
}

// Register geometry independently of payment, construction and activation.
// A restored site already owns its production queues and wall connections.
void Mission::AddBuildingCollider(Building& building)
{
	const auto p = building.point;
	const auto type = building.type;
	const float h = building.Height()/2;
	if (type==Structure::Wall)
	{
		building.body = map.physics.add_kinematic_box(p,{WallLayout::halfWidth,h,WallLayout::halfWidth});
		UpdateWall(building,true);
		return;
	}
	const auto& platform = map.structures[unsigned(type)].platform;
	const auto center = (platform.min+platform.max)*.5f;
	const auto half = (platform.max-platform.min)*.5f;
	building.footprint = Platform(building,center.x,-center.z,half.x,half.z,h);
	if (type==Structure::Depot)
	{
		const auto pieces = building.DepotParts();
		building.body = map.physics.add_kinematic_box(p,pieces[0].half);
		std::array<simplegl::ColliderBox,3> parts;
		for (unsigned i=0;i<parts.size();++i)
			parts[i] = {simplegl::translation(pieces[i].center-p),pieces[i].half};
		map.physics.set_kinematic_boxes(building.body,parts);
	}
	else building.body = map.physics.add_kinematic_box(building.footprint.center,building.footprint.half);
}

void Mission::Activate(int index)
{
	auto& building = buildings[unsigned(index)];
	building.project = 0;
	const auto type = building.type;
	if (type==Structure::WirePost || (type==Structure::Tower && std::ranges::any_of(buildings,[&](const Building& b) {
		return b.Ready() && b.side==building.side && b.type==Structure::WirePost;
	}))) RefreshRoutes();
	const auto side = unsigned(building.side);
	const auto p = building.point;
	auto& force = armies[side];
	// The foundation already changed the navigation grid. Completion
	// adds a supply destination even though its collision stays the same.
	if (type==Structure::AmmoTent)
		for (auto& field : force.ammoRoutes) field.version.reset();
	if (type==Structure::Clinic)
		for (auto& field : force.clinicRoutes) field.version.reset();
	if (type==Structure::Depot) ++force.depotsBuilt;
	if (!building.Production()) return;
	auto& site = force.OpenSite(SiteType(type));
	site.built = true;
	site.building = unsigned(index);
	site.point = p;
	const auto direction = Front(building.facing);
	site.yard = p+direction*14;
	site.rally = Ground(site.yard+direction*19,true);
}

void Mission::DamageBuilding(std::size_t index, int damage, std::optional<Vec3> impact)
{
	auto& b = buildings[index];
	if (!b.health || damage<=0) return;
	// A hit can arrive between two decisions. AI memory must be the
	// same on every peer, independent of the local HUD and radio alarm.
	const auto side = unsigned(b.side);
	if (impact && b.Ready() && !Human(side) && (b.type==Structure::HQ ||
		(damage>=b.health && (Defense(b.type) || b.Production() || b.type==Structure::Depot))))
	{
		const auto offset = *impact-map.Home(side);
		if (dot(offset,offset)<75*75)
			commanders[side].UnderAttack(ticks,unsigned(dot(offset,Front(map.Facing(side,1)))>0),b.type==Structure::Turret);
	}
	if (b.project)
	{
		const int id = b.project;
		auto& job = projects.at(id);
		const int hit = std::min(damage,b.health);
		job.progress = std::max(0,job.progress-hit*job.Duration());
		// Split hits and sustained fire must shed the same amount. A lethal
		// hit also releases the unused reservation for this section only.
		const int price = Cost(job.type);
		job.wear += hit*price;
		const int lost = job.progress ? job.wear/job.MaxHealth() : price-job.missing;
		job.wear %= job.MaxHealth();
		job.missing += lost;
		ScatterPlastik(b,impact,lost);
		if (job.progress)
		{
			b.health = job.Health();
			return;
		}
		// Only the section under fire is lost. No refund, completed-building
		// debris or production teardown for an unfinished foundation.
		map.explosions.push_back({b.point,b.type==Structure::Wall ? 2.f : 3.f});
		if (job.side==Side()) Notify("Construction site destroyed");
		EndProject(id,ProjectEnd::Destroyed);
		return;
	}
	const int remaining = b.Salvage();
	b.health = std::max(0,b.health-damage);
	if (b.health)
	{
		ScatterPlastik(b,impact,remaining-b.Salvage());
		return;
	}
	RemoveBuilding(index,remaining);
}

std::optional<MeltOffer> Mission::MeltValue(unsigned side, std::size_t index)
{
	if (index>=buildings.size()) return {};
	const auto& b = buildings[index];
	// A crew, a crossing truck or a door retrofit owns the building until
	// it finishes. Never sell the team's only HQ.
	if (side!=unsigned(b.side) || !b.Ready() || b.type==Structure::HQ ||
		b.gunner || b.passage.slot>=0 || b.retrofit) return {};
	const int upgrade = b.Production() ? armies[side].FindSite(index)->Investment() : 0;
	return MeltOffer{index,(b.Salvage()+upgrade)/2,b.installedEnergy*b.health/(2*b.MaxHealth())};
}

bool Mission::MeltBuilding(unsigned side, std::size_t index)
{
	// Recheck on the assigned tick. A hit or a new arrival can change the
	// quote between clicking the button and execution on the LAN host.
	const auto refund = MeltValue(side,index);
	if (!refund) return false;
	auto& b = buildings[index];
	const int remaining = b.Salvage();
	b.health = 0;
	RemoveBuilding(index,remaining,refund);
	return true;
}

void Mission::RemoveBuilding(std::size_t index, int remaining, std::optional<MeltOffer> refund)
{
	auto& b = buildings[index];
	const auto time = AnimationTime(index,1);
	DestroyPassage(b);
	if (b.gunner) LoseControl(*b.gunner,b.point);
	auto& force = armies[unsigned(b.side)];
	map.physics.remove_kinematic_box(b.body);
	if (b.type==Structure::Wall) walls.Remove(b.point);
	if (b.door) RemoveDoor(b);
	if (b.type==Structure::Depot) --force.depotsBuilt;
	bool upgraded = false;
	if (b.Production())
	{
		auto& site = *force.FindSite(index);
		upgraded = site.Upgraded();
		remaining += site.Investment();
		for (const auto& order : site.queue)
		{
			force.plastik += order.Cost();
			force.energy += order.Energy();
		}
		site = {site.type};
	}
	if (refund)
	{
		force.plastik += refund->plastik;
		force.energy += refund->energy;
		force.spentEnergy -= refund->energy;
		b.meltUntil = ticks+Building::meltDuration;
		b.meltUpgrade = upgraded;
		// Free the footprint first so the residual stain is accessible.
		RefreshRoutes();
		map.Spill(b.point,remaining-refund->plastik,TeamColor(Team(b.side)));
		sounds.push_back({SoundEvent::Deposit,b.point});
		if (unsigned(b.side)==Side())
		{
			auto message = "Melted   +"+std::to_string(refund->plastik)+" PLASTIK";
			if (refund->energy) message += "   +"+std::to_string(refund->energy)+" energy";
			Notify(message);
		}
		return;
	}
	map.Shatter(b.point,Team(b.side),b.type,b.facing,remaining,b.gun,time,upgraded,b.wall);
	if (b.type==Structure::HQ)
	{
		Eliminate(unsigned(b.side));
		return;
	}
	RefreshRoutes();
	if (unsigned(b.side)==Side()) Notify(b.type==Structure::Depot && !force.depotsBuilt ?
		"Last depot lost   /   Build a depot to unload cargo" : "Building lost");
}

unsigned Mission::Strike(Team attacker, std::optional<std::size_t> body, Vec3 hit, int damage, float blast,
	std::span<const std::size_t> excluded)
{
	unsigned sides = 0;
	for (std::size_t i=0;i<buildings.size();++i)
	{
		const auto& b = buildings[i];
		if (!b.health || Team(b.side)==attacker) continue;
		const auto strike = [&](int amount) {
			sides |= 1u<<unsigned(b.side);
			Warn(unsigned(b.side),b.type==Structure::HQ ? Alarm::Home : Alarm::Base,b.point);
			DamageBuilding(i,amount,hit);
		};
		if (body==b.body) { strike(damage); continue; }
		if (blast<2) continue;
		// Measure splash from the nearest wall, not the center of a large factory.
		const auto local = hit-b.point;
		const float r = b.Radius();
		const auto nearest = b.door ? b.door->Nearest(local,b.facing) :
			Vec3{std::clamp(local.x,-r,r),std::clamp(local.y,0.f,b.Height()),std::clamp(local.z,-r,r)};
		const auto delta = nearest-local;
		const float d2 = simplegl::dot(delta,delta);
		if (d2>blast*blast) continue;
		std::optional<std::size_t> blocker;
		if (d2>.001f && map.physics.cast_ray(hit,delta,&blocker,excluded) && blocker!=b.body) continue;
		strike(6);
	}
	return sides;
}

// Losing the HQ retires the whole faction in one simulation step. Keep
// building and roster indices stable for in-flight orders and LAN replay.
void Mission::Eliminate(unsigned side)
{
	auto& force = armies[side];
	force.eliminated = true;
	commanders[side].contact = {};
	commanders[side].posts = {};
	for (auto& bot : commanders)
		if (bot.contact.enemy==int(side)) bot.contact = {};
	const auto tint = TeamColor(Team(side));
	std::erase_if(projects,[&](const auto& item) {
		const auto& job = item.second;
		if (job.side!=side) return false;
		map.Spill(job.point,job.Value(),tint);
		force.spentEnergy += BlueprintFor(job.type).energy;
		return true;
	});
	std::erase_if(mines,[&](const Mine& mine) {
		if (mine.side!=side) return false;
		map.Spill(mine.point,Spec(mine.kind).plastik,tint);
		return true;
	});
	for (auto& body : map.tanks)
		if (unsigned(body.actor->team)==side) body.actor->Damage(body.actor->armor);
	for (unsigned i=side*teamSize;i<(side+1)*teamSize;++i)
	{
		auto& member = roster[i];
		if (!member.enlisted) continue;
		Leave(member);
		if (member.pilot) Release(*member.pilot);
		auto& unit = *member.soldier;
		if (member.tank) map.Spill(member.Position(),unit.material,tint);
		unit.Kill();
		unit.health = 0;
		unit.parked = true;
		member = {};
		member.soldier = &unit;
	}
	for (auto& b : buildings)
	{
		if (!b.health || unsigned(b.side)!=side) continue;
		const int remaining = b.Salvage();
		const auto time = AnimationTime(std::size_t(&b-buildings.data()),1);
		b.health = 0;
		if (b.gunner) Release(*b.gunner);
		map.physics.remove_kinematic_box(b.body);
		if (b.type==Structure::Wall) walls.Remove(b.point);
		if (b.door) RemoveDoor(b);
		if (b.project) { b.project = 0; continue; }
		const auto* site = b.Production() ? force.FindSite(std::size_t(&b-buildings.data())) : nullptr;
		map.Shatter(b.point,Team(side),b.type,b.facing,remaining,b.gun,time,site && site->Upgraded(),b.wall);
	}
	for (const auto& call : force.calls)
	{
		force.plastik += call.Material();
		if (call.Pending()) force.energy += Spec(call.power).energy;
	}
	force.calls.clear();
	// The bank and outstanding orders become neutral salvage, never an
	// immediate payout to the attacker. The HQ site may already be gone.
	map.Spill(map.Headquarters(Team(side)),force.plastik,tint);
	for (auto& site : force.sites)
	{
		int stock = site.Investment();
		for (const auto& order : site.queue)
		{
			stock += order.Cost();
			force.energy += order.Energy();
		}
		map.Spill(site.point,stock,tint);
		site = {site.type};
	}
	map.Spill(map.Headquarters(Team(side)),force.energy,{70,204,255},ResourceKind::Energy);
	force.energy = 0;
	force.sargeWait = 0;
	force.strength = force.builders = force.purchases = force.depotsBuilt = force.plastik = 0;
	RefreshRoutes();
	Plan();
	Notify(side==Side() ? "HQ destroyed   /   Team eliminated" : "Enemy HQ destroyed   /   Team eliminated");
}
