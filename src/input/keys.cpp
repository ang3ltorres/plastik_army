#include "common.hpp"

// Handle only non-repeating key presses. Restrict shortcuts by role
// before dispatching to the shared field and command bindings.
bool Game::MissionKey(SDL_Scancode code, SDL_Keymod mods)
{
	auto& m = mission;
	if (code==SDL_SCANCODE_F12 && !multiplayer.Online())
	{
		session.training = !session.training;
		return true;
	}
	if (DebugAllowed())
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
		touch = {};
		groundOrder = Action::Move;
		targetingCall = -1;
		wallStart.reset();
		rotation = 0;
		placement.reset();
		dragging = false;
		strategy.Stop();
		return true;
	}
	if (code==SDL_SCANCODE_ESCAPE)
	{
		if (touch.ClosePopup()) return true;
		if (debug.open) { debug.open = false; wallStart.reset(); }
		else if (groundOrder!=Action::Move) groundOrder = Action::Move;
		else if (targetingCall>=0) targetingCall = -1;
		else OpenPause();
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
	if (spectating && code!=SDL_SCANCODE_HOME && code!=SDL_SCANCODE_M &&
		!(debug.open && debug.Building() && code==SDL_SCANCODE_R)) return true;
	if (browsing && code!=SDL_SCANCODE_TAB && code!=SDL_SCANCODE_C &&
		code!=SDL_SCANCODE_SPACE && code!=SDL_SCANCODE_HOME && code!=SDL_SCANCODE_M) return true;
	// G alone builds a depot in RTS. In the field keep Ctrl free for landing.
	const bool mark = code==SDL_SCANCODE_G && (!m.Strategic() || (mods & SDL_KMOD_CTRL));
	if ((mark || code==SDL_SCANCODE_BACKSPACE) && !debug.open && !flight.Active())
	{
		if (soldier) m.Notify("Only the commander can mark");
		else if (mark) PlaceMarker();
		else if (m.TeamMarker()) Submit({Action::Mark,0});
		return true;
	}
	if (code==SDL_SCANCODE_X && !debug.open && !flight.Active())
	{
		const auto kind = (mods & SDL_KMOD_CTRL) ? Trap::Tacks :
			(mods & SDL_KMOD_SHIFT) ? Trap::Glue : Trap::Mine;
		Submit({Action::Plant,int(kind)});
		return true;
	}
	if (code == SDL_SCANCODE_TAB) { debug.open=false; wallStart.reset(); ToggleControl(); return true; }
	if (!m.Strategic()) return FieldKey(code,mods,soldier);
	if (!flight.Active()) StrategyKey(code,mods);
	return true;
}

bool Game::FieldKey(SDL_Scancode code, SDL_Keymod mods, bool soldier)
{
	auto& m = mission;
	if (!soldier && !m.Local().defense && !flight.Active())
	{
		if ((mods & SDL_KMOD_ALT) && code>=SDL_SCANCODE_1 && code<=SDL_SCANCODE_9)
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

void Game::StrategyKey(SDL_Scancode code, SDL_Keymod mods)
{
	auto& m = mission;
	if (debug.open && code!=SDL_SCANCODE_HOME && code!=SDL_SCANCODE_SPACE &&
		!(debug.Building() && code==SDL_SCANCODE_R)) return;
	if (code>=SDL_SCANCODE_1 && code<=SDL_SCANCODE_9)
	{
		GroupShortcut(1+unsigned(code-SDL_SCANCODE_1),mods);
		return;
	}
	recalledGroup = 0;
	if (mods & SDL_KMOD_CTRL)
	{
		const bool extend = mods & SDL_KMOD_SHIFT;
		switch (code)
		{
		case SDL_SCANCODE_H: SelectProducers(Facility::HQ,extend); return;
		case SDL_SCANCODE_N: SelectProducers(Facility::Barracks,extend); return;
		case SDL_SCANCODE_V: SelectProducers(Facility::Garage,extend); return;
		case SDL_SCANCODE_Y: SelectProducers(Facility::Airfield,extend); return;
		default: break;
		}
	}
	switch (code)
	{
	case SDL_SCANCODE_DELETE:
		if (placement || dragging) break;
		if (mods & SDL_KMOD_SHIFT) { RequestMelt(); break; }
		DeleteSelection();
		break;
	case SDL_SCANCODE_F2:
	case SDL_SCANCODE_F7:
		if (code==SDL_SCANCODE_F7 && !DebugAllowed()) break;
		LocateAttack();
		break;
	case SDL_SCANCODE_L: ChooseBuild(mods & SDL_KMOD_CTRL ? Structure::WirePost : Structure::Wall); break;
	case SDL_SCANCODE_B: ChooseBuild(Structure::Door); break;
	case SDL_SCANCODE_M:
		strategy.Stop();
		strategy.center = map.yard.Surface({});
		strategy.targetZoom = 110;
		strategy.Clamp();
		break;
	case SDL_SCANCODE_N: ChooseBuild(Structure::Barracks); break;
	case SDL_SCANCODE_V: ChooseBuild(Structure::Garage); break;
	case SDL_SCANCODE_Y: ChooseBuild(Structure::Airfield); break;
	case SDL_SCANCODE_C:
		if (m.roster[unsigned(First())].Alive()) ToggleControl(First());
		else m.Notify("Sarge returns at HQ");
		break;
	case SDL_SCANCODE_F:
		if (m.Builder(m.Side())) ChooseBuild(BuilderTool::AutoRepair);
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
			placement.reset();
			for (int i=First();i<First()+Mission::teamSize;++i) m.roster[unsigned(i)].selected = i==next;
			FocusSelection();
			return;
		}
		m.Notify("Train a radio operator at HQ 3");
		break;
	}
	case SDL_SCANCODE_Q: SelectGroup(0); break;
	case SDL_SCANCODE_HOME: strategy = {}; strategy.field = &map.yard.field; strategy.Clamp(); dragging = false; break;
	case SDL_SCANCODE_SPACE: FocusSelection(); break;
	case SDL_SCANCODE_R:
		if (placement || debug.Building()) rotation = (rotation+((mods & SDL_KMOD_SHIFT) ? 3u : 1u))%4;
		else Train({});
		break;
	case SDL_SCANCODE_T: ChooseBuild(Structure::Clinic); break;
	case SDL_SCANCODE_E: ChooseBuild(Structure::AmmoTent); break;
	case SDL_SCANCODE_U: ChooseBuild(Structure::Turret); break;
	case SDL_SCANCODE_I: ChooseBuild(Structure::Tower); break;
	case SDL_SCANCODE_K: ChooseBuild(Structure::Radar); break;
	case SDL_SCANCODE_O: ChooseBuild(Structure::Pillbox); break;
	case SDL_SCANCODE_G: ChooseBuild(Structure::Depot); break;
	case SDL_SCANCODE_P: ChooseTactic(Tactic::Patrol); break;
	case SDL_SCANCODE_H: ChooseTactic(Tactic::Hold); break;
	default: break;
	}
}

void Game::DeleteSelection()
{
	if (selectedProject)
	{
		Submit({Action::CancelSite,selectedProject});
		ClearBuildingSelection();
	}
	else if (factories.size()>1) mission.Notify("Select one building to demolish");
	else if (!factories.empty() || selectedBuilding)
	{
		const auto index = !factories.empty() ? factories.front()->building : *selectedBuilding;
		Submit({Action::Demolish,int(index)});
		ClearBuildingSelection();
	}
	else Submit({Action::Delete});
}
