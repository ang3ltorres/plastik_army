#include "common.hpp"

void Game::StrategyMouse(const SDL_Event& event)
{
	const bool click = event.type==SDL_EVENT_MOUSE_BUTTON_DOWN;
	if (!click && event.type!=SDL_EVENT_MOUSE_BUTTON_UP &&
		event.type!=SDL_EVENT_MOUSE_MOTION && event.type!=SDL_EVENT_MOUSE_WHEEL) return;
	auto& m = mission;
	const bool soldier = m.PlayerRole(m.localSlot)==Role::Soldier;
	const bool browsing = soldier;
	const bool spectating = m.Observing() || m.armies[m.Side()].eliminated;
	const auto mods = SDL_GetModState();
	int w,h;
	if (!SDL_GetWindowSize(window,&w,&h) || h<=0 || w<=0) return;
	using Drag = StrategyCamera::Drag;
	if (event.type == SDL_EVENT_MOUSE_MOTION)
	{
		if (strategy.drag==Drag::Orbit)
		{
			// Two-button steering splits the axes between yaw and travel.
			strategy.Orbit(event.motion.xrel*4.f/float(h),strategy.rightDown ? 0 : -event.motion.yrel*2.f/float(h));
			if (strategy.rightDown)
			{
				strategy.center = strategy.center-strategy.forward*(strategy.zoom*event.motion.yrel/float(h));
				strategy.Clamp();
			}
			return;
		}
		auto prior = mouse;
		mouse = {event.motion.x*Width()/float(w),event.motion.y*640/float(h)};
		if (minimap.dragging) { ChartPan(mouse); return; }
		if (strategy.rightDown && !strategy.rightDragged)
		{
			prior = strategy.rightStart;
			strategy.rightDragged = std::hypot(mouse.x-prior.x,mouse.y-prior.y)>5;
		}
		if (strategy.drag==Drag::Pan || strategy.rightDragged)
			strategy.Grab({prior.x-Width()/2,prior.y-320},{mouse.x-Width()/2,mouse.y-320});
		return;
	}
	if (event.type == SDL_EVENT_MOUSE_WHEEL && !dragging && strategy.drag==Drag::None)
	{
		mouse = {event.wheel.mouse_x*Width()/float(w),event.wheel.mouse_y*640/float(h)};
		const float steps = event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y;
		if (GroupAt(mouse)) return;
		if (ChartVisible() && minimap.Contains(mouse))
		{
			ChartPan(mouse);
			strategy.Wheel(steps,{});
			return;
		}
		strategy.Wheel(steps,mouse.y>=57 && mouse.y<536 ? Vec2{mouse.x-Width()/2,mouse.y-320} : Vec2{});
		return;
	}
	if (!click && event.type != SDL_EVENT_MOUSE_BUTTON_UP) return;
	const Vec2 cursor{event.button.x*Width()/float(w),event.button.y*640/float(h)};
	if (minimap.dragging)
	{
		if (!click && event.button.button==SDL_BUTTON_LEFT) minimap.dragging = false;
		return;
	}
	const bool press = click && !dragging && strategy.drag==Drag::None && !strategy.rightDown;
	if (press && !soldier && !spectating && !debug.open && !flight.Active() &&
		event.button.button==SDL_BUTTON_LEFT && (mods & SDL_KMOD_ALT))
	{
		mouse = cursor;
		PlaceMarker();
		return;
	}
	if (press && (event.button.button==SDL_BUTTON_LEFT || event.button.button==SDL_BUTTON_RIGHT))
	{
		if (const auto number = GroupAt(cursor))
		{
			mouse = cursor;
			GroupShortcut(number,mods,event.button.button==SDL_BUTTON_RIGHT);
			return;
		}
	}
	if (click) recalledGroup = 0;
	if (press && event.button.button==SDL_BUTTON_LEFT)
		if (auto slot = AlertAt(cursor))
		{
			mouse = cursor;
			LocateAttack(*slot);
			return;
		}
	if (press && ChartVisible() && minimap.Contains(cursor))
	{
		mouse = cursor;
		if (event.button.button==SDL_BUTTON_LEFT)
		{
			minimap.dragging = true;
			ChartPan(mouse);
		}
		else if (event.button.button==SDL_BUTTON_RIGHT && !spectating && !browsing)
		{
			if (placement!=Placement::None) placement = Placement::None;
			else ChartOrder(mouse);
		}
		return;
	}
	if (event.button.button==SDL_BUTTON_MIDDLE)
	{
		if (dragging) return;
		strategy.velocity = {};
		strategy.targetZoom = strategy.zoom;
		strategy.rightDragged = strategy.rightDown;
		mouse = cursor;
		strategy.drag = !click ? Drag::None : (mods & SDL_KMOD_SHIFT) ? Drag::Pan : Drag::Orbit;
		return;
	}
	// Defer the order until release so dragging never sends a command.
	const bool right = event.button.button==SDL_BUTTON_RIGHT;
	if (right)
	{
		if (click)
		{
			if (dragging) return;
			strategy.rightDown = true;
			strategy.rightDragged = strategy.drag!=Drag::None;
			strategy.rightStart = mouse = cursor;
			return;
		}
		if (!strategy.rightDown) return;
		strategy.rightDown = false;
		if (strategy.rightDragged)
		{
			strategy.rightDragged = false;
			return;
		}
	}
	if (strategy.drag!=Drag::None || strategy.rightDown) return;
	mouse = right ? strategy.rightStart : cursor;
	const bool activate = click || right;
	if ((placement==Placement::Wall || placement==Placement::WirePost) && wallStart)
	{
		if (right)
		{
			wallStart.reset();
			placement = Placement::None;
			return;
		}
		if (!click && event.button.button==SDL_BUTTON_LEFT)
		{
			if (mouse.y>=57 && mouse.y<536 && PickBuild(mouse,Width())<0 && !(ChartVisible() && minimap.Contains(mouse)))
			{
				const auto start = *wallStart;
				const auto end = Snap(Unproject(mouse),PlacementType());
				const auto delta = end-start;
				const auto plan = WallPlan(end);
				if (!m.Build(plan,true))
				{
					m.Notify(plan.sections ? "Check cells, sight, bulldozer and PLASTIK" :
						"Drag to extend the line");
					wallStart.reset();
					return;
				}
				const bool append = touch.queue || (mods & SDL_KMOD_SHIFT);
				// Reconstruct the route on the authoritative tick. Another
				// player may already have paid for an endpoint by then.
				if (delta==Vec3{})
					Submit({append ? Action::QueueBuild : Action::Build,int(PlacementType()),int(rotation),0,start.x,start.z});
				else if (placement==Placement::WirePost)
					Submit({append ? Action::QueueWire : Action::Wire,int(delta.x)/cellSize,int(delta.z)/cellSize,0,start.x,start.z});
				else
					Submit({append ? Action::QueueWall : Action::Wall,int(delta.x)/cellSize,int(delta.z)/cellSize,0,start.x,start.z});
				if (!append) placement = Placement::None;
			}
			wallStart.reset();
			return;
		}
	}
	if (debug.open)
	{
		if (right || event.button.button==SDL_BUTTON_LEFT) DebugClick(click,right);
		return;
	}
	if (browsing && right) return;
	if (spectating && (!click || event.button.button!=SDL_BUTTON_LEFT || mouse.y>=57)) return;
	if (activate && mouse.y<57)
	{
		// The team strip doubles as a shortcut to each base. A ruined base
		// remains worth visiting for the PLASTIK left behind.
		for (unsigned side=0;side<m.armies.size();++side)
		{
			if (!Contains(HQBox(side,Width()),mouse)) continue;
			const auto& hq = m.armies[side].Headquarters();
			if (!m.KnowsHQ(side))
			{
				m.Notify("Scout this HQ first");
				return;
			}
			if (event.button.button==SDL_BUTTON_LEFT)
			{
				strategy.Stop();
				strategy.center = map.Headquarters(Team(side));
				strategy.targetZoom = 88;
				strategy.Clamp();
			}
			else if (right && side!=m.Side() && hq.built && placement==Placement::None &&
				factories.empty() && !selectedBuilding && !selectedProject)
			{
				OrderAt(hq.point,-1,m.InView(hq.point) ? int(hq.building) : -1);
			}
			break;
		}
		return;
	}
	if (browsing)
	{
		// Soldiers share camera controls but have a single possession target,
		// never a production selection, placement tool or order cursor.
		if (!click || event.button.button!=SDL_BUTTON_LEFT) return;
		if (mouse.y>=536)
		{
			if (mouse.y>=576 && (Selection() || selectedBuilding)) ToggleControl();
			return;
		}
		ClearBuildingSelection();
		const int id = Pick(mouse,0);
		for (auto& unit : m.roster) unit.selected = false;
		if (id>=0) m.roster[unsigned(id)].selected = true;
		else if (const auto b = PickBuilding(mouse); b && Defense(m.buildings[*b].type)) selectedBuilding = b;
		if (event.button.clicks>=2 && (id>=0 || selectedBuilding)) ToggleControl(id);
		return;
	}
	if (click && event.button.button==SDL_BUTTON_LEFT && Contains(MeltButton(),mouse) && SelectedMelt())
	{
		if (event.button.clicks>=2) RequestMelt();
		else m.Notify("Select again to melt");
		return;
	}
	if (activate && mouse.y>=536 && mouse.y<565) return;
	const bool tools = activate && factories.empty() && m.Builder(m.Side());
	const int tool = tools ? PickBuild(mouse,Width()) : -1;
	if (activate && (mouse.y>=565 || tool>=0))
	{
		if (!factories.empty())
		{
			const ProductionMenu menu(factories);
			const int choice = menu.Pick(mouse,Width());
			if (choice<0) return;
			const auto order = menu.cards[unsigned(choice)].order;
			if (right) FactoryOrder(Action::Cancel,order.Code());
			else if (event.button.button==SDL_BUTTON_LEFT) Train(order,mods & SDL_KMOD_SHIFT);
			return;
		}
		if (const int id = SelectedOperator(); id>=0)
		{
			const int choice = PickAction(4,mouse,Width());
			if (choice<0) return;
			if (choice==3) { if (!right) ToggleControl(id); return; }
			const auto* call = m.armies[m.Side()].PendingCall(id);
			if (right)
			{
				if (call && int(call->power)==choice) Submit({Action::CancelCall,choice,id});
				targetingCall = -1;
			}
			else if (!call) Submit({Action::PrepareCall,choice,id});
			else if (int(call->power)!=choice) m.Notify("Right click your request to cancel it");
			else if (m.ticks<call->ready) m.Notify("Support is still preparing");
			else targetingCall = id;
			return;
		}
		if (right) { ClearBuildingSelection(); placement = Placement::None; return; }
		const int count = ActionCount();
		const int button = tools ? tool : PickAction(count,mouse,Width());
		if (button<0 || button>=count) return;
		if (event.button.button!=SDL_BUTTON_LEFT) return;
		if (m.Builder(m.Side()))
		{
			CommandAction(buildMenu[button].action);
		}
		else ChooseTactic(Tactics()[unsigned(button)].tactic);
		return;
	}
	if (activate && targetingCall>=0)
	{
		const auto* call = m.armies[m.Side()].PendingCall(targetingCall);
		if (!right && call && SelectedOperator()==targetingCall)
		{
			const auto at = Unproject(mouse);
			if (!map.yard.Contains(at,1) || !m.vision[m.Side()].Visible(at))
			{
				m.Notify("Target visible ground");
				return;
			}
			Submit({Action::LaunchCall,int(call->power),targetingCall,{},at.x,at.z});
		}
		targetingCall = -1;
		return;
	}
	if (activate && placement != Placement::None)
	{
		if (event.button.button == SDL_BUTTON_LEFT)
		{
			const auto point = placement==Placement::Door ? PlacementPlan(Unproject(mouse)).point : Unproject(mouse);
			if (placement==Placement::Wall || placement==Placement::WirePost)
			{
				wallStart = Snap(point,PlacementType());
				return;
			}
			const auto type = PlacementType();
			if (!m.Build(int(m.Side()),point,type,true,{},rotation))
			{
				const auto* reason = m.FootprintError(int(m.Side()),point,type);
				m.Notify(reason ? reason : "No open position for a bulldozer");
				return;
			}
			const bool append = touch.queue || (mods & SDL_KMOD_SHIFT);
			Submit({append ? Action::QueueBuild : Action::Build,int(type),int(rotation),0,point.x,point.z});
			if (append) return;
		}
		placement = Placement::None;
		return;
	}
	if (right)
	{
		// At a low tilt a click may be over sky. Only a visible target or
		// a point inside the battlefield can receive a command.
		const auto point = Unproject(mouse);
		const bool onMap = std::max(std::abs(point.x),std::abs(point.z))<=strategy.extent;
		if (!factories.empty())
		{
			const int leader = Pick(mouse,0);
			if (onMap || leader>=0) RallyAt(point,leader);
		}
		else if (selectedBuilding && Defense(m.buildings[*selectedBuilding].type))
		{
			if (const auto target = PickBuilding(mouse,true))
				Submit({Action::FocusDefense,int(*selectedBuilding),int(*target)});
			else ClearBuildingSelection();
		}
		else if (selectedBuilding || selectedProject) ClearBuildingSelection();
		else if (const int id=PickProject(mouse); id && groundOrder==Action::Move && m.Builder(m.Side()))
			Submit({mods & SDL_KMOD_SHIFT ? Action::QueueAssist : Action::Assist,id});
		else if (const auto target = PickBuilding(mouse,true))
			OrderAt(m.buildings[*target].point,-1,int(*target));
		else if (const int ally = Pick(mouse,0); groundOrder==Action::Move && ally>=0 && !m.roster[unsigned(ally)].selected)
			Submit({Action::Escort,ally});
		else if (const int enemy = Pick(mouse,1); enemy>=0)
			OrderAt(m.roster[unsigned(enemy)].Position(),enemy);
		else if (const auto* drop = PickKit(mouse); drop && groundOrder==Action::Move) OrderAt(drop->point,-1);
		else if (onMap) OrderAt(point,-1);
		return;
	}
	if (event.button.button != SDL_BUTTON_LEFT) return;
	if (click)
	{
		const int id = Pick(mouse,0);
		const bool possess = event.button.clicks>=2 && !(mods & SDL_KMOD_CTRL);
		const auto building = possess ? PickBuilding(mouse) : std::nullopt;
		if (building && Defense(m.buildings[*building].type))
			Submit({Action::TakeDefense,int(*building)});
		else if (possess && id>=0 && !PickSite(mouse) && !building) ToggleControl(id);
		else { strategy.Stop(); dragStart = mouse; dragging = true; }
	}
	else if (dragging)
	{
		dragging = false;
		const bool box = std::hypot(mouse.x-dragStart.x,mouse.y-dragStart.y)>5;
		const auto inside = [&](Vec2 p) {
			return (p.x-mouse.x)*(p.x-dragStart.x)<=0 && (p.y-mouse.y)*(p.y-dragStart.y)<=0;
		};
		const int id = box ? -1 : Pick(mouse,0);
		if (!box && (mods & SDL_KMOD_CTRL))
		{
			if (id>=0) { SelectType(id,mods & SDL_KMOD_SHIFT); return; }
			if (const auto* site = PickSite(mouse))
			{
				SelectProducers(site->type,mods & SDL_KMOD_SHIFT,site);
				return;
			}
		}
		const bool forceFactories = box && (mods & SDL_KMOD_CTRL);
		bool troops = false;
		if (box && !forceFactories && !((mods & SDL_KMOD_SHIFT) && !factories.empty()))
			for (int i=First();i<First()+Mission::teamSize;++i)
			{
				const auto& u = m.roster[unsigned(i)];
				if (u.Alive() && inside(Project(u.Position()))) { troops = true; break; }
			}
		selectedProject = box ? 0 : PickProject(mouse);
		bool pickedFactory = false;
		if (selectedProject || troops) factories.clear();
		else pickedFactory = SelectFactories(box,mods);
		selectedBuilding = box || pickedFactory || selectedProject ? std::nullopt : PickBuilding(mouse);
		groundOrder = Action::Move;
		if (selectedProject || pickedFactory || selectedBuilding || forceFactories)
		{
			for (auto& u : m.roster) u.selected = false;
			m.noticeTime = 0;
			return;
		}
		auto team = std::span(m.roster).subspan(unsigned(First()),Mission::teamSize);
		const bool shift = mods & SDL_KMOD_SHIFT;
		// Resolve Shift removals before adding newcomers. A full squad
		// keeps its members even when a lower roster slot gets clicked.
		UnitMask add;
		int count = 0;
		for (unsigned i=0;i<team.size();++i)
		{
			auto& member = team[i];
			const bool canSelect = member.Alive() && !member.Passenger();
			const bool pick = canSelect && (box ? inside(Project(member.Position())) : First()+int(i)==id);
			if (pick && !(shift && member.selected)) add.Add(i);
			member.selected = canSelect && shift && member.selected && !pick;
			count += member.selected;
		}
		for (;add && count<Mission::squadLimit;add.DropFirst(),++count)
		{
			auto& member = team[add.First()];
			member.selected = true;
			if (!box && !member.tank && !member.pilot) member.soldier->Respond(double(m.ticks)/60);
		}
		if (add) m.Notify("Squad full   /   64 units");
	}
	return;
}
