#include "common.hpp"

void Game::OrderAt(Vec3 point, int focus, int structure, bool fromMap)
{
	// A tactical click fixes a destination, even on a moving enemy. Never
	// turn an attack-move into a pursuit or a patrol into an escort.
	const bool append = SDL_GetModState() & SDL_KMOD_SHIFT;
	const auto move = append ? Action::QueueMove : Action::Move;
	if (groundOrder!=Action::Move)
	{
		const auto action = append && groundOrder==Action::AttackMove ? Action::QueueAttackMove : groundOrder;
		Submit({action,-1,-1,0,point.x,point.z});
		groundOrder = Action::Move;
		return;
	}
	if (focus<0 && structure<0)
	{
		const auto radius = fromMap ? 4/minimap.scale : FieldDrop::reach;
		if (const auto* drop = mission.DropAt(mission.Side(),point,radius))
		{
			Submit({move,-1,-1,0,drop->point.x,drop->point.z});
			return;
		}
	}
	if (focus<0 && structure<0 && std::ranges::any_of(mission.roster,[](const auto& u){
		return u.selected && u.Alive() && u.tank && u.tank->Collector();
	}))
	{
		const int source = fromMap ? 0 : PickStock(Project(point));
		int building = -1;
		bool headquarters = false;
		for (unsigned i=0;i<mission.buildings.size();++i)
		{
			const auto& b = mission.buildings[i];
			if (!b.Ready() || b.side!=int(mission.Side()) || (b.type!=Structure::Depot && b.type!=Structure::HQ)) continue;
			if (std::hypot(b.point.x-point.x,b.point.z-point.z)>=b.Radius()+3) continue;
			if (b.AcceptsCargo(mission.Side())) { building = int(i); break; }
			headquarters = true;
		}
		if (headquarters && building<0 && !source)
		{
			mission.Notify("Unload at a resource depot");
			return;
		}
		if (source || building>=0) { Submit({Action::Haul,source,building}); return; }
	}
	if (focus<0 && structure<0 && mission.Builder(mission.Side()))
	{
		if (const int id = PickProject(point))
		{
			Submit({append ? Action::QueueAssist : Action::Assist,id});
			return;
		}
	}
	Submit({focus<0 && structure<0 ? move : Action::Move,focus,structure,0,point.x,point.z});
}

Game::RepairMode Game::SelectedRepairMode() const
{
	bool on = false, off = false;
	for (const auto& u : std::span(mission.roster).subspan(unsigned(First()),Mission::teamSize))
		if (u.selected && u.Alive() && !u.pilot && u.tank && u.tank->Builder())
		{
			if (u.autoRepair && !u.order.hold) on = true;
			else off = true;
		}
	return on && off ? RepairMode::Mixed : on ? RepairMode::On : RepairMode::Off;
}

std::span<const Game::TacticalCard> Game::Tactics() const
{
	// Drawing and picking share the cards. Static defenses and support
	// buildings have different orders from mobile squads.
	static constexpr TacticalCard squad[]{
		{Tactic::Advance,"Attack move","F"},
		{Tactic::Patrol,"Patrol","P"},
		{Tactic::Hold,"Hold","H"},
		{Tactic::Possess,"Possess","Tab"},
		{Tactic::Builders,"Builders","7"}
	};
	static constexpr TacticalCard gun[]{
		{Tactic::Hold,"Auto fire","H"}, squad[3], squad[4]
	};
	static constexpr TacticalCard support[]{
		{Tactic::Army,"Army","Q"},
		{Tactic::Trucks,"Trucks","8"}, squad[4]
	};
	if (!selectedBuilding) return squad;
	if (Defense(mission.buildings[*selectedBuilding].type)) return gun;
	return support;
}

void Game::ChooseTactic(Tactic tactic)
{
	const auto previous = groundOrder;
	groundOrder = Action::Move;
	switch (tactic)
	{
	case Tactic::Advance:
	case Tactic::Patrol:
	{
		if (selectedBuilding || selectedProject) return;
		if (!factories.empty() && (tactic==Tactic::Patrol ||
			std::ranges::all_of(factories,[](const auto* site) { return site->type==Facility::HQ; }))) return;
		const auto next = tactic==Tactic::Advance ? Action::AttackMove : Action::Patrol;
		placement = Placement::None;
		wallStart.reset();
		targetingCall = -1;
		if (previous!=next) groundOrder = next;
		break;
	}
	case Tactic::Hold:
		if (selectedBuilding && Defense(mission.buildings[*selectedBuilding].type))
			Submit({Action::FocusDefense,int(*selectedBuilding)});
		else Submit({Action::Hold});
		break;
	case Tactic::Possess: ToggleControl(); break;
	case Tactic::Builders: CommandAction(10); break;
	case Tactic::Army: SelectGroup(0); break;
	case Tactic::Trucks: SelectGroup(8,GroupAction::Automatic); break;
	}
}

void Game::CommandAction(int button)
{
	// Possession needs the current building selection, including on LAN.
	if (button==5) { ToggleControl(); return; }
	if (button==repairButton)
	{
		if (mission.Builder(mission.Side()))
			Submit({Action::AutoRepair,int(SelectedRepairMode()!=RepairMode::On)});
		return;
	}
	rotation = 0;
	wallStart.reset();
	ClearBuildingSelection();
	placement = Placement::None;
	switch (button)
	{
	case 0: placement = Placement::Depot; break;
	case 1: placement = Placement::Clinic; break;
	case 15: placement = Placement::AmmoTent; break;
	case 6: placement = Placement::Garage; break;
	case 7: placement = Placement::Airfield; break;
	case 8: placement = Placement::Barracks; break;
	case 9: placement = Placement::Turret; break;
	case 11: placement = Placement::Tower; break;
	case 12: placement = Placement::Pillbox; break;
	case 13: placement = Placement::Wall; break;
	case 17: placement = Placement::Door; break;
	case 18: placement = Placement::Radar; break;
	case 19: placement = Placement::WirePost; break;
	case 10:
		SelectGroup(7,GroupAction::Automatic);
		if (!mission.armies[mission.Side()].builders) mission.Notify("Select HQ and train a bulldozer");
		break;
	}
	if (placement!=Placement::None && !mission.Builder(mission.Side()))
	{
		placement = Placement::None;
		mission.Notify("Train a bulldozer at HQ and select it to build");
	}
	else if (placement!=Placement::None)
	{
		if (const auto* lock = mission.armies[mission.Side()].Requirement(PlacementType()))
		{
			placement = Placement::None;
			mission.Notify(lock);
		}
	}
}
