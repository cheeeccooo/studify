#pragma once
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "core/profile.hpp"
#include "core/run.hpp"
#include "core/settings.hpp"
#include "world/world.hpp"

// Salvataggio su file JSON. Ogni scrittura passa da un file temporaneo e poi rename, così un crash
// a metà scrittura non corrompe lo stato.
namespace st {

void save_profile(const std::string& path, const Profile& p);
Profile load_profile(const std::string& path);

void save_settings(const std::string& path, const Settings& s);
Settings load_settings(const std::string& path);

void save_progress(const std::string& world_dir, const WorldProgress& p);
WorldProgress load_progress(const std::string& world_dir);

void save_run(const std::string& path, const Run& r);
std::optional<Run> load_run(const std::string& path);
void delete_run(const std::string& path);

void append_log(const std::string& path, double now, const std::string& type, const nlohmann::json& data);

} // namespace st
