#pragma once
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/profile.hpp"
#include "world/history.hpp"
#include "world/world.hpp"

// Il registro delle stanze (DESIGN.md §3.7): una scheda per ogni stanza completata, in <world>/history/. I progressi e le
// velocità si rifanno dalle schede, così eliminare o recuperare una stanza toglie o rimette tutto ciò che ne è conseguito.
// Le schede eliminate restano nel cestino, ignorate, finché non si eliminano definitivamente.
namespace st {


nlohmann::json card_to_json(const RoomCard& c);
bool card_from_json(const nlohmann::json& j, RoomCard& c); // false: non è una scheda (salvataggio vecchio)

// Salva la scheda; record: quello che sa solo chi la salva (le risposte date, il voto). Ritorna lo stamp
std::string save_card(const std::string& world_dir, const std::string& kind, const RoomCard& c, nlohmann::json record = nlohmann::json::object());
// Le schede vive del world (stanze, sessioni ed esami), dalla più vecchia
std::vector<RoomCard> load_cards(const std::string& world_dir);
// Rifà il progresso dalle schede
void replay_from_disk(const World& w, WorldProgress& p);
// Cambia quanto conta una stanza per le velocità
void set_card_weight(const World& w, WorldProgress& p, const std::string& id, double weight);
// La distrazione di una stanza si può correggere: le velocità si rifanno, il premio già preso resta
void set_card_distraction(const World& w, WorldProgress& p, const std::string& id, int halves);

// Il cestino. Tutte rifanno il progresso e aggiornano profilo e log; lo score può andare sotto zero
void trash_rooms(const std::string& log_path, const World& w, WorldProgress& p, Profile& profile, uint64_t run, const std::vector<std::string>& ids, double now);
void trash_run(const std::string& log_path, const World& w, WorldProgress& p, Profile& profile, uint64_t run, double now);
void restore_room(const std::string& log_path, const World& w, WorldProgress& p, Profile& profile, uint64_t run, const std::string& id);
void restore_run(const std::string& log_path, const World& w, WorldProgress& p, Profile& profile, uint64_t run);
// Definitivo: scheda, allegati, righe del log, fogli delle stanze, cartelle rimaste vuote. Solo roba già nel cestino
void purge_room(const std::string& log_path, const std::string& world_dir, const std::string& id);
void purge_run(const std::string& log_path, const std::string& world_dir, uint64_t run);
void purge_trash(const std::string& log_path, const std::string& world_dir);
// Toglie tutte le schede vive e nel cestino (Resetta progressi)
void delete_all_cards(const std::string& world_dir);

// Dal salvataggio con il segnalibro a quello con le schede: le stanze si ricostruiscono dal log, e ciò che il log non sa
// resta come ritocco a mano. Ritorna true se ha migrato
bool migrate_progress(const World& w, const std::string& log_path);

} // namespace st
