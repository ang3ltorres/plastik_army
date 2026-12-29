#include "../platform.hpp"

#include <SDL3/SDL_filesystem.h>

const bool platform::mobile = false;

// Desktop files and the browser's virtual filesystem have the same layout.
std::string platform::AssetRoot() { return std::string(SDL_GetBasePath())+"assets/"; }
void platform::RequestLanAccess() {}
bool platform::LanAllowed() { return true; }
