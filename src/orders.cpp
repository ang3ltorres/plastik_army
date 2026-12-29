#include "game.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

bool Command::Valid(std::size_t armies) const
{
	if (!armies || armies>maxArmies) return false;
	const auto rosterSize = armies*Mission::teamSize;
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
		return unsigned(arg)<std::size(radioPowers) && unsigned(target)<rosterSize;
	case Action::Melt: return arg>=0;
	case Action::FocusDefense: return arg>=0 && target>=-1;
	case Action::Plant: return unsigned(arg)<std::size(traps);
	case Action::AutoRepair: return arg==0 || arg==1;
	case Action::Take:
	case Action::Escort: return unsigned(arg)<rosterSize;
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
	case Action::Reinforce: return target!=-1 && unsigned(arg)<rosterSize;
	case Action::AttackRally:
	case Action::Rally: return target!=-1 && arg>=0 && arg<=int(Facility::HQ);
	case Action::Mark: return (arg==0 || arg==1) && target==-1 && !selection;
	case Action::Signal:
		return arg>=0 && arg<=int(FieldOrder::Hold) && unsigned(target)<rosterSize &&
			selection && selection.Count()<=Mission::squadLimit;
	case Action::Input: return Player::ValidButtons(unsigned(arg)) && std::abs(z)<=1.5f;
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

// Check on execution as well as submission. A client cannot use an old
// command after promotion or issue strategic orders from a soldier seat.
static bool Allowed(const Mission& m, unsigned slot, Action action)
{
	if (m.pilots.size()==1) return true;
	if (slot>=m.pilots.size() || !(m.participants&(1u<<slot))) return false;
	switch (m.PlayerRole(slot))
	{
	case Role::Commander: return true;
	case Role::Soldier:
		if (action==Action::Take || action==Action::TakeDefense || action==Action::Release) return true;
		return m.pilots[slot]->InControl() && ((action>=Action::Board && action<=Action::Shoot) ||
			action==Action::Plant || (action>=Action::PrepareCall && action<=Action::CancelCall));
	case Role::Solo: return true;
	}
	return false;
}

void Game::Submit(Command command)
{
	if (mission.Observing()) return;
	if (multiplayer.Online() && !Allowed(mission,mission.localSlot,command.action))
	{
		mission.Notify("Only the commander can issue orders");
		return;
	}
	if (command.action<Action::Take && command.action!=Action::FactoryMask)
		command.selection |= Selection();
	if (!command.Valid(mission.armies.size())) return;
	Acknowledge(command);
	if (multiplayer.Online()) multiplayer.Submit(command);
	else Execute(0,command);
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
		if (unsigned(side)==m.Side()) m.Notify("Hold position");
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
	{
		const bool sent = m.Escort(unsigned(side),command.selection,arg);
		if (sent && !game.multiplayer.Online() && !m.Strategic()) game.lessons[m.Side()].led = true;
		if (unsigned(side)==m.Side()) m.Notify(sent ? "Escorting friendly unit" : "Select an escort first");
		break;
	}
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
		if (auto site = m.projects.find(arg); site!=m.projects.end() && site->second.side==unsigned(side) && site->second.Started())
			m.Notify(site->second.missing ? "Site replaces lost PLASTIK automatically" : "Already building   /   No dozer needed");
		else m.Notify(m.Assign(unsigned(side),arg,command.selection,command.action==Action::QueueAssist) ?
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
	if (multiplayer.Online() && !Allowed(m,slot,command.action)) return;
	const bool local = slot==m.localSlot;
	auto& player = *m.pilots[slot];
	const unsigned side = unsigned(player.team);
	if (m.armies[side].eliminated) return;
	if (command.action==Action::Mark)
	{
		// Never accept a client-supplied team, altitude or unit order.
		const simplegl::Vec3 at{command.x,0,command.z};
		if (!command.Valid(m.armies.size()) || !map.yard.Contains(at)) return;
		auto& marker = m.armies[side].marker;
		if (command.arg) marker = map.yard.Surface(at);
		else marker.reset();
		if (side==m.Side())
		{
			if (!marker) m.Notify("Marker cleared");
			else m.Notify(local ? "Team marker   /   Backspace clears" : "Commander marked a position");
		}
		return;
	}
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
	if (command.action==Action::Signal)
	{
		if (auto order = SignalOrder(slot,command)) StrategicOrder(*this,int(side),*order);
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
		{
			const int previous = player.controlled;
			const auto defense = player.defense;
			const bool soldier = m.PlayerRole(slot)==Role::Soldier;
			if (local && flight.progress==1 && (strategy.zoom<245 || soldier))
			{
				strategy.center = defense ? m.buildings[*defense].point : m.Position(previous);
				strategy.Clamp();
			}
			m.Release(player);
			if (local)
			{
				SyncControl();
				if (soldier && previous>=0) m.roster[unsigned(previous)].selected = true;
				if (soldier) selectedBuilding = defense;
			}
			break;
		}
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
