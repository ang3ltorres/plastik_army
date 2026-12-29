#include "command.hpp"

static const char* SiteStatus(const Construction& job)
{
	switch (job.blocker)
	{
		case Construction::Blocker::Funds: return "Need PLASTIK";
		case Construction::Blocker::Enemy: return "Enemy on site";
		case Construction::Blocker::Manual: return "Move unit off site";
		case Construction::Blocker::Ally: return "Clearing site";
		case Construction::Blocker::None: break;
	}
	if (!job.assigned) return "Paused";
	return job.builders ? "Building" : "Driving";
}

void CommandHud::DrawHint()
{
	char buf[128];
	const int hovered = hoveredTool;
	if (touch.squads)
		Tip(selected ? "Tap to recall    /    Hold a number to save selection" :
			"Tap to recall    /    Hold a number to restore its default squad",gold);
	else if (platform::mobile && game.placement!=Game::Placement::None)
	{
		const auto kind = game.PlacementType();
		const auto price = BlueprintFor(kind);
		const bool line = game.placement==Game::Placement::Wall || game.placement==Game::Placement::WirePost;
		std::snprintf(buf,sizeof buf,"%s    /    %d PLASTIK    %d energy    /    %s",
			line ? "Drag a line" : kind==Structure::Door ? "Tap a straight wall" : "Drag to place",
			price.plastik,price.energy,touch.queue ? "Queue on" : "Tap Queue to repeat");
		Tip(buf,gold);
	}
	else if (platform::mobile && onChart) Tip("Drag the map to look    /    Hold to order",gold);
	else if (hovered>=0 && buildMenu[hovered].type)
	{
		const auto hoverType = *buildMenu[hovered].type;
		const auto bp = BlueprintFor(hoverType);
		const auto* lock = army.Requirement(hoverType);
		std::snprintf(buf,sizeof buf,"%s   /   %d PLASTIK   %d energy   /   %ds   /   %s",
			buildMenu[hovered].label,bp.plastik,bp.energy,bp.seconds,lock ? lock : "Select to place");
		Tip(buf,lock ? amber : gold);
	}
	else if (game.placement==Game::Placement::Radar && (onChart || game.minimap.dragging))
		Tip("Radar   /   Drag map to look   /   Right click cancel",gold);
	else if (collector && onChart && !game.dragging)
		Tip("Right click to collect   /   Gold PLASTIK   /   Cyan energy   /   Hollow pins are last sightings",gold);
	else if (!game.dragging && (game.minimap.dragging || onChart))
		Tip(game.DebugAllowed() ? "Drag to look   /   Right click order   /   Ctrl G mark   /   F8 hide" :
			"Drag to look   /   Right click order   /   Ctrl G mark   /   F4 hide",gold);
	else if (placing && !preview)
		Tip("Scout the whole footprint first   /   Right click to cancel",gold);
	else if (wounded && !preview)
	{
		std::snprintf(buf,sizeof buf,"%d selected   /   %d seeking medical care   /   Orders resume at full health",selected,wounded);
		Tip(buf,{118,250,255});
	}
	else if (breaching && !preview)
	{
		std::snprintf(buf,sizeof buf,"%d selected   /   %d breaking through   /   Orders resume once clear",selected,breaching);
		Tip(buf,amber);
	}
	else if (rearming && !preview)
	{
		std::snprintf(buf,sizeof buf,"%d selected   /   %d returning for ammo   /   Orders resume after refill",selected,rearming);
		Tip(buf,gold);
	}
	else if (single && !preview && single->tank && single->tank->Medic())
		Tip(platform::mobile ? "Medic jeep    /    Hold an ally to follow and repair" :
			"Medic jeep   /   Unit repair within 15 m   /   Right click ally to follow",gold);
	else if (collector && game.placement==Game::Placement::None && selected==1)
		CollectorHint();
	else if (game.placement==Game::Placement::None && single && single->tank && single->tank->kind==VehicleKind::Jeep)
		Tip(platform::mobile ? "Drive the jeep to deploy mines, glue or tacks" :
			"X Mine 50P   /   Shift X Glue 100P   /   Ctrl X Tacks 100P 200E",gold);
	else if (game.placement==Game::Placement::None && single && !single->tank && single->soldier->rank==Rank::Sweeper)
		Tip("Mine Sweeper   /   Detect within 21 m   /   Approach within 7 m to disarm",gold);
	else if (game.selectedProject)
	{
		const auto& job = mission.projects.at(game.selectedProject);
		std::snprintf(buf,sizeof buf,platform::mobile ?
			"%s   %d%%   HP %d/%d   /   %u working   /   %d P   %d E" :
			"%s   %d%%   HP %d/%d   /   %u working   /   Delete refunds %d P   %d E   /   Right click to assist",
			SiteStatus(job),int(job.Fraction()*100),job.Health(),job.MaxHealth(),job.builders,job.Value(),BlueprintFor(job.type).energy);
		Tip(buf,gold);
	}
	else if (worker && game.placement==Game::Placement::None)
	{
		const auto& job = mission.projects.at(worker->work);
		std::snprintf(buf,sizeof buf,platform::mobile ?
			"%s    %d%%    HP %d/%d    /    %u working    /    %zu queued" :
			"%s   %d%%   HP %d/%d   /   %u working   /   %zu queued   /   Shift queue   /   H stop",
			SiteStatus(job),int(job.Fraction()*100),job.Health(),job.MaxHealth(),job.builders,worker->buildQueue.size());
		Tip(buf,gold);
	}
	else if (game.placement==Game::Placement::None && mission.Builder(mission.Side()))
		BuilderHint();
	else if (game.placement!=Game::Placement::None) PlacementHint();
	else if (game.selectedBuilding) BuildingHint(mission.buildings[*game.selectedBuilding]);
	else SelectionHint();
}

