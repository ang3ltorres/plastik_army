#include "game.hpp"

#include <cmath>

bool Command::Valid() const
{
	if (!std::isfinite(x) || !std::isfinite(z) || std::abs(x)>512 || std::abs(z)>512) return false;
	switch (action)
	{
	case Action::Train: return arg>=-1 && arg<int(std::size(fleet));
	case Action::Build: return arg>=0 && arg<=int(Structure::HQ);
	case Action::Equip: return arg>=0 && arg<int(std::size(arsenal));
	case Action::Rally: return arg>=0 && arg<=int(Facility::HQ);
	case Action::Input: return arg>=0 && arg<512 && std::abs(z)<=1.5f;
	default: return action<=Action::Shoot;
	}
}

void Game::Submit(Command command)
{
	if (!command.Valid()) return;
	for (int i=0;i<Mission::squad;++i)
		if (mission.roster[unsigned(First()+i)].selected) command.selection |= 1u<<i;
	if (multiplayer.Online()) multiplayer.Submit(command);
	else Execute(0,command);
}

static void StrategicOrder(Game& game, int side, Command command)
{
	auto& m = game.mission;
	auto& army = m.armies[unsigned(side)];
	const auto arg = command.arg;
	const simplegl::Vec3 point{command.x,0,command.z};
	switch (command.action)
	{
	case Action::Move:
	case Action::Patrol: game.Formation(side,command); break;
	case Action::Hold:
		for (auto& u : m.roster)
			if (u.selected && u.Alive())
			{
				m.CancelWork(u);
				u.order = {u.Position()};
				u.soldier->brain.velocity = {};
				if (u.tank) u.tank->patrol.target = u.Position();
			}
		m.Notify("Hold position");
		break;
	case Action::Delete: m.KillSelected(unsigned(side)); break;
	case Action::Demolish:
		if (unsigned(arg)<m.buildings.size() && m.buildings[unsigned(arg)].side==side)
			m.DamageBuilding(unsigned(arg),m.buildings[unsigned(arg)].health);
		break;
	case Action::Supply: m.Supply(side); break;
	case Action::Train:
	{
		Recruitment order;
		if (arg>=0) order.vehicle = VehicleKind(arg);
		auto& site = army.Site(order.vehicle ? Factory(*order.vehicle) : Facility::Barracks);
		if (!site.built) return;
		if (site.Full()) m.Notify("Production queue full");
		else if (!army.HasSlot(order)) m.Notify("Unit slots full");
		else if (army.plastik<order.Cost()) m.Notify("Need "+std::to_string(order.Cost())+" PLASTIK");
		else if (!order.vehicle) m.Recruit(side);
		else if (!m.Purchase(side,*order.vehicle,site.rally)) m.Notify("Choose a clear rally point");
		break;
	}
	case Action::Rally:
	{
		auto& site = army.Site(Facility(arg));
		const auto cell = m.tracks.Index(point);
		if (!site.built || m.Tile(point)<0 || m.tracks.blocked[unsigned(cell)]) m.Notify("Choose open ground for the rally point");
		else
		{
			site.rally = m.tracks.Position(cell);
			m.Notify("Rally point set");
		}
		break;
	}
	case Action::Buy:
		m.Notify(m.Buy(side,point) ? "Plot purchased" : "Need 25 PLASTIK and a neighboring free plot");
		break;
	case Action::Build:
	{
		const auto type = Structure(arg);
		if (m.Build(side,point,type)) m.Notify("Bulldozer dispatched");
		else if (type==Structure::Generator && m.GeneratorCount(point)>=Mission::generatorLimit)
			m.Notify("This plot already has four generators");
		else if (type>=Structure::Garage && army.Site(SiteType(type)).built) m.Notify("You already have this building");
		else m.Notify("Need "+std::to_string(Cost(type))+" PLASTIK and clear owned ground");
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
	const unsigned side = slot%4;
	if (command.action==Action::Take)
	{
		if (player.controlled>=0) return;
		m.Take(player,command.arg);
		if (player.controlled<0)
		{
			if (local) m.Notify("Select a live, available unit");
			return;
		}
		player.buttons = 0;
		player.trigger = player.reloadRequested = false;
		if (local) SyncControl();
		return;
	}
	if (player.controlled>=0)
	{
		switch (command.action)
		{
		case Action::Release:
			if (local)
			{
				center = zoom>=245 ? simplegl::Vec3{} : m.Position(player.controlled);
				center.y = 0;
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
			player.pitch = command.z;
			break;
		case Action::Shoot: player.trigger = true; break;
		case Action::Reload:
			if (player.mounted) player.reloadRequested = true;
			else player.Reload();
			break;
		case Action::Equip: if (!player.mounted) player.Equip(Weapon(command.arg)); break;
		case Action::Jump: if (!player.mounted) player.RequestJump(); break;
		case Action::Crouch: if (!player.mounted) player.ToggleStance(Motion::Crouch); break;
		case Action::Prone: if (!player.mounted) player.ToggleStance(Motion::Prone); break;
		default: break;
		}
		return;
	}
	if (command.action>=Action::Take) return;

	// Selection belongs to the local UI. Reconstruct only the issuing team's
	// selection for this order, excluding any units borrowed by a co-commander.
	std::array<bool,Mission::squad*4> saved{};
	for (unsigned i=0;i<m.roster.size();++i)
	{
		auto& u = m.roster[i];
		saved[i] = u.selected;
		u.selected = i/Mission::squad==side && !u.pilot && (command.selection & (1u<<(i%Mission::squad)));
	}
	const auto previous = m.notice;
	const float time = m.noticeTime;
	StrategicOrder(*this,int(side),command);
	if (!local) { m.notice = previous; m.noticeTime = time; }
	for (unsigned i=0;i<m.roster.size();++i)
		m.roster[i].selected = saved[i] && (command.action!=Action::Delete || m.roster[i].Alive());
}
