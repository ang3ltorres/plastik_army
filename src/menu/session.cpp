#include "layout.hpp"

#include <SDL3/SDL.h>

#include <bit>

void GameSession::Show(Page next)
{
	browser.Close();
	if (page==Page::Join) SDL_StopTextInput(window);
	if (next!=Page::Briefing) previews = {};
	mapPicker = -1;
	page = next;
	redraw = true;
	// The debug profile never supplies or overwrites a network save.
	if (next==Page::Network) platform::RequestLanAccess();
	if (next==Page::Network && save.debug) save = SaveSlot(false);
	if (next==Page::Main && debugProfile!=save.debug) save = SaveSlot(debugProfile);
	choice = 0;
	colorPicker = -1;
	error.clear();
	if (page==Page::Join && !platform::mobile) SDL_StartTextInput(window);
}

void GameSession::ResetLobby(bool rematch)
{
	volume.music = VolumeSettings{}.music;
	const bool network = multiplayer.Online();
	SDL_SetWindowRelativeMouseMode(window,false);
	multiplayer = Multiplayer({});
	launch = false;
	if (network)
	{
		setup = {};
		save.pending.reset();
		fresh.reset();
		if (unsigned(startingTeam)>=battlefields[unsigned(level)].Teams()) startingTeam = Team::Green;
	}
	slot = 0;
	joinDeadline = 0;
	Show(network ? Page::Network : Page::Briefing);
	if (rematch && !network)
	{
		// Keep the solo settings, and reshuffle any unassigned starts.
		launch = true;
		DrawMenu();
	}
}

bool GameSession::Choose()
{
	if (page==Page::Network && choice!=3 && !platform::LanAllowed())
	{
		error = "Allow local network access to play on LAN";
		return true;
	}
	if (choice==2 && (page==Page::Main || page==Page::Network))
	{
		error.clear();
		browser.Open(save,page==Page::Main ? Files::Load : Files::Host);
		return true;
	}
	if (page==Page::Main)
	{
		if (choice==3) return false;
		Show(choice==0 ? Page::Briefing : Page::Network);
		return true;
	}
	const bool join = page==Page::Network && choice==1;
	if ((page==Page::Network && choice==3) || (page==Page::Join && choice==1))
	{
		Show(page==Page::Network ? Page::Main : Page::Network);
		return true;
	}
	if (join && platform::needsAddress)
	{
		Show(Page::Join);
		return true;
	}

	MultiplayerOptions options;
	options.port = std::uint16_t(port);
	if (join || page==Page::Join)
	{
		if (!platform::ValidAddress(address))
		{
			error = "Enter a valid IPv4 address";
			return true;
		}
		options.mode = Multiplayer::Mode::Join;
		options.address = address;
	}
	else
	{
		options.mode = Multiplayer::Mode::Host;
	}
	try
	{
		multiplayer = Multiplayer(options);
		setup = {};
		if (multiplayer.Client()) joinDeadline = SDL_GetTicks()+8000;
		Show(Page::Briefing);
	}
	catch (const std::exception&)
	{
		error = options.mode==Multiplayer::Mode::Join ? "Connection failed" : "Cannot open "+platform::Endpoint(port);
	}
	return true;
}

bool GameSession::MenuFrame()
{
	if (save.pending && !multiplayer.Online()) launch = true;
	if (!launch)
	{
		const auto previous = level;
		const auto before = setup;
		const auto setting = difficulty;
		const auto players = multiplayer.connected;
		const bool welcomed = multiplayer.welcomed;
		const auto file = Rehosting() ? save.pending->info.check : 0u;
		const auto transfer = multiplayer.receiving;
		try { multiplayer.Poll(*this); }
		catch (const std::exception& e)
		{
			ResetLobby();
			error = e.what();
			redraw = true;
		}
		if ((Rehosting() ? save.pending->info.check : 0u)!=file || transfer!=multiplayer.receiving) redraw = true;
		if (multiplayer.hostLeft || (joinDeadline && (!multiplayer.welcomed || multiplayer.receiving) && SDL_GetTicks()>=joinDeadline))
		{
			ResetLobby();
			Show(platform::needsAddress ? Page::Join : Page::Network);
			error = "Host unavailable, full or already playing";
			redraw = true;
		}
		SDL_Event event;
		while (!launch && PollEvent(event))
		{
			const int previousChoice = choice;
			if (!MenuEvent(event)) return false;
			if (choice!=previousChoice) redraw = true;
			if ((event.type>=SDL_EVENT_WINDOW_FIRST && event.type<=SDL_EVENT_WINDOW_LAST) ||
				event.type==SDL_EVENT_MOUSE_BUTTON_DOWN || event.type==SDL_EVENT_KEY_DOWN ||
				event.type==SDL_EVENT_TEXT_INPUT) redraw = true;
		}
		if (save.pending && !multiplayer.Online()) launch = true;
		// Notify peers before disk I/O so they can load concurrently.
		else if (redraw || launch || setup!=before || level!=previous || difficulty!=setting ||
			players!=multiplayer.connected || welcomed!=multiplayer.welcomed)
		{
			multiplayer.Publish(*this);
			DrawMenu();
			redraw = false;
		}
		if (!launch) return true;
	}
	if (save.pending && !multiplayer.Online())
	{
		const auto& info = save.pending->info;
		multiplayer.seed = info.seed;
		setup = info.setup;
		startingTeam = Team(info.lan && !info.Alive(info.startingTeam) ?
			unsigned(std::countr_zero(info.alive)) : info.startingTeam);
		level = Battlefield(info.level);
		difficulty = Difficulty(info.difficulty);
		loadingTicks = info.tick;
		DrawMenu(0);
	}
	previews = {};
	backdrop = {};
	sockets = {};
	lamps = {};
	wordmark.face.reset();
	shade = {};
	return true;
}
