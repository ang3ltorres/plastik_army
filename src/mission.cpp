#include "mission.hpp"
#include "simulation.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <stdexcept>

using simplegl::Vec3;
constexpr float pi = std::numbers::pi_v<float>;

static float Range(Vec3 a, Vec3 b)
{
	return sim::hypot(a.x-b.x,a.z-b.z);
}

bool SquadMember::Alive() const
{
	return enlisted && (tank ? tank->armor : Actor().health);
}

Vec3 SquadMember::Position() const
{
	return tank ? tank->patrol.position : Actor().character.feet();
}

Vec3 Mission::Position(int i) const
{
	return roster[unsigned(i)].Position();
}

static void Park(Marksman& unit)
{
	unit.parked = true;
	unit.character.set_external_position(unit.spawn-Vec3{0,100,0});
}

unsigned SquadMember::Seat() const
{
	if (!tank || tank->Remote()) return 0;
	return unsigned(std::ranges::find(tank->crew,this)-tank->crew.begin());
}

void Tank::ArrangeCrew()
{
	// Stable promotion preserves boarding order on exits and disconnects.
	std::array<SquadMember*,4> ordered{};
	unsigned n = 0;
	for (bool human : {true,false})
		for (auto* member : crew)
			if (member && bool(member->pilot)==human) ordered[n++] = member;
	crew = ordered;
}

void Mission::SetCrew(SquadMember& member, Tank* tank)
{
	if (auto* parked = member.tank)
	{
		parked->crew[member.Seat()] = nullptr;
		parked->ArrangeCrew();
		if (!parked->crew[0])
		{
			parked->patrol.previous = parked->patrol.target = parked->patrol.position;
			parked->patrol.previous_heading = parked->patrol.heading;
			parked->RememberPose();
		}
	}
	member.tank = tank;
	if (!tank) return;
	const auto seat = std::ranges::find(tank->crew,nullptr);
	if (unsigned(seat-tank->crew.begin())>=tank->Seats()) throw std::logic_error("Vehicle crew overflow");
	*seat = &member;
	tank->ArrangeCrew();
	Park(*member.soldier);
}

// Two of Hill's toys occupy the default depot pad. Slide the pad toward
// the field in whole cells, one column in from the base's wall line.
static Vec3 DepotPad(const Map& map, unsigned side)
{
	const auto forward = Front(map.Facing(side,0)), right = Front(map.Facing(side,1));
	const auto pad = map.Home(side)-forward*4-right*18;
	constexpr float clearance = HalfFootprint(Structure::Depot)+fleet[unsigned(VehicleKind::Truck)].clearance;
	const auto& yard = map.yard;
	for (int i=0;i<=8;++i)
	{
		const auto p = i ? pad+(forward*float(i)+right)*cellSize : pad;
		if (!yard.Contains(p,clearance)) break;
		const auto blocks = [&](const Resource& site) {
			const auto d = site.shape.center-p;
			return std::abs(d.x)<site.shape.half.x+clearance && std::abs(d.z)<site.shape.half.z+clearance;
		};
		if (std::ranges::none_of(yard.resources,blocks)) return p;
	}
	return pad;
}

Mission::Mission(Map& world, unsigned count, const MatchSetup& settings, unsigned players, Team start, bool resume) :
	map(world), drops(std::max(4u,map.yard.rules.padCount)), armies(map.starts.size()), vision(armies.size()),
	roster(armies.size()*teamSize), participants(players), setup(settings), tracks(map.navigation),
	routePreview(map.navigation), commanders(armies.size())
{
	PrepareRoads();
	if (!resume) DeployBases(count,players,start);
	CreatePilots(count);
	ConfigureTeams(start);
	for (auto& sight : vision)
	{
		sight.bases.resize(armies.size());
		sight.Initialize(int(map.yard.extent));
	}
	if (resume)
	{
		// Loading provides every soldier, vehicle and structure. Running the
		// opening economy here would issue free crews and duplicate bodies.
		for (unsigned i=0;i<roster.size();++i) roster[i].soldier = map.units[i];
		return;
	}
	for (unsigned i = 0; i < roster.size(); ++i)
	{
		auto& member = roster[i];
		auto& unit = *map.units[i];
		const unsigned side = i/teamSize, slot = i%teamSize;
		member.soldier = &unit;
		member.enlisted = int(slot) < armies[side].strength;
		if (!member.enlisted) Park(unit);
		unit.pace = .45f;
		unit.rank = slot==0 ? Rank::Sarge : Rank::Grunt;
		unit.material = member.enlisted ? Spec(unit.rank).price : 0;
		if (unit.rank==Rank::Sarge)
		{
			unit.health = unit.MaxHealth();
			unit.Equip(Spec(unit.rank).weapon);
		}
		unit.heading = sim::atan2(Front(map.Facing(side,0)).x,Front(map.Facing(side,0)).z);
		member.order.goal = member.Position();
		member.groups = member.automaticGroup = slot==0 ? 128u : slot <= 2 ? 1u : 2u;
		member.selected = !side && member.enlisted && unit.rank!=Rank::Sarge;
	}
	// All sides get one piloted truck, so the economy is working at launch.
	for (unsigned side=0;side<armies.size();++side)
	{
		if (armies[side].eliminated) continue;
		const auto truck = Ground(map.Home(side)-Front(map.Facing(side,1))*8,true,TruckAccess(Team(side)));
		Deploy(side,{VehicleKind::Truck},truck,truck);
		// Three infantry already exist. Issue a grunt for every additional
		// field player once, never manufacture replacement lives on death.
		const int soldiers = std::popcount(players&setup.Slots(side))-1;
		for (int i=3;i<soldiers;++i)
		{
			const auto point = Ground(map.Home(side)+Front(map.Facing(side,0))*9+
				Front(map.Facing(side,1))*(float(i-3)*2-3),false,Access(Team(side)));
			Deploy(side,{.rank=Rank::Grunt},point,point);
		}
	}
	AssignSoldiers(true);
	UpdateVision();
	noticeTime = 0;
}

void Mission::DeployBases(unsigned count, unsigned players, Team start)
{
	for (unsigned side=0;side<armies.size();++side)
	{
		const auto team = Team(side);
		auto& army = armies[side];
		const bool human = count==1 ? team==start : (players&setup.Slots(unsigned(team)))!=0;
		if (!human && setup.bots[unsigned(team)]==MatchSetup::closed)
		{
			army.eliminated = true;
			army.strength = army.plastik = army.energy = 0;
			continue;
		}
		army.plastik = setup.plastik<0 ? map.yard.rules.plastik : setup.plastik;
		army.energy = setup.energy<0 ? map.yard.rules.energy : setup.energy;
		Construct(unsigned(team),Structure::Depot,DepotPad(map,unsigned(team)));
	}
	for (unsigned side=0;side<armies.size();++side)
		if (!armies[side].eliminated) Construct(side,Structure::HQ,map.Headquarters(Team(side)));
	RefreshRoutes();
}

void Mission::CreatePilots(unsigned count)
{
	for (unsigned slot=unsigned(pilots.size());slot<count;++slot)
	{
		pilots.push_back(std::make_unique<Player>(map.physics,Team(setup.teams[slot])));
		pilots.back()->character.set_external_position({0,-120,0});
	}
}

void Mission::ConfigureTeams(Team startingTeam)
{
	const bool solo = pilots.size()==1;
	if (solo) participants = 1u<<unsigned(startingTeam);
	for (unsigned i=0;i<pilots.size();++i)
	{
		auto& player = *pilots[i];
		player.team = solo ? startingTeam : Team(setup.teams[i]);
		player.character.set_collision_groups(Access(player.team));
	}
}

NavigationGrid& Mission::PreviewTracks()
{
	routePreview.blocked = tracks.blocked;
	routePreview.passes = tracks.passes;
	routePreview.fields.clear();
	return routePreview;
}

Role Mission::PlayerRole(unsigned slot) const
{
	if (pilots.size()==1) return Role::Solo;
	const auto side = setup.teams[slot];
	if (std::popcount(Slots(side)&participants)<=1) return Role::Solo;
	return setup.Leader(side,participants)==slot ? Role::Commander : Role::Soldier;
}

bool Mission::CanReplace(const Player& player) const
{
	const auto leader = setup.Leader(unsigned(player.team),participants);
	return leader<pilots.size() && pilots[leader].get()==&player && PlayerRole(leader)==Role::Commander;
}

void Mission::LoseControl(Player& player, Vec3 point)
{
	// Infantry, gun emplacements and vehicle optics use first person.
	// Use replicated input so every peer makes the same decision.
	const auto* vehicle = player.controlled<0 ? nullptr : roster[unsigned(player.controlled)].tank;
	const bool firstPerson = !vehicle || (vehicle->Armed() && (player.buttons&Player::Aim));
	Release(player);
	if (firstPerson) player.redeployFrom = point;
	else
		for (unsigned slot=0;slot<pilots.size();++slot)
			if (pilots[slot].get()==&player && PlayerRole(slot)==Role::Soldier)
				player.redeployFrom = point;
}

