#include "game.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

bool Command::Valid() const
{
	if (action<Action::Take && action!=Action::FactoryMask && selection.Count()>UnitMask::squadLimit) return false;
	if (!std::isfinite(x) || !std::isfinite(z) || std::abs(x)>512 || std::abs(z)>512) return false;
	switch (action)
	{
	case Action::QueueMove:
	case Action::QueueAttackMove:
	case Action::AttackMove: return arg==-1 && target==-1;
	case Action::PrepareCall:
	case Action::LaunchCall:
	case Action::CancelCall:
		return unsigned(arg)<std::size(radioPowers) && unsigned(target)<4*Mission::teamSize;
	case Action::Melt: return arg>=0;
	case Action::FocusDefense: return arg>=0 && target>=-1;
	case Action::Plant: return unsigned(arg)<std::size(traps);
	case Action::AutoRepair: return arg==0 || arg==1;
	case Action::Escort: return arg>=0 && arg<4*Mission::teamSize;
	case Action::FactoryMask: return target>=0 && (arg==0 || arg==1) && bool(selection);
	case Action::TrainEach:
	case Action::Train:
	case Action::Cancel: return target!=-1 && arg>=Recruitment::radioCode && arg<int(std::size(fleet));
	case Action::Assist:
	case Action::QueueAssist:
	case Action::CancelSite: return arg>0;
	case Action::QueueWire:
	case Action::Wire:
	case Action::QueueWall:
	case Action::Wall:
		return (arg || target) && arg>-WallGrid::maxWidth && arg<WallGrid::maxWidth &&
			target>-WallGrid::maxWidth && target<WallGrid::maxWidth;
	case Action::QueueBuild:
	case Action::Build: return target>=0 && target<4 && arg>=0 && arg<int(Structure::HQ);
	case Action::Equip: return arg>=0 && arg<int(std::size(arsenal));
	case Action::Rally: return target!=-1 && arg>=0 && arg<=int(Facility::HQ);
	case Action::Input: return arg>=0 && arg<1024 && std::abs(z)<=1.5f;
	default: return action<=Action::Shoot;
	}
}

UnitMask Game::Selection() const
{
	UnitMask selected;
	const unsigned first = mission.Side()*Mission::teamSize;
	for (unsigned i=0;i<Mission::teamSize;++i)
		if (mission.roster[first+i].selected) selected.Add(i);
	return selected;
}

void Game::Submit(Command command)
{
	if (mission.Observing()) return;
	if (command.action<Action::Take && command.action!=Action::FactoryMask)
		command.selection |= Selection();
	if (!command.Valid()) return;
	Acknowledge(command);
	if (multiplayer.Online()) multiplayer.Submit(command);
	else
	{
		Record({unsigned(mission.ticks),SoloEvent::Order,std::bit_cast<std::array<unsigned,9>>(command)});
		Execute(0,command);
	}
}

// Share a route only when a unit can walk from its endpoint to its own
// slot. Terrain or a building cutting the formation in two creates another route.
struct FormationRoutes
{
	std::array<int,Mission::squadLimit> cells;
	unsigned count{};

	int Add(const NavigationGrid& grid, simplegl::Vec3 point, unsigned pass)
	{
		for (unsigned i=0;i<count;++i)
			if (grid.ClearSegment(grid.Position(cells[i]),point,pass)) return cells[i];
		return cells[count++] = grid.Index(point);
	}
};

