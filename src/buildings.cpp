#include "mission.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

using simplegl::Vec3;

static float Range(Vec3 a, Vec3 b)
{
	return std::hypot(a.x-b.x,a.z-b.z);
}

Vec3 Snap(Vec3 point, Structure type)
{
	// Snap the lower corner, keeping even footprints on grid intersections.
	const float half = HalfFootprint(type);
	const auto axis = [half](float value, float origin) {
		return origin+half+cellSize*std::floor((value-origin-half)/cellSize+.5f);
	};
	return {axis(point.x,-Yard::extent),0,axis(point.z,-Yard::extent)};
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
	if (!paid && force.plastik < Cost(type)) return "Not enough PLASTIK";
	if (type==Structure::Door)
		return FindDoorSite(unsigned(side),p,paid) ? nullptr : "Choose three straight, finished friendly wall sections";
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

	if (!Yard::Contains(p,radius)) return "Outside the map";
	// Keep the objective playable even before the first HQ is ordered.
	if (Overlap(p,radius,Yard::summit,HalfFootprint(Structure::HQ))) return "Reserved for the hill HQ";
	if (map.yard.TouchesFence(p,radius)) return "The ramps are still closed";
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
			if (u.work || u.clinicGoal) continue;
			if (u.order.repair<0) return bit;
			// A new construction order can recall a repair crew if all are busy.
			if (!chosen) chosen = bit;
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

bool Mission::ApproachSite(SquadMember& worker, const Construction& job, bool preview, int id, int repair)
{
	const auto start = worker.Position();
	const auto face = Facing(job.side,job.turns);
	const bool door = job.type==Structure::Door;
	const float reach = door ? 11.f : HalfFootprint(job.type)+6;
	const auto pass = Access(Team(job.side));
	Vec3 approach{};
	float shortest = 1e6f;
	constexpr float occupied = 1000.f; // More than the diagonal of the map.
	bool sharing = false;
	// Prefer distinct positions along the nearest face. Keep a fallback for
	// tight spaces where only one side is accessible.
	for (float offset : {0.f,6.f,-6.f})
	{
		if (offset && !sharing && shortest<occupied) break;
		for (unsigned turn : {0u,2u,1u,3u})
		{
			if (turn%2 && job.type==Structure::Wall && job.sections>1 && shortest<occupied) continue;
			if (door && turn%2) continue;
			const auto outward = door ? WallGrid::Direction((job.turns+2+turn*2)%8) : Front(face+turn);
			const auto cell = tracks.Index(job.point+outward*reach+Vec3{-outward.z,0,outward.x}*offset);
			const auto at = tracks.Position(cell);
			if (tracks.blocked[unsigned(cell)] || Range(at,job.point)<reach-1.5f) continue;
			if (preview) return true;
			float distance = Range(start,at);
			for (unsigned i=job.side*squad;i<(job.side+1)*squad;++i)
			{
				const auto& other = roster[i];
				if (&other==&worker || other.work!=id || other.order.repair!=repair) continue;
				sharing = true;
				if (Range(other.order.goal,at)<5.9f) distance += occupied;
			}
			if (distance>=shortest) continue;
			if (!tracks.ClearSegment(start,at,pass) &&
				tracks.Distances(tracks.Index(tracks.NearestOpen(start,pass)),pass)[unsigned(cell)]>10000) continue;
			approach = at;
			shortest = distance;
		}
	}
	if (shortest==1e6f) return false;
	worker.work = id;
	worker.order = {approach};
	worker.order.repair = repair;
	worker.tank->patrol.target = start;
	return true;
}

int Mission::RepairBudget(unsigned side) const
{
	const auto& force = armies[side];
	if (Human(side)) return force.plastik;
	// An AI commander retains the cost of replacing a truck, or a depot
	// when it has lost its last unloading point.
	const int reserve = force.depotsBuilt ? fleet[unsigned(VehicleKind::Truck)].price : Cost(Structure::Depot);
	return force.plastik-reserve;
}

// Completed buildings keep their collider, production and weapons during repairs.
// A repair order only borrows the construction approach search, never a project.
bool Mission::SendToRepair(SquadMember& worker, int index)
{
	const auto& b = buildings[unsigned(index)];
	const auto side = unsigned(worker.soldier->team);
	if (b.side!=int(side) || !b.Ready() || b.health>=b.MaxHealth()) return false;
	const Construction site{b.type,b.point,b.door ? b.facing : (b.facing+4-Facing(side,0))%4,0,1,side};
	return ApproachSite(worker,site,false,0,index);
}

void Mission::Repair(SquadMember& worker)
{
	auto& order = worker.order;
	const auto side = unsigned(worker.soldier->team);
	const int budget = RepairBudget(side);
	const auto here = worker.Position();
	const auto damaged = [&](const Building& b) {
		return b.side==int(side) && b.Ready() && b.health<b.MaxHealth();
	};
	if (order.repair>=0)
	{
		auto& b = buildings[unsigned(order.repair)];
		if (!damaged(b)) { worker.StopRepair(); return; }
		if (tracks.blocked[unsigned(tracks.Index(order.goal))])
		{
			if (!SendToRepair(worker,order.repair)) worker.StopRepair();
			return;
		}
		if (Range(here,order.goal)>1.1f) return;

		// Reverse damage accounting exactly. Each worker reads the HP left by
		// the previous worker, including fractional-value rounding boundaries.
		const int price = b.RepairCost();
		if (budget<price) return;
		armies[side].plastik -= price;
		++b.health;
		if (b.health==b.MaxHealth()) worker.StopRepair();
		return;
	}

	// Wait for the current move (including a factory rally) to finish.
	if (order.hold || order.patrol || order.focus>=0 || order.structure>=0 ||
		order.escort>=0 || Range(here,order.goal)>1.1f || budget<0) return;
	constexpr float radius = 8*cellSize;
	std::vector<std::pair<float,int>> candidates;
	for (unsigned i=0;i<buildings.size();++i)
	{
		const auto& b = buildings[i];
		if (!damaged(b)) continue;
		const auto d = b.point-here;
		const float distance = d.x*d.x+d.z*d.z;
		if (distance<=radius*radius) candidates.emplace_back(distance,int(i));
	}
	std::ranges::sort(candidates);
	for (const auto& [distance,index] : candidates)
		if (SendToRepair(worker,index)) return;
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
	if (type==Structure::Door) return sections==1 && Build(PlanDoor(unsigned(side),p),preview,mask,append);
	return Build({type,map.yard.Surface(Snap(p,type)),turns,0,sections,unsigned(side)},preview,mask,append);
}

bool Mission::Build(const Construction& job, bool preview, std::optional<std::uint64_t> mask, bool append)
{
	const auto type = job.type;
	const auto sections = job.sections, team = job.side;
	if (!sections || sections>Construction::mapCells || (type!=Structure::Wall && sections!=1)) return false;
	std::optional<DoorSite> retrofit;
	if (type==Structure::Door)
	{
		retrofit = FindDoorSite(team,job.point);
		if (!retrofit || retrofit->axis!=job.turns) return false;
	}
	const auto builders = Builders(team,mask);
	if (!builders) return false;
	if (type==Structure::HQ && job.point.x==0 && job.point.z==0)
		for (const auto& [id,other] : projects)
			if (other.side==team && other.type==type)
				return preview || Assign(team,id,builders,append);
	auto& force = armies[team];
	if (force.plastik<job.Value()) return false;
	for (unsigned i=0;!retrofit && i<sections;++i)
		if (!CanBuild(int(team),job.Section(i),type)) return false;
	if (!ApproachSite(roster[team*squad+unsigned(std::countr_zero(builders))],job,true)) return false;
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
	if (b.type==Structure::Wall) walls.Remove(b.point);
	if (b.door) RemoveDoor(b);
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

// Search only at handoff. A dozer can help another crew or resume a paid
// site with no crew. Break distance ties by project ID on every LAN peer.
static void HelpNearby(Mission& mission, SquadMember& worker, unsigned side)
{
	constexpr float radius = 8*cellSize;
	const auto start = worker.Position();
	std::vector<std::pair<float,int>> nearby;
	for (const auto& [id,job] : mission.projects)
	{
		if (job.side!=side) continue;
		const float distance = Range(start,job.point);
		if (distance<=radius) nearby.emplace_back(distance,id);
	}
	std::ranges::sort(nearby);
	for (const auto& [distance,id] : nearby)
		if (mission.ApproachSite(worker,mission.projects.at(id),false,id)) return;
}

void Mission::EndProject(int id, ProjectEnd reason)
{
	// Remove this site before its crew looks for the next one.
	const auto ended = projects.extract(id);
	const auto& job = ended.mapped();
	if (job.type==Structure::Door)
		for (auto i : job.doorSite.sections) buildings[i].retrofit = 0;
	if (reason==ProjectEnd::Cancelled) armies[job.side].plastik += job.Value();
	if (job.building>=0) RemoveFoundation(job.building);
	// A teammate can finish a site before another crew even starts it.
	for (unsigned i=job.side*squad;i<(job.side+1)*squad;++i)
	{
		auto& u = roster[i];
		std::erase(u.buildQueue,id);
		if (u.work!=id) continue;
		AdvanceQueue(u);
		if (reason==ProjectEnd::Completed && !u.work && u.Alive() && !u.pilot)
			HelpNearby(*this,u,job.side);
	}
	if (hillSite>=0 && buildings[unsigned(hillSite)].project==id) SyncHillSite();
}

void Mission::NextSection(int id)
{
	auto& job = projects.at(id);
	job.point = map.yard.Surface(job.Section(1));
	--job.sections;
	job.progress = 0;
	job.missing = job.wear = 0;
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
		const auto p = map.yard.Surface(plan.Section(i));
		if (const auto* reason = FootprintError(int(plan.side),p,plan.type,&plan)) return reason;
		if (plan.type==Structure::HQ && std::ranges::any_of(projects,[](const auto& entry){
			return entry.second.type==Structure::HQ;
		})) return "Hill HQ already under construction";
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
		if (!tank.armor || tank.Remote() || tank.crew[0]) continue;
		if (Occupies(tank.patrol.position,&tank,job.point,half))
			job.blocker = std::max(job.blocker,unsigned(tank.team)==job.side ? Blocker::Manual : Blocker::Enemy);
	}
}

bool Construction::Advance(int& plastik)
{
	// Each working dozer replaces one missing unit from the bank per tick.
	// A paused job costs nothing. Never bill two dozers for the same chip.
	if (missing)
	{
		if (!plastik)
		{
			blocker = Blocker::Funds;
			builders = 0;
			return false;
		}
		if (plastik<missing) builders = std::min(builders,unsigned(plastik));
		const int replaced = std::min(missing,int(builders));
		plastik -= replaced;
		missing -= replaced;
	}
	progress = std::min(Required(),progress+int(builders)*MaxHealth());
	return true;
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
		if (u.order.clearing || u.clinicGoal) continue;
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
		if (job.type==Structure::Door)
		{
			// Keep the original walls live and damageable until the retrofit
			// is fitted. Losing a required section cancels only the upgrade.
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
			if (!job.builders || !job.Advance(armies[job.side].plastik) || job.progress<job.Required()) continue;
			InstallDoor(site);
			RefreshRoutes();
			sounds.push_back({SoundEvent::Complete,job.point});
			if (job.side==Side()) Notify("Door ready   /   Friendly access only");
			EndProject(id,ProjectEnd::Completed);
			continue;
		}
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
		if (!job.Advance(armies[job.side].plastik)) continue;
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
		EndProject(id,ProjectEnd::Completed);
	}
	if (!hillChanged) return;
	if (hill<0) SyncHillSite();
	else
		for (auto it=projects.begin();it!=projects.end();)
		{
			const auto& [id,job] = *it++;
			if (job.type==Structure::HQ) EndProject(id,ProjectEnd::Cancelled);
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

int Mission::Place(unsigned side, Structure type, Vec3 p, unsigned turns)
{
	auto& building = buildings.emplace_back(p,int(side),type,Facing(side,turns));
	building.health = building.MaxHealth();
	const float h = building.Height()/2, r = building.Radius();
	Vec3 half{r,h,r};
	if (type==Structure::Wall)
	{
		walls.Add(p,side);
		building.body = map.physics.add_kinematic_box(p,{WallLayout::halfWidth,h,WallLayout::halfWidth});
		UpdateWall(building);
		return int(buildings.size())-1;
	}
	// The tent entrances follow local -Z. Rotate the narrow side with the ghost.
	if (type==Structure::Clinic) (building.facing%2 ? half.x : half.z) = 2.7f;
	if (type==Structure::AmmoTent) (building.facing%2 ? half.x : half.z) = 1.6f;
	// Keep the truck lane in front of the blender open to incoming fire.
	if (type==Structure::Depot)
	{
		(building.facing%2 ? half.z : half.x) = 3.5f;
		p = p-Front(building.facing)*2;
	}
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
		force.footAmmo.version.reset();
		force.groundAmmo.version.reset();
	}
	if (type==Structure::Clinic)
	{
		force.footClinic.version.reset();
		force.groundClinic.version.reset();
	}
	if (type==Structure::Depot) ++force.depotsBuilt;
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
	// Driver probes use terrain and resources only. Building contacts
	// are resolved against the actual model footprint in DrivingGrid.
	drivingCells = map.navigation.blocked;
	map.navigation.passes = tracks.passes = 0;
	driving.Clear();
	for (auto& building : buildings)
	{
		if (!building.health) continue;
		if (building.type==Structure::Wall) UpdateWall(building);
		driving.Add(unsigned(&building-buildings.data()),building);
		if (building.door)
		{
			RouteDoor(building);
			continue;
		}
		const float radius = building.Radius()+.9f, trackRadius = building.TrackRadius();
		const int center = tracks.Index(building.point);
		const int span = int(std::ceil(trackRadius/tracks.step));
		for (int z=-span; z<=span; ++z)
			for (int x=-span; x<=span; ++x)
			{
				const unsigned cell = unsigned(center+x+z*tracks.width);
				if (cell>=tracks.blocked.size()) continue;
				const auto offset = tracks.Position(int(cell))-building.point;
				const float d = std::max(std::abs(offset.x),std::abs(offset.z));
				if (d<radius) map.navigation.blocked[cell]=1;
				if (d<trackRadius) tracks.blocked[cell]=1;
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

void Mission::DamageBuilding(std::size_t index, int damage, std::optional<Vec3> impact)
{
	auto& b = buildings[index];
	if (!b.health || damage<=0) return;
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
			if (b.OnHill()) SyncHillSite();
			return;
		}
		// Only the section under fire is lost. No refund, completed-building
		// debris or production teardown for an unfinished foundation.
		map.explosions.push_back({b.point,b.type==Structure::Wall ? 2.f : 3.f});
		if (job.side==Side()) Notify("Construction site destroyed");
		if (job.sections==1) EndProject(id,ProjectEnd::Destroyed);
		else
		{
			RemoveFoundation(job.building);
			job.building = -1;
			NextSection(id);
		}
		return;
	}
	int remaining = b.Salvage();
	b.health = std::max(0,b.health-damage);
	if (b.health)
	{
		ScatterPlastik(b,impact,remaining-b.Salvage());
		return;
	}
	const int cycle = b.door ? b.door->tick : b.passage.tick;
	DestroyPassage(b);
	if (b.gunner) Release(*b.gunner);
	auto& force = armies[unsigned(b.side)];
	map.physics.remove_kinematic_box(b.body);
	if (b.type==Structure::Wall) walls.Remove(b.point);
	if (b.door) RemoveDoor(b);
	if (b.type==Structure::Depot) --force.depotsBuilt;
	bool upgraded = false;
	if (b.Production())
	{
		auto& site = *force.FindSite(index);
		upgraded = site.upgraded;
		if (upgraded) remaining += Recruitment{.upgrade=true}.Cost();
		for (const auto& order : site.queue) force.plastik += order.Cost();
		site = {site.type};
	}
	map.Shatter(b.point,Team(b.side),b.type,b.facing,remaining,b.gun,cycle,upgraded,b.wall);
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
	RefreshRoutes();
	if (unsigned(b.side)==Side()) Notify(b.type==Structure::Depot && !force.depotsBuilt ?
		"Last depot lost   /   Build a depot to unload PLASTIK" : "Building lost");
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

void Mission::Strike(Team attacker, std::optional<std::size_t> body, Vec3 hit, int damage, float blast,
	std::span<const std::size_t> excluded)
{
	for (std::size_t i=0;i<buildings.size();++i)
	{
		const auto& b = buildings[i];
		if (!b.health || Team(b.side)==attacker) continue;
		const auto strike = [&](int amount) {
			Warn(unsigned(b.side),b.OnHill() ? Alarm::Hill : b.type==Structure::HQ ? Alarm::Home : Alarm::Base,b.point);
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
}

// Losing the HQ retires the whole faction in one simulation step. Keep
// building and roster indices stable for in-flight orders and LAN replay.
void Mission::Eliminate(unsigned side)
{
	auto& force = armies[side];
	force.eliminated = true;
	const auto tint = TeamColor(Team(side));
	std::erase_if(projects,[&](const auto& item) {
		const auto& job = item.second;
		if (job.side!=side) return false;
		map.Spill(job.point,job.Value(),tint);
		return true;
	});
	if (hillSite>=0) SyncHillSite();
	std::erase_if(mines,[&](const Mine& mine) {
		if (mine.side!=side) return false;
		map.Spill(mine.point,Mine::price,tint);
		return true;
	});
	for (auto& body : map.tanks)
		if (unsigned(body.actor->team)==side) body.actor->Damage(body.actor->armor);
	for (unsigned i=side*squad;i<(side+1)*squad;++i)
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
		const int doorTick = b.door ? b.door->tick : 0;
		b.health = 0;
		if (b.gunner) Release(*b.gunner);
		map.physics.remove_kinematic_box(b.body);
		if (b.type==Structure::Wall) walls.Remove(b.point);
		if (b.door) RemoveDoor(b);
		if (b.project) { b.project = 0; continue; }
		const auto* site = b.Production() ? force.FindSite(std::size_t(&b-buildings.data())) : nullptr;
		map.Shatter(b.point,Team(side),b.type,b.facing,remaining,b.gun,doorTick,site && site->upgraded,b.wall);
	}
	if (King()==int(side)) { hill = -1; holdTicks = 0; }
	// The bank and outstanding orders become neutral salvage, never an
	// immediate payout to the attacker. The HQ site may already be gone.
	map.Spill(Map::Headquarters(Team(side)),force.plastik,tint);
	for (auto& site : force.sites)
	{
		int stock = site.upgraded ? Recruitment{.upgrade=true}.Cost() : 0;
		for (const auto& order : site.queue) stock += order.Cost();
		map.Spill(site.point,stock,tint);
		site = {site.type};
	}
	force.sargeWait = 0;
	force.strength = force.builders = force.purchases = force.depotsBuilt = force.plastik = 0;
	RefreshRoutes();
	Plan();
	Notify(side==Side() ? "HQ destroyed   /   Team eliminated" : "Enemy HQ destroyed   /   Team eliminated");
}