void Mission::AssignSoldiers(bool opening)
{
	for (unsigned slot=0;slot<pilots.size();++slot)
	{
		auto& player = *pilots[slot];
		if (!opening && !player.redeployFrom) continue;
		const bool soldier = PlayerRole(slot)==Role::Soldier;
		const auto side = unsigned(player.team);
		const bool connected = pilots.size()==1 ? Human(side) : (participants&(1u<<slot))!=0;
		if (!connected || player.InControl() || armies[side].eliminated || (opening && !soldier))
		{
			player.redeployFrom.reset();
			continue;
		}

		// Resolve simultaneous casualties in seat order. Roster order breaks
		// distance ties and gives the opening infantry to the lobby seats.
		const auto base = side*teamSize;
		int next = -1;
		float best = std::numeric_limits<float>::max();
		for (unsigned i=base;i<base+teamSize;++i)
		{
			const auto& member = roster[i];
			if (member.pilot || !member.Alive() || member.soldier->facility>=0 || member.Passenger()) continue;
			if (opening)
			{
				if (member.tank) continue;
				next = int(i);
				break;
			}
			const auto delta = member.Position()-*player.redeployFrom;
			const float distance = dot(delta,delta);
			if (distance<best) { best = distance; next = int(i); }
		}
		if (next>=0) Take(player,next);
		// A commander without a replacement can keep managing the army.
		// Do not pull them out of RTS when a factory finishes later.
		else if (!soldier) player.redeployFrom.reset();
		// A saved base can have fewer infantry than its new field players.
		// Wait for a recruit without granting extra units or resources.
		else if (opening) player.redeployFrom = map.Home(side);
	}
}

void Mission::SetParticipants(unsigned mask)
{
	const auto previous = participants;
	participants = mask;
	if (pilots.size()>1)
		for (unsigned slot=0;slot<pilots.size();++slot)
			if (!(mask&(1u<<slot))) Release(*pilots[slot]);
	for (unsigned side=0;side<armies.size();++side)
	{
		const auto slots = Slots(side);
		if ((previous & slots) || !Human(side)) continue;
		commanders[side].raid = {};
		commanders[side].posts = {};
		commanders[side].rally = {};
		commanders[side].watch = {};
		commanders[side].contact = {};
		armies[side].supplies.runner = -1;
		// A captain inherited from the AI may still be running an assault.
		auto& captain = roster[side*teamSize];
		captain.order = {captain.Position()};
		captain.soldier->brain.velocity = {};
		if (ArmyMen::StanceFor(captain.soldier->motion).upright) captain.soldier->motion = Motion::Standing;
	}
}

void Mission::KillSelected(unsigned side, UnitMask mask)
{
	if (phase!=Phase::Live) return;
	int killed = 0;
	for (unsigned i=side*teamSize; i<(side+1)*teamSize; ++i)
	{
		auto& member = roster[unsigned(i)];
		if (member.Passenger() || member.pilot || !mask.Contains(unsigned(i%teamSize)) || !member.Alive()) continue;
		member.selected = false;
		// Use normal casualty handling without rewarding the previous attacker.
		if (auto* vehicle = member.tank)
		{
			vehicle->attacker = vehicle->team;
			vehicle->Damage(vehicle->armor);
		}
		else
		{
			auto& unit = *member.soldier;
			unit.attacker = unit.team;
			unit.lastHit = {};
			unit.Kill();
		}
		++killed;
	}
	if (killed) Notify(std::to_string(killed)+(killed==1 ? " unit lost" : " units lost"));
}

void Mission::Notify(std::string message)
{
	notice = std::move(message);
	noticeTime = 2.8f;
}

Vec3 Mission::Ground(Vec3 point, bool tank, unsigned pass) const
{
	const auto& grid = tank ? tracks : map.navigation;
	point.y = 0;
	return grid.NearestOpen(point,pass);
}

// Control borrows a soldier's combat state. Only one capsule can be live at a time.
static void Transfer(ArmyMen& from, ArmyMen& to, Vec3 point)
{
	to.rank = from.rank;
	to.material = from.material;
	to.shotAge = from.shotAge;
	to.swing = from.swing;
	to.animation = from.animation;
	to.animation.replyAt = -1;
	to.pace = from.pace;
	to.rates = from.rates;
	to.glue = from.glue;
	to.health = from.health;
	to.attacker = from.attacker;
	to.inventory = from.inventory;
	to.rounds = from.rounds;
	to.magazines = from.magazines;
	to.cooldown = from.cooldown;
	to.reload = from.reload;
	to.recoil = from.recoil;
	to.equipped_weapon = from.equipped_weapon;
	to.motion = from.motion;
	to.character.set_external_position(point,ArmyMen::StanceFor(to.motion).capsule);
	if (to.health) to.character.respawn(point);
}

void Mission::Take(Player& player, int index)
{
	auto& controlled = player.controlled;
	if (player.InControl() || unsigned(index)>=roster.size() || index/teamSize!=int(player.team)) return;
	// Tab can reclaim a seated soldier that returned to command mode.
	auto& requested = roster[unsigned(index)];
	if (!requested.Alive() || requested.soldier->facility>=0) return;
	// Keep the exact vehicle seat during a takeover, even with a human gunner.
	if (requested.pilot && CanReplace(player)) Release(*requested.pilot,true);
	else if (requested.pilot && requested.tank)
		for (auto* rider : requested.tank->crew)
			if (rider && !rider->pilot) { index = int(rider-roster.data()); break; }
	if (roster[unsigned(index)].pilot || !roster[unsigned(index)].Alive() || roster[unsigned(index)].soldier->facility>=0) return;
	auto& member = roster[unsigned(index)];
	auto& unit = *member.soldier;
	const auto point = member.Position();
	member.StopRepair();
	Park(unit);
	member.LeaveWork();
	member.ammoGoal.reset();
	member.clinicGoal.reset();
	player.redeployFrom.reset();
	controlled = index;
	member.breach = {};
	// A former guard can lead their own squad during possession.
	member.order.escort = -1;
	member.pilot = &player;
	if (member.tank)
	{
		member.tank->ArrangeCrew();
		member.tank->haul = {};
		member.tank->bends.clear();
		member.tank->roadVersion = 0;
	}
	player.buttons = 0;
	player.trigger = player.reloadRequested = false;
	player.spawn = unit.spawn;
	player.mounted = member.tank != nullptr;
	Transfer(unit,player,member.tank ? Vec3{0,-120,0} : point);
	player.yaw = pi - (member.tank ? member.tank->patrol.heading + member.tank->turret_yaw : unit.heading);
	player.pitch = member.tank ? member.tank->pitch : -0.04f;
	if (member.Seat()>=2) player.yaw = pi-member.tank->patrol.heading+(member.Seat()==2 ? -pi/2 : pi/2);
	player.ClearInput();
	if (&player==&Local()) noticeTime = 0;
}

bool Mission::TakeDefense(Player& player, std::size_t index)
{
	if (player.InControl() || index>=buildings.size()) return false;
	auto& b = buildings[index];
	if (b.side!=int(player.team) || !b.Ready() || !Defense(b.type)) return false;
	if (b.gunner)
	{
		if (!CanReplace(player)) return false;
		Release(*b.gunner);
	}
	player.redeployFrom.reset();
	b.gunner = &player;
	player.defense = index;
	player.buttons = 0;
	player.trigger = player.reloadRequested = false;
	player.yaw = std::remainder(float(b.facing+1)*pi*.5f-b.gun.yaw,2*pi);
	player.pitch = std::clamp(b.gun.pitch,-1.45f,1.45f);
	if (&player==&Local()) noticeTime = 0;
	return true;
}

void Mission::Release(Player& player, bool replacing)
{
	if (player.defense)
	{
		buildings[*player.defense].gunner = nullptr;
		player.defense.reset();
		player.buttons = 0;
		player.trigger = false;
		return;
	}
	auto& controlled = player.controlled;
	if (controlled<0) return;
	auto& member = roster[unsigned(controlled)];
	auto& unit = *member.soldier;
	const auto point = Position(controlled);
	member.pilot = nullptr;
	Transfer(player,unit,player.character.feet());
	// Map::Step creates ragdolls after automatic possession. Leave the fall
	// with this body so the next unit cannot change its rank or salvage.
	if (player.fallen)
	{
		unit.fallen = player.fallen;
		unit.lastHit = player.lastHit;
		player.fallen.reset();
		player.lastHit = {};
	}
	unit.heading = pi-player.yaw;
	unit.brain = {};
	if (member.tank)
	{
		Park(unit);
		if (!replacing && member.tank->armor) member.tank->ArrangeCrew();
		if (member.tank->Collector() && unit.facility<0) member.tank->haul = {.returning=member.tank->cargo==Tank::capacity};
		if (!member.Passenger()) member.tank->patrol.target = point;
	}
	else unit.parked = false;
	// Possession can end between navigation cells. Never move a unit just
	// to align it with the grid when control returns to the commander.
	if (unit.health) member.order = {point};
	player.mounted = true;
	player.character.set_external_position({0,-120,0});
	player.ClearInput();
	controlled = -1;
}

static constexpr float boardingRange = 7.f;