void Game::Formation(int side, Command command)
{
	auto& m = mission;
	const int focus = command.arg, structure = command.target;
	const bool patrol = command.action==Action::Patrol;
	const bool append = command.action==Action::QueueMove || command.action==Action::QueueAttackMove;
	const bool advance = command.action==Action::AttackMove || command.action==Action::QueueAttackMove;
	const bool local = unsigned(side)==m.Side();
	if (focus>=0 && (focus>=int(m.roster.size()) || !m.Spotted(unsigned(side),m.roster[unsigned(focus)]))) return;
	if (structure>=0 && (unsigned(structure)>=m.buildings.size() || !m.Spotted(unsigned(side),m.buildings[unsigned(structure)]))) return;
	auto point = focus>=0 ? m.Position(focus) : simplegl::Vec3{command.x,0,command.z};
	const auto* drop = !patrol && !advance && focus<0 && structure<0 ? m.DropAt(unsigned(side),point) : nullptr;
	if (drop) point = drop->point;
	int n = 0;
	bool full = false, busy = false;
	const auto chosen = [&](int i) {
		const auto& u = m.roster[unsigned(i)];
		if (!command.selection.Contains(unsigned(i%Mission::teamSize)) || !u.Alive() || u.pilot ||
			u.Passenger() || u.soldier->facility>=0) return false;
		if (append)
		{
			if (u.order.waypoints.size()==Order::maxWaypoints) { full = true; return false; }
			// A queue click must never cancel paid work or pull a truck
			// off automatic haul. A normal order can still take it over.
			if (u.work || u.order.repair>=0 || (u.tank && u.tank->Collector() && u.tank->haul.automatic))
			{
				busy = true;
				return false;
			}
		}
		return true;
	};
	for (int i=side*Mission::teamSize;i<(side+1)*Mission::teamSize;++i)
		if (chosen(i)) ++n;
	if (!n)
	{
		if (local) m.Notify(full ? "Route full   /   8 stops queued" : busy ? "Workers busy   /   Move first" : "Select troops first");
		return;
	}
	if (n>Mission::squadLimit) return;
	int slot = 0, vehicleSlot = 0;
	bool needRunner = drop;
	unsigned queued = 0;
	FormationRoutes outbound[2], inbound[2];
	const auto pass = Access(Team(side));
	for (int i=side*Mission::teamSize; i<(side+1)*Mission::teamSize; ++i)
	{
		auto& u = m.roster[unsigned(i)];
		if (!chosen(i)) continue;
		simplegl::Vec3 offset{};
		if (n > 1)
		{
			if (u.tank)
			{
				offset.x = (point.x < 0 ? 1.f : -1.f)*(11.f+float(vehicleSlot/4)*14.f);
				offset.z = float(vehicleSlot%4)*12-18;
				++vehicleSlot;
			}
			else
			{
				const int rows = std::min(n,4);
				offset = {float(slot/rows)*3-1,0,(float(slot%rows)-float(rows-1)*0.5f)*3};
				++slot;
			}
		}
		const bool tank = u.tank != nullptr;
		const bool contact = tank && u.tank->Robot() && (structure>=0 || focus>=0);
		// A vehicle formation leaves the center empty. Put one eligible
		// member on the case itself, leaving space for the rest to cover it.
		if (needRunner && (!tank || !u.tank->Airborne()))
		{
			offset = {};
			needRunner = false;
		}
		if (contact) offset = {};
		const auto target = contact && structure>=0 ? m.buildings[unsigned(structure)].point : point+offset;
		const auto goal = m.Ground(target,tank,pass);
		const auto& grid = tank ? m.tracks : map.navigation;
		const bool shared = n>1 && (!tank || !u.tank->Airborne());
		const int approach = shared ? outbound[tank].Add(grid,goal,pass) : -1;
		if (append && u.order.Marching())
		{
			auto& route = u.order.waypoints;
			route.push_back({goal,approach,advance});
			queued = std::max(queued,unsigned(route.size()));
			continue;
		}
		u.LeaveWork();
		if (u.tank && u.tank->Collector()) u.tank->haul = {.automatic=false};
		u.order = {goal,patrol ? m.Ground(u.Position(),tank,pass) : u.Position(),focus,patrol,true};
		// Preserve the formation while chasing a moving focus target.
		if (focus>=0 && !patrol) u.order.anchor = offset;
		u.order.approach = approach;
		if (patrol && shared) u.order.returnApproach = inbound[tank].Add(grid,u.order.anchor,pass);
		u.breach = {};
		u.order.structure = structure;
		u.order.attackMove = advance;
		if (tank) u.tank->patrol.target = u.Position();
	}
	if (!local) return;
	if (full) m.Notify("Some routes full   /   8 stops queued");
	else if (queued) m.Notify(std::string(advance ? "Attack move" : "Move")+" queued   /   "+std::to_string(queued)+" of 8");
	else if (drop && !needRunner) m.Notify(std::string("Collect   /   ")+Spec(drop->kind).name);
	else if (advance) m.Notify("Advancing   /   Engage on sight");
	else m.Notify(patrol ? "Patrolling route" : structure>=0 ? "Attack building" : focus >= 0 ? "Focus fire" : "Moving to guard");
}

