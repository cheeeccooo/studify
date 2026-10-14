#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/profile.hpp"
#include "world/world.hpp"

// Regole della run (DESIGN.md §4-§9). Ogni funzione riceve `now` in secondi Unix:
// lo stato dipende solo da timestamp, quindi sopravvive a chiusure dell'app e si testa senza aspettare.
namespace st {

// Soglie di tempo (secondi)
constexpr double kChooseGrace = 5 * 60;      // tra le stanze, a reward pieno
constexpr double kOverrunGrace = 5 * 60;     // dopo l'allarme del break
constexpr double kQuarterAt = 10 * 60;       // reward ridotti a un quarto
constexpr double kLostAt = 15 * 60;          // run persa
constexpr double kEmergencyMax = 5 * 60;
constexpr int kEmergencyStreakLimit = 3;
constexpr double kMinRoomSeconds = 60;       // Cleared room disattivato prima di questo
constexpr int kStartHalves = 6;              // 3 cuori

// I valori sono salvati su disco: aggiungere solo in fondo.
enum class NodeType { Enemy, Break, Boss };
enum class RoomSize { Normal, Big };
enum class Phase { Intermezzo, Room, Break, Emergency, Completed, Lost, Checkpoint, Correction };
// Il tipo si scopre entrando: i nodi nemico non lo dicono (§4.3)
enum class RoomKind { Theory, Exercises, Hardcore };
enum class BreakKind { Token, Megatoken };

struct Node {
    NodeType type = NodeType::Enemy;
    RoomSize size = RoomSize::Normal;
};

// Cronometro che si può mettere in pausa.
struct PausableTimer {
    double accumulated = 0;
    double since = -1; // <0: fermo
    double elapsed(double now) const { return accumulated + (since >= 0 ? now - since : 0); }
    void start(double now) { if (since < 0) since = now; }
    void stop(double now) { if (since >= 0) { accumulated += now - since; since = -1; } }
    void reset() { accumulated = 0; since = -1; }
};

struct Room {
    RoomKind kind = RoomKind::Theory;
    bool boss = false;
    int from_page = 0;  // teoria: indici nel world, [from, to)
    int to_page = 0;
    std::vector<std::string> exercises; // esercizi e quesiti: id nel world, nell'ordine del PDF
    RoomSize size = RoomSize::Normal;
    double est_minutes = 0;
    double hidden_seconds = 0;
    bool calibration = false;
    PausableTimer clock; // tempo effettivo nella stanza (fermo durante emergenza e megatoken)
    int halves_lost = 0;
};

struct Run {
    uint64_t seed = 0;
    int lap = 0;
    bool quick = false; // partita rapida: piani finché c'è materiale, checkpoint a fine piano (§4.7)
    int checkpoints = 0;
    double cashed = 0;  // score già incassato ai checkpoint
    std::string world_dir;
    double started_at = 0;

    std::vector<std::vector<Node>> floors; // il numero di piani non viene mostrato
    int floor = 0;
    int node = 0; // prossimo nodo da affrontare nel piano corrente
    int rooms_generated = 0;

    Phase phase = Phase::Intermezzo;
    int hearts = kStartHalves; // in mezzi cuori
    int max_hearts = kStartHalves;
    int deaths = 0;
    double score_unlocked = 0;
    double score_locked = 0;
    int tokens_earned = 0;     // guadagnati in questa run e non ancora spesi
    int megatokens_earned = 0;
    int rooms_cleared = 0;

    Room room;
    bool in_room = false; // c'è una stanza aperta (anche se in pausa)

    PausableTimer between; // tempo fuori dalle stanze
    double between_applied = 1.0;

    BreakKind break_kind = BreakKind::Token;
    double break_start = 0;
    double break_seconds = 0;
    bool alarm_fired = false;
    double overrun_applied = 1.0;
    Phase break_return = Phase::Intermezzo;

    double emergency_start = 0;
    Phase emergency_return = Phase::Intermezzo;
    int emergency_streak = 0;

    std::string end_reason;

    double score() const { return score_unlocked + score_locked; }
    const Node* next_node() const;
    int nodes_in_floor() const { return floor < int(floors.size()) ? int(floors[floor].size()) : 0; }
};

// Cosa è successo dentro update(), per suoni e animazioni.
enum class EventType { HalfHeartLost, Death, TimeRevealed, BreakAlarm, RunLost, FloorLost };
struct Event {
    EventType type;
    double value = 0;
};

struct RoomResult {
    RoomKind kind = RoomKind::Theory;
    bool boss = false;
    bool needs_correction = false; // esercizi: prima dei premi c'è l'autocorrezione
    int questions = 0, correct = 0;
    double bonus = 0;              // score in più per le risposte giuste o per l'hardcore senza errori
    bool flawless = false;         // hardcore senza errori
    double actual_seconds = 0;
    double hidden_seconds = 0;
    bool beaten = false;
    double score_gain = 0;
    int tokens = 0;
    bool megatoken = false;
    int from_page = 0, to_page = 0;
    bool run_completed = false;
    bool checkpoint = false; // partita rapida: piano finito, score incassato
    double cashed = 0;
};

using Logger = std::function<void(const std::string& type, const nlohmann::json& data)>;

// Contesto su cui la run agisce.
struct Game {
    World* world = nullptr;
    WorldProgress* progress = nullptr;
    Profile* profile = nullptr;
    Run run;
    Logger log = [](const std::string&, const nlohmann::json&) {};
};

std::vector<std::vector<Node>> generate_floors(uint64_t seed);

// Moltiplicatore dei reward dopo `t` secondi oltre le soglie (§4.6, §8.3).
double penalty_multiplier(double t, double grace);

void start_run(Game& g, uint64_t seed, int lap, double now, bool quick = false);
void resume_checkpoint(Game& g, double now); // partita rapida: riparte dal checkpoint
std::vector<Event> update(Game& g, double now);

bool can_enter_room(const Game& g);
bool enter_room(Game& g, double now);
bool can_clear(const Game& g, double now);
// Teoria: chiude la stanza e assegna i premi. Esercizi: ferma il tempo e passa all'autocorrezione
// (Phase::Correction, needs_correction = true).
RoomResult clear_room(Game& g, double now);
// Esito dell'autocorrezione, un valore per esercizio nell'ordine di room.exercises.
RoomResult submit_correction(Game& g, double now, const std::vector<bool>& correct, std::vector<Event>* events = nullptr);

// Esercizi scelti per una stanza (indici in world.exercises): prima quelli mai provati, poi quelli
// sbagliati, fino a coprire target_minutes. Esposta per i test.
std::vector<int> pick_exercises(const World& w, const WorldProgress& p, const std::vector<int>& available,
                                double target_minutes, uint64_t seed);

int available_tokens(const Game& g);
int available_megatokens(const Game& g);
bool take_break(Game& g, double now);       // break room: spende un token
bool skip_break_room(Game& g, double now);
bool use_megatoken(Game& g, double now);    // ovunque, anche in stanza
void end_break(Game& g, double now);

bool emergency(Game& g, double now);
void resume_from_emergency(Game& g, double now);
void abandon(Game& g, double now);

// Stato derivato per l'interfaccia
double room_elapsed(const Run& r, double now);
double between_elapsed(const Run& r, double now);
double break_remaining(const Run& r, double now);
double overrun_elapsed(const Run& r, double now);
bool time_revealed(const Run& r);

} // namespace st