void CommandHud::CollectorHint()
{
	char buf[128];
	auto& v = *collector->tank;
	const char* status = collector->soldier->facility>=0 ?
		(!v.cargo ? "Leaving platform" : v.haul.progress ? "Unloading" : "Docking") :
		!v.haul.automatic ? "Stopped" :
		v.haul.returning && !army.depotsBuilt ? "Need depot" :
		v.haul.returning ? "Returning" :
		v.haul.progress ? "Loading" : v.haul.source ? "Collecting" : v.haul.escort ? "Need escort" : "Searching";
	std::snprintf(buf,sizeof buf,platform::mobile ? "%s    %d/%d %s    /    Hold a resource to collect it" :
		"%s   %d/%d %s   /   Right click resource   /   J auto   /   H stop",
		status,v.cargo,Tank::capacity,v.cargo ? ResourceName(v.cargoKind) : "cargo");
	Tip(buf,gold);
}

void CommandHud::BuilderHint()
{
	char buf[128];
	if (repair<0)
		Tip(platform::mobile ? "Choose a building    /    Tap Auto to toggle repairs" :
			"F Auto-Repair   /   Right click to build   /   Shift queue   /   H hold",gold);
	else
	{
		const auto& b = mission.buildings[unsigned(repair)];
		std::snprintf(buf,sizeof buf,platform::mobile ?
			"%s    /    HP %d of %d    /    %d PLASTIK to finish" :
			"%s   /   HP %d of %d   /   %d PLASTIK to finish   /   F toggle",
			army.plastik<b.RepairCost() ? "Need PLASTIK" : "Auto-Repair",
			b.health,b.MaxHealth(),b.ValueAt(b.MaxHealth())-b.Salvage());
		Tip(buf,gold);
	}
}

void CommandHud::PlacementHint()
{
	char buf[128];
	if (game.placement==Game::Placement::WirePost)
	{
		std::snprintf(buf,sizeof buf,"Drag wire   /   %u posts   /   %d PLASTIK   /   Links up to 16 m   /   Shift queue",
			plan.sections,plan.Value());
		Tip(buf,valid ? lime : gold);
	}
	else if (game.placement==Game::Placement::Wall)
	{
		if (anchor) Tip("Drag from this wall to extend   /   Shared cells are free",gold);
		else
		{
			std::snprintf(buf,sizeof buf,"Drag any angle   /   %u new   /   %d PLASTIK   /   Shift queue   /   Right cancel",
				plan.sections,int(plan.sections)*Cost(Structure::Wall));
			Tip(buf,valid ? lime : gold);
		}
	}
	else if (game.placement==Game::Placement::Door)
	{
		Tip(valid ? "Door   /   50 PLASTIK   /   Left fit   /   Shift queue   /   Friendly access only" :
			"Door   /   Pick 3 straight friendly walls   /   50 PLASTIK   /   Right cancel",valid ? lime : gold);
	}
	else if (game.placement==Game::Placement::Radar)
	{
		std::snprintf(buf,sizeof buf,"Radar   /   1x1   /   %d m sight   /   Left place   /   Shift queue   /   Right cancel",Building::radarSight);
		Tip(buf,gold);
	}
	else
	{
		const auto size = Cells(game.PlacementType());
		std::snprintf(buf,sizeof buf,"%dx%d   /   R rotate   /   Left place   /   Shift queue   /   Right cancel",size,size);
		Tip(buf,gold);
	}
}