static void StrategicOrder(Game& game, int side, Command command)
{
	auto& m = game.mission;
	const auto arg = command.arg;
	const simplegl::Vec3 point{command.x,0,command.z};
	switch (command.action)
	{
	case Action::Move:
	case Action::AttackMove:
	case Action::QueueMove:
	case Action::QueueAttackMove:
	case Action::Patrol: game.Formation(side,command); break;
	case Action::Hold:
		for (int i=0;i<Mission::teamSize;++i)
		{
			auto& u = m.roster[unsigned(side*Mission::teamSize+i)];
			if (!command.selection.Contains(unsigned(i)) || u.pilot || u.Passenger() || !u.Alive() || u.soldier->facility>=0) continue;
			u.LeaveWork();
			if (u.tank && u.tank->Collector()) u.tank->haul = {.automatic=false};
			u.order = {u.Position()};
			u.order.hold = true;
			u.breach = {};
			u.soldier->brain.velocity = {};
			if (u.tank) u.tank->patrol.target = u.Position();
		}
		m.Notify("Hold position");
		break;
	case Action::Delete: m.KillSelected(unsigned(side),command.selection); break;
	case Action::Melt:
		if (!m.MeltBuilding(unsigned(side),unsigned(arg)) && unsigned(side)==m.Side())
			m.Notify("Melt unavailable   /   Check building and occupants");
		break;
	case Action::Demolish:
		if (unsigned(arg)<m.buildings.size() && m.buildings[unsigned(arg)].side==side && m.buildings[unsigned(arg)].Ready())
			m.DamageBuilding(unsigned(arg),m.buildings[unsigned(arg)].health);
		break;
	case Action::Escort:
		m.Notify(m.Escort(unsigned(side),command.selection,arg) ? "Escorting friendly unit" : "Select an escort first");
		break;
	case Action::AutoRepair:
		for (int i=0;i<Mission::teamSize;++i)
		{
			auto& u = m.roster[unsigned(side*Mission::teamSize+i)];
			if (!command.selection.Contains(unsigned(i)) || !u.Alive() || u.pilot || !u.tank || !u.tank->Builder()) continue;
			u.autoRepair = arg!=0;
			if (!u.autoRepair) u.StopRepair();
			else u.order.hold = false;
		}
		break;
	case Action::Haul: m.Dispatch(unsigned(side),command.selection,arg,command.target); break;
	case Action::CancelSite:
		if (auto site=m.projects.find(arg); site!=m.projects.end() && site->second.side==unsigned(side))
		{
			const int refund = site->second.Value();
			const int energy = BlueprintFor(site->second.type).energy;
			m.EndProject(arg,Mission::ProjectEnd::Cancelled);
			m.Notify("Site cancelled   /   "+std::to_string(refund)+" P   "+std::to_string(energy)+" E refunded");
		}
		break;
	case Action::Assist:
	case Action::QueueAssist:
		m.Notify(m.Assign(unsigned(side),arg,command.selection,command.action==Action::QueueAssist) ?
			"Construction assigned" : "Select a bulldozer with a route to this site");
		break;
	case Action::QueueWire:
	case Action::Wire:
	case Action::QueueWall:
	case Action::Wall:
	{
		const auto end = point+simplegl::Vec3{float(arg*cellSize),0,float(command.target*cellSize)};
		const bool wire = command.action==Action::Wire || command.action==Action::QueueWire;
		const auto job = wire ? m.PlanWire(unsigned(side),point,end) : m.PlanWall(unsigned(side),point,end);
		const bool append = command.action==Action::QueueWall || command.action==Action::QueueWire;
		if (m.Build(job,false,command.selection,append))
			m.Notify(std::to_string(job.sections)+(wire ? " wire posts ordered" : " sandbag sections ordered"));
		else m.Notify("Fence needs clear cells, a bulldozer and PLASTIK");
		break;
	}
	case Action::QueueBuild:
	case Action::Build:
	{
		const auto type = Structure(arg);
		if (m.Build(side,point,type,false,command.selection,unsigned(command.target),1,command.action==Action::QueueBuild))
			m.Notify(command.action==Action::QueueBuild ? "Construction queued" : "Construction assigned");
		else if (const auto* reason = m.FootprintError(side,point,type)) m.Notify(reason);
		else m.Notify("Select a bulldozer with a route to this site");
		break;
	}
	default: break;
	}
}