// Search from empty vehicles so a fully crewed battle needs no infantry
// searches. Rebuild assignments in stable order without keeping vehicle
// pointers alive between scans. Only one Grunt approaches each driver seat.
void Mission::RecruitDrivers()
{
	constexpr float radius = 10.f*cellSize;
	for (auto& member : roster) member.boardGoal.reset();
	for (const auto& body : map.tanks)
	{
		auto& vehicle = *body.actor;
		if (!vehicle.armor || vehicle.Remote() || vehicle.crew[0]) continue;
		const auto point = vehicle.patrol.position;
		if (point.y-map.yard.Surface(point).y>1.f) continue;
		const auto pass = Access(vehicle.team);
		const auto bay = map.navigation.NearestOpen(point,pass);
		if (Range(bay,point)>boardingRange) continue;
		const unsigned first = unsigned(vehicle.team)*teamSize;
		SquadMember* driver = nullptr;
		float nearest = radius*radius;
		for (unsigned i=first;i<first+teamSize;++i)
		{
			auto& member = roster[i];
			if (!member.enlisted || member.tank || member.pilot || member.boardGoal ||
				commanders[unsigned(vehicle.team)].contact.Assigned(int(i-first)) ||
				member.soldier->rank!=Rank::Grunt || !member.soldier->Active() || member.soldier->glue.Stuck() ||
				member.soldier->facility>=0 || member.soldier->swing.Busy() || member.ServiceGoal() ||
				member.order.hold || member.order.Yielding()) continue;
			const auto feet = member.Position();
			const auto delta = feet-point;
			const float distance = delta.x*delta.x+delta.z*delta.z;
			if (distance>nearest || (driver && distance==nearest)) continue;
			// Do not divert a player's explicit march across the map.
			if (Human(unsigned(vehicle.team)) && member.order.commanded &&
				distance>boardingRange*boardingRange) continue;
			if (!map.navigation.ClearSegment(feet,bay,pass))
			{
				const auto& route = map.navigation.Distances(map.navigation.Index(bay),pass);
				if (route[unsigned(map.navigation.Index(feet))]==std::numeric_limits<NavigationGrid::Distance>::max()) continue;
			}
			driver = &member;
			nearest = distance;
		}
		if (!driver) continue;
		const auto feet = driver->Position();
		if (nearest>boardingRange*boardingRange || std::abs(feet.y-point.y)>2 ||
			!map.navigation.ClearSegment(feet,point,pass))
		{
			driver->boardGoal = bay;
			continue;
		}

		SetCrew(*driver,&vehicle);
		driver->soldier->brain = {};
		auto& order = driver->order;
		if (!order.commanded && !order.patrol && order.escort<0 && order.focus<0 && order.structure<0)
			order.goal = point;
		else if (!vehicle.Airborne())
			order.goal = Ground(order.goal,true,vehicle.RoutePass());
		order.approach = order.returnApproach = -1;
		if (vehicle.Collector()) vehicle.haul = {.returning=vehicle.cargo==Tank::capacity};
	}
}

void Mission::Board(Player& player)
{
	const int controlled = player.controlled;
	if (controlled<0) return;
	auto& member = roster[unsigned(controlled)];
	if (member.soldier->facility>=0 || player.glue.Stuck() || player.swing.Busy()) return;
	auto* tank = member.tank;
	if (tank && tank->Remote()) { Notify("Remote control   /   Tab returns to command"); return; }
	if (!tank)
	{
		float nearest = boardingRange;
		for (auto& body : map.tanks)
		{
			auto* candidate = body.actor;
			if (candidate->team!=player.team || !candidate->armor || candidate->Remote() ||
				(candidate->crew[0] && candidate->crew[0]->soldier->facility>=0) ||
				candidate->crew[candidate->Seats()-1] || candidate->patrol.position.y-map.yard.Surface(candidate->patrol.position).y>1) continue;
			const float distance = Range(player.character.feet(),candidate->patrol.position);
			if (distance<nearest) { tank = candidate; nearest = distance; }
		}
	}
	if (member.tank)
	{
		const auto p = tank->patrol.position;
		if (p.y-map.yard.Surface(p).y > 1) { Notify("Land first  /  hold Ctrl"); return; }
		const Vec3 side{sim::cos(tank->patrol.heading),0,-sim::sin(tank->patrol.heading)};
		const float clearance = tank->kind == VehicleKind::Plane ? 6.25f : 4.f;
		for (float offset : {clearance,-clearance})
		{
			auto exit = map.yard.Surface(p + side*offset);
			if (map.navigation.blocked[unsigned(map.navigation.Index(exit))]) continue;
			SetCrew(member,nullptr);
			player.mounted = false;
			player.character.respawn(exit+Vec3{0,0.1f,0});
			player.ClearInput();
			return;
		}
		Notify("Exit blocked");
	}
	else if (tank)
	{
		SetCrew(member,tank);
		player.mounted = true;
		player.character.set_external_position({0,-120,0});
		player.yaw = pi-tank->patrol.heading-tank->turret_yaw;
		player.pitch = tank->pitch;
		if (member.Seat()>=2) player.yaw = pi-tank->patrol.heading+(member.Seat()==2 ? -pi/2 : pi/2);
	}
	else Notify("Approach a grounded friendly vehicle with a free seat");
}

// AI and setup code can request the first live factory of a given type.
// Each type has a permanent starting slot, even before it is built.
ProductionSite& Force::Site(Facility type)
{
	for (auto& site : sites)
		if (site.built && site.type==type) return site;
	return sites[unsigned(type)];
}

ProductionSite& Force::OpenSite(Facility type)
{
	for (auto& site : sites)
		if (!site.built && site.type==type) return site;
	return sites.emplace_back(type);
}

ProductionSite* Force::FindSite(std::size_t building)
{
	for (auto& site : sites)
		if (site.built && site.building==building) return &site;
	return nullptr;
}

int Force::FreeSlots() const
{
	int reserved = strength + (sargeWait>0);
	for (const auto& call : calls) reserved += call.Slots();
	for (const auto& site : sites) reserved += int(site.queue.size()) - site.Upgrading();
	return eliminated ? 0 : Map::teamSize-reserved;
}

bool Force::HasSlot() const
{
	return FreeSlots()>0;
}

// Check the owning army as well as the selected line. Orders already
// paid for continue when a prerequisite is lost, and can still be cancelled.
const char* Force::Requirement(Recruitment order) const
{
	if (order.hqLevel)
	{
		if (order.hqLevel!=HQLevel()+1) return "Check HQ level";
		if (!HasBarracks()) return "Finish a barracks first";
		if (order.hqLevel==3 && !std::ranges::any_of(sites,[](const auto& site) {
			return site.built && site.type==Facility::Garage;
		})) return "Finish a garage first";
	}
	else if (order.upgrade)
	{
		if (order.upgradeSite==Facility::Garage && HQLevel()<3) return "Requires HQ level 3";
		if (order.upgradeSite==Facility::Barracks && HQLevel()<2) return "Requires HQ level 2";
	}
	if (order.rank==Rank::Radio && HQLevel()<3) return "Requires HQ level 3";
	if (order.vehicle==VehicleKind::Huey && !SuperGarage()) return "Requires Super garage";
	return nullptr;
}

void Force::Enqueue(ProductionSite& site, Recruitment order)
{
	if (site.queue.empty()) site.production = float(order.Seconds());
	site.queue.push_back(order);
	plastik -= order.Cost();
	energy -= order.Energy();
}

// Remove the newest matching card so a repeated click cannot reset the
// progress of an identical unit already being trained.
bool Force::Cancel(ProductionSite& site, Recruitment order)
{
	if (!site.built) return false;
	auto& queue = site.queue;
	for (auto it=queue.end(); it!=queue.begin();)
	{
		--it;
		if (it->Code()!=order.Code()) continue;
		plastik += it->Cost();
		energy += it->Energy();
		if (it==queue.begin()) site.PopFront();
		else queue.erase(it);
		return true;
	}
	return false;
}

bool Mission::YardClear(Vec3 yard, float clearance) const
{
	for (const auto& body : map.tanks)
	{
		const auto at = body.actor->patrol.position;
		if (body.actor->armor && at.y-yard.y<=6 && Range(at,yard)<clearance+body.actor->spec.clearance) return false;
	}
	for (int i=0; i<int(roster.size()); ++i)
		if (!roster[unsigned(i)].tank && roster[unsigned(i)].Alive() && Range(Position(i),yard)<clearance) return false;
	return true;
}

bool Mission::Purchase(int side, VehicleKind kind, Vec3 point, bool preview)
{
	auto& force = armies[unsigned(side)];
	const auto& spec = fleet[unsigned(kind)];
	const auto line = std::ranges::find_if(force.sites,[&](const auto& site) { return site.Offers({kind}); });
	if (line==force.sites.end() || !force.HasSlot() || force.plastik < spec.price) return false;
	if (force.energy<spec.energy || force.Requirement({kind})) return false;

	if (!map.yard.Contains(point) || tracks.Blocked(unsigned(tracks.Index(point)),VehicleAccess(Team(side),kind))) return false;
	if (preview) return true;
	line->rally = tracks.Position(tracks.Index(point));
	return Train(unsigned(side),*line,{kind});
}

void Mission::Produce(unsigned side, float dt)
{
	for (auto& site : armies[side].sites)
	{
		if (site.rallyLeader>=0 && !CanLead(side,site.rallyLeader)) site.rallyLeader = -1;
		if (!site.queue.empty()) Deliver(side,site,dt);
	}
}

