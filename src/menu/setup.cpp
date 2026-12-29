#include "layout.hpp"
#include "../lobby_layout.hpp"

#include <bit>

void GameSession::SelectMap(Battlefield field)
{
	if (Rehosting()) return;
	level = field;
	if (unsigned(startingTeam)>=battlefields[unsigned(level)].Teams()) startingTeam = Team::Green;
	mapPicker = -1;
	error.clear();
}

void GameSession::StartMatch()
{
	if (multiplayer.Client()) return;
	if (!multiplayer.Online()) setup.teams[0] = unsigned(startingTeam);
	if (Rehosting() && !save.pending->info.Allows(LobbySettings(),multiplayer.connected))
	{
		error = "Invalid saved army assignment";
		return;
	}
	if (std::popcount(LobbySettings().Active(multiplayer.connected))<2)
	{
		error = "Enable an opponent first";
		return;
	}
	launch = true;
}

static unsigned Cycle(unsigned value, int step, unsigned count)
{
	return (value+(step>0 ? 1 : count-1))%count;
}

// Keep every army visible, including the eight sockets on Doubles.
static void Assign(PerArmy<unsigned>& list, unsigned side, unsigned value, bool shared = false)
{
	if (!shared)
		for (auto& entry : list)
			if (entry==value) { entry = list[side]; break; }
	list[side] = value;
}

void GameSession::SetupClick(float x, float y, int step)
{
	if (multiplayer.Client()) return;
	error.clear();
	const auto online = multiplayer.Online();
	const auto players = multiplayer.connected;
	const auto& field = battlefields[unsigned(level)];
	const LobbyRows rows(field.Teams(),online);
	const auto settings = LobbySettings();
	if (mapPicker>=0)
	{
		if (step<0 || y>=559) mapPicker = -1;
		else for (unsigned i=0;i<std::size(battlefields);++i)
		{
			const auto card = MapCard(i);
			if (x>=card.x && x<card.x+card.width && y>=card.y && y<card.y+card.height)
				SelectMap(Battlefield(i));
		}
		return;
	}
	if (colorPicker>=0)
	{
		if (x>=-195 && x<195 && y>=200 && y<452)
		{
			const unsigned lamp = unsigned((x+195)/130)+3*unsigned((y-200)/84);
			Assign(setup.colors,unsigned(colorPicker),lampsOrder[lamp]);
		}
		colorPicker = -1;
		return;
	}
	if (x>=-446 && x< -176 && y>=63 && y<517)
	{
		if (Rehosting() && (y<430 || y>=477)) return;
		if (y<316)
			SelectMap(Battlefield(Cycle(unsigned(level),x< -311 ? -1 : 1,std::size(battlefields))));
		if (y>=332 && y<477)
		{
			const unsigned row = unsigned((y-332)/49);
			const int direction = x< -311 ? -1 : 1;
			if (row<2)
			{
				const auto& map = battlefields[unsigned(level)];
				auto& amount = row ? setup.energy : setup.plastik;
				const int base = row ? map.energy : map.plastik;
				const int current = amount<0 ? base : amount;
				const int delta = row ? 100 : 250;
				amount = std::clamp(current+direction*delta,0,20000);
			}
			else if (online)
				setup.limit = unsigned(std::clamp(int(setup.limit)+direction,std::max(2,std::popcount(players)),8));
			else training = !training;
		}
		if (y>=480 && y<517) setup.energy = setup.plastik = -1;
	}
	if (x>=-150 && x<448 && y>=rows.top && y<rows.ArmyY(field.Teams()))
	{
		const auto side = unsigned((y-rows.top)/rows.army);
		if (side>=field.Teams() || (Rehosting() && !save.pending->info.Alive(side))) return;
		if (x<29) colorPicker = int(side);
		else if (x<194)
		{
			if (Rehosting()) return;
			const unsigned current = settings.starts[side]==MatchSetup::random ? field.padCount : settings.starts[side];
			const auto next = Cycle(current,step,field.padCount+1);
			const auto pad = next==field.padCount ? MatchSetup::random : next;
			setup.starts = settings.starts;
			Assign(setup.starts,side,pad,pad==MatchSetup::random);
		}
		else if (online ? !(players&settings.Slots(side)) : side!=unsigned(startingTeam))
		{
			auto& bot = setup.bots[side];
			if (!Rehosting() && (x>=377 || bot==MatchSetup::closed))
				bot = bot==MatchSetup::closed ? MatchSetup::preset : MatchSetup::closed;
			else bot = Cycle(bot==MatchSetup::preset ? unsigned(difficulty) : bot,step,5);
		}
	}
	if (x>=-150 && x<448 && y>=rows.seats && y<(online ? rows.seats+4*rows.player : rows.DifficultyY()+45))
	{
		if (!online)
		{
			if (y<rows.seats+46) startingTeam = Team(unsigned((x+150)*float(field.Teams())/600));
			else if (y>=rows.DifficultyY() && y<rows.DifficultyY()+45)
			{
				difficulty = Difficulty(unsigned((x+150)/120));
				for (auto& bot : setup.bots) if (bot!=MatchSetup::closed) bot = MatchSetup::preset;
			}
			return;
		}
		const unsigned seat = unsigned((y-rows.seats)/rows.player)+(x>=150 ? 4 : 0);
		if (!(players&(1u<<seat))) return;
		const auto team = settings.teams[seat];
		if (x-(seat>=4 ? 300 : 0)< -7)
		{
			auto next = Cycle(team,step,field.Teams());
			while (Rehosting() && !save.pending->info.Alive(next)) next = Cycle(next,step,field.Teams());
			const auto current = settings.Leader(next,players);
			setup.commanders[next] = current<8 ? current : seat;
			setup.teams[seat] = next;
		}
		else
		{
			// A role click promotes one soldier and demotes the old leader
			// in the same snapshot. A lone player always gets both controls.
			const auto others = (settings.Slots(team)&players)&~(1u<<seat);
			if (others) setup.commanders[team] = settings.Leader(team,players)==seat ?
				unsigned(std::countr_zero(others)) : seat;
		}
	}
	if (y>=567 && y<619)
	{
		if (x>=-265 && x< -85)
		{
			if (Rehosting()) FreshMatch();
			else mapPicker = int(level);
		}
		if (x>=-80 && x<100) browser.Open(save,online ? Files::Host : Files::Load);
		if (x>=112 && x<448) StartMatch();
	}
}
