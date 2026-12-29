#pragma once

#include <string>

namespace platform
{
	extern const bool mobile;
	std::string AssetRoot();
	void RequestLanAccess();
	bool LanAllowed();

	// A browser connects to the room on the server that served this page.
	extern const bool needsAddress;
	bool ValidAddress(const std::string& address);
	std::string Endpoint(int port);
	std::string Host(int port);

	// A false return yields to the next frame while assets are in transit.
	bool PrepareMap(const char* name, bool muted);
	void OnExit(const char* error = nullptr);
}
