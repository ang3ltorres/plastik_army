#include "../platform.hpp"

#include <SDL3/SDL.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace fs = std::filesystem;
const bool platform::mobile = true;

// SDL reads APK entries by relative path. The glTF loader, FreeType and
// streaming audio also need regular seekable files. Keep only the files we
// actually use in app-private cache, separate from SDL's persistent saves.
struct Entry
{
	std::string path;
	std::size_t size{};
};
static fs::path cache;
static std::vector<Entry> files;
static std::atomic_bool lanAllowed{true};

static void Extract(const Entry& entry)
{
	const auto path = cache / entry.path;
	std::error_code error;
	if (fs::file_size(path,error)==entry.size && !error) return;
	fs::create_directories(path.parent_path());
	std::size_t size{};
	std::unique_ptr<void,decltype(&SDL_free)> data(SDL_LoadFile(entry.path.c_str(),&size),SDL_free);
	const auto pending = path.string()+".tmp";
	if (!data || size!=entry.size || !SDL_SaveFile(pending.c_str(),data.get(),size))
		throw std::runtime_error("Cannot unpack "+entry.path+": "+SDL_GetError());
	fs::rename(pending,path);
}

std::string platform::AssetRoot()
{
	const auto* root = SDL_GetAndroidCachePath();
	std::unique_ptr<void,decltype(&SDL_free)> index(SDL_LoadFile("asset-index.txt",nullptr),SDL_free);
	if (!root || !index) throw std::runtime_error("Cannot open the Android asset index");
	cache = fs::path(root)/"plastik-army";
	std::istringstream entries(static_cast<const char*>(index.get()));
	std::string version, previous;
	entries >> version;
	std::ifstream(cache/"version") >> previous;
	if (version!=previous)
	{
		fs::remove_all(cache);
		fs::create_directories(cache);
		std::ofstream(cache/"version") << version;
	}

	files.clear();
	for (Entry file; entries >> file.size >> file.path;)
	{
		if (file.path.starts_with("menu/") || file.path.starts_with("fonts/") || file.path.ends_with(".png"))
			Extract(file);
		else files.push_back(file);
	}
	return cache.string()+"/";
}

bool platform::PrepareMap(const char* name, bool muted)
{
	const auto map = std::string("maps/")+name+".";
	for (const auto& file : files)
	{
		if (file.path.starts_with("maps/") && !file.path.starts_with(map)) continue;
		if (muted && (file.path.starts_with("sound/") || file.path.starts_with("music/"))) continue;
		Extract(file);
	}
	return true;
}

void platform::RequestLanAccess()
{
	if (SDL_GetAndroidSDKVersion()<37) return;
	// Android may deliver the result on the UI thread after leaving the lobby.
	lanAllowed = false;
	SDL_RequestAndroidPermission("android.permission.ACCESS_LOCAL_NETWORK",
		[](void*, const char*, bool granted) { lanAllowed = granted; },nullptr);
}

bool platform::LanAllowed() { return lanAllowed; }

void platform::OnExit(const char* error)
{
	if (error) SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,"%s",error);
}
