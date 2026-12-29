#include "common.hpp"

bool Game::MissionEvent(const SDL_Event& event)
{
	auto& m = mission;
	const bool key = event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat;
	const bool click = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
	const auto code = key ? event.key.scancode : SDL_SCANCODE_UNKNOWN;
	if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED || code == SDL_SCANCODE_F11)
		return false;
	if (event.type==SDL_EVENT_WINDOW_MOVED || event.type==SDL_EVENT_WINDOW_RESIZED ||
		event.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
	{
		// A fullscreen change can move a stationary pointer across the HUD
		// without a motion event. SDL's cached X11 position can still be
		// relative to the old window until the pointer moves again.
		int w,h;
		if (!SDL_GetWindowRelativeMouseMode(window) && SDL_GetWindowSize(window,&w,&h) && h>0)
		{
			float x,y;
			int sx,sy;
			if (std::string_view(SDL_GetCurrentVideoDriver())=="x11" && SDL_GetWindowPosition(window,&sx,&sy))
			{
				SDL_GetGlobalMouseState(&x,&y);
				x -= float(sx);
				y -= float(sy);
			}
			else SDL_GetMouseState(&x,&y);
			mouse = {x*640/float(h),y*640/float(h)};
		}
		return true;
	}
	if (pauseOpen && session.browser.Visible())
	{
		session.browser.Event(session,event,this);
		return true;
	}
	if (DebugAllowed() && !m.Finished() && code>=SDL_SCANCODE_F1 && code<=SDL_SCANCODE_F5)
	{
		const bool all = code==SDL_SCANCODE_F5;
		const unsigned side = all ? unsigned(m.armies.size()) :
			unsigned(code-SDL_SCANCODE_F1)+(event.key.mod&SDL_KMOD_SHIFT ? 4u : 0u);
		if (!all && side>=m.armies.size()) return true;
		SwitchTeam(side);
		return true;
	}
	if (code==SDL_SCANCODE_F9 && !multiplayer.Client() && !m.Finished()) { Save(); return true; }
	if (code==SDL_SCANCODE_F10 && !multiplayer.Online()) { Load(); return true; }
	if (pauseOpen)
	{
		PauseEvent(event);
		return true;
	}
	if (event.type==SDL_EVENT_WINDOW_FOCUS_LOST)
	{
		wallStart.reset();
		strategy.Stop();
		minimap.dragging = dragging = false;
		if (!multiplayer.Online() && m.phase==Phase::Live) OpenPause();
		return true;
	}
	if (m.Finished())
	{
		debrief.Handle(*this,event);
		return true;
	}
	if (code==SDL_SCANCODE_F12 && !multiplayer.Online())
	{
		session.training = !session.training;
		return true;
	}
	if (key && DebugAllowed())
	{
		const bool slower = code==SDL_SCANCODE_MINUS || code==SDL_SCANCODE_KP_MINUS;
		const bool faster = code==SDL_SCANCODE_EQUALS || code==SDL_SCANCODE_KP_PLUS;
		if (slower || faster)
		{
			if (slower && debug.speed>0) --debug.speed;
			if (faster && debug.speed+1<std::size(DebugMenu::rates)) ++debug.speed;
			return true;
		}
	}
	if (code==SDL_SCANCODE_F6 && DebugAllowed() && !flight.Active())
	{
		if (!m.Strategic()) { m.Notify("Tab to command, then F6"); return true; }
		minimap.dragging = false;
		debug.open = !debug.open;
		wallStart.reset();
		rotation = 0;
		placement = Placement::None;
		dragging = false;
		strategy.Stop();
		return true;
	}
	if (debug.open && code==SDL_SCANCODE_ESCAPE) { debug.open=false; wallStart.reset(); return true; }
	if (code==SDL_SCANCODE_ESCAPE && groundOrder!=Action::Move) { groundOrder = Action::Move; return true; }
	if (code==SDL_SCANCODE_ESCAPE && targetingCall>=0) { targetingCall = -1; return true; }
	if (code == SDL_SCANCODE_ESCAPE)
	{
		OpenPause();
		return true;
	}
	const bool soldier = m.PlayerRole(m.localSlot)==Role::Soldier;
	const bool browsing = soldier && m.Strategic();
	const bool spectating = m.Observing() || m.armies[m.Side()].eliminated;
	if (code==(DebugAllowed() ? SDL_SCANCODE_F8 : SDL_SCANCODE_F4) && m.Strategic())
	{
		minimap.enabled = !minimap.enabled;
		minimap.dragging = false;
		return true;
	}
	if (spectating && key && code!=SDL_SCANCODE_HOME && code!=SDL_SCANCODE_M &&
		!(debug.open && debug.Building() && code==SDL_SCANCODE_R)) return true;
	if (browsing && key && code!=SDL_SCANCODE_TAB && code!=SDL_SCANCODE_C &&
		code!=SDL_SCANCODE_SPACE && code!=SDL_SCANCODE_HOME && code!=SDL_SCANCODE_M) return true;
	// G alone builds a depot in RTS. In the field keep Ctrl free for landing.
	const bool mark = code==SDL_SCANCODE_G && (!m.Strategic() || (event.key.mod & SDL_KMOD_CTRL));
	if ((mark || code==SDL_SCANCODE_BACKSPACE) && !debug.open && !flight.Active())
	{
		if (soldier) m.Notify("Only the commander can mark");
		else if (mark) PlaceMarker();
		else if (m.TeamMarker()) Submit({Action::Mark,0});
		return true;
	}
	if (code==SDL_SCANCODE_X && !debug.open && !flight.Active())
	{
		const auto kind = (event.key.mod & SDL_KMOD_CTRL) ? Trap::Tacks :
			(event.key.mod & SDL_KMOD_SHIFT) ? Trap::Glue : Trap::Mine;
		Submit({Action::Plant,int(kind)});
		return true;
	}
	if (code == SDL_SCANCODE_TAB) { debug.open=false; wallStart.reset(); ToggleControl(); return true; }
	if (!m.Strategic())
	{
		if (!soldier && !m.Local().defense && key && !flight.Active())
		{
			if ((event.key.mod & SDL_KMOD_ALT) && code>=SDL_SCANCODE_1 && code<=SDL_SCANCODE_9)
			{
				const auto keyNumber = 1+unsigned(code-SDL_SCANCODE_1);
				SelectGroup(keyNumber);
				m.Notify("Squad "+std::to_string(keyNumber)+"   /   "+std::to_string(FieldSquad().Count())+" ready");
				return true;
			}
			if (code==SDL_SCANCODE_Q) { Signal(FieldOrder::Follow); return true; }
			if (code==SDL_SCANCODE_F) { Signal(FieldOrder::Advance); return true; }
			if (code==SDL_SCANCODE_H) { Signal(FieldOrder::Hold); return true; }
		}
		if (code == SDL_SCANCODE_0 || (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_9))
		{
			if (!vehicle && m.Operator(m.Local().controlled))
			{
				const int id = m.Local().controlled;
				if (code==SDL_SCANCODE_0)
				{
					if (const auto* call = m.armies[m.Side()].PendingCall(id))
						Submit({Action::CancelCall,int(call->power),id});
				}
				else if (code<=SDL_SCANCODE_3) Submit({Action::PrepareCall,code-SDL_SCANCODE_1,id});
			}
			else if (m.Local().rank==Rank::Sarge && (!vehicle || m.roster[unsigned(m.Local().controlled)].Seat()>=2))
				Submit({Action::Equip,code==SDL_SCANCODE_0 ? 0 : 1+code-SDL_SCANCODE_1});
			return true;
		}
		if (code == SDL_SCANCODE_E)
		{
			Submit({Action::Board});
			return true;
		}
		return code == SDL_SCANCODE_F1 || code == SDL_SCANCODE_F2;
	}
	if (flight.Active()) return true;
	if (debug.open && key && code!=SDL_SCANCODE_HOME && code!=SDL_SCANCODE_SPACE &&
		!(debug.Building() && code==SDL_SCANCODE_R)) return true;
	const auto mods = key ? event.key.mod : SDL_GetModState();
	if (code>=SDL_SCANCODE_1 && code<=SDL_SCANCODE_9)
	{
		GroupShortcut(1+unsigned(code-SDL_SCANCODE_1),mods);
		return true;
	}
	if (key) recalledGroup = 0;
	if (key && (mods & SDL_KMOD_CTRL))
	{
		const bool extend = mods & SDL_KMOD_SHIFT;
		switch (code)
		{
		case SDL_SCANCODE_H: SelectProducers(Facility::HQ,extend); return true;
		case SDL_SCANCODE_N: SelectProducers(Facility::Barracks,extend); return true;
		case SDL_SCANCODE_V: SelectProducers(Facility::Garage,extend); return true;
		case SDL_SCANCODE_Y: SelectProducers(Facility::Airfield,extend); return true;
		default: break;
		}
	}
	switch (code)
	{
	case SDL_SCANCODE_DELETE:
		if (placement!=Placement::None || dragging) break;
		if (mods & SDL_KMOD_SHIFT) { RequestMelt(); break; }
		if (selectedProject)
		{
			Submit({Action::CancelSite,selectedProject});
			ClearBuildingSelection();
		}
		else if (factories.size()>1) m.Notify("Select one building to demolish");
		else if (!factories.empty() || selectedBuilding)
		{
			const auto index = !factories.empty() ? factories.front()->building : *selectedBuilding;
			Submit({Action::Demolish,int(index)});
			ClearBuildingSelection();
		}
		else Submit({Action::Delete});
		break;
	case SDL_SCANCODE_F2:
	case SDL_SCANCODE_F7:
		if (code==SDL_SCANCODE_F7 && !DebugAllowed()) break;
		LocateAttack();
		break;
	case SDL_SCANCODE_L: CommandAction(mods & SDL_KMOD_CTRL ? 19 : 13); break;
	case SDL_SCANCODE_B: CommandAction(17); break;
	case SDL_SCANCODE_M:
		strategy.Stop();
		strategy.center = map.yard.Surface({});
		strategy.targetZoom = 110;
		strategy.Clamp();
		break;
	case SDL_SCANCODE_N: CommandAction(8); break;
	case SDL_SCANCODE_V: CommandAction(6); break;
	case SDL_SCANCODE_Y: CommandAction(7); break;
	case SDL_SCANCODE_C:
		if (m.roster[unsigned(First())].Alive()) ToggleControl(First());
		else m.Notify("Sarge returns at HQ");
		break;
	case SDL_SCANCODE_F:
		if (m.Builder(m.Side())) CommandAction(repairButton);
		else ChooseTactic(Tactic::Advance);
		break;
	case SDL_SCANCODE_J: Submit({Action::Haul,0}); break;
	case SDL_SCANCODE_Z:
	{
		const int previous = SelectedOperator();
		for (int n=0;n<Mission::teamSize;++n)
		{
			const int next = First()+((previous<0 ? 0 : previous-First()+1)+n)%Mission::teamSize;
			if (!m.Operator(next) || m.roster[unsigned(next)].pilot) continue;
			ClearBuildingSelection();
			placement = Placement::None;
			for (int i=First();i<First()+Mission::teamSize;++i) m.roster[unsigned(i)].selected = i==next;
			FocusSelection();
			return true;
		}
		m.Notify("Train a radio operator at HQ 3");
		break;
	}
	case SDL_SCANCODE_Q: SelectGroup(0); break;
	case SDL_SCANCODE_HOME: strategy = {}; strategy.field = &map.yard.field; strategy.Clamp(); dragging = false; break;
	case SDL_SCANCODE_SPACE: FocusSelection(); break;
	case SDL_SCANCODE_R:
		if (placement!=Placement::None || debug.Building()) rotation = (rotation+((mods & SDL_KMOD_SHIFT) ? 3u : 1u))%4;
		else Train({});
		break;
	case SDL_SCANCODE_T: CommandAction(1); break;
	case SDL_SCANCODE_E: CommandAction(15); break;
	case SDL_SCANCODE_U: CommandAction(9); break;
	case SDL_SCANCODE_I: CommandAction(11); break;
	case SDL_SCANCODE_K: CommandAction(18); break;
	case SDL_SCANCODE_O: CommandAction(12); break;
	case SDL_SCANCODE_G: CommandAction(0); break;
	case SDL_SCANCODE_P: ChooseTactic(Tactic::Patrol); break;
	case SDL_SCANCODE_H: ChooseTactic(Tactic::Hold); break;
	default: break;
	}
	int w,h;
	SDL_GetWindowSize(window,&w,&h);
	if (h <= 0 || w <= 0) return true;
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
			return true;
		}
		auto prior = mouse;
		mouse = {event.motion.x*Width()/float(w),event.motion.y*640/float(h)};
		if (minimap.dragging) { ChartPan(mouse); return true; }
		if (strategy.rightDown && !strategy.rightDragged)
		{
			prior = strategy.rightStart;
			strategy.rightDragged = std::hypot(mouse.x-prior.x,mouse.y-prior.y)>5;
		}
		if (strategy.drag==Drag::Pan || strategy.rightDragged)
			strategy.Grab({prior.x-Width()/2,prior.y-320},{mouse.x-Width()/2,mouse.y-320});
		return true;
	}
	if (event.type == SDL_EVENT_MOUSE_WHEEL && !dragging && strategy.drag==Drag::None)
	{
		mouse = {event.wheel.mouse_x*Width()/float(w),event.wheel.mouse_y*640/float(h)};
		const float steps = event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED ? -event.wheel.y : event.wheel.y;
		if (GroupAt(mouse)) return true;
		if (ChartVisible() && minimap.Contains(mouse))
		{
			ChartPan(mouse);
			strategy.Wheel(steps,{});
			return true;
		}
		strategy.Wheel(steps,mouse.y>=57 && mouse.y<536 ? Vec2{mouse.x-Width()/2,mouse.y-320} : Vec2{});
		return true;
	}
	if (!click && event.type != SDL_EVENT_MOUSE_BUTTON_UP) return true;
	const Vec2 cursor{event.button.x*Width()/float(w),event.button.y*640/float(h)};
	if (minimap.dragging)
	{
		if (!click && event.button.button==SDL_BUTTON_LEFT) minimap.dragging = false;
		return true;
	}
	const bool press = click && !dragging && strategy.drag==Drag::None && !strategy.rightDown;
	if (press && !soldier && !spectating && !debug.open && !flight.Active() &&
		event.button.button==SDL_BUTTON_LEFT && (mods & SDL_KMOD_ALT))
	{
		mouse = cursor;
		PlaceMarker();
		return true;
	}
	if (press && (event.button.button==SDL_BUTTON_LEFT || event.button.button==SDL_BUTTON_RIGHT))
	{
		if (const auto number = GroupAt(cursor))
		{
			mouse = cursor;
			GroupShortcut(number,mods,event.button.button==SDL_BUTTON_RIGHT);
			return true;
		}
	}
	if (click) recalledGroup = 0;
	if (press && event.button.button==SDL_BUTTON_LEFT)
		if (auto slot = AlertAt(cursor))
		{
			mouse = cursor;
			LocateAttack(*slot);
			return true;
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
		return true;
	}
	if (event.button.button==SDL_BUTTON_MIDDLE)
	{
		if (dragging) return true;
		strategy.velocity = {};
		strategy.targetZoom = strategy.zoom;
		strategy.rightDragged = strategy.rightDown;
		mouse = cursor;
		strategy.drag = !click ? Drag::None : (mods & SDL_KMOD_SHIFT) ? Drag::Pan : Drag::Orbit;
		return true;
	}
	// Defer the order until release so dragging never sends a command.
	const bool right = event.button.button==SDL_BUTTON_RIGHT;
	if (right)
	{
		if (click)
		{
			if (dragging) return true;
			strategy.rightDown = true;
			strategy.rightDragged = strategy.drag!=Drag::None;
			strategy.rightStart = mouse = cursor;
			return true;
		}
		if (!strategy.rightDown) return true;
		strategy.rightDown = false;
		if (strategy.rightDragged)
		{
			strategy.rightDragged = false;
			return true;
		}
	}
	if (strategy.drag!=Drag::None || strategy.rightDown) return true;
	mouse = right ? strategy.rightStart : cursor;
	const bool activate = click || right;
	if ((placement==Placement::Wall || placement==Placement::WirePost) && wallStart)
	{
		if (right)
		{
			wallStart.reset();
			placement = Placement::None;
			return true;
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
					return true;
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
			return true;
		}
	}
	if (debug.open)
	{
		if (right || event.button.button==SDL_BUTTON_LEFT) DebugClick(click,right);
		return true;
	}
	if (browsing && right) return true;
	if (spectating && (!click || event.button.button!=SDL_BUTTON_LEFT || mouse.y>=57)) return true;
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
				return true;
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
		return true;
	}
	if (browsing)
	{
		// Soldiers share camera controls but have a single possession target,
		// never a production selection, placement tool or order cursor.
		if (!click || event.button.button!=SDL_BUTTON_LEFT) return true;
		if (mouse.y>=536)
		{
			if (mouse.y>=576 && (Selection() || selectedBuilding)) ToggleControl();
			return true;
		}
		ClearBuildingSelection();
		const int id = Pick(mouse,0);
		for (auto& unit : m.roster) unit.selected = false;
		if (id>=0) m.roster[unsigned(id)].selected = true;
		else if (const auto b = PickBuilding(mouse); b && Defense(m.buildings[*b].type)) selectedBuilding = b;
		if (event.button.clicks>=2 && (id>=0 || selectedBuilding)) ToggleControl(id);
		return true;
	}
	if (click && event.button.button==SDL_BUTTON_LEFT && Contains(MeltButton(),mouse) && SelectedMelt())
	{
		if (event.button.clicks>=2) RequestMelt();
		else m.Notify("Select again to melt");
		return true;
	}
	if (activate && mouse.y>=536 && mouse.y<565) return true;
	const bool tools = activate && factories.empty() && m.Builder(m.Side());
	const int tool = tools ? PickBuild(mouse,Width()) : -1;
	if (activate && (mouse.y>=565 || tool>=0))
	{
		if (!factories.empty())
		{
			const ProductionMenu menu(factories);
			const int choice = menu.Pick(mouse,Width());
			if (choice<0) return true;
			const auto order = menu.cards[unsigned(choice)].order;
			if (right) FactoryOrder(Action::Cancel,order.Code());
			else if (event.button.button==SDL_BUTTON_LEFT) Train(order,mods & SDL_KMOD_SHIFT);
			return true;
		}
		if (const int id = SelectedOperator(); id>=0)
		{
			const int choice = PickAction(4,mouse,Width());
			if (choice<0) return true;
			if (choice==3) { if (!right) ToggleControl(id); return true; }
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
			return true;
		}
		if (right) { ClearBuildingSelection(); placement = Placement::None; return true; }
		const int count = ActionCount();
		const int button = tools ? tool : PickAction(count,mouse,Width());
		if (button<0 || button>=count) return true;
		if (event.button.button!=SDL_BUTTON_LEFT) return true;
		if (m.Builder(m.Side()))
		{
			CommandAction(buildMenu[button].action);
		}
		else ChooseTactic(Tactics()[unsigned(button)].tactic);
		return true;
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
				return true;
			}
			Submit({Action::LaunchCall,int(call->power),targetingCall,{},at.x,at.z});
		}
		targetingCall = -1;
		return true;
	}
	if (activate && placement != Placement::None)
	{
		if (event.button.button == SDL_BUTTON_LEFT)
		{
			const auto point = placement==Placement::Door ? PlacementPlan(Unproject(mouse)).point : Unproject(mouse);
			if (placement==Placement::Wall || placement==Placement::WirePost)
			{
				wallStart = Snap(point,PlacementType());
				return true;
			}
			const auto type = PlacementType();
			if (!m.Build(int(m.Side()),point,type,true,{},rotation))
			{
				const auto* reason = m.FootprintError(int(m.Side()),point,type);
				m.Notify(reason ? reason : "No open position for a bulldozer");
				return true;
			}
			const bool append = touch.queue || (mods & SDL_KMOD_SHIFT);
			Submit({append ? Action::QueueBuild : Action::Build,int(type),int(rotation),0,point.x,point.z});
			if (append) return true;
		}
		placement = Placement::None;
		return true;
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
		return true;
	}
	if (event.button.button != SDL_BUTTON_LEFT) return true;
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
			if (id>=0) { SelectType(id,mods & SDL_KMOD_SHIFT); return true; }
			if (const auto* site = PickSite(mouse))
			{
				SelectProducers(site->type,mods & SDL_KMOD_SHIFT,site);
				return true;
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
			return true;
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
	return true;
}