// Try the painted front first, then both flanks and the rear. Check the
// strip from the door to the pad and the ground route to the rally point.
std::optional<Vec3> Mission::ExitPoint(const ProductionSite& site, std::optional<VehicleKind> vehicle)
{
	const auto& building = buildings[site.building];
	auto& grid = vehicle ? tracks : map.navigation;
	const float clearance = vehicle ? fleet[unsigned(*vehicle)].clearance : 1.f;
	const bool flying = vehicle && fleet[unsigned(*vehicle)].altitude>0;
	const auto team = Team(building.side);
	const auto pass = vehicle && !flying ? VehicleAccess(team,*vehicle) : Access(team);
	const float reach = vehicle ? 14.f : 8.f;
	std::array<float,13> offsets{0,2,-2,4,-4,6,-6,8,-8,10,-10,12,-12};
	if (building.type==Structure::Barracks) offsets[0] = -3.f;
	else if (!vehicle) std::swap(offsets[0],offsets[armies[unsigned(building.side)].deployments%7]);
	std::optional<Vec3> slope;
	const std::vector<NavigationGrid::Distance>* routes = nullptr;
	for (unsigned turn : {0u,1u,3u,2u})
	{
		const auto front = Front(building.facing+turn), right = Front(building.facing+turn+1);
		for (float offset : offsets)
		{
			if (std::abs(offset)>=reach) break;
			const auto door = site.point+front*8+right*std::clamp(offset,-4.f,4.f);
			const auto pad = map.yard.Surface(site.point+front*reach+right*offset);
			const auto cell = unsigned(grid.Index(pad));
			if (!map.yard.Contains(pad) || grid.Blocked(cell,pass) || map.navigation.blocked[unsigned(map.navigation.Index(door))] ||
				!map.navigation.ClearSegment(door,pad) || !YardClear(pad,clearance)) continue;
			if (!flying && !grid.ClearSegment(pad,site.rally,pass))
			{
				if (!routes) routes = &grid.Distances(grid.Index(site.rally),pass);
				if ((*routes)[cell]==std::numeric_limits<NavigationGrid::Distance>::max()) continue;
			}
			if (!vehicle) return pad+Vec3{0,.05f,0};
			// Prefer level ground under the wheels. Keep the first usable
			// slope as a fallback when every other lane is closed.
			bool level = true;
			for (unsigned axis=0;axis<4;++axis)
			{
				const auto edge = map.yard.Surface(pad+Front(axis)*clearance);
				if (std::abs(edge.y-pad.y)>.1f) { level = false; break; }
			}
			if (level) return pad;
			if (!slope) slope = pad;
		}
	}
	return slope;
}

void Mission::Deliver(unsigned side, ProductionSite& site, float dt)
{
	if (site.production<=0 || (site.production-=dt)>0) return;
	const auto order = site.queue.front();
	if (order.upgrade)
	{
		++site.level;
		sounds.push_back({SoundEvent::Complete,site.point});
		if (side==Side()) Notify(order.hqLevel==2 ? "Super HQ   /   Garage, AA, pillbox, radar and Super barracks unlocked" :
			order.hqLevel==3 ? "HQ 3   /   Radio operator, Super garage and airfield unlocked" :
			site.type==Facility::Garage ?
			"Super garage ready   /   Dumdum here   /   Helicopters at airfields" :
			"Super barracks ready   /   Specialists unlocked");
	}
	else if (buildings[site.building].passage.slot>=0) { site.production = .1f; return; }
	else if (const auto point = ExitPoint(site,order.vehicle))
	{
		auto* unit = Deploy(side,order,*point,site.rally);
		if (!unit) { site.production = 1.f; return; }
		if (site.rallyLeader>=0)
		{
			const auto slot = unsigned(unit-roster.data())%teamSize;
			Escort(side,UnitMask::One(slot),site.rallyLeader);
		}
		else if (site.attackRally)
		{
			unit->order.commanded = true;
			unit->order.attackMove = true;
		}
		const auto& b = buildings[site.building];
		const auto forward = Front(b.facing), right = Front(b.facing+1);
		Vec3 start = b.point;
		if (b.type==Structure::Barracks) start = start+forward*2.73f-right*2.96f;
		else if (b.type==Structure::HQ) start = start-forward*1.12f-right*1.49f;
		// When the painted door is sealed the existing exit search may
		// reserve a different side. Keep that escape route usable.
		if (dot(*point-b.point,forward)<7) start = b.point+(*point-b.point)*.52f;
		Enter(*unit,site.building,start,*point);
		++armies[side].trained;
	}
	else
	{
		site.production = 1.f;
		if (side==Side()) Notify(std::string("Clear an exit or change rally   /   ")+siteNames[unsigned(site.type)]);
		return;
	}
	armies[side].spentEnergy += order.Energy();
	site.PopFront();
	commanders[side].nextSquads = 0;
}

bool Mission::Train(unsigned side, ProductionSite& site, Recruitment order)
{
	auto& force = armies[side];
	if (!site.Offers(order) || force.plastik<order.Cost()) return false;
	if (force.energy<order.Energy() || force.Requirement(order)) return false;
	if (order.upgrade)
	{
		if (site.Upgrading()) return false;
	}
	else
	{
		if (!force.HasSlot()) return false;
		if (order.vehicle && tracks.Blocked(unsigned(tracks.Index(site.rally)),VehicleAccess(Team(side),*order.vehicle))) return false;
	}
	force.Enqueue(site,order);
	if (side==Side()) Notify(std::string(order.Name())+(order.upgrade ? " upgrade queued" : " ordered"));
	return true;
}

bool Mission::Recruit(int side, Rank rank)
{
	const Recruitment order{.rank=rank};
	return Train(unsigned(side),armies[unsigned(side)].Site(order.Site()),order);
}

bool Mission::Upgrade(unsigned side)
{
	return Train(side,armies[side].Site(Facility::Barracks),{.upgrade=true});
}

void Mission::Plan()
{
	// Major changes wake all commanders, staggered over four simulation ticks.
	for (unsigned i=0;i<commanders.size();++i)
	{
		auto& bot = commanders[i];
		bot.nextSquads = 0;
		bot.nextThink = ticks+1+int(i);
	}
}

static Vec3 BuildingAim(Vec3 eye, const Building& target)
{
	auto delta = target.point+Vec3{0,target.Height()*.6f,0}-eye;
	if (target.door && target.door->Open())
	{
		// Aim at the nearer drive housing instead of firing down the empty lane.
		const auto axis = WallGrid::Direction(target.facing);
		const float housing = (Door::span+Door::opening)*.5f*Door::Stretch(target.facing);
		delta = delta+axis*std::copysign(housing,dot(eye-target.point,axis));
	}
	return delta;
}

// A foundation has a physical body as soon as construction starts.
// Direct fire requires that exact body to be the first hit.
bool Building::VisibleFrom(const Map& map, Vec3 eye, std::span<const std::size_t> excluded, Vec3& aim) const
{
	const auto delta = BuildingAim(eye,*this);
	std::optional<std::size_t> hit;
	if (!map.physics.cast_ray(eye,delta,&hit,excluded) || hit!=body) return false;
	aim = delta;
	return true;
}

// Lead a moving target at launch. The missile itself flies straight, so
// a change of direction or diving behind cover can still dodge it.
static Vec3 Intercept(const SquadMember& target, Vec3 aim)
{
	const auto last = target.tank ? target.tank->patrol.previous : target.Actor().character.feet(0);
	const auto velocity = (target.Position()-last)*60.f;
	const float speed2 = dot(velocity,velocity);
	if (speed2<.01f || speed2>50*50) return aim; // Stationary or teleported.
	// Solve |aim + v*t| = missile speed * t for positive t.
	const float a = planeMissile.speed*planeMissile.speed-speed2;
	const float b = dot(aim,velocity);
	const float seconds = (b+std::sqrt(b*b+a*dot(aim,aim)))/a;
	return aim+velocity*seconds;
}

Vec3 SquadMember::Chest() const
{
	const float height = tank ? 1.2f : ArmyMen::StanceFor(Actor().motion).capsule.height*.55f;
	return Position()+Vec3{0,height,0};
}

// The roster advances one team at a time. Its enemies stay in place until
// the next team's turn. Share positions between gun and melee decisions
// in roster order so equal-range targets keep the same tie.
std::span<const Mission::Targets::Candidate> Mission::Targets::For(const Mission& mission, int team)
{
	if (team!=side)
	{
		side = team;
		count = 0;
		for (int i=0;i<int(mission.roster.size());++i)
		{
			const auto& enemy = mission.roster[unsigned(i)];
			if (i/teamSize==side || !mission.Spotted(unsigned(side),enemy)) continue;
			entries[count++] = {i,enemy.Chest()};
		}
	}
	return std::span(entries).first(count);
}

// Engage a barrier only when the intended march cuts through it.
// A parallel fence or an isolated post should not hold up the column.
// Use the near part of the order so a distant barrier costs no raycast.
static bool CutsRoute(const Mission& m, const Building& b, Vec3 feet, Vec3 goal)
{
	const auto d = b.point-feet;
	constexpr float nearby = 24;
	if (std::abs(d.x)>nearby || std::abs(d.z)>nearby) return false;
	auto step = goal-feet;
	step.y = 0;
	const float length2 = dot(step,step);
	if (length2<1 || dot(step,d)<=0) return false;
	if (b.type==Structure::WirePost)
	{
		for (const auto& wire : m.wires)
			if ((wire.from==b.point || wire.to==b.point) && wire.Crosses(feet,step,true)) return true;
	}
	const float along = std::min(1.f,dot(step,d)/length2);
	const auto gap = d-step*along;
	const auto radius = b.Radius();
	return gap.x*gap.x+gap.z*gap.z<radius*radius;
}

