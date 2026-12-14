#pragma once
// The project file (.wuvi): the shots, their sources and layers, and the general settings, as JSON.
#include "Json.h"
#include "Model.h"
#include <filesystem>

namespace wuvi::projectfile
{
json::Value toJson (const Project&);
Project fromJson (const json::Value&);   // anything missing or wrong gets its default

bool save (const Project&, const std::filesystem::path&, std::string& error);
bool load (const std::filesystem::path&, Project&, std::string& error);

// The project a new user starts with: one shot ("Shot 1", 1920 x 1080), no sources yet
Project starter();
} // namespace wuvi::projectfile
