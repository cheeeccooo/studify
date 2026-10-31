#pragma once
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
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
// Toglie dal log le righe scelte (una run scartata, un world eliminato): di ciò che si elimina non resta traccia
void remove_log_rows(const std::string& path, const std::function<bool(const nlohmann::json& row)>& remove);
// Cambia sul posto le righe del log: la funzione ritorna true se ne ha cambiata una
void edit_log_rows(const std::string& path, const std::function<bool(nlohmann::json& row)>& edit);
// Toglie la cartella se è vuota, e così quelle sopra fino a stop escluso (il .DS_Store di macOS non conta)
void prune_empty_dirs(const std::filesystem::path& dir, const std::filesystem::path& stop);
// Claude Code tiene le conversazioni in <config>/projects/<cartella di lavoro, con - al posto dei simboli>
std::string claude_projects_dir();
std::string claude_project_name(const std::string& dir);
// Toglie le conversazioni di Claude Code con quella cartella di lavoro e, con subdirs, delle sue sottocartelle (tranne
// quelle delle cartelle in keep: i nomi non distinguono "a/b" da "a-b")
void forget_claude_sessions(const std::string& projects_dir, const std::string& dir, bool subdirs = false,
                            const std::vector<std::string>& keep = {});

} // namespace st