// Only divert a stalled walker. Jolt knows which part actually stopped
// the capsule, including high wings and low tracks that a waist ray misses.
static void PassObstacle(Mission& mission, Marksman& unit, Vec3 feet, unsigned pass)
{
	auto& map = mission.map;
	auto& brain = unit.brain;
	const float speed = sim::hypot(brain.velocity.x,brain.velocity.z);
	if (speed<.1f) return;
	const auto travel = brain.velocity*(1.f/speed);
	const Vec3 side{travel.z,0,-travel.x};
	const auto steer = [&](Vec3 point) {
		brain.waypoint = point;
		const auto delta = point-feet;
		brain.velocity = delta*(speed/std::max(.1f,sim::hypot(delta.x,delta.z)));
		brain.jump = false;
	};
	// If the tail stops the retreat, take the sideways leg early.
	// Planning a fresh retreat here would send us back into the wing.
	if (brain.sidestep)
	{
		const auto edge = *brain.sidestep;
		brain.sidestep.reset();
		if (map.navigation.ClearSegment(feet,edge,pass))
		{
			steer(edge);
			return;
		}
	}
	const auto skirt = [&](Vec3 center,float width,float back = 0) {
		const float lateral = dot(center-feet,side);
		const float near = lateral<0 ? width : -width;
		// Back out from between a wing and the tail before moving sideways.
		const auto start = back>1 ? feet-travel*back : feet;
		if (back>1 && (!map.yard.Contains(start) || !map.navigation.ClearSegment(feet,start,pass))) return;
		for (const float edge : {near,-near})
		{
			const auto corner = feet+side*(lateral+edge)-travel*back;
			if (!map.yard.Contains(corner) || !map.navigation.ClearSegment(start,corner,pass)) continue;
			if (back>1) brain.sidestep = corner;
			steer(back>1 ? start : corner);
			return;
		}
	};
	if (const auto hit = unit.character.blocking_box(travel))
	{
		for (const auto& body : map.tanks)
		{
			if (body.hull!=*hit && body.turret!=*hit) continue;
			const auto& tank = *body.actor;
			if (!tank.armor) return;
			const float heading = tank.patrol.heading;
			const Vec3 front{sim::sin(heading),0,sim::cos(heading)}, right{front.z,0,-front.x};
			const auto& model = tank.parts;
			const auto center = tank.patrol.position+front*model.hull_center.z+right*model.hull_center.x;
			const float width = std::abs(dot(front,side))*model.half_extent.z+
				std::abs(dot(right,side))*model.half_extent.x+1.6f;
			const float depth = std::abs(dot(front,travel))*model.half_extent.z+
				std::abs(dot(right,travel))*model.half_extent.x;
			skirt(center,width,std::max(0.f,depth+.5f-dot(center-feet,travel)));
			return;
		}
		return;
	}
	// Other walkers are characters, separate from the vehicle colliders.
	const auto first = unsigned(unit.team)*Mission::teamSize;
	for (const auto& ally : std::span(mission.roster).subspan(first,Mission::teamSize))
	{
		if (ally.tank || ally.soldier==&unit || !ally.Alive()) continue;
		const auto offset = ally.Position()-feet;
		if (dot(offset,offset)>1.4f || dot(offset,travel)<.25f) continue;
		skirt(feet+offset,2.5f);
		return;
	}
}

static void DriveGround(Tank& tank, NavigationGrid& roads, Vec3 goal)
{
	auto& path = tank.patrol;
	const auto from = path.position;
	const auto pass = tank.RoutePass();
	auto& bends = tank.bends;
	const bool changed = path.routeGoal!=goal || tank.roadVersion!=roads.version;
	// A player can park inside the turning margin. PlanRoad already
	// starts from the closest lane. Aim down its first leg instead of
	// trying to turn sideways on the spot to reach the sample centre.
	const bool blocked = !changed && !bends.empty() && !roads.Blocked(unsigned(roads.Index(from)),pass) &&
		!roads.ClearSegment(from,bends.back(),pass);
	if (changed || blocked)
	{
		path.routeGoal = goal;
		tank.roadVersion = roads.version;
		if (roads.Blocked(unsigned(roads.Index(goal)),pass)) goal = roads.NearestOpen(goal,pass);
		const NavigationGrid::Stop stop{goal};
		roads.PlanRoad(from,{&stop,1},pass,&bends);
	}
	// Straighten a turn as soon as the next leg is visible. An unreachable
	// order waits for a road change instead of searching again every tick.
	while (bends.size()>1 && roads.ClearSegment(from,bends[bends.size()-2],pass)) bends.pop_back();
	path.target = bends.empty() ? from : bends.back();
}

void Mission::Act(int index)
{
	Targets targets;
	Act(index,targets);
}

