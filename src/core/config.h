#pragma once

#include <string>

namespace rei::core {

std::string currentWallpaper();
bool writeWallpaper(const std::string& wallpaperPath);
std::string generatedColorsPath();
std::string generatedPalettePath();
void appendLog(const std::string& name, const std::string& message);
int readMangoBorderPx();

} // namespace rei::core
