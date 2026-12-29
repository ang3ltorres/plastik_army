#include "../platform.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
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

// Keep peak scratch space independent of the largest map. APK entries can
// be compressed, so SDL may have to inflate the source as it reads.
static bool CopyAsset(const Entry& entry, const fs::path& pending)
{
	std::unique_ptr<SDL_IOStream,decltype(&SDL_CloseIO)> source(
		SDL_IOFromFile(entry.path.c_str(),"rb"),SDL_CloseIO);
	if (!source || SDL_GetIOSize(source.get())!=static_cast<Sint64>(entry.size)) return false;

	std::ofstream output(pending,std::ios::binary);
	std::array<char,64*1024> buffer;
	for (auto left = entry.size; left>0;)
	{
		const auto count = SDL_ReadIO(source.get(),buffer.data(),std::min(left,buffer.size()));
		if (!count || !output.write(buffer.data(),static_cast<std::streamsize>(count))) return false;
		left -= count;
	}
	output.close();
	return !output.fail();
}

static void Extract(const Entry& entry)
{
	const auto path = cache / entry.path;
	std::error_code error;
	if (fs::file_size(path,error)==entry.size && !error) return;
	fs::create_directories(path.parent_path());
	const auto pending = path.string()+".tmp";
	if (!CopyAsset(entry,pending))
	{
		fs::remove(pending,error);
		throw std::runtime_error("Cannot unpack "+entry.path);
	}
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
