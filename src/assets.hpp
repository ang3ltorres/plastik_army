#pragma once

#include <string>

// Directories are relative to the executable, independent of the working directory.
// Constructing the paths performs no I/O, so the main menu still loads only fonts.
struct AssetPaths
{
	explicit AssetPaths(const std::string& root) :
		models(root+"models/"), maps(root+"maps/"), sound(root+"sound/"),
		music(root+"music/"), fonts(root+"fonts/") {}

	std::string models, maps, sound, music, fonts;
};