void CommandHud::BuildingHint(const Building& b)
{
	char buf[128];
	if (const auto* gun = Defense(b.type))
	{
		const auto* order = b.fireTarget>=0 ? "Focused" : platform::mobile ?
			"Hold on an enemy building" : "Right click enemy building";
		std::snprintf(buf,sizeof buf,"%s   /   %s   /   %.0f m   /   %d HP   /   %s",gun->name,
			b.type==Structure::Turret ? "Air first" : "Ground first",double(gun->range),b.health,
			b.gunner ? "Occupied" : order);
		Tip(buf,gold);
	}
	else if (b.type==Structure::WirePost)
		Tip("Wire post   /   Links to posts and guard towers within 16 m   /   Allies pass",gold);
	else if (b.type==Structure::Wall)
		Tip("Wall    /    Select a bulldozer to fit a door",gold);
	else if (b.door)
	{
		std::snprintf(buf,sizeof buf,"Door   /   %s   /   Friendly access only   /   HP %d of %d",
			b.door->Open() ? "Open" : "Closed",b.health,b.MaxHealth());
		Tip(buf,gold);
	}
	else if (b.type==Structure::Radar)
	{
		std::snprintf(buf,sizeof buf,"Radar tower   /   %d m sight   /   Unarmed   /   HP %d of %d",
			Building::radarSight,b.health,b.MaxHealth());
		Tip(buf,gold);
	}
	else if (b.type==Structure::AmmoTent)
		Tip("Ammo tent   /   1 spare magazine every 0.5s   /   Friendly units inside the gold ring",gold);
	else if (b.type==Structure::Clinic)
	{
		std::snprintf(buf,sizeof buf,"Field clinic   /   Repairs and resupplies nearby units every %ds",Mission::clinicSeconds);
		Tip(buf,gold);
	}
	else
	{
		std::snprintf(buf,sizeof buf,"Depot   /   %d PLASTIK   %d energy delivered   /   %d active",
			b.delivered,b.deliveredEnergy,army.depotsBuilt);
		Tip(buf,gold);
	}
}

void CommandHud::SelectionHint()
{
	char buf[128];
	if (platform::mobile)
	{
		if (touch.order || game.groundOrder!=Action::Move) Tip("Tap a destination or target",game.groundOrder==Action::Move ? paper : gold);
		else if (selected)
		{
			std::snprintf(buf,sizeof buf,"%d selected    /    Hold to order    /    Double tap to possess",selected);
			Tip(buf,paper);
		}
		else Tip("Drag to pan    /    Hold and drag to select    /    Pinch to zoom",paper);
		return;
	}
	if (game.groundOrder==Action::AttackMove)
		return Tip("Attack move   /   Right click destination   /   Shift queue   /   Esc cancel",gold);
	if (game.groundOrder==Action::Patrol)
		return Tip("Patrol   /   Right click destination   /   Esc cancel",gold);
	if (route)
		std::snprintf(buf,sizeof buf,"%d selected   /   %zu stops   /   Shift right click to add   /   H stop",
			selected,route->waypoints.size()+1);
	else if (!selected)
		std::snprintf(buf,sizeof buf,"Drag to select    /    Double click to possess    /    C for Sarge");
	else if (selected==1)
		std::snprintf(buf,sizeof buf,"1 selected    /    Right click to order    /    Shift to queue");
	else if (fighters>Mission::squadLimit)
		std::snprintf(buf,sizeof buf,"Squad %d/%d   /   Q cycle   /   1-9 squads   /   Shift add   /   C Sarge   /   Right click order",
			selected,Mission::squadLimit);
	else
		std::snprintf(buf,sizeof buf,"%d selected    /    Right click to order    /    Ctrl + 1-9 to save a squad",
			selected);
	Tip(buf,paper);
}