void Mission::Act(int index, Targets& targets)
{
	auto& member = roster[unsigned(index)];
	auto& unit = *member.soldier;
	unit.brain.aiming = false;
	auto* tank = member.tank;
	const auto feet = member.Position();
	const auto pass = member.RoutePass();
	if (!tank && CloseCombat(index,targets)) return;
	// Keep patrol, escort and attack orders intact through the supply trip.
	// A construction clearance or a short traffic detour still takes priority.
	if (!member.clinicGoal) SeekAmmo(member);
	auto service = member.ServiceGoal();
	if (service || tank) member.breach = {};
	else if (Breach(index)) return;
	if (!service && !tank && !member.order.hold) service = member.boardGoal;
	Order detour{service.value_or(feet)};
	const auto side = unsigned(index/teamSize);
	auto& contact = commanders[side].contact;
	const auto* assigned = contact.Assigned(index%teamSize);
	if (!tank && unit.rank==Rank::Sarge && !Captain(index) && !assigned &&
		!service && unit.equipped_weapon!=Weapon::Sidearm) unit.Equip(Weapon::Sidearm);
	const auto* guard = !service && !member.order.Yielding() && !member.order.clearing ? assigned : nullptr;
	if (guard) detour.goal = guard->goal;
	const auto kit = guard || service || member.order.Yielding() ? std::nullopt : Detour(index);
	if (kit) detour.goal = *kit;
	auto& order = (guard || service || kit) && !member.order.Yielding() ? detour : member.order;
	// Another crew may have closed the path while leaving the actual work
	// spot open. Reconsider the other faces before circling the new wall.
	if (tank && tank->Builder() && &order==&member.order && !order.Yielding() &&
		(member.work || order.repair>=0) && tank->roadVersion!=tracks.version &&
		Range(feet,order.goal)>1.1f && !tracks.ClearSegment(feet,order.goal,tank->RoutePass()))
	{
		if (member.work)
		{
			if (!ApproachSite(member,projects.at(member.work),member.work)) AdvanceQueue(member);
		}
		else if (!SendToRepair(member,order.repair)) member.StopRepair();
	}
	// Use physical arrival, never the zero steering distance used while
	// firing. A fighter circles at 14 m and cannot reach its orbit center.
	if (!order.waypoints.empty() && !order.Yielding())
	{
		const float radius = !tank ? 1.6f : tank->kind==VehicleKind::Plane ? 17.f : 3.f;
		const auto& grid = tank ? tracks : map.navigation;
		const bool flying = tank && tank->Airborne();
		if (!flying && grid.Blocked(unsigned(grid.Index(order.goal)),pass))
			order.goal = Ground(order.goal,tank!=nullptr,pass);
		if (Range(feet,order.goal)<=radius)
		{
			const auto next = order.waypoints.front();
			order.waypoints.erase(order.waypoints.begin());
			order.goal = flying ? next.goal : Ground(next.goal,tank!=nullptr,pass);
			order.approach = next.approach;
			order.attackMove = next.attackMove;
			member.breach = {};
		}
	}
	auto eye = feet + Vec3{0,tank ? 3.4f : ArmyMen::StanceFor(unit.motion).eye_height,0};
	if (tank && tank->kind==VehicleKind::Plane) eye.y = feet.y+tank->parts.turret_center.y;
	if (tank && tank->kind==VehicleKind::Huey)
	{
		const float forward = -tank->parts.turret_pivot.z;
		eye = feet+Vec3{sim::sin(tank->patrol.heading)*forward,tank->parts.turret_pivot.y,
			sim::cos(tank->patrol.heading)*forward};
	}
	if (tank && (tank->kind==VehicleKind::Jeep || tank->kind==VehicleKind::Halftrack))
	{
		// The gun turns over the cargo bed, well behind the vehicle center.
		const float heading = tank->patrol.heading;
		eye = feet + Vec3{0,tank->parts.cannon_pivot.y,0}
			- Vec3{sim::sin(heading),0,sim::cos(heading)}*tank->parts.turret_pivot.z;
	}
	if (order.yieldUntil && ticks >= order.yieldUntil)
	{
		order.yieldUntil = 0;
		// Wait for the last squad member before pulling back into the lane.
		// A collector has a new pickup or ramp to reach after yielding.
		// Waiting for an entire queue to leave the ramp would deadlock it.
		const int first = index/teamSize*teamSize;
		const bool busy = member.work || order.repair>=0 || (tank && tank->Collector() && tank->haul.automatic) ||
			(tank && (order.Marching() || Range(feet,order.goal)>14.f));
		bool occupied = !busy && tank && driving.Occupied(map,*tank,order.goal,tank->patrol.heading);
		for (int i = first; !busy && i < first+teamSize; ++i)
		{
			const auto& other = roster[unsigned(i)];
			if (i==index || (tank && other.tank) || !other.Alive() || other.Passenger()) continue;
			const float radius = (tank ? tank->spec.clearance : .5f)+(other.tank ? other.tank->spec.clearance : .5f);
			if (Range(Position(i),order.goal)<radius) { occupied = true; break; }
		}
		if (occupied)
		{
			if (!order.clearing) order.yieldPoint = feet;
			order.yieldUntil = ticks+30;
		}
		// A human captain skips AI updates while idle. Keep steering
		// through the return trip so the last walking input can stop.
		else if (Captain(index)) order.commanded = true;
	}
	if (order.escort>=0)
	{
		const auto& leader = roster[unsigned(order.escort)];
		if (!leader.Alive()) order = {feet};
		else
		{
			const auto destination = leader.Position()+order.anchor;
			if (Range(destination,order.goal)>3.f) order.goal = Ground(destination,tank!=nullptr,pass);
		}
	}
	const auto& goal = order.Yielding() ? order.yieldPoint : order.goal;
	// Explicit attacks stop at firing range. Other troops fire on visible
	// structures opportunistically while carrying out their original order.
	const auto excluded = tank ? std::span<const std::size_t>(tank->colliders) : std::span<const std::size_t>{};
	const bool flame = !tank && unit.equipped_weapon==Weapon::Flame;
	const bool advance = order.attackMove && !order.Yielding() && !guard && !service;
	const float reach = member.OutOfAmmo() ? 0.f : tank ? (tank->Armed() ? Shot::vehicleReach : 0.f) :
		flame ? Spec(Rank::Scorch).reach : Spec(unit.rank).reach;
	// A grenade can be within the unit's nominal sight range but beyond
	// its uphill throw. Do not stop the squad until the actual arc fits.
	const bool ballistic = !tank && Spec(unit.equipped_weapon).gravity>0;
	const auto canReach = [&](Vec3 delta) {
		return !ballistic || unit.Launch(eye,delta,true,0,0,true).has_value();
	};
	Vec3 aim{};
	float best = reach;
	const SquadMember* movingTarget = nullptr;
	const auto sight = [&](const Building& b, bool bombard=false) {
		if (!b.health || b.side==index/teamSize) return false;
		if (std::abs(eye.x-b.point.x)>best || std::abs(eye.z-b.point.z)>best) return false;
		const float range = Range(eye,b.point);
		if (range>best || range<.2f || !vision[side].Visible(b.point)) return false;
		Vec3 delta{};
		if (bombard) delta = BuildingAim(eye,b);
		else if (!b.VisibleFrom(map,eye,excluded,delta)) return false;
		if (!canReach(delta)) return false;
		aim = delta;
		best = range;
		return true;
	};
	const auto visible = [&](int i, Vec3 chest) {
		const auto delta = chest-eye;
		if (std::abs(delta.x)>best || std::abs(delta.z)>best) return false;
		// An aircraft overhead can be close on the map but beyond the jet.
		if (flame && dot(delta,delta)>reach*reach) return false;
		const float range = Range(eye,chest);
		if (range < .2f || range > best) return false;
		const auto& enemy = roster[unsigned(i)];
		std::optional<std::size_t> body;
		// Don't stop on the first sliver of a ridge visible at eye level.
		// Aimed rifles launch below the eye and can keep striking that lip.
		const auto sightline = (guard || advance) && !tank ? eye-Vec3{0,.14f,0} : eye;
		if (map.physics.cast_ray(sightline,chest-sightline,&body,excluded))
		{
			if (!enemy.tank) return false;
			const auto& [hull,turret] = enemy.tank->colliders;
			if (body!=hull && body!=turret) return false;
		}
		if (!canReach(delta)) return false;
		best = range;
		aim = delta;
		movingTarget = &enemy;
		return true;
	};
	// A warning narrows the search to the launch area. The observer must
	// reacquire a visible target there. Leaving that patch breaks contact.
	bool spotted = false;
	if (guard && (contact.enemy==Commander::Contact::unknown || Range(eye,contact.origin)<guard->sight+16))
	{
		best = guard->sight;
		if (contact.Gun())
		{
			for (const auto& b : buildings)
				if (contact.Near(b.side,b.point) && Defense(b.type) && sight(b))
					spotted = true;
		}
		else
		{
			for (const auto& [i,chest] : targets.For(*this,index/teamSize))
			{
				if (!contact.Near(i/teamSize,chest)) continue;
				if (visible(i,chest)) { spotted = true; continue; }
				// A shoulder or turret can be exposed above a ridge. Only
				// check a second sight line after repeated direct hits.
				if (!contact.direct || contact.hits<2) continue;
				const auto& rival = roster[unsigned(i)];
				const auto height = rival.tank ? rival.tank->parts.turret_center.y :
					ArmyMen::StanceFor(rival.Actor().motion).capsule.height*.8f;
				if (visible(i,rival.Position()+Vec3{0,height,0})) spotted = true;
			}
		}
		if (spotted)
		{
			contact.seen = ticks;
			if (contact.enemy==Commander::Contact::unknown && movingTarget)
			{
				contact.origin = eye+aim;
				contact.enemy = int(movingTarget->soldier->team);
				using Source = Commander::Contact::Source;
				contact.source = !movingTarget->tank ? Source::Infantry :
					movingTarget->tank->Airborne() ? Source::Aircraft : Source::Vehicle;
			}
		}
		else best = reach;
	}
	// A designated mortar target can be behind cover. FireRifle solves
	// the high arc and the shell still collides along its entire path.
	const bool firing = !order.clearing && order.structure>=0 &&
		sight(buildings[unsigned(order.structure)],!tank && unit.equipped_weapon==Weapon::Mortar);
	const bool focused = !firing && order.focus>=0 && visible(order.focus,roster[unsigned(order.focus)].Chest());
	const bool chase = order.focus>=0 && order.commanded && !order.patrol && !order.Yielding();
	// Reuse a shared approach cell until the target moves a few meters.
	// When the shot opens up, hold our firing position instead of charging.
	if (chase && !focused)
	{
		const auto enemy = Position(order.focus);
		const auto slot = enemy+order.anchor;
		if (Range(slot,order.goal)>3.f)
		{
			order.goal = Ground(slot,tank!=nullptr,pass);
			order.approach = (tank ? tracks : map.navigation).Index(Ground(enemy,tank!=nullptr,pass));
		}
	}
	// A wide rank can leave short-range weapons guarding an empty spot
	// outside range. Close in only while the explicit target is visible.
	if (order.approach>=0 && order.commanded && !order.Yielding() && reach>0 &&
		(chase || order.structure>=0) && !firing && !focused && Range(feet,goal)<3)
	{
		const auto enemy = chase ? Position(order.focus) : buildings[unsigned(order.structure)].point;
		if (Range(enemy,goal)>3)
		{
			order.anchor = {};
			order.goal = Ground(enemy,tank!=nullptr,pass);
			order.approach = -1;
		}
	}
	const bool canEngage = !service && reach!=0 && (advance || !Captain(index) || order.focus>=0 || firing);
	if (canEngage && !firing && !focused && !spotted && (advance || !Captain(index)))
	{
		// A raiding mortar carries five bombs. Save those for designated
		// buildings. The last three rockets can also stop hostile armor.
		const bool raiding = commanders[side].raid.units.Contains(unsigned(index%teamSize));
		const bool mortarCrew = raiding && !tank && unit.rank==Rank::Mortar;
		const bool antiArmor = raiding && !tank && unit.rank==Rank::Bazooka && unit.magazines<=2;
		// A Half-track screens the column against aircraft before ground
		// troops. Check contacts here once so the same shot drives movement.
		if (tank && tank->kind==VehicleKind::Halftrack)
			for (const auto& [i,chest] : targets.For(*this,index/teamSize))
				if (const auto* aircraft=roster[unsigned(i)].tank; aircraft && aircraft->Airborne()) visible(i,chest);
		if (!mortarCrew && aim==Vec3{})
			for (const auto& [i,chest] : targets.For(*this,index/teamSize))
			{
				if (i==order.focus) continue;
				const auto* enemy = roster[unsigned(i)].tank;
				if (!antiArmor || (enemy && enemy->Combat())) visible(i,chest);
			}
		if (aim==Vec3{})
			for (const auto& building : buildings)
			{
				if ((advance || raiding) && (building.type==Structure::Wall || building.door || building.type==Structure::WirePost))
				{
					if ((tank && tank->Airborne()) || !building.health || unsigned(building.side)==side ||
						!CutsRoute(*this,building,feet,goal)) continue;
				}
				// A siege crew can spend a reserved shell cutting its way
				// through the fence, even if no riflemen remain.
				else if (mortarCrew || antiArmor) continue;
				sight(building);
			}
	}
	const bool engaged = advance && aim!=Vec3{};
	// Keep the lead guard in cover while the others close on a flank.
	const bool covering = spotted && (guard==contact.guards.data() || best<=reach);
	const auto distance = firing || (focused && chase) || covering || engaged ? 0.f : Range(feet,goal);
	if (order.patrol && !order.Yielding() && distance < 2)
	{
		std::swap(order.anchor,order.goal);
		std::swap(order.approach,order.returnApproach);
	}
	const int approach = order.Yielding() ? -1 : order.approach;
	if (Captain(index) && !order.Yielding() && !engaged && !order.patrol && order.escort<0 &&
		order.focus<0 && order.structure<0 && distance<.9f && !(tank && tank->Airborne()))
		order.commanded = false;
	if (tank)
	{
		auto& path = tank->patrol;
		if (tank->kind==VehicleKind::Plane) path.target = goal;
		else if (distance < (order.yieldUntil ? .2f : 1.f)) path.target = feet;
		else if (tank->Airborne()) path.target = goal;
		else
		{
			const auto previousTarget = path.target;
			DriveGround(*tank,tracks,goal);
			if (!order.Yielding() && !ClearLane(index,path.target-feet)) path.target = feet;
			else driving.Steer(*this,*tank,previousTarget);
		}
	}
	else
	{
		if (!ArmyMen::StanceFor(unit.motion).upright) (void)unit.TrySetMotion(Motion::Standing);
		if (unit.rank==Rank::Sarge && unit.equipped_weapon==Weapon::None)
			unit.Equip(Spec(unit.rank).weapon);
		const bool sprint = member.clinicGoal || distance>=12;
		const auto motion = distance<.9f ? Motion::Standing : sprint ? Motion::Running : Motion::Walking;
		unit.motion = motion;
		if (motion == Motion::Standing) unit.brain.velocity = {};
		else
		{
			const float speed = ArmyMen::StanceFor(motion).move_speed;
			unit.brain.Navigate(map.navigation,feet,goal,motion==Motion::Running ? speed*unit.pace : speed,approach,pass);
			if (unit.brain.jump && distance>3 && !order.Yielding())
				PassObstacle(*this,unit,feet,pass);
			const auto v = unit.brain.velocity;
			if (!order.Yielding()) ClearLane(index,v);
			if (simplegl::dot(v,v)>.0001f)
			{
				unit.brain.facing = sim::atan2(v.x,v.z);
				unit.brain.turning = true;
			}
		}
	}

	if (!canEngage || aim==Vec3{}) return;
	if (movingTarget && tank && tank->kind==VehicleKind::Plane)
	{
		aim = Intercept(*movingTarget,aim);
		best = sim::hypot(aim.x,aim.z);
	}
	const float heading = sim::atan2(aim.x,aim.z);
	if (tank)
	{
		const auto elevation = sim::atan2(aim.y+(tank->kind == VehicleKind::Tank ? .6f : 0.f),best);
		if (auto shot = tank->AimCannon(heading,elevation,true,false)) map.QueueAutonomousShot(*shot,best);
	}
	else
	{
		unit.brain.facing = heading;
		unit.brain.turning = true;
		unit.brain.aiming = true;
		if (unit.brain.cooldown > 0) return;
		if (auto shot = unit.FireRifle(eye,aim,true,map.rifle_random,true))
		{
			map.QueueAutonomousShot(*shot,best);
			// Sustain a short stream, then pause to reacquire a moving target.
			if (flame) unit.brain.cooldown = unit.rounds%10 ? Spec(Weapon::Flame).interval : .55f;
			else
			{
				const bool rapid = unit.equipped_weapon==Weapon::M60;
				unit.brain.cooldown = unit.rounds%(rapid ? 7 : 3) ? (rapid ? .14f : .32f) : 1.3f;
			}
		}
	}
}