void Game::Execute(unsigned slot, Command command)
{
	auto& m = mission;
	const bool local = slot==m.localSlot;
	auto& player = *m.pilots[slot];
	const unsigned side = unsigned(player.team);
	if (m.armies[side].eliminated) return;
	if (command.action==Action::PrepareCall || command.action==Action::LaunchCall || command.action==Action::CancelCall)
	{
		const int id = command.target;
		if (unsigned(id)/Mission::teamSize!=side || !m.Operator(id)) return;
		if (player.InControl() ? player.controlled!=id : m.roster[unsigned(id)].pilot!=nullptr) return;
		const auto power = RadioPower(command.arg);
		const char* error = nullptr;
		if (command.action==Action::PrepareCall) error = m.PrepareCall(id,power);
		else if (command.action==Action::LaunchCall) error = m.LaunchCall(id,power,{command.x,0,command.z});
		else
		{
			const auto* request = m.armies[side].PendingCall(id);
			if (!request || request->power!=power) return;
			m.CancelCall(id);
		}
		if (local) m.Notify(error ? error : command.action==Action::CancelCall ? "Support refunded" :
			command.action==Action::PrepareCall ? "Support requested" : "Support inbound");
		return;
	}
	if (command.action==Action::Plant)
	{
		bool placed = false;
		const auto kind = Trap(command.arg);
		if (player.controlled>=0) placed = m.Plant(m.roster[unsigned(player.controlled)],kind);
		else if (!player.InControl())
			for (unsigned i=0;i<Mission::teamSize;++i)
			{
				auto& member = m.roster[side*Mission::teamSize+i];
				if (command.selection.Contains(unsigned(i)) && !member.pilot) placed |= m.Plant(member,kind);
			}
		if (local)
		{
			const auto& spec = Spec(kind);
			const auto& force = m.armies[side];
			if (placed) m.Notify(std::string(spec.name)+" deployed   /   Arms in 2s");
			else if (force.plastik<spec.plastik || force.energy<spec.energy) m.Notify("Check PLASTIK and energy");
			else m.Notify("Jeep needs clear ground and 8s to reload");
		}
		return;
	}
	if (command.action==Action::TakeDefense)
	{
		if (m.TakeDefense(player,unsigned(command.arg)))
		{
			if (local) SyncControl();
		}
		else if (local) m.Notify("Defense unavailable or already occupied");
		return;
	}
	if (command.action==Action::Take)
	{
		if (player.InControl()) return;
		m.Take(player,command.arg);
		if (player.controlled<0)
		{
			if (local) m.Notify("Select a live, available unit");
			return;
		}
		if (local) SyncControl();
		return;
	}
	if (player.InControl())
	{
		if (player.defense && command.action!=Action::Input && command.action!=Action::Shoot &&
			command.action!=Action::Release) return;
		const bool personal = !player.defense && (!player.mounted || m.roster[unsigned(player.controlled)].Seat()>=2);
		switch (command.action)
		{
		case Action::Release:
			if (local)
			{
				if (flight.progress==1 && strategy.zoom<245)
				{
					strategy.center = player.defense ? m.buildings[*player.defense].point : m.Position(player.controlled);
					strategy.Clamp();
				}
			}
			m.Release(player);
			if (local) SyncControl();
			break;
		case Action::Board:
			m.Board(player);
			if (local) SyncControl();
			break;
		case Action::Input:
			player.buttons = unsigned(command.arg);
			player.yaw = command.x;
			player.pitch = player.defense ? std::clamp(command.z,-1.45f,1.45f) : command.z;
			break;
		case Action::Melee: m.BeginSwing(player.controlled); break;
		case Action::Shoot: player.trigger = true; break;
		case Action::Reload:
			if (!personal) player.reloadRequested = true;
			else player.Reload();
			break;
		case Action::Equip:
			if (personal) player.Equip(Weapon(command.arg));
			break;
		case Action::Jump: if (!player.mounted) player.RequestJump(); break;
		case Action::Crouch: if (!player.mounted) player.ToggleStance(Motion::Crouch); break;
		case Action::Prone: if (!player.mounted) player.ToggleStance(Motion::Prone); break;
		default: break;
		}
		return;
	}
	if (command.action>=Action::Take) return;

	if (command.action==Action::FocusDefense)
	{
		if (unsigned(command.arg)>=m.buildings.size()) return;
		auto& gun = m.buildings[unsigned(command.arg)];
		const auto* spec = Defense(gun.type);
		if (unsigned(gun.side)!=side || !spec || !gun.Ready()) return;
		if (gun.gunner) { if (local) m.Notify("Gun under direct control"); return; }
		if (command.target>=0)
		{
			if (unsigned(command.target)>=m.buildings.size()) return;
			const auto& target = m.buildings[unsigned(command.target)];
			if (!m.Spotted(side,target)) return;
			const auto d = target.point-gun.point;
			if (d.x*d.x+d.z*d.z>spec->range*spec->range)
			{
				if (local) m.Notify("Building outside gun range");
				return;
			}
		}
		gun.fireTarget = command.target;
		if (local) m.Notify(gun.fireTarget<0 ? "Automatic targeting" : "Focus fire on building");
		return;
	}
	if (command.action>=Action::FactoryMask && command.action<=Action::Rally)
		ExecuteProduction(slot,command);
	else StrategicOrder(*this,int(side),command);
}
