#pragma once

#include "../checkpoint.hpp"

union SDL_Event;
struct GameSession;

// A lobby and an in-game pause panel use the same list. Scan only when
// opened so keeping the panel up during LAN play never touches the disk.
struct SaveBrowser
{
	enum class Mode { Closed, Load, Host, Save };
	struct Row
	{
		std::string title, detail, date, time;
		bool present{}, compatible{};
	};
	std::array<Row,SaveSlot::count> rows;
	Mode mode{};
	int selected{};
	bool confirm{};
	std::string message;

	bool Visible() const { return mode!=Mode::Closed; }
	void Open(const SaveSlot& profile, Mode action);
	void Close() { mode = Mode::Closed; }
	void Event(GameSession& session, const SDL_Event& event, Game* game = nullptr);
	void Draw(GameSession& session) const;
};