Vec3 Building::SightOrigin() const
{
	return point+Vec3{0,Defense(type)->muzzleHeight,0};
}

Shot Building::Sight(float yaw, float pitch) const
{
	const float horizontal = sim::cos(pitch);
	const Vec3 axis{sim::sin(yaw)*horizontal,sim::sin(pitch),-sim::cos(yaw)*horizontal};
	return {SightOrigin(),axis,Team(side),false,Weapon::Auto,body,type==Structure::Tower};
}

// Converge both AA barrels onto the sight line. Shorten the muzzle offset
// for point-blank targets so a gun pressed against cover cannot shoot through it.
static Shot GunRound(Building& b, Vec3 aim, int ticks)
{
	const auto& spec = *Defense(b.type);
	const auto eye = b.SightOrigin();
	const float length = std::sqrt(simplegl::dot(aim,aim));
	const auto axis = aim*(1.f/length);
	auto muzzle = eye+axis*std::min(spec.barrel,length*.8f);
	if (b.type==Structure::Turret)
	{
		const float barrel = (ticks/spec.interval)%2 ? .35f : -.35f;
		const float yaw = b.gun.yaw-float(b.facing+1)*pi*.5f;
		muzzle = muzzle+Vec3{sim::cos(yaw)*barrel,0,-sim::sin(yaw)*barrel};
	}
	const auto line = eye+aim-muzzle;
	b.nextShot = ticks+spec.interval;
	return {muzzle,line*(1.f/std::sqrt(simplegl::dot(line,line))),Team(b.side),false,Weapon::Auto,b.body,b.gunner && b.type==Structure::Tower};
}

void Mission::Operate(Building& b)
{
	const auto& player = *b.gunner;
	b.gun.yaw = float(b.facing+1)*pi*.5f-player.yaw;
	b.gun.pitch = player.pitch;
	if (ticks<b.nextShot || !(player.trigger || (player.buttons&Player::Fire))) return;
	const auto sight = b.Sight(player.yaw,player.pitch);
	const auto aim = sight.AimPoint(*this)-sight.origin;
	if (simplegl::dot(aim,aim)>.0001f) map.shots.push_back(GunRound(b,aim,ticks));
}

static Vec3 TrackMobileThreat(const Mission& mission, const Building& b, const Commander::Contact& contact)
{
	const auto& map = mission.map;
	const auto& spec = *Defense(b.type);
	const auto eye = b.SightOrigin();
	const bool antiAir = b.type==Structure::Turret;
	const float scan = spec.range*spec.range;
	float best = !contact.Gun() && contact.Warns(mission.ticks,b.point) ? 4*scan : scan;
	Vec3 aim{};
	for (const auto& enemy : mission.roster)
	{
		if (!mission.Spotted(unsigned(b.side),enemy)) continue;
		const auto* vehicle = enemy.tank;
		const auto position = enemy.Position();
		if (antiAir != (vehicle && vehicle->Airborne() && position.y-map.yard.Surface(position).y>1.f)) continue;
		const auto offset = position-eye;
		const float distance = offset.x*offset.x+offset.z*offset.z;
		if (distance>best || (distance>scan && !contact.Near(int(enemy.soldier->team),position))) continue;

		const float height = vehicle ? vehicle->parts.hull_center.y :
			ArmyMen::StanceFor(enemy.Actor().motion).capsule.height*.55f;
		auto delta = offset+Vec3{0,height,0};
		if (simplegl::dot(delta,delta)<.001f) continue;
		std::optional<std::size_t> body;
		if (map.physics.cast_ray(eye,delta,&body,{&b.body,1}) &&
			(!vehicle || !body || (*body!=vehicle->colliders[0] && *body!=vehicle->colliders[1]))) continue;

		// Lead moving targets by their recent displacement, capped to avoid
		// extrapolating a teleport when a player changes seats.
		const auto previous = vehicle ? vehicle->patrol.previous : enemy.Actor().character.feet(0);
		const auto travel = position-previous;
		if (simplegl::dot(travel,travel)<1.f)
		{
			const float seconds = std::max(0.f,std::sqrt(simplegl::dot(delta,delta))-spec.barrel)/Shot::speed;
			delta = delta+travel*(seconds*60);
		}
		best = distance;
		aim = delta;
	}
	return aim;
}

// Acquire only on a firing tick. Stagger batteries so a wall of defenses
// doesn't perform every visibility query on the same frame.
void Mission::Defend(Building& b)
{
	const auto& spec = *Defense(b.type);
	const auto eye = b.SightOrigin();
	// A nearby observer can call a battery onto repeated incoming fire.
	// Only the reported patch gets extra attention, and only for five seconds.
	const auto& contact = commanders[unsigned(b.side)].contact;
	const float scan = spec.range*spec.range;
	float best = contact.Gun() && contact.Warns(ticks,b.point) ? 4*scan : scan;
	Vec3 aim{};
	const auto acquire = [&](const Building& site) {
		if (!Spotted(unsigned(b.side),site)) return;
		const auto delta = site.point-eye;
		const float distance = delta.x*delta.x+delta.z*delta.z;
		if (distance>best || (distance>scan && !(Defense(site.type) && contact.Near(site.side,site.point))) ||
			!site.VisibleFrom(map,eye,{&b.body,1},aim)) return;
		best = distance;
	};
	// A passing truck can briefly hide a designated target. Keep the
	// order and engage other visible threats until the line opens again.
	if (b.fireTarget>=0)
	{
		const auto& site = buildings[unsigned(b.fireTarget)];
		if (!Spotted(unsigned(b.side),site)) b.fireTarget = -1;
		else acquire(site);
	}
	if (aim==Vec3{}) aim = TrackMobileThreat(*this,b,contact);
	// AA batteries still cover aircraft first. Towers and pillboxes
	// defend against ground units first. Any idle gun can lay siege.
	if (aim==Vec3{})
		for (const auto& site : buildings) acquire(site);
	const float length = std::sqrt(simplegl::dot(aim,aim));
	if (length<.01f) return;
	const auto axis = aim*(1.f/length);
	b.gun.yaw = sim::atan2(-axis.x,-axis.z)+float(b.facing+1)*pi*.5f;
	b.gun.pitch = sim::atan2(axis.y,sim::hypot(axis.x,axis.z));
	map.QueueAutonomousShot(GunRound(b,aim,ticks),sim::hypot(aim.x,aim.z));
}

