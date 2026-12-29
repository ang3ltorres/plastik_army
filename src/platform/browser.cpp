#include "../platform.hpp"

#include <emscripten/emscripten.h>
#include <stdexcept>

const bool platform::needsAddress = false;
bool platform::ValidAddress(const std::string& address) { return address.empty(); }
std::string platform::Endpoint(int port) { return "Web room "+std::to_string(port); }
std::string platform::Host(int port) { return Endpoint(port); }

EM_JS(int, prepare_map, (const char* name, int muted), {
	return Module['prepareMap'](UTF8ToString(name), muted);
});

bool platform::PrepareMap(const char* name, bool muted)
{
	const int result = prepare_map(name,muted);
	if (result<0) throw std::runtime_error("Download failed. Retry or reload the page");
	return result>0;
}

EM_JS(void, show_exit, (const char* error), {
	Module['showExit'](error ? UTF8ToString(error) : 'Mission closed');
});

void platform::OnExit(const char* error) { show_exit(error); }