void Mission::Tick(float dt)
{
	++ticks;
	noticeTime -= dt;
	map.shots.clear();
	UpdateVision();
	AdvanceSwings();
	for (unsigned side=0;side<armies.size();++side)
		if (!armies[side].calls.empty()) UpdateCalls(side);
	UpdateDoors();
	for (auto& building : buildings)
	{
		if (!building.Ready()) continue;
		if (building.fireTarget>=0 && !Spotted(unsigned(building.side),buildings[unsigned(building.fireTarget)]))
			building.fireTarget = -1;
		if (building.gunner) Operate(building);
		else if (const auto* spec = Defense(building.type); spec && ticks>=building.nextShot &&
			(ticks+int(building.body))%spec->interval==0) Defend(building);
	}
	for (unsigned side = 0; side < armies.size(); ++side)
	{
		auto& force = armies[side];
		if (force.eliminated) continue;
		auto& hq = force.Site(Facility::HQ);
		if (hq.built && force.sargeWait>0 && (force.sargeWait-=dt)<=0)
		{
			auto& captain = roster[side*teamSize];
			auto& unit = *captain.soldier;
			auto point = std::optional{unit.spawn};
			if (map.navigation.blocked[unsigned(map.navigation.Index(*point))] || !YardClear(*point,1.f))
				point = ExitPoint(hq,{});
			if (point)
			{
				force.sargeWait = 0;
				unit.ResetAt(*point,double(ticks)/60);
				unit.parked = false;
				captain.enlisted = true;
				captain.groups = captain.automaticGroup = 128;
				captain.order = {*point};
				++force.strength;
				if (side==Side()) Notify("Sarge is back at HQ");
			}
			else force.sargeWait = 1.f;
		}
		Produce(side,dt);
	}
	if (ticks%30==0) ServiceTents();
	UpdateDrops();
	if (!mines.empty() && ticks%4==0) Sweep();
	for (unsigned side=0;side<armies.size();++side)
	{
		if (Human(side) || armies[side].eliminated) continue;
		auto& bot = commanders[side];
		if (ticks>=bot.nextThink) bot.Update(*this,side);
		if (bot.contact.enemy>=0 && ticks>=bot.contact.next) bot.Respond(*this,side);
	}
	if (!projects.empty()) Work();
	Fuses();
	if (ticks%12==0) RecruitDrivers();
	PerArmy<UnitRates> rates;
	for (unsigned side=0;side<armies.size();++side) rates[side] = armies[side].supplies.Rates(ticks);
	for (auto& pilot : pilots) if (pilot->controlled>=0)
	{
		pilot->rates = rates[unsigned(pilot->team)];
		pilot->Tick(dt);
	}
	driving.IndexVehicles(map);
	Targets targets;
	for (int i = 0; i < int(roster.size()); ++i)
	{
		auto& member = roster[unsigned(i)];
		if (!member.enlisted) continue;
		auto& unit = *member.soldier;
		auto* tank = member.tank;
		if (!member.Alive())
		{
			Casualty(unsigned(i));
			continue;
		}
		// Keep the original task through a short detour. A guard whose
		// post became a building stays outside instead of walking back in.
		auto& order = member.order;
		// Lose the lock immediately, even during a reload, a supply trip or
		// a skipped decision tick. The last known ground order still stands.
		const auto side = unsigned(i/teamSize);
		unit.rates = rates[side];
		if (tank) tank->rates = rates[side];
		if (order.structure>=0 && !Spotted(side,buildings[unsigned(order.structure)])) order.structure = -1;
		if (order.focus>=0 && !Spotted(side,roster[unsigned(order.focus)])) order.focus = -1;
		if (order.clearing)
		{
			const auto it = projects.find(order.clearing);
			if (member.pilot || it==projects.end() || !it->second.assigned || it->second.progress)
			{
				order.clearing = 0;
				if (Captain(i)) order.commanded = true;
				const auto& grid = tank ? tracks : map.navigation;
				if (!member.work && grid.Blocked(unsigned(grid.Index(order.goal)),member.RoutePass()))
					order.goal = order.yieldPoint;
			}
		}
		const bool decide = (ticks+i)%6==0;
		if (decide && unit.facility<0 && !member.pilot && !member.Passenger())
		{
			const bool returning = member.clinicGoal.has_value();
			SeekClinic(member);
			if (returning && !member.clinicGoal && Captain(i) && !order.commanded && !tank)
			{
				unit.brain.velocity = {};
				unit.motion = Motion::Standing;
			}
		}
		if (!member.clinicGoal && unit.facility<0 && tank && tank->Collector() && !order.Yielding()) Haul(member);
		if (unit.facility>=0)
		{
			if (tank && !tank->Airborne() && (ticks+i)%12==0) ClearTraffic(i);
			AdvancePassage(member);
			continue;
		}
		// Stagger searches and payments across the roster. Construction,
		// direct control and temporary clearance always take precedence.
		if (tank && tank->Builder() && member.autoRepair && !member.clinicGoal && !member.work && !member.pilot &&
			!order.Yielding() && (ticks+i)%15==0) Repair(member);
		if (tank && tank->Medic() && (ticks+i)%90==0) Assist(*tank);
		if (member.pilot || member.Passenger()) continue;
		// The human captain keeps the player's stance and loadout while idle.
		if (Captain(i) && !member.clinicGoal && !member.order.commanded && !member.order.Yielding() && !(tank && tank->Collector())) continue;
		unit.brain.cooldown -= dt*unit.rates.fire;
		if (decide) Act(i,targets);
		if (tank)
		{
			if (tank->Airborne())
			{
				const auto floor = map.yard.Surface(tank->patrol.position).y;
				tank->Approach(tank->patrol.target,dt,floor,member.ammoGoal.has_value(),member.clinicGoal && !order.Yielding());
			}
			else
			{
				const bool detouring = order.Yielding() || member.ServiceGoal() || armies[side].supplies.runner==i ||
					commanders[side].contact.units.Contains(unsigned(i%teamSize));
				const float seconds = dt*tank->glue.Speed()*tank->rates.move;
				const float cruise = detouring ? 1.f : order.throttle;
				driving.MoveVehicle(*this,*tank,seconds,cruise,order.Yielding());
				if ((ticks+i)%30==0) ClearTraffic(i);
			}
		}
	}
	// Keep seat order intact until every casualty has been accounted for.
	for (auto& army : armies) army.purchases = 0;
	for (auto& body : map.tanks)
	{
		if (!body.actor->armor)
		{
			if (body.actor->crew[0]) body.actor->crew = {};
		}
		else if (body.actor->Combat()) ++armies[unsigned(body.actor->team)].purchases;
	}
	// Resolve after every impact this tick, including simultaneous HQ losses.
	// An eliminated host still runs the match for the surviving LAN teams.
	const auto survivors = std::ranges::count(armies,false,&Force::eliminated);
	if (!survivors) phase = Phase::Draw;
	else if (survivors==1 || (!debugMode && pilots.size()==1 && armies[Side()].eliminated))
		phase = armies[Side()].eliminated ? Phase::Defeat : Phase::Victory;
}

void Mission::Casualty(unsigned id)
{
	auto& member = roster[id];
	auto& unit = *member.soldier;
	auto& force = armies[id/teamSize];
	// A later recruit reusing this slot must not inherit its assignment.
	auto& bot = commanders[id/teamSize];
	const auto keep = ~(UnitMask::One(id%teamSize));
	bot.raid.units &= keep;
	bot.raid.strikers &= keep;
	bot.contact.units &= keep;
	for (auto& post : bot.posts) post.units &= keep;
	auto* tank = member.tank;
	Leave(member);
	const bool passenger = member.Passenger();
	const auto attacker = tank ? tank->attacker : member.Actor().attacker;
	if (unit.rank==Rank::Radio) CancelCall(int(id),true);
	member.LeaveWork();
	if (auto* pilot = member.pilot)
		LoseControl(*pilot,tank ? tank->patrol.position : pilot->fallen.value_or(member.Position()));
	if (!passenger && attacker!=unit.team && !armies[unsigned(attacker)].eliminated)
	{
		auto& foe = armies[unsigned(attacker)];
		++foe.kills;
	}
	if (tank) map.Spill(tank->patrol.position,unit.material,TeamColor(unit.team));
	if (tank && tank->Builder()) --force.builders;
	--force.strength;
	if (unit.rank==Rank::Sarge && force.Site(Facility::HQ).built) force.sargeWait = 30.f;
	unit.health = 0;
	unit.brain = {};
	Park(unit);
	// A recruit can take this slot before the next production tick.
	for (auto& site : force.sites)
		if (site.rallyLeader==int(id)) site.rallyLeader = -1;
	member = {};
	member.soldier = &unit;
	for (auto& other : roster)
	{
		if (other.order.focus==int(id))
		{
			if (other.order.commanded && !other.order.patrol) other.order = {other.Position()};
			else other.order.focus = -1;
		}
		if (other.order.escort==int(id)) other.order = {other.Position()};
	}
}

SquadMember* Mission::Deploy(unsigned side, Recruitment order, Vec3 point, Vec3 rally)
{
	auto& force = armies[side];
	if (force.eliminated) return nullptr;
	// Slot zero belongs to Sarge, even during his recovery countdown.
	auto first = roster.begin()+std::ptrdiff_t(side)*teamSize;
	auto free = std::find_if(first+1,first+teamSize,[](const auto& u){ return !u.enlisted; });
	if (free==first+teamSize) return nullptr;
	auto& member = *free;
	auto& unit = *member.soldier;
	unit.rank = order.rank;
	unit.material = order.vehicle ? 0 : order.Cost();
	unit.ResetAt(point,double(ticks)/60);
	unit.brain = {};
	unit.animation.phase_offset = double(free-roster.begin())*1.367;
	unit.heading = sim::atan2(Front(map.Facing(side,0)).x,Front(map.Facing(side,0)).z);
	unsigned group = order.rank==Rank::Radio ? 0u : 2u;
	member.refillUntil = 0;
	if (order.vehicle)
	{
		const auto kind = *order.vehicle;
		auto& vehicle = map.SpawnVehicle(Team(side),kind,point);
		// Remote vehicles use a roster slot for orders, without a dismountable driver.
		if (vehicle.Remote()) { member.tank = &vehicle; Park(unit); }
		else SetCrew(member,&vehicle);
		group = vehicle.Medic() ? 9 : vehicle.Collector() ? 8 :
			kind==VehicleKind::Halftrack || vehicle.Robot() ? 4 : 3+unsigned(kind);
		member.order = {rally};
		if (vehicle.Builder()) ++force.builders;
		else if (vehicle.Combat()) ++force.purchases;
	}
	else
	{
		unit.parked = false;
		member.order = {rally};
	}
	member.automaticGroup = GroupBit(group);
	member.groups = member.automaticGroup & ~savedGroups[side];
	if (side==Side() && order.rank!=Rank::Paratrooper)
	{
		auto message = std::string(order.Name())+" ready";
		if (member.groups) message += "   /   Group "+std::to_string(group);
		else if (order.rank==Rank::Radio) message += "   /   Z to select";
		Notify(message);
	}
	member.enlisted = true;
	++force.strength;
	++force.deployments;
	return &member;
}
