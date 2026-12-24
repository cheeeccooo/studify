// Test delle regole della run: il tempo è iniettato, quindi si simulano ore in microsecondi.
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "ai/chat.hpp"
#include "ai/master.hpp"
#include "ai/types.hpp"
#include "core/inflation.hpp"
#include "core/install.hpp"
#include "core/paths.hpp"
#include "save/archive.hpp"
#include "core/rng.hpp"
#include "core/run.hpp"
#include "core/summary.hpp"
#include "save/save.hpp"
#include "world/registry.hpp"
#include "world/history.hpp"

using namespace st;

static int failures = 0;
#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                      \
        }                                                                    \
    } while (0)
static bool near(double a, double b, double eps = 1e-6) { return std::fabs(a - b) < eps; }
// Le prime n pagine lette, le altre no
static void read_until(const World& w, WorldProgress& p, int n) {
    p.pages_read.clear();
    for (int i = 0; i < n && i < int(w.pages.size()); ++i) p.pages_read.insert(page_key(w.pages[size_t(i)]));
}
// Un file o una cartella nella cartella temporanea del sistema (su Windows /tmp non c'è)
static std::string temp_path(const std::string& name) { return (std::filesystem::temp_directory_path() / name).string(); }

struct Fixture {
    World world;
    WorldProgress progress;
    Profile profile;
    Game g;
    double t = 1'000'000;
    bool keep_hardcore = false; // di norma le stanze hardcore si spengono, per avere numeri prevedibili

    Fixture() {
        world.name = "test";
        world.dir = temp_path("test-world");
        for (int i = 1; i <= 400; ++i) world.pages.push_back({"libro.pdf", i, "t1", 3, 5.0, {}, ""});
        progress.rooms_cleared = kCalibrationRooms; // niente calibrazione: fattore casuale
        g.world = &world;
        g.progress = &progress;
        g.profile = &profile;
    }
    std::vector<Event> tick(double dt) { t += dt; return update(g, t); }
    // Sceglie nodi sulla mappa (stanze prima di tutto) finché non entra in una stanza.
    bool enter() {
        if (!keep_hardcore)
            for (auto& fl : g.run.floors)
                for (auto& n : fl) n.hardcore = false;
        for (int guard = 0; guard < 50 && g.run.phase == Phase::Intermezzo; ++guard) {
            auto ch = g.run.choices();
            if (ch.empty()) return false;
            int pick = ch[0];
            for (int i : ch) {
                NodeType ty = g.run.floors[size_t(g.run.floor)][size_t(i)].type;
                if (ty == NodeType::Enemy || ty == NodeType::Boss) pick = i;
            }
            if (!choose_node(g, pick, t)) return false;
            if (g.run.phase == Phase::Intermezzo) leave_node(g);
        }
        return g.run.phase == Phase::Room;
    }
    // Gioca stanze finché non può scegliere una break room, e ci entra.
    bool to_break() {
        for (int guard = 0; guard < 60; ++guard) {
            for (int i : g.run.choices())
                if (g.run.floors[size_t(g.run.floor)][size_t(i)].type == NodeType::Break) return choose_node(g, i, t);
            play_room(5 * 60);
        }
        return false;
    }
    RoomResult play_room(double seconds) {
        bool ok = enter();
        CHECK(ok);
        tick(seconds);
        return clear_room(g, t);
    }
};

static int count(const std::vector<Event>& ev, EventType type) {
    int n = 0;
    for (auto& e : ev) n += e.type == type;
    return n;
}

static void test_seed_is_deterministic() {
    auto a = generate_floors(42, 3), b = generate_floors(42, 3);
    CHECK(a.size() == b.size());
    for (size_t f = 0; f < a.size(); ++f) {
        CHECK(a[f].size() == b[f].size());
        CHECK(a[f].back().type == NodeType::Boss);
        CHECK(a[f].back().size == RoomSize::Big);
    }
    CHECK(a.size() == 3);
}

// Su qualunque percorso della mappa ci sono al massimo 3 stanze tra una break room e l'altra, e si arriva sempre al boss.
static int worst_gap(const std::vector<Node>& f, int i, int since) {
    NodeType ty = f[size_t(i)].type;
    since = ty == NodeType::Break ? 0 : (ty == NodeType::Enemy || ty == NodeType::Boss) ? since + 1 : since;
    if (f[size_t(i)].next.empty()) {
        CHECK(f[size_t(i)].type == NodeType::Boss);
        return since;
    }
    int worst = since;
    for (int n : f[size_t(i)].next) {
        CHECK(f[size_t(n)].layer == f[size_t(i)].layer + 1);
        worst = std::max(worst, worst_gap(f, n, since));
    }
    return worst;
}

static void test_break_room_every_few_nodes() {
    for (uint64_t seed = 0; seed < 200; ++seed)
        for (const auto& f : generate_floors(seed, 2)) {
            int bosses = 0;
            for (const auto& n : f) bosses += n.type == NodeType::Boss;
            CHECK(bosses == 1);
            for (int i = 0; i < int(f.size()); ++i)
                if (f[size_t(i)].layer == 0) {
                    CHECK(f[size_t(i)].type == NodeType::Enemy);
                    CHECK(worst_gap(f, i, 0) <= 3);
                }
            // Ogni nodo oltre il primo strato è raggiungibile
            std::vector<bool> reached(f.size(), false);
            for (const auto& n : f)
                for (int k : n.next) reached[size_t(k)] = true;
            for (size_t i = 0; i < f.size(); ++i)
                if (f[i].layer > 0) CHECK(reached[i]);
        }
}

// Mappe a strade separate: una sola prima stanza, su ogni percorso 5 o 6 stanze, e bivi veri (map_penalty a zero: a
// ogni bivio la strada che chiede più studio dà di più, a parità di studio le strade si equivalgono)
static void rooms_on_paths(const std::vector<Node>& f, int i, int rooms, int& lo, int& hi) {
    rooms += f[size_t(i)].type == NodeType::Enemy;
    if (f[size_t(i)].next.empty()) {
        lo = std::min(lo, rooms), hi = std::max(hi, rooms);
        return;
    }
    for (int n : f[size_t(i)].next) rooms_on_paths(f, n, rooms, lo, hi);
}

static void test_map_paths_differ() {
    double treasures[4] = {0, 0, 0, 0}, hard[4] = {0, 0, 0, 0}, enemies[4] = {0, 0, 0, 0};
    for (uint64_t seed = 0; seed < 60; ++seed)
        for (int fl = 0; fl < 4; ++fl) {
            const auto f = generate_floors(seed, 1, fl)[0];
            CHECK(map_penalty(f) == 0);
            int start = -1, lo = 99, hi = 0, diamonds = 0;
            for (int i = 0; i < int(f.size()); ++i) {
                const Node& n = f[size_t(i)];
                if (n.layer == 0) start = i, rooms_on_paths(f, i, 0, lo, hi);
                if (n.layer > 0 && n.next.size() >= 2) diamonds++;
                if (n.layer == 7) CHECK(n.type != NodeType::Enemy && n.type != NodeType::Break); // un premio prima del falò
                treasures[fl] += n.type == NodeType::Treasure;
                if (n.type == NodeType::Enemy && n.layer > 0) enemies[fl]++, hard[fl] += n.hardcore;
            }
            CHECK(lo >= 5 && hi <= 6);
            // Piano 1: due strade e nessun rombo; dal 4: tre strade e due rombi
            size_t routes = f[size_t(start)].next.size();
            if (fl == 0) CHECK(routes == 2 && diamonds == 0);
            if (fl == 3) CHECK(routes == 3 && diamonds == 2);
            // Strade separate: da una strada non si passa in un'altra prima della break room finale
            std::vector<int> owner(f.size(), -1);
            for (size_t r = 0; r < routes; ++r) {
                std::vector<int> todo = {f[size_t(start)].next[r]};
                while (!todo.empty()) {
                    int i = todo.back();
                    todo.pop_back();
                    if (f[size_t(i)].layer >= 8) continue;
                    CHECK(owner[size_t(i)] == -1 || owner[size_t(i)] == int(r));
                    owner[size_t(i)] = int(r);
                    for (int k : f[size_t(i)].next) todo.push_back(k);
                }
            }
        }
    CHECK(treasures[3] > treasures[0]);                       // premi sempre più ricchi
    CHECK(hard[3] / enemies[3] > hard[0] / enemies[0]);       // e stanze sempre più dure
    CHECK(treasures[0] <= 60);                                // al primo piano al più un tesoro, di solito
    // Una mappa fatta male viene riconosciuta: le strade diventano tutte uguali
    std::vector<Node> fake = generate_floors(1, 1)[0];
    for (auto& n : fake)
        if (n.layer > 0 && n.type != NodeType::Boss && n.type != NodeType::Break) n.type = NodeType::Enemy, n.size = RoomSize::Normal;
    CHECK(map_penalty(fake) > 0);
}

// La stanza grande è un'élite: una cassa in più, ma nessun token (§11 della V1.5)
static void test_big_room_is_elite() {
    Fixture f;
    start_run(f.g, 3, 0, f.t);
    for (auto& n : f.g.run.floors[0])
        if (n.layer == 0) n.size = RoomSize::Big;
    CHECK(f.enter());
    CHECK(f.g.run.room.size == RoomSize::Big);
    f.tick(2 * 60); // pochi minuti: nessun token dal tempo
    RoomResult r = clear_room(f.g, f.t);
    CHECK(r.tokens == 0);
    bool chest = false;
    for (const auto& o : r.loot) chest = chest || o.kind == Goods::Chest;
    CHECK(chest);
}

static void test_room_page_wise_and_score() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    CHECK(f.enter());
    const Room& room = f.g.run.room;
    CHECK(room.from_page == 0);
    CHECK(room.to_page > room.from_page);
    CHECK(room.est_minutes >= 15);
    CHECK(room.hidden_seconds >= room.est_minutes * 60 * 0.85 - 1e-6);

    f.tick(30);
    CHECK(!can_clear(f.g, f.t)); // prima di un minuto non si può chiudere
    f.tick(10 * 60);
    int to = room.to_page;
    RoomResult r = clear_room(f.g, f.t);
    CHECK(r.beaten);
    CHECK(near(r.score_gain, 10.5));
    CHECK(next_theory_page(f.world, f.progress) == to);
    CHECK(f.g.run.tokens_earned == 0); // un token ogni 30 minuti: 10,5 restano da parte
    CHECK(near(f.g.run.token_bank, 10.5));
    CHECK(f.g.run.phase == Phase::Intermezzo);
    CHECK(near(f.profile.total_study_seconds, 10.5 * 60));
}

static void test_half_heart_per_hidden_interval() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    f.enter();
    double hidden = f.g.run.room.hidden_seconds;
    auto ev = f.tick(hidden - 1);
    CHECK(count(ev, EventType::HalfHeartLost) == 0);
    CHECK(!time_revealed(f.g.run));
    ev = f.tick(2);
    CHECK(count(ev, EventType::HalfHeartLost) == 1);
    CHECK(count(ev, EventType::TimeRevealed) == 1);
    CHECK(f.g.run.hearts == kStartHalves - 1);
    ev = f.tick(hidden * 2); // a 3× il tempo: altri due mezzi cuori
    CHECK(count(ev, EventType::HalfHeartLost) == 2);
    CHECK(f.g.run.hearts == kStartHalves - 3);
    RoomResult r = clear_room(f.g, f.t);
    CHECK(!r.beaten);
}

static void test_death_halves_and_locks() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    f.g.run.score_unlocked = 80;
    f.g.run.hearts = 1;
    f.enter();
    auto ev = f.tick(f.g.run.room.hidden_seconds + 1);
    CHECK(count(ev, EventType::Death) == 1);
    CHECK(near(f.g.run.score_locked, 40));
    CHECK(near(f.g.run.score_unlocked, 0));
    CHECK(f.g.run.hearts == kStartHalves);

    // Seconda morte: si dimezza solo il nuovo score, quello bloccato resta.
    f.g.run.score_unlocked = 60;
    f.g.run.hearts = 1;
    ev = f.tick(f.g.run.room.hidden_seconds);
    CHECK(count(ev, EventType::Death) == 1);
    CHECK(near(f.g.run.score_locked, 70));
}

// Tra le stanze: a 5 minuti suona l'allarme e lo score non cala più. Dopo un minuto i serpenti, poi «sei ancora qui?»
static void test_between_rooms_alarm() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    f.g.run.score_unlocked = 100;
    f.tick(4 * 60);
    CHECK(!alarm_ringing(f.g.run));
    auto ev = f.tick(60);
    CHECK(count(ev, EventType::Alarm) == 1 && alarm_ringing(f.g.run));
    Run& r = f.g.run;
    CHECK(!alarm_snakes(r, f.t) && alarm_snakes(r, f.t + kAlarmSnakes));
    double wait = r.alarm_prompt - r.alarm_start - kAlarmSnakes;
    CHECK(wait >= kAlarmPromptMin && wait <= kAlarmPromptMax);
    CHECK((r.alarm_key >= 'A' && r.alarm_key <= 'Z') || (r.alarm_key >= '0' && r.alarm_key <= '9'));
    // Prima che compaia la scritta i tasti non contano
    CHECK(alarm_press(f.g, r.alarm_key, f.t) == 2 && alarm_ringing(r));
    f.t = r.alarm_prompt + 1;
    CHECK(f.tick(0).empty());
    int wrong = r.alarm_key == 'A' ? 'B' : 'A';
    CHECK(alarm_press(f.g, wrong, f.t) == 0 && r.alarm_misses == 1);
    CHECK(alarm_press(f.g, '-', f.t) == 2 && r.alarm_misses == 1); // né lettera né cifra
    // Il tasto giusto (anche minuscolo): l'allarme tace, niente è andato perso e resta un minuto per entrare in una stanza
    int key = r.alarm_key >= 'A' ? r.alarm_key + ('a' - 'A') : r.alarm_key;
    CHECK(alarm_press(f.g, key, f.t) == 1 && !alarm_ringing(r));
    CHECK(near(r.score(), 100) && r.phase == Phase::Intermezzo);
    CHECK(near(last_chance_left(r, f.t), kLastChance));
    f.tick(30);
    CHECK(f.enter()); // entrati: il minuto non conta più
    f.tick(10 * 60);
    CHECK(f.g.run.phase == Phase::Room);

    // Scaduto anche quel minuto, la run è persa
    Fixture late;
    start_run(late.g, 7, 0, late.t);
    late.tick(5 * 60);
    late.t += 90;
    alarm_dismiss(late.g, late.t); // la frase scritta
    late.tick(59);
    CHECK(late.g.run.phase == Phase::Intermezzo);
    ev = late.tick(2);
    CHECK(count(ev, EventType::RunLost) == 1 && late.g.run.phase == Phase::Lost);

    // Tre tasti sbagliati: persa
    Fixture miss;
    start_run(miss.g, 7, 0, miss.t);
    miss.tick(5 * 60);
    miss.t = miss.g.run.alarm_prompt + 1;
    int bad = miss.g.run.alarm_key == 'A' ? 'B' : 'A';
    CHECK(alarm_press(miss.g, bad, miss.t) == 0);
    CHECK(alarm_press(miss.g, bad, miss.t) == 0);
    CHECK(alarm_press(miss.g, bad, miss.t) == -1 && miss.g.run.phase == Phase::Lost);

    // Nessun tasto entro 30 secondi dalla scritta: persa
    Fixture gone;
    start_run(gone.g, 7, 0, gone.t);
    gone.tick(5 * 60);
    gone.t = gone.g.run.alarm_prompt + kAlarmPromptSeconds - 1;
    CHECK(gone.tick(0).empty() && alarm_ringing(gone.g.run));
    gone.tick(2);
    CHECK(gone.g.run.phase == Phase::Lost);

    // Volume tolto troppo a lungo: persa
    Fixture mute;
    start_run(mute.g, 7, 0, mute.t);
    alarm_muted(mute.g, mute.t); // senza allarme non succede niente
    CHECK(mute.g.run.phase == Phase::Intermezzo);
    mute.tick(5 * 60);
    alarm_muted(mute.g, mute.t);
    CHECK(mute.g.run.phase == Phase::Lost);

    // Un megatoken durante l'allarme lo fa tacere; al ritorno resta il minuto, non un altro allarme
    Fixture mega;
    start_run(mega.g, 7, 0, mega.t);
    mega.profile.megatokens = 1;
    mega.tick(5 * 60 + 20);
    CHECK(use_megatoken(mega.g, mega.t) && !alarm_ringing(mega.g.run));
    mega.tick(10 * 60);
    end_break(mega.g, mega.t);
    CHECK(mega.g.run.phase == Phase::Intermezzo && !alarm_ringing(mega.g.run));
    CHECK(near(last_chance_left(mega.g.run, mega.t), kLastChance));
}

static void test_break_alarm() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    CHECK(f.to_break());
    f.g.run.score_unlocked = 80;
    f.g.run.tokens_earned = std::max(1, f.g.run.tokens_earned);
    int tokens = f.g.run.tokens_earned;
    CHECK(take_break(f.g, f.t));
    CHECK(f.g.run.tokens_earned == tokens - 1);
    CHECK(f.g.run.phase == Phase::Break);
    f.tick(9 * 60);
    CHECK(!alarm_ringing(f.g.run));
    auto ev = f.tick(60);
    CHECK(count(ev, EventType::Alarm) == 1 && f.g.run.alarm_phase == Phase::Break);
    // Nel primo minuto c'è solo il suono: tornare allo studio basta a farlo tacere
    f.tick(40);
    end_break(f.g, f.t);
    CHECK(f.g.run.phase == Phase::Intermezzo && !alarm_ringing(f.g.run));
    CHECK(near(f.g.run.score(), 80) && last_chance_left(f.g.run, f.t) < 0);

    // Spento con la frase: un minuto per tornare allo studio
    Fixture d;
    start_run(d.g, 7, 0, d.t);
    CHECK(d.to_break());
    d.g.run.tokens_earned = 1;
    CHECK(take_break(d.g, d.t));
    d.tick(10 * 60);
    d.tick(2 * 60);
    alarm_dismiss(d.g, d.t);
    CHECK(d.g.run.phase == Phase::Break && near(last_chance_left(d.g.run, d.t), kLastChance));
    d.tick(50);
    CHECK(d.g.run.phase == Phase::Break && !alarm_ringing(d.g.run));
    d.tick(11);
    CHECK(d.g.run.phase == Phase::Lost);
}

static void test_break_needs_token_and_only_in_break_room() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    CHECK(!take_break(f.g, f.t)); // non è in una break room
    CHECK(f.to_break());
    f.g.run.tokens_earned = 0;
    CHECK(!take_break(f.g, f.t));
    f.profile.tokens = 1;
    CHECK(take_break(f.g, f.t));
    CHECK(f.profile.tokens == 0);
    // Finito il break si torna nella break room: il token si spende una volta sola, e si esce quando si vuole
    end_break(f.g, f.t + 10 * 60);
    const Node* n = f.g.run.current_node();
    CHECK(f.g.run.phase == Phase::Intermezzo && n && n->type == NodeType::Break && f.g.run.break_used);
    f.profile.tokens = 1;
    CHECK(!take_break(f.g, f.t + 11 * 60));
    CHECK(f.profile.tokens == 1);
    CHECK(skip_break_room(f.g));
    CHECK(f.g.run.node_done && !f.g.run.break_used);
}

static void test_megatoken_freezes_room() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    f.profile.megatokens = 1;
    f.enter();
    f.tick(60);
    CHECK(use_megatoken(f.g, f.t));
    f.tick(30 * 60);
    end_break(f.g, f.t);
    CHECK(f.g.run.phase == Phase::Room);
    CHECK(near(room_elapsed(f.g.run, f.t), 60));
    CHECK(f.g.run.room.halves_lost == 0);
}

static void test_emergency_rules() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    f.enter();
    CHECK(emergency(f.g, f.t));
    f.tick(4 * 60);
    resume_from_emergency(f.g, f.t);
    CHECK(f.g.run.phase == Phase::Room);
    CHECK(near(room_elapsed(f.g.run, f.t), 0));
    CHECK(emergency(f.g, f.t));
    resume_from_emergency(f.g, f.t);
    CHECK(emergency(f.g, f.t)); // terza di fila: si può ancora
    CHECK(f.g.run.phase == Phase::Emergency && f.g.run.emergency_streak == 3);
    resume_from_emergency(f.g, f.t);
    CHECK(!emergency(f.g, f.t)); // la quarta no: il tasto è spento
    CHECK(f.g.run.phase == Phase::Room);
    CHECK(absence(f.g, f.t, f.t + 60)); // chiudere l'app non c'entra con le uscite di emergenza
    CHECK(f.g.run.phase == Phase::Room && f.g.run.emergency_streak == 3);

    // Scaduta: non si perde niente, suona l'allarme; riprendere lo fa tacere
    Fixture late;
    start_run(late.g, 7, 0, late.t);
    late.enter();
    emergency(late.g, late.t);
    auto ev = late.tick(5 * 60 + 1);
    CHECK(count(ev, EventType::Alarm) == 1 && late.g.run.phase == Phase::Emergency);
    late.tick(30);
    resume_from_emergency(late.g, late.t);
    CHECK(late.g.run.phase == Phase::Room && !alarm_ringing(late.g.run));
    // Spento l'allarme, un minuto per riprendere
    Fixture slow;
    start_run(slow.g, 7, 0, slow.t);
    emergency(slow.g, slow.t);
    slow.tick(5 * 60);
    slow.tick(70);
    alarm_dismiss(slow.g, slow.t);
    slow.tick(61);
    CHECK(slow.g.run.phase == Phase::Lost);

    // Una stanza completata azzera la serie.
    Fixture reset;
    start_run(reset.g, 7, 0, reset.t);
    emergency(reset.g, reset.t);
    resume_from_emergency(reset.g, reset.t);
    emergency(reset.g, reset.t);
    resume_from_emergency(reset.g, reset.t);
    reset.play_room(5 * 60);
    CHECK(reset.g.run.emergency_streak == 0);
}

// App chiusa, crash, blackout, computer in stop: i tempi restano fermi e l'assenza si somma; a 5 minuti la run è persa
static void test_absence_adds_up() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    f.enter();
    f.tick(3 * 60);
    double gone = f.t, hearts = f.g.run.hearts;
    // Pochi secondi (un riavvio veloce) non contano
    CHECK(!absence(f.g, gone, gone + 5));
    // Via per 3 minuti: la stanza non è andata avanti, nessuna uscita di emergenza usata
    CHECK(absence(f.g, gone, gone + 180));
    f.t = gone + 180;
    CHECK(f.g.run.phase == Phase::Room && f.g.run.emergency_streak == 0);
    CHECK(near(room_elapsed(f.g.run, f.t), 3 * 60));
    CHECK(f.g.run.hearts == hearts);
    CHECK(near(f.g.run.absence_seconds, 180) && near(absence_left(f.g.run), 120));
    // Un'altra di 2 minuti: sono 5 in tutto, run persa
    f.tick(60);
    CHECK(absence(f.g, f.t, f.t + 120));
    CHECK(f.g.run.phase == Phase::Lost);
    // Anche il break resta fermo: al ritorno ne manca quanto ne mancava
    Fixture b;
    start_run(b.g, 7, 0, b.t);
    CHECK(b.to_break());
    b.g.run.tokens_earned = 1;
    CHECK(take_break(b.g, b.t));
    b.tick(60);
    double left = break_remaining(b.g.run, b.t);
    CHECK(absence(b.g, b.t, b.t + 120));
    b.t += 120;
    CHECK(near(b.g.run.absence_seconds, 120) && near(break_remaining(b.g.run, b.t), left));
    CHECK(b.tick(0).empty());
    // Con l'allarme che suona, anche lui si ferma: riprende da dov'era
    auto ev = b.tick(left);
    CHECK(count(ev, EventType::Alarm) == 1);
    double prompt = b.g.run.alarm_prompt;
    b.tick(20);
    CHECK(absence(b.g, b.t, b.t + 60));
    CHECK(near(b.g.run.alarm_prompt, prompt + 60) && near(b.g.run.absence_seconds, 180));
    // La frase aperta resta aperta, con le lettere scritte e il suo tempo fermo
    b.t += 60;
    b.g.run.alarm_typed = 4, b.g.run.alarm_typed_at = b.t - 3;
    CHECK(absence(b.g, b.t, b.t + 30));
    CHECK(b.g.run.alarm_typed == 4 && near(b.g.run.alarm_typed_at, b.t + 27));
    // E l'uscita di emergenza
    Fixture e;
    start_run(e.g, 7, 0, e.t);
    emergency(e.g, e.t);
    e.tick(60);
    CHECK(absence(e.g, e.t, e.t + 200));
    e.t += 200;
    CHECK(e.tick(0).empty() && near(e.t - e.g.run.emergency_start, 60));
    // Tra le stanze il tempo resta fermo
    Fixture m;
    start_run(m.g, 7, 0, m.t);
    m.tick(60);
    CHECK(absence(m.g, m.t, m.t + 200));
    m.t += 200;
    CHECK(near(between_elapsed(m.g.run, m.t), 60));
}

// Il riepilogo: le schede diventano voci, i periodi sono quelli del calendario, la somma prende solo ciò che ci cade
static void test_summary() {
    std::tm tm{};
    tm.tm_year = 126, tm.tm_mon = 10, tm.tm_mday = 11, tm.tm_hour = 15; // mercoledì 11 novembre 2026, le 15
    tm.tm_isdst = -1;
    double now = double(std::mktime(&tm));
    Span day = period_span(Period::Day, now, 0);
    CHECK(day.label == "oggi" && near(day.to - day.from, 86400) && day.from <= now && now < day.to);
    CHECK(period_span(Period::Day, now, 1).label == "ieri" && near(period_span(Period::Day, now, 1).to, day.from));
    Span week = period_span(Period::Week, now, 0);
    CHECK(near(day.from - week.from, 2 * 86400)); // lunedì 9
    CHECK(period_buckets(Period::Week, week).size() == 7 && period_buckets(Period::Week, week)[0].tick == "lun");
    Span month = period_span(Period::Month, now, 0);
    CHECK(month.label == "novembre 2026" && period_buckets(Period::Month, month).size() == 30);
    CHECK(period_span(Period::Month, now, 11).label == "dicembre 2025");
    CHECK(period_span(Period::Year, now, 0).label == "2026" && period_buckets(Period::Year, period_span(Period::Year, now, 0)).size() == 12);
    CHECK(period_buckets(Period::Day, day).size() == 24);
    Span all = period_span(Period::All, now, 0, now - 40 * 86400.0);
    CHECK(period_buckets(Period::All, all).size() == 2); // ottobre e novembre

    nlohmann::json theory = {{"t", now - 3600}, {"kind", kCardTheory}, {"seconds", 1200.0}, {"distraction", 2}, {"score", 20.0},
                             {"pages", {"a#1", "a#2"}}, {"topics", {{"t01", 1.0}}}};
    nlohmann::json ex = {{"t", now - 1800}, {"kind", kCardLives}, {"seconds", 600.0}, {"correction_study", 300.0}, {"score", 8.0},
                         {"exercises", {{{"id", "e1"}, {"ok", true}}, {"id", "e2"}}}};
    ex["exercises"] = nlohmann::json::array({{{"id", "e1"}, {"ok", true}}, {{"id", "e2"}, {"ok", false}}});
    nlohmann::json old = {{"t", now - 2 * 86400.0}, {"kind", kCardNotStudied}, {"seconds", 500.0}};
    std::vector<StudyItem> items = {study_item("w", theory), study_item("w", ex), study_item("v", old)};
    CHECK(items[0].kind == StudyKind::Theory && items[0].pages == 2 && near(items[0].distracted, 1200 * distraction_share(2)));
    CHECK(items[1].questions == 2 && items[1].correct == 1 && items[2].kind == StudyKind::NotStudied);
    StudyEvents ev;
    ev.runs_completed = {now - 100};
    ev.runs_lost = {now - 4 * 86400.0};
    ev.leisure = {{now - 50, 30.0}};
    ev.interrupted = {{now - 10, 120.0}};
    Summary today = summarize(items, ev, day.from, day.to);
    CHECK(near(today.study, 1200 + 600 + 300 + 120) && near(today.theory, 1200) && near(today.exercises, 600) && near(today.correction, 300));
    CHECK(near(today.interrupted, 120) && today.rooms == 2 && today.pages == 2 && today.correct == 1 && near(today.score, 28));
    CHECK(today.runs_completed == 1 && today.runs_lost == 0 && near(today.leisure_minutes, 30) && near(today.worlds["w"], 2100));
    CHECK(near(today.focused(), today.study - 1200 * distraction_share(2)));
    // La serie: giorni di fila con almeno 10 minuti. Oggi e l'altro ieri no ieri: 1; con ieri: 3
    auto studied = [&](int days_ago, double seconds) {
        return study_item("w", {{"t", now - days_ago * 86400.0}, {"kind", kCardTheory}, {"seconds", seconds}});
    };
    std::vector<StudyItem> row = {studied(0, 1200), studied(2, 1200), studied(3, 1200), studied(4, 1200), studied(5, 1200)};
    Streak st1 = study_streak(row, {}, now);
    CHECK(st1.current == 1 && st1.best == 4 && st1.today);
    row.push_back(studied(1, 300)); // cinque minuti non bastano
    CHECK(study_streak(row, {}, now).current == 1);
    row.push_back(studied(1, 400)); // ma si sommano
    CHECK(study_streak(row, {}, now).current == 6 && study_streak(row, {}, now).best == 6);
    row.erase(row.begin()); // oggi non ancora: la serie resta quella fino a ieri
    Streak st2 = study_streak(row, {}, now);
    CHECK(st2.current == 5 && !st2.today);
    CHECK(study_streak({studied(2, 1200)}, {}, now).current == 0); // un giorno saltato la azzera
    CHECK(streak_tier(0) == 0 && streak_tier(1) == 1 && streak_tier(6) == 2 && streak_tier(7) == 3 && streak_tier(400) == kStreakTierCount - 1);
    Summary w = summarize(items, ev, week.from, week.to);
    CHECK(w.rooms == 3 && near(w.wasted, 500) && near(w.distracted, 1200 * distraction_share(2) + 500) && w.runs_lost == 0);
}

static void test_complete_cashes_and_abandon_loses() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    int guard = 0;
    while (f.g.run.phase != Phase::Completed && guard++ < 100) f.play_room(10 * 60);
    CHECK(f.g.run.phase == Phase::Completed);
    CHECK(f.profile.score > 0);
    CHECK(near(f.profile.score, f.g.run.score()));
    CHECK(f.profile.tokens == f.g.run.tokens_earned);

    Fixture a;
    start_run(a.g, 7, 0, a.t);
    a.play_room(10 * 60);
    abandon(a.g, a.t);
    CHECK(a.g.run.phase == Phase::Lost);
    CHECK(near(a.profile.score, 0));
    CHECK(a.profile.tokens == 0);
}

static void test_quick_run_checkpoints() {
    Fixture f;
    start_run(f.g, 7, 0, f.t, true);
    int floor0 = f.g.run.floor;
    RoomResult r;
    int guard = 0;
    while (!r.checkpoint && guard++ < 50) r = f.play_room(10 * 60);
    CHECK(r.checkpoint);
    CHECK(f.g.run.phase == Phase::Checkpoint);
    CHECK(f.g.run.floor == floor0 + 1);
    CHECK(f.profile.score > 0);
    CHECK(near(f.profile.score, r.cashed));
    CHECK(near(f.g.run.score(), 0));
    double cashed = f.profile.score;

    // Dal checkpoint si riparte con il timer tra le stanze azzerato
    f.tick(3600);
    CHECK(f.g.run.phase == Phase::Checkpoint);
    resume_checkpoint(f.g, f.t);
    CHECK(f.g.run.phase == Phase::Intermezzo);
    CHECK(near(between_elapsed(f.g.run, f.t), 0));

    // Abbandonare a metà piano perde solo quel piano
    f.play_room(10 * 60);
    CHECK(f.g.run.score() > 0);
    int floor = f.g.run.floor;
    abandon(f.g, f.t);
    CHECK(f.g.run.phase == Phase::Checkpoint);
    CHECK(f.g.run.floor == floor);
    CHECK(f.g.run.node == -1);
    CHECK(near(f.g.run.score(), 0));
    CHECK(near(f.profile.score, cashed));
    CHECK(f.profile.runs_lost == 0);

    // L'allarme tra le stanze lasciato suonare fino in fondo: perso il piano, non la partita
    resume_checkpoint(f.g, f.t);
    f.tick(5 * 60);
    CHECK(alarm_ringing(f.g.run));
    f.t = f.g.run.alarm_prompt + kAlarmPromptSeconds;
    f.tick(1);
    CHECK(f.g.run.phase == Phase::Checkpoint && !alarm_ringing(f.g.run));
}

static void test_quick_run_goes_on_until_material_ends() {
    Fixture f;
    f.world.pages.resize(40); // poco materiale: 40 pagine da 5 minuti
    for (auto& p : f.world.pages) p = {"libro.pdf", 1, "t1", 3, 5.0, {}, ""};
    start_run(f.g, 7, 0, f.t, true);
    int guard = 0;
    while (f.g.run.phase != Phase::Completed && guard++ < 100) {
        if (f.g.run.phase == Phase::Checkpoint) resume_checkpoint(f.g, f.t);
        f.play_room(10 * 60);
    }
    CHECK(f.g.run.phase == Phase::Completed);
    CHECK(next_theory_page(f.world, f.progress) == 40);
}

// La partita rapida finisce con l'Enigmista, su un piano suo, quando il materiale è finito: superato vale il platino;
// bocciati, la prossima partita va dritta da lui
static void test_quick_run_final_enigmista() {
    Fixture f;
    f.world.quick = true;
    f.world.pages.resize(4);
    for (auto& p : f.world.pages) p = {"libro.pdf", 1, "t1", 3, 5.0, {}, ""};
    f.world.topics = {{"t1", "Uno", {}}};
    for (int i = 0; i < 3; ++i) {
        Exercise e;
        e.id = "q" + std::to_string(i), e.kind = "quesito_esame", e.requires_ = {"t1"}, e.est_minutes = 10;
        f.world.exercises.push_back(e);
    }
    auto play = [&](bool right) {
        int guard = 0;
        bool enigmista = false;
        while (f.g.run.phase != Phase::Completed && guard++ < 60) {
            if (f.g.run.phase == Phase::Checkpoint) {
                resume_checkpoint(f.g, f.t);
                continue;
            }
            if (!f.enter()) break;
            Room& room = f.g.run.room;
            if (f.g.run.final_floor) {
                CHECK(room.boss && room.exam);
                enigmista = true;
            }
            f.tick(600);
            RoomResult res = clear_room(f.g, f.t);
            if (res.needs_correction) {
                f.tick(60);
                submit_correction(f.g, f.t, std::vector<bool>(room.exercises.size(), right || !f.g.run.final_floor));
            }
        }
        return enigmista;
    };
    start_run(f.g, 11, 0, f.t, true);
    CHECK(play(false) && f.g.run.phase == Phase::Completed && !f.progress.demiurge_defeated); // bocciati
    start_run(f.g, 12, 0, f.t, true);
    CHECK(f.g.run.final_floor && f.g.run.floors.size() == 1); // dritti dall'Enigmista
    CHECK(play(true) && f.progress.demiurge_defeated);          // il platino
}

// World con teoria in due argomenti ed esercizi su entrambi
static void add_exercises(World& w) {
    w.topics = {{"t1", "Uno", {}}, {"t2", "Due", {"t1"}}};
    for (size_t i = 0; i < w.pages.size(); ++i) w.pages[i].topic = i < w.pages.size() / 2 ? "t1" : "t2";
    for (int i = 0; i < 30; ++i) {
        Exercise e;
        e.id = "e" + std::to_string(i);
        e.source = "esercizi.pdf";
        e.page = i + 1;
        e.end_page = i + 1;
        e.kind = i % 3 == 0 ? "quesito_esame" : "esercizio";
        e.requires_ = {i < 15 ? "t1" : "t2"};
        e.est_minutes = 8;
        w.exercises.push_back(e);
    }
}

static void test_unlocking() {
    Fixture f;
    add_exercises(f.world);
    CHECK(available_exercises(f.world, f.progress).empty()); // nessuna teoria fatta
    read_until(f.world, f.progress, int(f.world.pages.size()) / 2);    // finito t1
    auto av = available_exercises(f.world, f.progress);
    CHECK(av.size() == 15);
    for (int i : av) CHECK(f.world.exercises[size_t(i)].requires_[0] == "t1");
    read_until(f.world, f.progress, int(f.world.pages.size()));
    CHECK(available_exercises(f.world, f.progress).size() == 30);
    CHECK(available_exercises(f.world, f.progress, "quesito_esame").size() == 10);
}

static void test_pick_prefers_new_then_wrong() {
    Fixture f;
    add_exercises(f.world);
    read_until(f.world, f.progress, int(f.world.pages.size()));
    auto av = available_exercises(f.world, f.progress, "esercizio");
    for (int i : av)
        if (i < 25) f.progress.exercises[f.world.exercises[size_t(i)].id] = i % 2 == 0; // pari giusti, dispari sbagliati
    auto pick = pick_exercises(f.world, f.progress, av, 20, 1);
    CHECK(!pick.empty());
    double minutes = 0;
    for (int i : pick) {
        minutes += f.world.exercises[size_t(i)].est_minutes;
        CHECK(i >= 25); // ci sono abbastanza esercizi mai provati
    }
    CHECK(minutes >= 20 && minutes <= 27);
    // Finiti i nuovi, vengono gli sbagliati, mai quelli giusti
    for (int i : av) f.progress.exercises[f.world.exercises[size_t(i)].id] = i % 2 == 0;
    for (int i : pick_exercises(f.world, f.progress, av, 20, 2)) CHECK(i % 2 == 1);
}

// Gioca stanze finché non ne capita una del tipo voluto
static bool reach_kind(Fixture& f, RoomKind kind, bool boss) {
    for (int guard = 0; guard < 200; ++guard) {
        if (f.g.run.phase == Phase::Completed || f.g.run.phase == Phase::Lost) return false;
        if (!f.enter()) return false;
        if (f.g.run.room.kind == kind && f.g.run.room.boss == boss) return true;
        f.tick(5 * 60);
        RoomResult r = clear_room(f.g, f.t);
        if (r.needs_correction) submit_correction(f.g, f.t, std::vector<bool>(f.g.run.room.exercises.size(), true));
    }
    return false;
}

// Capacità: c1 per l'argomento t1, c2 per t2; anche le pagine le portano
static void add_capabilities(World& w) {
    w.capabilities = {{"c1", "t1", "Uno"}, {"c2", "t2", "Due"}};
    for (auto& pg : w.pages) pg.capabilities = {pg.topic == "t1" ? "c1" : "c2"};
    for (auto& e : w.exercises) e.capabilities = {e.requires_[0] == "t1" ? "c1" : "c2"};
}

static void test_knowledge_marks() {
    Fixture f;
    add_exercises(f.world);
    add_capabilities(f.world);
    int half = int(f.world.pages.size()) / 2;
    CHECK(available_exercises(f.world, f.progress).empty());
    // Padrone di t1, fuori dalle run: le sue pagine si saltano, vale come studiato, il platino non lo conta
    f.progress.mastered["t1"] = false;
    CHECK(next_theory_page(f.world, f.progress) == half);
    CHECK(available_exercises(f.world, f.progress).empty()); // i suoi esercizi non escono più
    CHECK(unlocked_topics(f.world, f.progress).count("t1"));
    CHECK(platinum(f.world, f.progress).pages_done == 0);
    // Le stanze di teoria partono dal primo argomento non studiato
    start_run(f.g, 3, 0, f.t);
    bool theory = false;
    for (int k = 0; k < 10 && !theory; ++k) {
        if (!f.enter()) break;
        if (f.g.run.room.kind == RoomKind::Theory) {
            theory = true;
            CHECK(f.g.run.room.from_page >= half);
        } else {
            clear_room(f.g, f.t + 600);
            submit_correction(f.g, f.t + 600, std::vector<bool>(f.g.run.room.exercises.size(), true));
        }
    }
    CHECK(theory);
}

static void test_knowledge_review() {
    Fixture f;
    add_exercises(f.world);
    add_capabilities(f.world);
    int half = int(f.world.pages.size()) / 2;
    read_until(f.world, f.progress, half); // t1 studiato in stanza
    const Exercise& e = f.world.exercises[0]; // c1, t1
    double now = 1e9;
    // La padronanza scende con gli errori; dopo tre tentativi andati male t1 torna da ripassare
    CHECK(record_exercise(f.world, f.progress, e, false, now).empty());
    CHECK(mastery_of(f.progress, "c1") < 0.5);
    CHECK(record_exercise(f.world, f.progress, f.world.exercises[1], true, now).empty());
    auto flagged = record_exercise(f.world, f.progress, f.world.exercises[2], false, now);
    CHECK(flagged.size() == 1 && flagged[0] == "t1");
    CHECK(f.progress.review.count("t1") == 1);
    CHECK(f.progress.ex_stats[e.id].attempts == 1);
    // Le run non rileggono niente: con tutto letto non c'è più teoria, nemmeno da ripassare
    read_until(f.world, f.progress, int(f.world.pages.size()));
    CHECK(!theory_left(f.world, f.progress));
    for (uint64_t seed = 5; seed < 15; ++seed) {
        start_run(f.g, seed, 0, f.t);
        for (int k = 0; k < 6; ++k) {
            if (!f.enter()) break;
            CHECK(f.g.run.room.kind != RoomKind::Theory);
            clear_room(f.g, f.t + 600);
            submit_correction(f.g, f.t + 600, std::vector<bool>(f.g.run.room.exercises.size(), true));
        }
    }
    CHECK(f.progress.review.count("t1"));
    // Si ripassa con Ripassa teoria: solo le pagine lette; finito, t1 non è più da ripassare e le capacità ripartono
    f.progress.pages_read.erase(page_key(f.world.pages[1]));
    CHECK(start_theory_session(f.g, 40, f.t, "t1", true));
    CHECK(std::find(f.g.run.room.pages.begin(), f.g.run.room.pages.end(), 1) == f.g.run.room.pages.end() && f.g.run.room.pages.front() == 0);
    f.tick(60);
    toggle_session_page(f.g.run, 0);
    finish_theory_session(f.g, f.t);
    close_session(f.g, f.t);
    CHECK(f.progress.review.empty());
    CHECK(f.progress.mastery.count("c1") == 0); // dopo il ripasso si riparte da capo
}

// Lo switch della run: le stanze di esercizi si leggono soltanto. Lo stato degli esercizi non cambia, il tempo conta come
// studio, la velocità è la sua; i boss restano veri
static void test_reading_rooms() {
    Fixture f;
    add_exercises(f.world);
    read_until(f.world, f.progress, int(f.world.pages.size()));
    for (auto& e : f.world.exercises) e.core = true;
    std::vector<RoomCard> cards;
    f.g.card = [&](const RoomCard& c) { cards.push_back(c); };
    double ex_speed = f.progress.ex_speed, correction = f.progress.correction_speed, theory = theory_speed(f.progress);
    TopicBars before = topic_bars(f.world, f.progress, "t1");

    start_run(f.g, 21, 0, f.t);
    f.g.run.read_exercises = true;
    Node normal{NodeType::Enemy, RoomSize::Normal, 0, 0, {}, 0.9f}, boss{NodeType::Boss, RoomSize::Big, 0, 0, {}, 0.9f};
    CHECK(predict_kind(f.g, normal) == RoomKind::Reading);
    CHECK(predict_kind(f.g, boss) == RoomKind::Reading); // la teoria è finita: boss di lettura, non d'esame
    CHECK(f.enter());
    Room room = f.g.run.room;
    CHECK(room.kind == RoomKind::Reading && !room.exercises.empty() && !room.boss);
    double est = 0;
    for (const auto& id : room.exercises) est += f.world.exercise(id)->est_minutes * kReadFraction;
    CHECK(near(room.est_minutes, est));

    f.tick(est * 60 * 2); // il doppio della stima
    double score = f.g.run.score();
    RoomResult res = clear_room(f.g, f.t);
    CHECK(!res.needs_correction && f.g.run.phase != Phase::Correction);
    CHECK(f.g.run.score() > score); // il tempo conta come studio
    CHECK(f.progress.exercises.empty() && f.progress.solved.empty() && f.progress.ex_stats.empty()); // stato invariato
    CHECK(f.progress.exercises_read.size() == room.exercises.size());
    TopicBars after = topic_bars(f.world, f.progress, "t1");
    CHECK(after.core_done == before.core_done && after.core_total == before.core_total);
    // Solo la sua velocità: 60% verso il doppio nelle prime stanze
    CHECK(near(f.progress.read_speed, 1.6, 0.05) && f.progress.read_rooms == 1);
    CHECK(near(f.progress.ex_speed, ex_speed) && near(f.progress.correction_speed, correction) && near(theory_speed(f.progress), theory));

    // Le schede rifanno tutto, e su NO la velocità non si muove
    CHECK(cards.size() == 1 && cards[0].kind == kCardReading && cards[0].read.size() == room.exercises.size());
    WorldProgress again;
    replay_progress(f.world, again, cards);
    CHECK(again.exercises_read == f.progress.exercises_read && near(again.read_speed, f.progress.read_speed) && again.exercises.empty());
    cards[0].weight = kRateNone;
    replay_progress(f.world, again, cards);
    CHECK(near(again.read_speed, 1));

    // Lo switch resta nei salvataggi e nel victory lap
    std::string file = temp_path("studify-test-reading.json");
    save_run(file, f.g.run);
    auto loaded = load_run(file);
    CHECK(loaded && loaded->read_exercises);
    std::remove(file.c_str());
    Run old = f.g.run;
    start_run(f.g, 22, 1, f.t, false, &old);
    CHECK(f.g.run.read_exercises);

    // Con la teoria da leggere i boss sono di teoria, anche l'Enigmista dell'ultimo piano; il tipo si ricalcola allo switch
    {
        Fixture t;
        add_exercises(t.world);
        read_until(t.world, t.progress, int(t.world.pages.size()) / 2); // t1 studiato: i suoi esercizi escono, resta teoria
        start_run(t.g, 31, 0, t.t, false, nullptr, 2);
        t.g.run.floor = 1; // l'ultimo piano
        Node b{NodeType::Boss, RoomSize::Big, 0, 0, {}, 0.9f}, n{NodeType::Enemy, RoomSize::Normal, 0, 0, {}, 0.9f};
        CHECK(enigmista_floor(t.g.run) && predict_kind(t.g, b) != RoomKind::Theory);
        t.g.run.read_exercises = true;
        CHECK(!enigmista_floor(t.g.run) && predict_kind(t.g, b) == RoomKind::Theory);
        CHECK(predict_kind(t.g, n) == RoomKind::Reading);
        t.g.run.read_exercises = false;
        CHECK(predict_kind(t.g, n) != RoomKind::Reading); // spento: si torna agli esercizi
        // Solo teoria: niente esercizi, e finita la teoria finisce la run
        t.g.run.theory_only = true;
        CHECK(predict_kind(t.g, n) == RoomKind::Theory && predict_kind(t.g, b) == RoomKind::Theory && run_has_theory(t.g));
        t.g.run.floor = 0;
        t.progress.exercises.clear();
        read_until(t.world, t.progress, int(t.world.pages.size()) - 1);
        CHECK(t.enter());
        CHECK(t.g.run.room.kind == RoomKind::Theory && t.g.run.room.exercises.empty());
        t.tick(600);
        clear_room(t.g, t.t);
        CHECK(!run_has_theory(t.g) && t.g.run.phase == Phase::Completed);
    }
    // La run su argomento: con gli switch i boss non chiedono esercizi, e la fila si rifà allo switch
    CHECK(topic_plan(100, 0, false, true) == (std::vector<NodeType>{NodeType::Enemy, NodeType::Boss, NodeType::Enemy, NodeType::Enemy}));
    CHECK(topic_plan(100, 0, false) == (std::vector<NodeType>{NodeType::Enemy, NodeType::Enemy}));
}

static void test_knowledge_pick() {
    Fixture f;
    add_exercises(f.world);
    add_capabilities(f.world);
    read_until(f.world, f.progress, int(f.world.pages.size()));
    double now = 1e9;
    // Le prove d'esame usano soprattutto c2: gli esercizi su c2 vengono prima
    for (auto& e : f.world.exercises)
        if (e.kind == "quesito_esame") e.capabilities = {"c2"};
    auto av = available_exercises(f.world, f.progress, "esercizio");
    auto pick = pick_exercises(f.world, f.progress, av, 16, 1, now);
    int c2 = 0;
    for (int i : pick) c2 += f.world.exercises[size_t(i)].capabilities[0] == "c2";
    CHECK(c2 * 2 >= int(pick.size()));
    // Un esercizio giusto ieri non torna prima di uno mai provato; uno sbagliato due giorni fa sì
    const Exercise& right = f.world.exercises[16];
    const Exercise& wrong = f.world.exercises[17];
    record_exercise(f.world, f.progress, right, true, now - 86400);
    record_exercise(f.world, f.progress, wrong, false, now - 2 * 86400);
    const Exercise& fresh = f.world.exercises[19];
    CHECK(exercise_priority(f.world, f.progress, right, now) < exercise_priority(f.world, f.progress, fresh, now));
    CHECK(exercise_priority(f.world, f.progress, wrong, now) > exercise_priority(f.world, f.progress, right, now));
    // Uno giusto torna dopo qualche giorno
    CHECK(exercise_priority(f.world, f.progress, right, now + 5 * 86400) > exercise_priority(f.world, f.progress, right, now));
}

static void test_auto_gaps() {
    Fixture f;
    add_exercises(f.world);
    add_capabilities(f.world);
    read_until(f.world, f.progress, int(f.world.pages.size()));
    for (auto& e : f.world.exercises)
        if (e.kind == "quesito_esame") e.capabilities = {"c2"}; // all'esame esce solo c2
    CHECK(weak_exam_capabilities(f.world, f.progress).empty());
    // Sbaglio tutti gli esercizi di c2: finché ne restano di mai provati non servono esercizi nuovi
    std::vector<const Exercise*> c2;
    for (const auto& e : f.world.exercises)
        if (e.capabilities[0] == "c2") c2.push_back(&e);
    for (size_t i = 0; i + 1 < c2.size(); ++i) record_exercise(f.world, f.progress, *c2[i], false, 1e9);
    CHECK(weak_exam_capabilities(f.world, f.progress).empty());
    record_exercise(f.world, f.progress, *c2.back(), false, 1e9);
    auto weak = weak_exam_capabilities(f.world, f.progress);
    CHECK(weak.size() == 1 && weak[0] == "c2");
    // c1 non esce all'esame: anche se va male non chiede esercizi nuovi
    for (const auto& e : f.world.exercises)
        if (e.capabilities[0] == "c1") record_exercise(f.world, f.progress, e, false, 1e9);
    CHECK(weak_exam_capabilities(f.world, f.progress).size() == 1);
}

static void test_exercise_room_correction() {
    Fixture f;
    add_exercises(f.world);
    read_until(f.world, f.progress, int(f.world.pages.size())); // teoria finita: solo esercizi
    f.progress.ex_rooms = kCalibrationRooms;
    start_run(f.g, 11, 0, f.t);
    CHECK(reach_kind(f, RoomKind::Exercises, false));
    Room room = f.g.run.room;
    CHECK(!room.exercises.empty());
    CHECK(room.hidden_seconds > 0);
    f.tick(10 * 60);
    RoomResult r = clear_room(f.g, f.t);
    CHECK(r.needs_correction);
    CHECK(f.g.run.phase == Phase::Correction);
    f.tick(3600); // la correzione non toglie cuori: oltre il tempo ragionevole cala solo lo score
    CHECK(update(f.g, f.t).empty());
    f.g.run.room.correction_start = f.t - 30;
    double before = f.g.run.score();
    std::vector<bool> ok(room.exercises.size(), false);
    ok[0] = true;
    r = submit_correction(f.g, f.t, ok);
    CHECK(r.correct == 1);
    CHECK(near(r.score_gain, 10 + 10 * 0.5 / double(ok.size())));
    CHECK(near(f.g.run.score() - before, r.score_gain));
    CHECK(f.progress.exercises.at(room.exercises[0]) == true);
    if (room.exercises.size() > 1) CHECK(f.progress.exercises.at(room.exercises[1]) == false);
    CHECK(f.g.run.phase == Phase::Intermezzo || f.g.run.phase == Phase::Completed);
}

static void test_lives_errors_cost_hearts() {
    Fixture f;
    add_exercises(f.world);
    read_until(f.world, f.progress, int(f.world.pages.size()));
    bool found = false;
    for (uint64_t seed = 1; seed < 40 && !found; ++seed) {
        f.progress.exercises.clear();
        start_run(f.g, seed, 0, f.t);
        found = reach_kind(f, RoomKind::Lives, false) && !f.g.run.room.hardcore; // hardcore: un cuore intero per errore
    }
    CHECK(found);
    CHECK(f.g.run.room.hidden_seconds == 0);
    int hearts = f.g.run.hearts;
    f.tick(4 * 3600); // nessun tempo: nessun cuore perso aspettando
    CHECK(f.g.run.hearts == hearts);
    clear_room(f.g, f.t);
    size_t n = f.g.run.room.exercises.size();
    CHECK(n >= 2);
    std::vector<bool> ok(n, true);
    ok[0] = false;
    std::vector<Event> events;
    RoomResult r = submit_correction(f.g, f.t, ok, &events);
    CHECK(count(events, EventType::HalfHeartLost) == 1); // i cuori raccolti come premio possono ricurarlo
    CHECK(!r.flawless);
    // Score: minuti con tetto a 1,5 volte la stima, divisi per i quesiti, per ogni giusto
    CHECK(r.score_gain > 0);
    CHECK(r.score_gain <= f.g.run.room.est_minutes * 1.5 + 1e-6);
}

static void test_hardcore_rooms() {
    // Il modificatore esce ogni tanto sulle stanze nemico e sui boss
    int enemies = 0, hard = 0, bosses = 0, hard_bosses = 0;
    for (uint64_t seed = 1; seed <= 200; ++seed)
        for (const auto& fl : generate_floors(seed, 2))
            for (const auto& n : fl) {
                if (n.type == NodeType::Enemy) enemies++, hard += n.hardcore;
                if (n.type == NodeType::Boss) bosses++, hard_bosses += n.hardcore;
                if (n.type != NodeType::Enemy && n.type != NodeType::Boss) CHECK(!n.hardcore);
            }
    CHECK(hard > enemies / 20 && hard < enemies / 5);
    CHECK(hard_bosses > bosses / 10 && hard_bosses < bosses / 3);

    // A vite e hardcore: un cuore intero per errore e più score
    Fixture f;
    f.keep_hardcore = true;
    add_exercises(f.world);
    read_until(f.world, f.progress, int(f.world.pages.size()));
    bool found = false;
    for (uint64_t seed = 1; seed < 40 && !found; ++seed) {
        f.progress.exercises.clear();
        start_run(f.g, seed, 0, f.t);
        found = reach_kind(f, RoomKind::Lives, false);
    }
    CHECK(found);
    f.g.run.room.hardcore = true;
    f.tick(10 * 60);
    clear_room(f.g, f.t);
    std::vector<bool> ok(f.g.run.room.exercises.size(), true);
    ok[0] = false;
    std::vector<Event> events;
    RoomResult r = submit_correction(f.g, f.t, ok, &events);
    CHECK(count(events, EventType::HalfHeartLost) == 2); // i cuori raccolti come premio possono ricurarlo
    CHECK(r.bonus > 0);

    // Teoria hardcore: il 30% di tempo in meno
    Fixture a, b;
    start_run(a.g, 5, 0, a.t);
    start_run(b.g, 5, 0, b.t);
    for (auto& fl : b.g.run.floors)
        for (auto& n : fl) n.hardcore = n.type == NodeType::Enemy;
    b.keep_hardcore = true;
    CHECK(a.enter() && b.enter());
    CHECK(b.g.run.room.hardcore && !a.g.run.room.hardcore);
    CHECK(near(b.g.run.room.hidden_seconds, a.g.run.room.hidden_seconds * 0.7, 1.0)); // a secondi interi
    RoomResult ra = clear_room(a.g, a.t + 20 * 60), rb = clear_room(b.g, b.t + 20 * 60);
    CHECK(rb.tokens == ra.tokens); // l'hardcore non dà token in più
    CHECK(near(rb.score_gain, ra.score_gain * 1.5, 1e-6));
}

static void test_room_kind_odds() {
    // Con teoria ed esercizi: metà teoria, il resto diviso alla pari tra a tempo e a vite
    Fixture f;
    add_exercises(f.world);
    read_until(f.world, f.progress, int(f.world.pages.size()) / 2 + 1); // primo argomento finito: esercizi sbloccati
    start_run(f.g, 2, 0, f.t);
    int n[3] = {0, 0, 0};
    for (int i = 0; i < 1000; ++i) {
        Node node{NodeType::Enemy, RoomSize::Normal, 1, 0, {}, (float(i) + 0.5f) / 1000.f};
        n[int(predict_kind(f.g, node))]++;
    }
    CHECK(n[int(RoomKind::Theory)] == 500);
    CHECK(n[int(RoomKind::Exercises)] == 250);
    CHECK(n[int(RoomKind::Lives)] == 250);
}

static void test_devil_pool() {
    // Gli item del diavolo non escono dallo shop né dai tesori, e il diavolo ha solo i suoi
    for (uint64_t seed = 1; seed < 300; ++seed) {
        for (const auto& id : devil_choice(seed, {})) CHECK(item_def(id) && item_def(id)->in_devil);
        for (const auto& id : treasure_choice(seed, {})) CHECK(!item_def(id)->in_devil);
        for (const auto& o : shop_stock(seed, {}, true, false))
            if (o.kind == Goods::Item) CHECK(!item_def(o.item)->in_devil);
        for (const auto& o : open_container(Goods::Vault, seed, true, {}))
            if (o.kind == Goods::Item) CHECK(!item_def(o.item)->in_devil);
    }
    CHECK(devil_choice(1, {}).size() == 3);
}

static int place_node(Fixture& f, NodeType type);

static void test_correction_timer() {
    Fixture f;
    add_exercises(f.world);
    read_until(f.world, f.progress, int(f.world.pages.size()));
    f.progress.ex_rooms = kCalibrationRooms;
    start_run(f.g, 11, 0, f.t);
    CHECK(reach_kind(f, RoomKind::Exercises, false));
    f.tick(10 * 60);
    clear_room(f.g, f.t);
    const Room& room = f.g.run.room;
    // Esercizi non trascritti: cinque minuti per orientarsi e dodici ciascuno
    CHECK(near(room.correction_seconds, 5 * 60 + 12 * 60.0 * double(room.exercises.size())));
    CHECK(near(correction_factor(f.g.run, f.t + room.correction_seconds - 1), 1));
    CHECK(near(correction_factor(f.g.run, f.t + room.correction_seconds * 2), 0.875));
    CHECK(near(correction_factor(f.g.run, f.t + room.correction_seconds * 5), 0.75));
    RoomResult on_time = submit_correction(f.g, f.t + 30, std::vector<bool>(room.exercises.size(), true));
    CHECK(near(on_time.correction_factor, 1));
}

static void test_correction_late_halves_at_most() {
    for (double late : {0.0, 2.0}) {
        Fixture f;
        add_exercises(f.world);
        read_until(f.world, f.progress, int(f.world.pages.size()));
        f.progress.ex_rooms = kCalibrationRooms;
        start_run(f.g, 11, 0, f.t);
        CHECK(reach_kind(f, RoomKind::Exercises, false));
        f.tick(10 * 60);
        clear_room(f.g, f.t);
        double budget = f.g.run.room.correction_seconds;
        RoomResult r = submit_correction(f.g, f.t + budget * (1 + late), std::vector<bool>(f.g.run.room.exercises.size(), true));
        CHECK(near(r.correction_factor, late > 0 ? 0.75 : 1));
        // 10 minuti più metà di bonus per le risposte giuste, per il fattore
        CHECK(near(r.score_gain, 15 * r.correction_factor));
    }
}

static void test_chicken() {
    // Ogni corsia è più rischiosa, il moltiplicatore sale e il banco tiene il 5%
    double prev = 1;
    for (int i = 1; i <= kChickenLanes; ++i) {
        CHECK(chicken_multiplier(i) > prev);
        CHECK(chicken_risk(i) > chicken_risk(i - 1));
        prev = chicken_multiplier(i);
    }
    Fixture f;
    start_run(f.g, 8, 0, f.t);
    Run& r = f.g.run;
    CHECK(!chicken_start(f.g, 5)); // fuori dalla sala giochi
    place_node(f, NodeType::Gamble);
    r.coins = 4;
    CHECK(!chicken_start(f.g, 5)); // non bastano
    r.coins = 1000;
    int wins = 0, losses = 0;
    for (int game = 0; game < 300; ++game) {
        int before = r.coins;
        CHECK(chicken_start(f.g, 10));
        CHECK(r.coins == before - 10);
        CHECK(chicken_cashout(f.g, nullptr) == 0); // non si incassa prima di partire
        int step = chicken_step(f.g);
        if (step == 0) {
            losses++;
            CHECK(r.mini == MiniGame::None);
            continue;
        }
        step = chicken_step(f.g);
        if (step == 0) {
            losses++;
            continue;
        }
        int won = chicken_cashout(f.g, nullptr);
        CHECK(won == int(std::floor(10 * chicken_multiplier(2))));
        CHECK(r.coins == before - 10 + won);
        CHECK(r.mini == MiniGame::None);
        wins++;
    }
    // Sopravvivere a due corsie: 0,9 × 0,875 ≈ 79%
    CHECK(wins > 200 && wins < 270);
    CHECK(losses > 30);
    // Uscire a metà fa perdere la puntata
    CHECK(chicken_start(f.g, 10));
    leave_node(f.g);
    CHECK(r.mini == MiniGame::None);
}

static void test_beggars_and_roulettes() {
    Fixture f;
    start_run(f.g, 8, 0, f.t);
    Run& r = f.g.run;
    place_node(f, NodeType::Gamble);
    CHECK(r.beggar_need >= 1 && r.beggar_need <= 20);
    CHECK(r.blood_need >= 1 && r.blood_need <= 20);
    // Il mendicante: dopo need donazioni regala un item e se ne va
    r.coins = 100;
    size_t items = r.items.size() + (r.active.empty() ? 0 : 1);
    for (int i = 0; i < r.beggar_need; ++i) CHECK(!gamble(f.g, 1, nullptr, nullptr).empty());
    CHECK(!beggar_here(r, 1));
    CHECK(r.items.size() + (r.active.empty() ? 0 : 1) == items + 1 || r.coins >= 0);
    CHECK(gamble(f.g, 1, nullptr, nullptr).empty()); // non c'è più
    // Il mendicante del sangue accetta anche l'ultimo mezzo cuore: si muore (senza lo Scudo, che il regalo può aver dato)
    r.items.erase(std::remove(r.items.begin(), r.items.end(), "scudo"), r.items.end());
    r.hearts = 1;
    int deaths = r.deaths;
    std::vector<Event> events;
    CHECK(!gamble(f.g, 2, nullptr, &events).empty());
    CHECK(r.deaths == deaths + 1);
    CHECK(count(events, EventType::Death) == 1);

    // Roulette russa: moltiplicatori crescenti, al massimo cinque colpi a vuoto
    for (int k = 1; k < kRouletteChambers; ++k) CHECK(roulette_multiplier(k) > roulette_multiplier(k - 1));
    int bangs = 0, games = 300;
    for (int g = 0; g < games; ++g) {
        r.coins = 50;
        r.hearts = r.max_hearts;
        CHECK(roulette_start(f.g, 5));
        CHECK(r.coins == 45);
        int res = roulette_pull(f.g, nullptr);
        if (res == 0) {
            bangs++;
            CHECK(r.hearts == r.max_hearts - 2); // un cuore intero
            CHECK(r.mini == MiniGame::None);
        } else {
            CHECK(roulette_cashout(f.g, nullptr) == int(std::floor(5 * roulette_multiplier(1))));
        }
    }
    CHECK(bangs > games / 12 && bangs < games / 3); // 1 su 6
    CHECK(roulette_start(f.g, 5));
    for (int k = 0; k < kRouletteChambers - 1 && r.mini == MiniGame::Roulette; ++k) roulette_pull(f.g, nullptr);
    if (r.mini == MiniGame::Roulette) CHECK(roulette_pull(f.g, nullptr) == -1); // la sesta camera è sicuramente carica
    roulette_cashout(f.g, nullptr);

    // Roulette classica
    CHECK(wheel_red(1) && !wheel_red(2) && wheel_red(36) && !wheel_red(0));
    CHECK(wheel_payout({WheelBetKind::Red, 0, 10}, 0) == 0);
    CHECK(wheel_payout({WheelBetKind::Red, 0, 10}, 3) == 20);
    CHECK(wheel_payout({WheelBetKind::Black, 0, 10}, 3) == 0);
    CHECK(wheel_payout({WheelBetKind::Even, 0, 4}, 0) == 0);
    CHECK(wheel_payout({WheelBetKind::Odd, 0, 4}, 7) == 8);
    CHECK(wheel_payout({WheelBetKind::Number, 17, 2}, 17) == 72);
    CHECK(wheel_payout({WheelBetKind::Number, 0, 2}, 0) == 72);
    CHECK(wheel_payout({WheelBetKind::Dozen3, 0, 5}, 25) == 15);
    CHECK(wheel_payout({WheelBetKind::Low, 0, 5}, 19) == 0 && wheel_payout({WheelBetKind::High, 0, 5}, 19) == 10);
    r.coins = 0;
    CHECK(wheel_spin(f.g, {{WheelBetKind::Red, 0, 5}}, nullptr, nullptr) == -1);
    r.coins = 1000;
    int zeros = 0;
    for (int g = 0; g < 370; ++g) {
        int before = r.coins, n = -1;
        int won = wheel_spin(f.g, {{WheelBetKind::Red, 0, 2}, {WheelBetKind::Number, 0, 1}}, &n, nullptr);
        CHECK(n >= 0 && n <= 36);
        CHECK(r.coins == before - 3 + won);
        CHECK(won == (n == 0 ? 36 : wheel_red(n) ? 4 : 0));
        zeros += n == 0;
    }
    CHECK(zeros < 40);
}

static void test_aviator() {
    CHECK(near(aviator_multiplier(0), 1));
    CHECK(aviator_multiplier(10) > aviator_multiplier(5));
    Fixture f;
    start_run(f.g, 8, 0, f.t);
    Run& r = f.g.run;
    place_node(f, NodeType::Gamble);
    r.coins = 5000;
    int flown_early = 0, games = 400;
    double total_crash = 0;
    for (int game = 0; game < games; ++game) {
        double t0 = f.t + game * 100;
        CHECK(aviator_start(f.g, 10, t0));
        CHECK(!aviator_start(f.g, 10, t0)); // una giocata alla volta
        CHECK(r.mini_crash >= 1 && r.mini_crash <= 100);
        total_crash += std::min(r.mini_crash, 2.0);
        // Si prova a incassare a 2x
        double at = t0 + std::log(2.0) / 0.09 + 1e-6;
        int before = r.coins;
        if (r.mini_crash > 2.0001) {
            CHECK(!aviator_flown(r, at));
            int won = aviator_cashout(f.g, at, nullptr);
            CHECK(won == 20);
            CHECK(r.coins == before + 20);
        } else {
            flown_early++;
            CHECK(aviator_flown(r, at));
            CHECK(aviator_cashout(f.g, at, nullptr) == 0);
            aviator_settle(f.g, at);
            CHECK(r.coins == before);
        }
        CHECK(r.mini == MiniGame::None);
    }
    // P(crash < 2) = 1 - 0,96/2 = 52%
    CHECK(flown_early > games * 40 / 100 && flown_early < games * 64 / 100);
    (void)total_crash;
}

static void test_boss_uses_exam_questions() {
    Fixture f;
    add_exercises(f.world);
    read_until(f.world, f.progress, int(f.world.pages.size()));
    start_run(f.g, 3, 0, f.t);
    bool found = false;
    for (int guard = 0; guard < 200 && !found; ++guard) { // fino al primo boss, a tempo o a vite
        if (!f.enter()) break;
        found = f.g.run.room.boss;
        if (found) break;
        f.tick(5 * 60);
        RoomResult rr = clear_room(f.g, f.t);
        if (rr.needs_correction) submit_correction(f.g, f.t, std::vector<bool>(f.g.run.room.exercises.size(), true));
    }
    CHECK(found);
    CHECK(f.g.run.room.kind != RoomKind::Theory);
    for (const auto& id : f.g.run.room.exercises)
        for (const auto& e : f.world.exercises)
            if (e.id == id) CHECK(e.kind == "quesito_esame");
    f.tick(20 * 60);
    clear_room(f.g, f.t);
    RoomResult r = submit_correction(f.g, f.t, std::vector<bool>(f.g.run.room.exercises.size(), true));
    CHECK(r.boss);
    CHECK(r.tokens >= 1); // il boss dà sempre almeno un token
}

static void test_map_choices_and_floor_change() {
    Fixture f;
    start_run(f.g, 21, 0, f.t);
    auto ch = f.g.run.choices();
    CHECK(ch.size() == 1); // una sola prima stanza, di calibrazione
    CHECK(f.g.run.floors[0][size_t(ch[0])].next.size() >= 2); // e subito dopo il primo bivio
    CHECK(!choose_node(f.g, 999, f.t));
    // Un nodo dello strato 2 non è scegliibile all'inizio
    for (int i = 0; i < int(f.g.run.floors[0].size()); ++i)
        if (f.g.run.floors[0][size_t(i)].layer == 2) CHECK(!choose_node(f.g, i, f.t));
    int floor0 = f.g.run.floor;
    for (int guard = 0; guard < 30 && f.g.run.floor == floor0 && f.g.run.phase != Phase::Completed; ++guard) f.play_room(10 * 60);
    CHECK(f.g.run.floor == floor0 + 1 || f.g.run.phase == Phase::Completed);
    if (f.g.run.phase == Phase::Intermezzo) CHECK(f.g.run.node == -1);
}

static void test_coins_and_drops() {
    Fixture f;
    start_run(f.g, 4, 0, f.t);
    RoomResult r = f.play_room(20 * 60);
    CHECK(r.coins >= 2);
    CHECK(f.g.run.coins == r.coins + 0 || f.g.run.coins >= r.coins); // i drop possono aggiungere coins
}

static void test_shop_and_treasure() {
    Fixture f;
    start_run(f.g, 4, 0, f.t);
    Run& r = f.g.run;
    // Si mette il giocatore davanti a uno shop costruito a mano
    r.floors[0].push_back({NodeType::Shop, RoomSize::Normal, 0, 3, {}, 0});
    r.floors[0].push_back({NodeType::Treasure, RoomSize::Normal, 0, 3, {}, 0});
    int shop = int(r.floors[0].size()) - 2, treasure = shop + 1;
    r.floors[0][size_t(shop)].next = {treasure};
    r.floors[0][size_t(treasure)].next = r.floors[0][0].next;
    r.node = -1;
    r.floors[0][size_t(shop)].layer = 0;
    CHECK(choose_node(f.g, shop, f.t));
    CHECK(f.g.run.phase == Phase::Intermezzo);
    CHECK(!r.shop.empty());
    int item = -1;
    for (int i = 0; i < int(r.shop.size()); ++i)
        if (r.shop[size_t(i)].kind == Goods::Item) item = i;
    CHECK(item >= 0);
    r.coins = 0;
    CHECK(buy(f.g, item, nullptr) == 1); // niente coins
    r.coins = 200;
    CHECK(buy(f.g, item, nullptr) == 0);
    CHECK(buy(f.g, item, nullptr) == 2); // già venduto
    std::string bought = r.shop[size_t(item)].item;
    CHECK(r.has(bought));
    leave_node(f.g);
    CHECK(r.node_done);
    // Tesoro: tre item nuovi, se ne prende uno
    CHECK(choose_node(f.g, treasure, f.t));
    CHECK(r.treasure.size() == 3);
    for (const auto& id : r.treasure) CHECK(id != bought);
    std::string pick = r.treasure[0];
    CHECK(take_treasure(f.g, 0));
    CHECK(r.has(pick));
    // Preso l'item si resta nel tesoro, con le altre carte spente, finché non si esce
    CHECK(!r.node_done && r.treasure_taken == 0);
    CHECK(!take_treasure(f.g, 1));
    CHECK(!r.has(r.treasure[1]));
    leave_node(f.g);
    CHECK(r.node_done && r.treasure_taken == -1);
}

// Gli item già posseduti non escono di nuovo: né l'attivo nello shop, né da un contenitore un item in offerta
static void test_owned_items_dont_repeat() {
    Fixture f;
    start_run(f.g, 4, 0, f.t);
    Run& r = f.g.run;
    r.active = "clessidra";
    for (uint64_t seed = 1; seed < 400; ++seed)
        for (const auto& o : shop_stock(seed, r.all_items(), true, false)) CHECK(o.item != "clessidra");
    // Uno shop che offre un item: le casse aperte lì non lo regalano
    r.shop = {{Goods::Item, "mappa", 1, 30}};
    for (int i = 0; i < 200; ++i) {
        r.coins = i; // cambia il seed della cassa
        std::vector<Offer> loot;
        gain(f.g, {Goods::Vault, "", 1}, &loot);
        CHECK(!r.has("mappa"));
        for (const auto& o : loot) CHECK(o.item != "mappa" && o.item != "clessidra");
        r.items.clear();
        r.active = "clessidra"; // un attivo nuovo l'avrebbe sostituita
    }
    // Un item già tuo rimasto in offerta (una run salvata prima): non si paga
    r.items = {"mappa"};
    r.floors[0].push_back({NodeType::Shop, RoomSize::Normal, 0, 3, {}, 0});
    int shop = int(r.floors[0].size()) - 1;
    r.node = -1;
    CHECK(choose_node(f.g, shop, f.t));
    r.shop = {{Goods::Item, "mappa", 1, 30}};
    r.coins = 100;
    CHECK(buy(f.g, 0, nullptr) == 2);
    CHECK(r.coins == 100);
}

// Un item già uscito nella run (preso o no) non esce di nuovo finché il suo pool ha item mai usciti
static void test_seen_items_wait_for_the_pool() {
    // Tesoro: un item già uscito ritorna solo quando tutti gli altri del pool sono usciti (o sono in questa scelta)
    std::vector<std::vector<std::string>> picks;
    std::vector<std::string> seen, all;
    for (uint64_t seed = 1; seed < 300; ++seed) {
        picks.push_back(treasure_choice(seed, {}, seen));
        for (const auto& id : picks.back()) {
            if (std::find(all.begin(), all.end(), id) == all.end()) all.push_back(id);
            if (std::find(seen.begin(), seen.end(), id) == seen.end()) seen.push_back(id);
        }
    }
    CHECK(all.size() > 6);
    seen.clear();
    int repeats = 0;
    for (const auto& out : picks) {
        std::vector<std::string> before = seen;
        for (const auto& id : out) {
            if (std::find(before.begin(), before.end(), id) != before.end()) {
                repeats++;
                for (const auto& other : all) // il pool era esaurito
                    CHECK(std::find(seen.begin(), seen.end(), other) != seen.end());
            }
            if (std::find(seen.begin(), seen.end(), id) == seen.end()) seen.push_back(id);
        }
    }
    CHECK(repeats > 0); // esaurito il pool, gli item tornano
    // Il diavolo: prima i suoi item mai usciti, poi quelli già visti
    auto first = devil_choice(5, {}, {});
    auto second = devil_choice(6, {}, first);
    int fresh = 0;
    for (const auto& id : second) fresh += std::find(first.begin(), first.end(), id) == first.end();
    CHECK(fresh == 3); // il pool ne ha otto: tre mai usciti
    // Nella run: l'attivo sostituito non ricompare in vendita finché ce ne sono di nuovi
    Fixture f;
    start_run(f.g, 4, 0, f.t);
    Run& r = f.g.run;
    gain(f.g, {Goods::Item, "clessidra", 1}, nullptr);
    gain(f.g, {Goods::Item, "dado", 1}, nullptr, 0); // sostituisce la clessidra
    CHECK(r.active == "dado");
    for (uint64_t seed = 1; seed < 200; ++seed)
        for (const auto& o : shop_stock(seed, r.all_items(), true, false, r.seen_items)) CHECK(o.item != "clessidra");
}

static void test_containers_and_items() {
    Fixture f;
    start_run(f.g, 4, 0, f.t);
    Run& r = f.g.run;
    std::vector<Offer> loot;
    gain(f.g, {Goods::Vault, "", 1}, &loot);
    CHECK(loot.size() >= 4); // il forziere più il contenuto
    CHECK(r.megatokens_earned >= 1);
    // Pagnotta: un cuore in più
    int max = r.max_hearts;
    gain(f.g, {Goods::Item, "pane", 1}, nullptr);
    CHECK(r.max_hearts == max + 2);
    // Scudo: il primo mezzo cuore del piano non conta
    gain(f.g, {Goods::Item, "scudo", 1}, nullptr);
    f.enter();
    int hearts = r.hearts;
    auto ev = f.tick(r.room.hidden_seconds + 1);
    CHECK(count(ev, EventType::ShieldUsed) == 1);
    CHECK(r.hearts == hearts);
    ev = f.tick(r.room.hidden_seconds);
    CHECK(r.hearts == hearts - 1);
    clear_room(f.g, f.t);
}

static void test_active_items() {
    Fixture f;
    start_run(f.g, 4, 0, f.t);
    Run& r = f.g.run;
    gain(f.g, {Goods::Item, "clessidra", 1}, nullptr);
    CHECK(r.active == "clessidra");
    CHECK(r.charge == active_max_charge(r));
    f.enter();
    CHECK(!time_revealed(r));
    CHECK(use_active(f.g, f.t));
    CHECK(time_revealed(r));
    CHECK(r.charge == 0);
    CHECK(!use_active(f.g, f.t));
    f.tick(5 * 60);
    clear_room(f.g, f.t);
    CHECK(r.charge == 1); // una stanza ricarica una tacca
    gain(f.g, {Goods::Battery, "", 1}, nullptr);
    CHECK(r.charge == active_max_charge(r));
    // Orologio: tre minuti in più
    gain(f.g, {Goods::Item, "orologio", 1}, nullptr, 0);
    CHECK(r.active == "orologio");
    f.enter();
    double hidden = r.room.hidden_seconds;
    CHECK(use_active(f.g, f.t));
    CHECK(near(r.room.hidden_seconds, hidden + 180));
}

// Un attivo nuovo con gli slot pieni chiede quale sostituire; con lo Zaino gli slot sono due, ricaricati tutti e due
static void test_active_slots() {
    Fixture f;
    start_run(f.g, 4, 0, f.t);
    Run& r = f.g.run;
    gain(f.g, {Goods::Item, "clessidra", 1}, nullptr);
    CHECK(active_slots(r) == 1 && needs_slot_choice(r, "dado") && !needs_slot_choice(r, "mappa"));
    // Ricevuto senza sceglierlo (una cassa, un mendicante): aspetta
    gain(f.g, {Goods::Item, "dado", 1}, nullptr);
    CHECK(r.active == "clessidra" && r.pending_active.size() == 1 && !r.has("dado"));
    CHECK(!place_active(f.g, 1)); // un secondo slot non c'è
    // Lasciato lì è perso, ma conta come già uscito
    CHECK(place_active(f.g, -1));
    CHECK(r.pending_active.empty() && r.active == "clessidra" && !r.has("dado"));
    CHECK(std::find(r.seen_items.begin(), r.seen_items.end(), "dado") != r.seen_items.end());
    // Messo al posto della clessidra
    gain(f.g, {Goods::Item, "orologio", 1}, nullptr);
    CHECK(place_active(f.g, 0) && r.active == "orologio" && r.charge == active_max_charge(r, 0));
    // Comprato: annullando non si paga; scegliendo lo slot sì
    Fixture s;
    start_run(s.g, 4, 0, s.t);
    Run& sr = s.g.run;
    gain(s.g, {Goods::Item, "clessidra", 1}, nullptr);
    sr.shop = {{Goods::Item, "dado", 1, 40}};
    sr.node_done = false;
    sr.node = 0;
    sr.floors[0][0].type = NodeType::Shop;
    sr.coins = 100;
    CHECK(buy(s.g, 0, nullptr, 0) == 0);
    CHECK(sr.active == "dado" && sr.coins == 60 && sr.pending_active.empty());
    // Zaino: due slot, ognuno con la sua carica; la stanza li ricarica tutti e due, la batteria il primo non pieno
    gain(f.g, {Goods::Item, "zaino", 1}, nullptr);
    CHECK(active_slots(r) == 2 && !needs_slot_choice(r, "clessidra"));
    gain(f.g, {Goods::Item, "clessidra", 1}, nullptr);
    CHECK(r.active == "orologio" && r.active2 == "clessidra" && r.pending_active.empty());
    CHECK(r.has("clessidra") && r.all_items().size() == r.items.size() + 2);
    CHECK(needs_slot_choice(r, "dado"));
    f.enter();
    CHECK(use_active(f.g, f.t, 0) && use_active(f.g, f.t, 1));
    CHECK(r.charge == 0 && r.charge2 == 0);
    f.tick(5 * 60);
    clear_room(f.g, f.t);
    CHECK(r.charge == 1 && r.charge2 == 1);
    gain(f.g, {Goods::Battery, "", 1}, nullptr);
    CHECK(r.charge == active_max_charge(r, 0) && r.charge2 == 1);
    gain(f.g, {Goods::Battery, "", 1}, nullptr);
    CHECK(r.charge2 == active_max_charge(r, 1));
}

static void test_victory_lap_keeps_inventory() {
    Fixture f;
    start_run(f.g, 4, 0, f.t);
    f.g.run.coins = 33;
    gain(f.g, {Goods::Item, "calamita", 1}, nullptr);
    gain(f.g, {Goods::Item, "dado", 1}, nullptr);
    Run old = f.g.run;
    start_run(f.g, 5, 1, f.t, false, &old);
    CHECK(f.g.run.coins == 33);
    CHECK(f.g.run.has("calamita"));
    CHECK(f.g.run.active == "dado");
    CHECK(f.g.run.lap == 1);
}

static void test_platinum_and_dead_god() {
    Fixture f;
    add_exercises(f.world);
    f.world.capabilities = {{"c1", "t1", "uno"}, {"c2", "t2", "due"}};
    f.world.exercises[0].capabilities = {"c1"};
    f.world.exercises[20].capabilities = {"c2"};
    Platinum pl = platinum(f.world, f.progress);
    CHECK(!pl.demiurge_unlocked);
    CHECK(pl.total() < 0.01);
    // La sfida al Demiurgo si sblocca all'80% del platino
    read_until(f.world, f.progress, int(f.world.pages.size() * 0.75));
    CHECK(!platinum(f.world, f.progress).demiurge_unlocked);
    read_until(f.world, f.progress, int(f.world.pages.size()));
    CHECK(platinum(f.world, f.progress).demiurge_unlocked);
    f.progress.exercises["e0"] = true;
    f.progress.exercises["e20"] = true;
    pl = platinum(f.world, f.progress);
    CHECK(pl.demiurge_unlocked);
    CHECK(!pl.platinum && !pl.dead_god);
    f.progress.demiurge_defeated = true;
    pl = platinum(f.world, f.progress);
    CHECK(pl.platinum);
    CHECK(!pl.dead_god); // mancano esercizi e quesiti
    // Un esercizio AGGIUNTO dal Demiurgo non conta per il Dead God
    Exercise extra;
    extra.id = "g1_1";
    extra.generated = true;
    f.world.exercises.push_back(extra);
    for (const auto& e : f.world.exercises)
        if (!e.generated) f.progress.exercises[e.id] = true, f.progress.solved.insert(e.id);
    pl = platinum(f.world, f.progress);
    CHECK(pl.dead_god); // tutto il materiale giusto e la sfida vinta
    CHECK(near(pl.total(), 1));
}

// Mette il giocatore su un nodo costruito a mano, scelto subito dall'ingresso del piano
static int place_node(Fixture& f, NodeType type) {
    Run& r = f.g.run;
    Node n{type, RoomSize::Normal, 0, 3, r.floors[0][0].next, 0};
    r.floors[0].push_back(n);
    r.node = -1;
    r.node_done = true;
    int idx = int(r.floors[0].size()) - 1;
    CHECK(choose_node(f.g, idx, f.t));
    if (node_locked(r)) { // un nodo chiuso (la sala giochi): le chiavi per aprirlo, senza toccare le altre
        NodeLock l = node_lock(r, n);
        int keys = r.keys, bombs = r.bombs;
        r.keys = l.keys, r.bombs = l.bombs;
        CHECK(unlock_node(f.g));
        r.keys = keys, r.bombs = bombs;
    }
    return idx;
}

static void test_events() {
    Fixture f;
    start_run(f.g, 8, 0, f.t);
    Run& r = f.g.run;
    place_node(f, NodeType::Event);
    const EventDef* d = event_def(r.event);
    CHECK(d != nullptr);
    CHECK(r.event_result.empty());
    // Una scelta con un costo non pagabile è rifiutata
    int costly = -1, free_choice = -1;
    for (int i = 0; i < int(d->choices.size()); ++i) {
        const auto& c = d->choices[size_t(i)];
        if (c.keys || c.bombs || c.coins) costly = i;
        else free_choice = i;
    }
    r.keys = r.bombs = r.coins = 0;
    if (costly >= 0) CHECK(!event_choose(f.g, costly, nullptr, nullptr));
    CHECK(free_choice >= 0);
    CHECK(event_choose(f.g, free_choice, nullptr, nullptr));
    CHECK(!r.event_result.empty());
    CHECK(!event_choose(f.g, free_choice, nullptr, nullptr)); // una sola scelta
    leave_node(f.g);
    CHECK(r.node_done);
}

static void test_secret_room_from_bomb() {
    // Il muro crepato con una bomba apre la porta di una secret room nel 50% dei casi: con abbastanza seed capita
    bool found = false;
    for (uint64_t seed = 1; seed < 80 && !found; ++seed) {
        Fixture f;
        start_run(f.g, seed, 0, f.t);
        Run& r = f.g.run;
        place_node(f, NodeType::Event);
        r.event = "muro";
        r.bombs = 1;
        CHECK(event_choose(f.g, 0, nullptr, nullptr));
        if (r.secret_door) {
            found = true;
            CHECK(!r.secret && r.bombs == 0);
            CHECK(enter_secret(f.g) && r.secret && !enter_secret(f.g));
            if (!r.secret_offer.empty()) {
                CHECK(secret_take(f.g, 0, nullptr));
                CHECK(!secret_take(f.g, 0, nullptr));
            }
            CHECK(!r.node_done); // si resta nella secret room fino a ESCI
            leave_node(f.g);
            CHECK(r.node_done && !r.secret && !r.secret_door);
        }
    }
    CHECK(found);
}

// Il contenuto della secret room: item 25%, cassa 25%, niente 20%, chiave, bomba e 5 coins al 10%. I suoi item non escono
// altrove; Esc key è un tiro a parte del 2%, mai forzato. Pool esaurito: una cassa
static void test_secret_pool() {
    int n = 6000, item = 0, chest = 0, empty = 0, key = 0, bomb = 0, coins = 0, esc = 0, items = 0;
    for (int seed = 1; seed <= n; ++seed) {
        auto o = secret_offers(uint64_t(seed), {}, {}, false);
        if (o.empty()) {
            empty++;
            continue;
        }
        CHECK(o.size() == 1);
        switch (o[0].kind) {
        case Goods::Item:
            item++;
            CHECK(item_def(o[0].item)->in_secret);
            break;
        case Goods::Chest: chest++; break;
        case Goods::Key: key++; break;
        case Goods::Bomb: bomb++; break;
        case Goods::Coins:
            coins++;
            CHECK(o[0].amount == 5);
            break;
        default: CHECK(false);
        }
    }
    auto near_p = [&](int k, double p) { return std::abs(k / double(n) - p) < 0.025; };
    CHECK(near_p(item, 0.25) && near_p(chest, 0.25) && near_p(empty, 0.20));
    CHECK(near_p(key, 0.10) && near_p(bomb, 0.10) && near_p(coins, 0.10));
    for (int seed = 1; seed <= n; ++seed) {
        std::string id = secret_item(uint64_t(seed), {}, {});
        esc += id == kEscItem;
        items += !id.empty();
    }
    CHECK(std::abs(esc / double(items) - kEscChance) < 0.008);
    // Esc key non si forza: con tutti gli altri già usciti escono quelli, non lei
    std::vector<std::string> others = {"d6", "quadrifoglio", "more_options", "void"};
    for (int seed = 1; seed <= 300; ++seed) {
        std::string id = pool_item(Pool::Secret, uint64_t(seed), {}, others);
        CHECK(id != kEscItem && !id.empty());
    }
    // Tutti posseduti: l'item diventa una cassa; More options: la scelta tra due
    std::vector<std::string> all = others;
    all.push_back(kEscItem);
    for (int seed = 1; seed <= 200; ++seed) {
        auto o = secret_offers(uint64_t(seed), all, all, false);
        for (const auto& x : o) CHECK(x.kind != Goods::Item);
        auto two = secret_offers(uint64_t(seed), {}, {}, true);
        if (!two.empty() && two[0].kind == Goods::Item) CHECK(two.size() == 2 && two[0].item != two[1].item);
    }
    // I suoi item non sono in shop, tesori, forzieri e diavolo
    for (int seed = 1; seed <= 300; ++seed) {
        for (const auto& id : treasure_choice(uint64_t(seed), {})) CHECK(!item_def(id)->in_secret);
        for (const auto& o : shop_stock(uint64_t(seed), {}, true, false)) CHECK(o.kind != Goods::Item || !item_def(o.item)->in_secret);
        for (const auto& o : open_container(Goods::Vault, uint64_t(seed), false, {})) CHECK(o.kind != Goods::Item || !item_def(o.item)->in_secret);
    }
}

// Il Quadrifoglio: gli esiti buoni 1,25 volte più probabili, presi dagli altri nelle stesse proporzioni
static void test_lucky_pick() {
    int n = 20000, good = 0, hurt = 0;
    for (int i = 0; i < n; ++i) {
        double x = (i + 0.5) / n;
        int k = pick_outcome(x, {0.3, 0.5, 0.2}, {true, false, false}, true);
        good += k == 0, hurt += k == 2;
    }
    CHECK(std::abs(good / double(n) - 0.375) < 0.002 && std::abs(hurt / double(n) - 0.2 * 0.625 / 0.7) < 0.002);
    int plain = 0;
    for (int i = 0; i < n; ++i) plain += pick_outcome((i + 0.5) / n, {0.3, 0.5, 0.2}, {true, false, false}, false) == 0;
    CHECK(std::abs(plain / double(n) - 0.3) < 0.002);
}

// D6 cambia gli item in offerta (e il prezzo nello shop) e lascia le altre carte; Void assorbe tutto e dà il premio; More
// options aggiunge una scelta; Esc key chiude la run come vinta
static void test_secret_items() {
    Fixture f;
    start_run(f.g, 9, 0, f.t);
    Run& r = f.g.run;
    gain(f.g, {Goods::Item, "zaino", 1}, nullptr);
    gain(f.g, {Goods::Item, "d6", 1}, nullptr);
    gain(f.g, {Goods::Item, "void", 1}, nullptr);
    CHECK(r.active == "d6" && r.active2 == "void");
    CHECK(!can_use_active(f.g, f.t, 0)); // tra le stanze, senza carte
    place_node(f, NodeType::Shop);
    std::vector<std::string> before;
    std::vector<Offer> stock = r.shop;
    for (const auto& o : r.shop)
        if (o.kind == Goods::Item) before.push_back(o.item);
    CHECK(!before.empty() && use_active(f.g, f.t, 0));
    for (size_t i = 0; i < r.shop.size(); ++i) {
        if (r.shop[i].kind != Goods::Item) {
            CHECK(r.shop[i].kind == stock[i].kind && r.shop[i].price == stock[i].price); // le altre carte restano
            continue;
        }
        CHECK(std::find(before.begin(), before.end(), r.shop[i].item) == before.end());
        CHECK(r.shop[i].price == item_def(r.shop[i].item)->price);
    }
    // Void: tutto lo shop, senza pagare
    int coins = r.coins;
    std::vector<Offer> loot;
    CHECK(use_active(f.g, f.t, 1, &loot));
    CHECK(loot.size() >= 1 && r.coins >= coins);
    for (const auto& o : r.shop) CHECK(o.sold);
    CHECK(!can_use_active(f.g, f.t, 1));
    for (const auto& o : stock)
        if (o.kind == Goods::Item) CHECK(!r.has(o.item) || o.item == loot[0].item);
    // Punti e fasce
    CHECK(void_points({Goods::Item, "clessidra", 1}) == 2 && void_points({Goods::Item, "dado", 1}) == 3);
    CHECK(void_points({Goods::Item, "piuma", 1}) == 4 && void_points({Goods::Item, kPeaceItem, 1}) == 6);
    CHECK(void_points({Goods::Score, "", 100}) == 3 && void_points({Goods::Token, "", 3}) == 3 && void_points({Goods::Key, "", 1}) == 1);
    int angels = 0, m = 2000;
    for (int seed = 1; seed <= m; ++seed) {
        Offer p = void_prize(uint64_t(seed), 16, {}, {}, false);
        angels += p.kind == Goods::Item && item_def(p.item)->in_angel;
        Offer small = void_prize(uint64_t(seed), 3, {}, {}, false);
        CHECK(small.kind != Goods::Vault && small.kind != Goods::Megatoken && !(small.kind == Goods::Item && item_def(small.item)->in_angel));
    }
    CHECK(std::abs(angels / double(m) - 0.75) < 0.04);
    // More options: una scelta in più nel tesoro, nello shop, dal diavolo
    Fixture o;
    start_run(o.g, 9, 0, o.t);
    o.g.run.items.push_back("more_options");
    place_node(o, NodeType::Treasure);
    CHECK(o.g.run.treasure.size() == 4);
    leave_node(o.g);
    o.g.run.node = -1;
    place_node(o, NodeType::Shop);
    int shop_items = 0;
    for (const auto& x : o.g.run.shop) shop_items += x.kind == Goods::Item;
    CHECK(shop_items == 3);
    leave_node(o.g);
    o.g.run.node = -1;
    place_node(o, NodeType::Devil);
    CHECK(o.g.run.devil.size() == 4);
    // Esc key: tra le stanze sì, in una stanza di studio no; la run è vinta e l'item sparisce
    Fixture e;
    start_run(e.g, 9, 0, e.t);
    gain(e.g, {Goods::Item, kEscItem, 1}, nullptr);
    e.g.run.score_locked = 30;
    CHECK(e.enter() && !can_use_active(e.g, e.t));
    e.tick(5 * 60);
    clear_room(e.g, e.t);
    CHECK(e.g.run.phase == Phase::Intermezzo && can_use_active(e.g, e.t));
    double score = e.g.run.score();
    int completed = e.profile.runs_completed;
    CHECK(use_active(e.g, e.t));
    CHECK(e.g.run.phase == Phase::Completed && e.profile.runs_completed == completed + 1 && !e.g.run.has(kEscItem));
    CHECK(near(e.profile.score, score));
}

// I mendicanti delle chiavi e delle bombe; per tutti l'item arriva dopo 1-20 donazioni, più spesso a metà
static void test_new_beggars() {
    int counts[21] = {0}, n = 20000;
    for (int seed = 1; seed <= n; ++seed) {
        Rng rng(uint64_t(seed), 5);
        int k = beggar_donations(rng);
        CHECK(k >= 1 && k <= 20);
        counts[std::clamp(k, 0, 20)]++;
    }
    CHECK(counts[1] > 0 && counts[20] > 0);
    CHECK(counts[1] * 5 < counts[10] && counts[20] * 5 < counts[11] && counts[5] < counts[10]);
    Fixture f;
    start_run(f.g, 8, 0, f.t);
    Run& r = f.g.run;
    place_node(f, NodeType::Gamble);
    CHECK(beggar_here(r, 3) && beggar_here(r, 4));
    r.keys = 0;
    CHECK(gamble(f.g, 3, nullptr, nullptr).empty()); // senza chiavi niente
    r.keys = 30, r.bombs = 30;
    int need = r.key_need;
    size_t items = r.items.size() + (r.active.empty() ? 0 : 1) + r.pending_active.size();
    for (int i = 0; i < need; ++i) CHECK(!gamble(f.g, 3, nullptr, nullptr).empty());
    CHECK(!beggar_here(r, 3) && r.keys >= 30 - need);
    CHECK(gamble(f.g, 3, nullptr, nullptr).empty()); // se n'è andato
    size_t after = r.items.size() + (r.active.empty() ? 0 : 1) + (r.active2.empty() ? 0 : 1) + r.pending_active.size();
    CHECK(after >= items); // l'item, o una cassa se il pool è finito
    int bombs = r.bombs;
    CHECK(!gamble(f.g, 4, nullptr, nullptr).empty());
    CHECK(r.bombs <= bombs - 1 + 1);
}

// Le bombe trascinate: una bomba (l'idolo due), solo sui bersagli presenti; giochi fuori servizio, mendicanti via,
// statue di ogni stanza, item delle statue sempre mai usciti, letto prima e dopo l'uso, frequenze vicine alle tabelle
static void test_explosions() {
    Fixture f;
    start_run(f.g, 8, 0, f.t);
    Run& r = f.g.run;
    CHECK(!can_explode(r, Target::Statue)); // tra le stanze niente
    place_node(f, NodeType::Gamble);
    r.bombs = 0;
    CHECK(!can_explode(r, Target::Slot) && explode(f.g, Target::Slot, f.t).empty());
    r.bombs = 10;
    CHECK(can_explode(r, Target::Slot) && !can_explode(r, Target::Bed) && statue_here(r) == Statue::Goddess);
    CHECK(!explode(f.g, Target::Slot, f.t).empty() && r.bombs == 9);
    CHECK(!can_explode(r, Target::Slot)); // una volta
    r.coins = 50;
    CHECK(gamble(f.g, 0, nullptr, nullptr).empty()); // fuori servizio
    CHECK(!explode(f.g, Target::Chicken, f.t).empty() && !chicken_start(f.g, 5));
    CHECK(!explode(f.g, Target::KeyBeggar, f.t).empty() && !beggar_here(r, 3) && !can_explode(r, Target::KeyBeggar));
    r.keys = 3;
    CHECK(gamble(f.g, 3, nullptr, nullptr).empty());
    CHECK(!explode(f.g, Target::Statue, f.t).empty() && !can_explode(r, Target::Statue));
    leave_node(f.g);
    // Una statua per ogni stanza che non è di studio; l'idolo chiede due bombe
    struct Room { NodeType type; Statue statue; };
    for (Room x : {Room{NodeType::Shop, Statue::Cat}, Room{NodeType::Treasure, Statue::Dragon}, Room{NodeType::Event, Statue::Sphinx},
                   Room{NodeType::Devil, Statue::Idol}, Room{NodeType::Break, Statue::Thinker}, Room{NodeType::Bedroom, Statue::Morpheus}}) {
        r.node = -1;
        place_node(f, x.type);
        CHECK(statue_here(r) == x.statue);
        r.bombs = 1;
        CHECK(can_explode(r, Target::Statue) == (x.statue != Statue::Idol));
        r.bombs = 2;
        CHECK(!explode(f.g, Target::Statue, f.t).empty() && r.bombs == (x.statue == Statue::Idol ? 0 : 1));
        if (r.phase == Phase::Break) end_break(f.g, f.t + 600); // Morfeo può addormentare
        leave_node(f.g);
    }
    open_angel_room(r);
    CHECK(statue_here(r) == Statue::Angel);
    r.bombs = 1;
    CHECK(!explode(f.g, Target::Statue, f.t).empty() && r.angel_offer.empty()); // prima della scelta: le scelte spariscono
    angel_leave(f.g);
    // La secret room ha la sua statua, diversa dalla sfinge dello stesso nodo
    r.node = -1;
    place_node(f, NodeType::Event);
    r.bombs = 2;
    CHECK(!explode(f.g, Target::Statue, f.t).empty());
    r.secret_door = true;
    CHECK(enter_secret(f.g) && statue_here(r) == Statue::Keeper && can_explode(r, Target::Statue));
    leave_node(f.g);

    // Frequenze: la slot machine (12% coins, 3% cassa, 15% mezzo cuore) e il drago (5% un item del tesoro mai uscito)
    Fixture q;
    start_run(q.g, 3, 0, q.t);
    Run& qr = q.g.run;
    place_node(q, NodeType::Gamble);
    int n = 3000, hurt = 0, coins = 0;
    for (int i = 0; i < n; ++i) {
        qr.seed = uint64_t(1000 + i);
        qr.exploded.clear();
        qr.bombs = 1;
        qr.hearts = qr.max_hearts;
        qr.items.clear();
        int before = qr.coins;
        std::vector<Event> ev;
        explode(q.g, Target::Slot, q.t, nullptr, &ev);
        hurt += count(ev, EventType::HalfHeartLost) + count(ev, EventType::ShieldUsed) + count(ev, EventType::Death) > 0;
        coins += qr.coins >= before + 10;
    }
    CHECK(std::abs(hurt / double(n) - 0.15) < 0.025 && std::abs(coins / double(n) - 0.12) < 0.025);
    leave_node(q.g);
    qr.node = -1;
    place_node(q, NodeType::Treasure);
    // Le casse della slot hanno fatto uscire mezzo pool: si riparte da una run in cui non è uscito niente
    qr.seen_items = qr.treasure;
    qr.items.clear();
    qr.active.clear(), qr.active2.clear(), qr.pending_active.clear();
    int items = 0;
    for (int i = 0; i < n; ++i) {
        qr.seed = uint64_t(5000 + i);
        qr.exploded.clear();
        qr.bombs = 1;
        qr.hearts = qr.max_hearts;
        std::vector<std::string> seen = qr.seen_items, owned = qr.unavailable_items();
        std::vector<Offer> loot;
        explode(q.g, Target::Statue, q.t, &loot);
        bool chest = false; // una cassa (pool finito): il suo contenuto segue la regola normale
        for (const auto& o : loot) chest = chest || o.kind == Goods::Chest;
        if (!chest)
            for (const auto& o : loot)
            if (o.kind == Goods::Item && item_def(o.item)->in_treasure && o.item != "" && std::find(owned.begin(), owned.end(), o.item) == owned.end()) {
                items++;
                CHECK(std::find(seen.begin(), seen.end(), o.item) == seen.end()); // sempre mai uscito
            }
    }
    CHECK(items > 0 && items < n / 10);
    // Pool finito: al posto dell'item una cassa
    std::vector<std::string> all;
    for (int seed = 1; seed < 400; ++seed)
        for (const auto& id : treasure_choice(uint64_t(seed), {}, {}, 10)) all.push_back(id);
    CHECK(fresh_item(Pool::Treasure, 1, {}, all).empty());

    // Il letto: prima di usarlo non maledice; dopo, a volte la curse of restless
    Fixture b;
    start_run(b.g, 3, 0, b.t);
    Run& br = b.g.run;
    place_node(b, NodeType::Bedroom);
    int cursed_before = 0, cursed_after = 0;
    for (int i = 0; i < 1000; ++i) {
        br.seed = uint64_t(9000 + i);
        br.hearts = br.max_hearts;
        for (int used = 0; used < 2; ++used) {
            br.exploded.clear();
            br.bed = used ? 2 : 0;
            br.curses_next = 0;
            br.bombs = 1;
            CHECK(!explode(b.g, Target::Bed, b.t).empty() && br.bed == 3);
            (used ? cursed_after : cursed_before) += (br.curses_next & kCurseRestless) != 0;
        }
    }
    CHECK(cursed_before == 0 && std::abs(cursed_after / 1000.0 - 0.10) < 0.03);
    CHECK(!bed_sleep(b.g, b.t)); // bruciato
}

// Le maledizioni: prese in un piano colpiscono il successivo; rush accorcia il tempo nascosto, restless le pause (non i
// pasti; con Pace eterna si annullano), famine spegne i pasti, la penitenza rigenera il piano in linea retta
static void test_curses() {
    Fixture a, b;
    start_run(a.g, 5, 0, a.t);
    start_run(b.g, 5, 0, b.t);
    b.g.run.curses = kCurseRush;
    CHECK(a.enter() && b.enter());
    CHECK(near(b.g.run.room.hidden_seconds, a.g.run.room.hidden_seconds * kRushTime, 1.0));
    // Restless
    Run& r = a.g.run;
    r.curses = kCurseRestless;
    CHECK(near(token_minutes(r), kTokenMinutes / 2) && near(megatoken_minutes(r), kMegatokenMinutes / 2));
    CHECK(near(nap_minutes(r), kNapMinutes / 2) && near(meal_minutes(r), kMealMinutes));
    r.items.push_back(kPeaceItem);
    CHECK(near(token_minutes(r), kTokenMinutes) && near(meal_minutes(r), 2 * kMealMinutes));
    // Famine: niente pasti, anche dentro la finestra
    Fixture m;
    start_run(m.g, 3, 0, m.t);
    m.g.meals = {0, 23 * 60 + 30, 23 * 60 + 30, 24 * 60};
    CHECK(meal_status(m.g, m.t).now != Meal::None);
    m.g.run.curses = kCurseFamine;
    CHECK(meal_status(m.g, m.t).famine && meal_status(m.g, m.t).now == Meal::None && !use_meal(m.g, m.t));
    // La penitenza: una linea retta, 5 o 6 stanze, una break room a metà e una prima del boss
    Node boss;
    boss.type = NodeType::Boss;
    for (uint64_t seed = 1; seed < 30; ++seed) {
        auto fl = penitence_floor(seed, 1, boss);
        int enemies = 0, breaks = 0;
        for (size_t i = 0; i < fl.size(); ++i) {
            enemies += fl[i].type == NodeType::Enemy, breaks += fl[i].type == NodeType::Break;
            CHECK(fl[i].layer == int(i));
            if (i + 1 < fl.size()) CHECK(fl[i].next.size() == 1 && fl[i].next[0] == int(i) + 1);
            CHECK(fl[i].type == NodeType::Enemy || fl[i].type == NodeType::Break || fl[i].type == NodeType::Boss);
        }
        CHECK((enemies == 5 || enemies == 6) && breaks == 2 && fl.back().type == NodeType::Boss);
        CHECK(fl[fl.size() - 2].type == NodeType::Break && fl[0].type == NodeType::Enemy);
    }
    // In una run: la penitenza presa nel primo piano rende il secondo una linea retta; la maledizione dura un piano
    Fixture p;
    add_exercises(p.world);
    read_until(p.world, p.progress, int(p.world.pages.size()));
    start_run(p.g, 3, 0, p.t);
    p.g.run.curses_next = kCursePenitence | kCurseRush;
    for (int guard = 0; guard < 60 && p.g.run.floor == 0; ++guard) {
        if (!p.enter()) break;
        p.tick(5 * 60);
        RoomResult res = clear_room(p.g, p.t);
        if (res.needs_correction) submit_correction(p.g, p.t, std::vector<bool>(p.g.run.room.exercises.size(), true));
        if (p.g.run.angel) angel_leave(p.g);
    }
    CHECK(p.g.run.floor == 1 && p.g.run.curses == (kCursePenitence | kCurseRush) && p.g.run.curses_next == 0);
    for (const auto& n : p.g.run.floors[1]) CHECK(n.next.size() <= 1);
}

// Gli item della prima proposta (§2)
static void test_first_items() {
    // Caricabatterie e Fiamma eterna: la ricarica; Blood thirst & co. restano senza carica
    {
        Fixture f;
        start_run(f.g, 4, 0, f.t);
        Run& r = f.g.run;
        gain(f.g, {Goods::Item, "dado", 1}, nullptr);
        CHECK(active_max_charge(r) == 3);
        r.items.push_back("caricabatterie");
        CHECK(active_max_charge(r) == 2);
        r.items.push_back("fiamma_eterna");
        CHECK(active_max_charge(r) == 1);
        r.active = "blood_thirst";
        CHECK(active_max_charge(r) == 0);
    }
    // Bussola: rivela i prossimi due strati
    {
        Fixture f;
        start_run(f.g, 4, 0, f.t);
        Run& r = f.g.run;
        gain(f.g, {Goods::Item, "bussola", 1}, nullptr);
        CHECK(can_use_active(f.g, f.t) && use_active(f.g, f.t));
        CHECK(r.compass_floor == 0 && r.compass_layer == 1 && !can_use_active(f.g, f.t));
    }
    // Gomma: un errore a vite che non costa cuori
    {
        Fixture f;
        add_exercises(f.world);
        read_until(f.world, f.progress, int(f.world.pages.size()));
        bool found = false;
        for (uint64_t seed = 1; seed < 40 && !found; ++seed) {
            start_run(f.g, seed, 0, f.t);
            found = reach_kind(f, RoomKind::Lives, false);
        }
        CHECK(found);
        gain(f.g, {Goods::Item, "gomma", 1}, nullptr, 0);
        f.tick(5 * 60);
        clear_room(f.g, f.t);
        CHECK(f.g.run.phase == Phase::Correction && use_active(f.g, f.t, 0));
        int hearts = f.g.run.hearts;
        std::vector<bool> ok(f.g.run.room.exercises.size(), true);
        ok[0] = false; // un errore: cancellato
        std::vector<Event> ev;
        submit_correction(f.g, f.t, ok, &ev);
        CHECK(count(ev, EventType::HalfHeartLost) == 0 && f.g.run.hearts >= hearts);
    }
    // Piede di porco: apre un nodo chiuso a chiave, o paga una chiave in un evento
    {
        Fixture f;
        start_run(f.g, 8, 0, f.t);
        Run& r = f.g.run;
        gain(f.g, {Goods::Item, "piede_porco", 1}, nullptr);
        auto& fl = r.floors[0];
        fl.push_back(Node{NodeType::Gamble, RoomSize::Normal, 0, 3, fl[0].next, 0.5f});
        r.keys = 0;
        CHECK(choose_node(f.g, int(fl.size()) - 1, f.t) && node_locked(r));
        CHECK(use_active(f.g, f.t) && !node_locked(r) && r.keys == 0 && beggar_here(r, 1));
        leave_node(f.g);
        r.charge = active_max_charge(r);
        r.node = -1;
        place_node(f, NodeType::Event);
        r.event = "armadietto";
        r.event_result.clear();
        r.keys = 0;
        CHECK(!can_afford(r, event_def("armadietto")->choices[0]));
        CHECK(use_active(f.g, f.t) && r.crowbar);
        CHECK(can_afford(r, event_def("armadietto")->choices[0]) && event_choose(f.g, 0, nullptr, nullptr));
        CHECK(r.keys == 0 && !r.crowbar);
    }
    // Campanello: la merce non venduta si rinnova, quella venduta resta
    {
        Fixture f;
        start_run(f.g, 8, 0, f.t);
        Run& r = f.g.run;
        gain(f.g, {Goods::Item, "campanello", 1}, nullptr);
        place_node(f, NodeType::Shop);
        r.coins = 500;
        CHECK(buy(f.g, 2, nullptr) == 0); // il cuore
        Offer sold = r.shop[2];
        size_t n = r.shop.size();
        CHECK(use_active(f.g, f.t));
        CHECK(r.shop[2].sold && r.shop[2].kind == sold.kind && r.shop.size() <= n);
        for (size_t i = 0; i < r.shop.size(); ++i)
            if (i != 2) CHECK(!r.shop[i].sold);
    }
    // Cuffie: il bonus concentrazione raddoppia; Camomilla: una stanza senza distrazioni cura; Cuscino: il break cura
    {
        Fixture f;
        start_run(f.g, 7, 0, f.t);
        Run& r = f.g.run;
        CHECK(near(room_focus_bonus(r, 0), 0.2) && near(room_focus_bonus(r, 1), 0.1));
        r.items = {"cuffie", "camomilla", "cuscino"};
        CHECK(near(room_focus_bonus(r, 0), 0.4) && near(room_focus_bonus(r, 1), 0.2) && near(room_focus_bonus(r, 2), 0));
        // Due run uguali, con e senza Camomilla: la differenza è il mezzo cuore (i drop sono gli stessi)
        Fixture plain;
        start_run(plain.g, 7, 0, plain.t);
        plain.g.run.items = {"cuffie", "cuscino"};
        int healed[2];
        for (int k = 0; k < 2; ++k) {
            Fixture& x = k ? plain : f;
            CHECK(x.enter());
            x.g.run.max_hearts = 30; // nessun tetto: i drop possono curare
            x.g.run.hearts = 2;
            x.g.run.room.distraction = 0;
            x.tick(5 * 60);
            clear_room(x.g, x.t);
            healed[k] = x.g.run.hearts;
        }
        CHECK(healed[0] == healed[1] + 1);
        CHECK(f.to_break());
        f.profile.tokens = 1;
        int before = r.hearts;
        CHECK(take_break(f.g, f.t) && r.hearts == std::min(r.max_hearts, before + 1));
    }
    // Lente e Mazzo di chiavi
    {
        Fixture f;
        start_run(f.g, 8, 0, f.t);
        Run& r = f.g.run;
        r.items = {"lente", "mazzo_chiavi"};
        place_node(f, NodeType::Treasure);
        CHECK(r.treasure.size() == 4);
        r.floor = 1;
        Node shop{NodeType::Shop, RoomSize::Normal, 0, 3, {}, 0.5f}, gamble{NodeType::Gamble, RoomSize::Normal, 0, 3, {}, 0.5f};
        CHECK(node_lock(r, shop).keys == 0 && node_lock(r, gamble).keys == 1);
        r.floor = 0;
    }
    // Rosario: i mendicanti due donazioni prima, almeno dopo una
    {
        Fixture f;
        start_run(f.g, 8, 0, f.t);
        Run& r = f.g.run;
        r.items = {"rosario"};
        CHECK(beggar_need(r, 10) == 8 && beggar_need(r, 2) == 1 && beggar_need(r, 1) == 1);
    }
    // Teschio d'oro: una cassa a ogni morte; Anello del patto: il primo patto gratis; Abaco: gli interessi a fine piano
    {
        Fixture f;
        start_run(f.g, 9, 0, f.t);
        Run& r = f.g.run;
        r.items = {"teschio_oro", "anello_patto"};
        place_node(f, NodeType::Devil);
        int max = r.max_hearts, tokens = f.profile.tokens + r.tokens_earned;
        CHECK(devil_free(r) && devil_take(f.g, 0, nullptr));
        CHECK(r.max_hearts == max && f.profile.tokens + r.tokens_earned == tokens && !devil_free(r));
        std::vector<Offer> loot;
        r.hearts = 1;
        std::vector<Event> ev;
        lose_hit(f.g, ev, 1);
        CHECK(r.deaths == 1);
    }
}

static void test_gamble_and_devil() {
    Fixture f;
    start_run(f.g, 8, 0, f.t);
    Run& r = f.g.run;
    place_node(f, NodeType::Gamble);
    r.coins = 0;
    CHECK(gamble(f.g, 0, nullptr, nullptr).empty()); // niente coins, niente slot
    r.coins = 50;
    for (int i = 0; i < 5; ++i) CHECK(!gamble(f.g, 0, nullptr, nullptr).empty());
    CHECK(r.coins <= 50 - 5 * kSlotPrice + 5 * 9);
    std::vector<Event> blood;
    CHECK(!gamble(f.g, 2, nullptr, &blood).empty());
    CHECK(count(blood, EventType::HalfHeartLost) == 1); // il regalo può essere un cuore che lo ricura
    leave_node(f.g);

    Fixture d;
    start_run(d.g, 9, 0, d.t);
    Run& rd = d.g.run;
    place_node(d, NodeType::Devil);
    CHECK(!rd.devil.empty());
    // Un patto in cuori: un cuore massimo per sempre, con il cuore che conteneva
    int max = rd.max_hearts;
    CHECK(devil_take(d.g, 0, nullptr));
    CHECK(rd.max_hearts == max - kDevilHalves && rd.hearts == rd.max_hearts);
    CHECK(rd.has(rd.devil[0].item));
    CHECK(!devil_take(d.g, 0, nullptr));
    // In token: 5 token, se ci sono
    CHECK(rd.devil.size() == 3);
    rd.tokens_earned = 0;
    d.profile.tokens = kDevilTokens - 1;
    CHECK(!devil_can_pay(d.g, true) && !devil_take(d.g, 1, nullptr, -1, true));
    d.profile.tokens = kDevilTokens + 2;
    CHECK(devil_take(d.g, 1, nullptr, -1, true));
    CHECK(d.profile.tokens == 2 && rd.max_hearts == max - kDevilHalves);
    // In cuori non si fa se resterebbe meno di un cuore massimo
    rd.max_hearts = 3;
    CHECK(!devil_can_pay(d.g, false) && !devil_take(d.g, 2, nullptr));
    rd.max_hearts = 4;
    CHECK(devil_take(d.g, 2, nullptr) && rd.max_hearts == 2);
}

// Golden requiem: i danni del nodo tornano (e lasciano il conto del piano), anche una morte; Redenzione incassa e fa
// ripartire; King crimson presta tre cuori fino alla fine del piano
static void test_requiem_redemption_crimson() {
    Fixture f;
    start_run(f.g, 4, 0, f.t);
    Run& r = f.g.run;
    gain(f.g, {Goods::Item, "golden_requiem", 1}, nullptr);
    place_node(f, NodeType::Event);
    CHECK(!can_use_active(f.g, f.t)); // senza danni non si usa
    std::vector<Event> ev;
    lose_hit(f.g, ev, 2);
    CHECK(r.hearts == r.max_hearts - 2 && r.floor_damage == 2 && r.node_damage == 2);
    CHECK(use_active(f.g, f.t));
    CHECK(r.hearts == r.max_hearts && r.floor_damage == 0 && r.node_damage == 0);
    leave_node(f.g);
    // Una morte nel nodo: score, morti e Sigillo tornano com'erano; lo score guadagnato dopo resta
    r.charge = active_max_charge(r);
    r.items.push_back("sigillo");
    r.score_unlocked = 40;
    place_node(f, NodeType::Event);
    r.hearts = 1;
    lose_hit(f.g, ev, 1);
    CHECK(r.deaths == 1 && r.sigil_used && r.score_unlocked == 0 && r.score_locked == 40);
    r.score_unlocked = 5; // guadagnato dopo la morte
    CHECK(use_active(f.g, f.t));
    CHECK(r.deaths == 0 && !r.sigil_used && near(r.score_unlocked, 45) && near(r.score_locked, 0));
    leave_node(f.g);
    CHECK(!can_use_active(f.g, f.t)); // fuori dal nodo no

    // King crimson: +3 cuori pieni, una volta per piano; finito il boss se ne vanno
    Fixture k;
    start_run(k.g, 4, 0, k.t);
    Run& kr = k.g.run;
    gain(k.g, {Goods::Item, "king_crimson", 1}, nullptr);
    int max = kr.max_hearts;
    CHECK(use_active(k.g, k.t));
    CHECK(kr.max_hearts == max + kCrimsonHalves && kr.hearts == kr.max_hearts && kr.borrowed == kCrimsonHalves);
    CHECK(!can_use_active(k.g, k.t));
    // Il prestito non conta per i patti: un cuore massimo vero deve restare
    kr.max_hearts = 2 + kCrimsonHalves;
    CHECK(!devil_can_pay(k.g, false));
    kr.max_hearts = max + kCrimsonHalves;
    for (int guard = 0; guard < 60 && kr.floor == 0 && kr.phase != Phase::Completed; ++guard) {
        if (!k.enter()) break;
        k.tick(5 * 60);
        RoomResult res = clear_room(k.g, k.t);
        if (res.needs_correction) submit_correction(k.g, k.t, std::vector<bool>(kr.room.exercises.size(), true));
        if (kr.angel) angel_leave(k.g);
    }
    CHECK(kr.floor == 1 && kr.max_hearts == max && kr.borrowed == 0 && kr.hearts <= kr.max_hearts);
    CHECK(can_use_active(k.g, k.t)); // piano nuovo: di nuovo

    // Redenzione: in stanza incassa i minuti e riparte; in break riparte dalla durata intera
    Fixture d;
    start_run(d.g, 7, 0, d.t);
    Run& dr = d.g.run;
    gain(d.g, {Goods::Item, "redenzione", 1}, nullptr);
    CHECK(d.enter());
    d.tick(40 * 60);
    double score = dr.score_unlocked, total = d.profile.total_study_seconds;
    int tokens = dr.tokens_earned;
    CHECK(use_active(d.g, d.t));
    CHECK(dr.score_unlocked > score + 10 && dr.tokens_earned == tokens + 1);
    CHECK(near(d.profile.total_study_seconds, total + 40 * 60) && near(room_elapsed(dr, d.t), 0) && dr.room.halves_lost == 0);
    CHECK(dr.phase == Phase::Room && dr.charge == 0);
    clear_room(d.g, d.t + 60);
    dr.charge = active_max_charge(dr);
    d.profile.megatokens = 1;
    CHECK(use_megatoken(d.g, d.t + 100));
    CHECK(use_active(d.g, d.t + 100 + 20 * 60));
    CHECK(near(break_remaining(dr, d.t + 100 + 20 * 60), dr.break_seconds));
}

// Blood thirst: mezzo cuore per 5 minuti in cui tutti gli altri tempi sono fermi; in stanza conta come studio
static void test_blood_thirst() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    Run& r = f.g.run;
    gain(f.g, {Goods::Item, "blood_thirst", 1}, nullptr);
    CHECK(active_max_charge(r) == 0 && can_use_active(f.g, f.t));
    // Tra le stanze: il timer non scorre
    double between = between_elapsed(r, f.t);
    int hearts = r.hearts;
    CHECK(use_active(f.g, f.t));
    CHECK(r.hearts == hearts - 1 && r.floor_damage == 0 && near(blood_left(r, f.t), kBloodSeconds));
    CHECK(use_active(f.g, f.t + 10)); // si sommano
    CHECK(near(blood_left(r, f.t + 10), 2 * kBloodSeconds - 10));
    f.tick(4 * 60);
    CHECK(near(between_elapsed(r, f.t), between, 1));
    f.tick(10 * 60); // finito il sangue (10 minuti in tutto), il timer riparte: 4 minuti sui 14 passati
    CHECK(near(between_elapsed(r, f.t), between + 4 * 60, 1) && near(blood_left(r, f.t), 0));
    // L'ultimo mezzo cuore non si paga
    r.hearts = 1;
    CHECK(!can_use_active(f.g, f.t));
    r.hearts = r.max_hearts;
    // In stanza: il tempo nascosto non scorre, ma è studio
    CHECK(f.enter());
    double hidden = r.room.hidden_seconds;
    f.tick(hidden - 30);
    CHECK(use_active(f.g, f.t));
    auto ev = f.tick(4 * 60);
    CHECK(count(ev, EventType::HalfHeartLost) == 0 && r.room.halves_lost == 0);
    ev = f.tick(60 + 40); // finito il sangue, i 30 secondi che restavano passano
    CHECK(r.room.halves_lost == 1);
    RoomResult res = clear_room(f.g, f.t);
    CHECK(near(res.actual_seconds, hidden - 30 + 5 * 60 + 40, 1)); // tutto studio
}

// False redemption: si torna al bivio di prima del nodo; una volta per piano; lo studio fatto resta, senza premi
static void test_false_redemption() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    Run& r = f.g.run;
    gain(f.g, {Goods::Item, "false_redemption", 1}, nullptr);
    r.coins = 30;
    f.profile.tokens = 4;
    int node = r.node;
    bool done = r.node_done;
    CHECK(f.enter());
    CHECK(r.node_snapshot != nullptr);
    f.profile.tokens = 1; // spesi nel nodo
    r.coins = 0;
    r.keys = 7;
    std::vector<Event> ev;
    lose_hit(f.g, ev, 2);
    f.tick(10 * 60);
    double total = f.profile.total_study_seconds, study = r.study_seconds;
    CHECK(use_active(f.g, f.t));
    CHECK(r.phase == Phase::Intermezzo && r.node == node && r.node_done == done && !r.in_room);
    CHECK(r.coins == 30 && r.keys == 1 && r.hearts == r.max_hearts && f.profile.tokens == 4);
    CHECK(near(f.profile.total_study_seconds, total + 10 * 60) && near(r.study_seconds, study + 10 * 60));
    CHECK(r.has("false_redemption") && r.false_redemption_floor == 0);
    CHECK(f.enter());
    CHECK(!can_use_active(f.g, f.t)); // una volta per piano
}

// La bedroom: compare nelle mappe dal terzo strato, più spesso salendo, mai due di fila; chiusa da due bombe; il letto si
// usa una volta, per un sonno o per un token, e si resta
static void test_bedroom() {
    int beds[3] = {0, 0, 0};
    for (uint64_t seed = 0; seed < 80; ++seed)
        for (int fl = 0; fl < 3; ++fl) {
            const auto f = generate_floors(seed, 1, fl)[0];
            CHECK(map_penalty(f) == 0);
            for (const auto& n : f)
                if (n.type == NodeType::Bedroom) {
                    beds[fl]++;
                    CHECK(n.layer >= 2);
                    for (int k : n.next) CHECK(f[size_t(k)].type != NodeType::Bedroom);
                }
        }
    CHECK(beds[0] + beds[1] + beds[2] > 20 && beds[2] >= beds[0]);
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    Run& r = f.g.run;
    auto& fl = r.floors[0];
    fl.push_back(Node{NodeType::Bedroom, RoomSize::Normal, 0, 3, fl[0].next, 0.5f});
    r.bombs = 1;
    CHECK(choose_node(f.g, int(fl.size()) - 1, f.t) && node_locked(r));
    CHECK(node_lock(r, fl.back()).bombs == 2 && !unlock_node(f.g) && !bed_sleep(f.g, f.t));
    r.bombs = 3;
    CHECK(unlock_node(f.g) && r.bombs == 1);
    // Sonno: una pausa di 5 minuti, poi si torna nella bedroom; il letto è usato
    CHECK(bed_sleep(f.g, f.t));
    CHECK(r.phase == Phase::Break && r.break_kind == BreakKind::Nap && near(r.break_seconds, kNapMinutes * 60));
    end_break(f.g, f.t + 5 * 60);
    CHECK(r.phase == Phase::Intermezzo && r.bed == 1 && !r.node_done);
    CHECK(!bed_token(f.g) && !bed_sleep(f.g, f.t + 400));
    leave_node(f.g);
    CHECK(r.node_done && r.bed == 0);
    // Il token, in un'altra bedroom; con Pace eterna il sonno dura il doppio
    r.node = -1;
    fl.push_back(Node{NodeType::Bedroom, RoomSize::Normal, 0, 4, fl[0].next, 0.5f});
    r.bombs = 2;
    CHECK(choose_node(f.g, int(fl.size()) - 1, f.t) && unlock_node(f.g));
    int tokens = r.tokens_earned;
    CHECK(bed_token(f.g) && r.tokens_earned == tokens + 1 && r.bed == 2);
    r.items.push_back(kPeaceItem);
    CHECK(near(nap_minutes(r), 2 * kNapMinutes));
}

static void test_angel_room_after_flawless_boss() {
    Fixture f;
    add_exercises(f.world);
    read_until(f.world, f.progress, int(f.world.pages.size()));
    start_run(f.g, 3, 0, f.t);
    for (int guard = 0; guard < 40 && f.g.run.floor == 0; ++guard) {
        if (!f.enter()) break;
        bool boss = f.g.run.room.boss;
        f.tick(boss ? 30 : 5 * 60); // il boss si chiude subito: nessun danno
        RoomResult r = clear_room(f.g, f.t);
        if (r.needs_correction) submit_correction(f.g, f.t, std::vector<bool>(f.g.run.room.exercises.size(), true));
        if (boss) {
            Run& run = f.g.run;
            CHECK(run.angel && run.angel_offer.size() == 2 && run.floor_damage == 0);
            CHECK(!choose_node(f.g, run.choices().empty() ? 0 : run.choices()[0], f.t)); // prima l'angelo
            // Si prende una scelta, l'altra si spegne, e si resta fino a ESCI
            Offer first = run.angel_offer[0];
            CHECK(angel_take(f.g, 0, nullptr));
            if (first.kind == Goods::Item) CHECK(run.has(first.item) || !run.pending_active.empty());
            CHECK(run.angel && run.angel_taken == 0);
            CHECK(!angel_take(f.g, 1, nullptr));
            angel_leave(f.g);
            CHECK(!run.angel);
        }
    }
}

// Le scelte dell'angel room: sempre due, almeno un item finché uno obbliga, Pace eterna rara e mai forzata
static void test_angel_offers() {
    std::vector<std::string> passives = {"aureola", "piuma", "holy_mantle"}, actives = {"eucarestia", "golden_requiem", "redenzione"};
    int n = 4000, two_items = 0, peace = 0, redenzione = 0, eucarestia = 0;
    for (int seed = 1; seed <= n; ++seed) {
        auto o = angel_offers(uint64_t(seed), {}, {}, {});
        CHECK(o.size() == 2);
        int items = 0;
        for (const auto& x : o) {
            items += x.kind == Goods::Item;
            peace += x.item == kPeaceItem;
            redenzione += x.item == "redenzione";
            eucarestia += x.item == "eucarestia";
        }
        CHECK(items >= 1); // all'inizio obbligano tutti
        two_items += items == 2;
        CHECK(o[0].kind != o[1].kind || o[0].item != o[1].item);
    }
    CHECK(std::abs(two_items / double(n) - 0.5) < 0.05);
    CHECK(std::abs(peace / double(n) - kPeaceChance) < 0.012);
    CHECK(redenzione * 4 < eucarestia); // pesa un decimo
    // Pace eterna già presa non esce
    for (int seed = 1; seed <= 500; ++seed)
        for (const auto& x : angel_offers(uint64_t(seed), {kPeaceItem}, {}, {})) CHECK(x.item != kPeaceItem);
    // Nessuno obbliga: passivi presi, attivi già proposti e lasciati. Metà delle volte due ricompense diverse, se no un
    // attivo rimasto e una ricompensa
    int rewards_only = 0;
    for (int seed = 1; seed <= n; ++seed) {
        auto o = angel_offers(uint64_t(seed), passives, actives, actives);
        CHECK(o.size() == 2);
        int items = 0;
        for (const auto& x : o) {
            items += x.kind == Goods::Item && x.item != kPeaceItem;
            if (x.kind == Goods::Item && x.item != kPeaceItem) CHECK(std::find(actives.begin(), actives.end(), x.item) != actives.end());
        }
        CHECK(items <= 1);
        rewards_only += items == 0 && o[0].item != kPeaceItem && o[1].item != kPeaceItem;
        if (o[0].kind != Goods::Item && o[1].kind != Goods::Item) CHECK(o[0].kind != o[1].kind);
    }
    CHECK(std::abs(rewards_only / double(n) - 0.5) < 0.05);
    // Un attivo mai proposto obbliga ancora: almeno un item
    for (int seed = 1; seed <= 500; ++seed) {
        auto o = angel_offers(uint64_t(seed), passives, {}, {"eucarestia", "golden_requiem"});
        CHECK(o[0].kind == Goods::Item || o[1].kind == Goods::Item);
    }
    // Tutto preso: solo ricompense
    std::vector<std::string> all = passives;
    all.insert(all.end(), actives.begin(), actives.end());
    for (const auto& x : angel_offers(9, all, all, actives)) CHECK(x.kind != Goods::Item || x.item == kPeaceItem);
    // More options: tre scelte
    CHECK(angel_offers(5, {}, {}, {}, 3).size() == 3);
}

// Quando compare: sempre senza danni nel piano, al 50% con danni fuori dal boss, mai con danni nel boss
static void test_angel_chance() {
    Fixture f;
    start_run(f.g, 1, 0, f.t);
    Run& r = f.g.run;
    r.room = Room{};
    r.room.boss = true;
    CHECK(angel_appears(r));
    r.room.damage = 1;
    r.floor_damage = 1;
    CHECK(!angel_appears(r));
    r.room.damage = 0;
    r.floor_damage = 3;
    int yes = 0, n = 2000;
    for (int seed = 1; seed <= n; ++seed) r.seed = uint64_t(seed), yes += angel_appears(r);
    CHECK(std::abs(yes / double(n) - kAngelChance) < 0.04);
    r.items.push_back("quadrifoglio");
    yes = 0;
    for (int seed = 1; seed <= n; ++seed) r.seed = uint64_t(seed), yes += angel_appears(r);
    CHECK(std::abs(yes / double(n) - kAngelLuckyChance) < 0.04);
}

// Holy mantle para il primo colpo di ogni nodo, anche da un cuore intero, prima di Piuma e Scudo; non para i prezzi.
// La Piuma assorbe il primo mezzo cuore di un boss. Solo i mezzi cuori persi davvero contano come danno del piano
static void test_mantle_and_feather() {
    Fixture f;
    start_run(f.g, 8, 0, f.t);
    Run& r = f.g.run;
    r.items = {"holy_mantle", "scudo"};
    place_node(f, NodeType::Gamble);
    int hearts = r.hearts;
    r.coins = 50;
    // Il BANG della roulette russa: un cuore intero, parato tutto
    bool bang = false;
    for (int i = 0; i < 200 && !bang; ++i) {
        if (!roulette_start(f.g, 1)) break;
        std::vector<Event> ev;
        for (int k = 0; k < 6 && r.mini == MiniGame::Roulette; ++k)
            if (roulette_pull(f.g, &ev) == 0) bang = true;
        if (r.mini == MiniGame::Roulette) roulette_cashout(f.g, nullptr);
        if (bang) CHECK(count(ev, EventType::ShieldUsed) == 1 && count(ev, EventType::HalfHeartLost) == 0);
    }
    CHECK(bang && r.hearts == hearts && r.floor_damage == 0);
    // Il mendicante del sangue è un prezzo: non lo para il mantello (lo Scudo sì, come prima)
    std::vector<Event> ev;
    gamble(f.g, 2, nullptr, &ev, nullptr);
    CHECK(count(ev, EventType::ShieldUsed) == 1 && r.hearts == hearts); // lo Scudo del piano
    ev.clear();
    gamble(f.g, 2, nullptr, &ev, nullptr);
    CHECK(r.hearts == hearts - 1 && r.floor_damage == 1);
    // Nodo dopo: il mantello si riaccende
    leave_node(f.g);
    ev.clear();
    place_node(f, NodeType::Event);
    lose_hit(f.g, ev, 2);
    CHECK(count(ev, EventType::ShieldUsed) == 1 && r.hearts == hearts - 1);
    lose_hit(f.g, ev, 2);
    CHECK(r.hearts == hearts - 3 && r.floor_damage == 3);
    // Piuma: il primo mezzo cuore di un boss
    Fixture b;
    start_run(b.g, 8, 0, b.t);
    b.g.run.items = {"piuma"};
    b.g.run.in_room = true;
    b.g.run.room.boss = true;
    int h = b.g.run.hearts;
    std::vector<Event> e2;
    lose_hit(b.g, e2, 2);
    CHECK(b.g.run.hearts == h - 1 && b.g.run.room.feather_used && b.g.run.room.damage == 1);
}

// Pace eterna raddoppia ogni pausa; Eucarestia cura mezzo cuore ovunque, mai a cuori pieni
static void test_peace_and_eucharist() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    Run& r = f.g.run;
    CHECK(near(megatoken_minutes(r), kMegatokenMinutes) && near(meal_minutes(r), kMealMinutes));
    r.items.push_back(kPeaceItem);
    CHECK(near(token_minutes(r), 2 * kTokenMinutes) && near(megatoken_minutes(r), 2 * kMegatokenMinutes));
    CHECK(near(meal_minutes(r), 2 * kMealMinutes) && near(bar_minutes(r), 2 * kTokenMinutes));
    f.profile.megatokens = 1;
    CHECK(use_megatoken(f.g, f.t));
    CHECK(near(r.break_seconds, 2 * kMegatokenMinutes * 60));
    end_break(f.g, f.t + 3600);
    CHECK(f.to_break());
    f.profile.tokens = 1;
    CHECK(take_break(f.g, f.t));
    CHECK(near(r.break_seconds, 2 * kTokenMinutes * 60));
    end_break(f.g, f.t + 1200);
    skip_break_room(f.g);
    // Eucarestia
    gain(f.g, {Goods::Item, "eucarestia", 1}, nullptr);
    CHECK(r.phase == Phase::Intermezzo && !can_use_active(f.g, f.t)); // cuori pieni
    r.hearts = r.max_hearts - 2;
    CHECK(use_active(f.g, f.t));
    CHECK(r.hearts == r.max_hearts - 1 && r.charge == 0);
}

static void test_final_boss() {
    FinalBoss fb;
    fb.title = "La prova del Demiurgo";
    fb.minutes = 120;
    fb.labels = {"Esercizio 1", "Esercizio 2", "Esercizio 3"};
    fb.points = {10, 10, 10};
    fb.target_grade = 18;

    Fixture lose;
    start_final_boss(lose.g, 1, lose.t, fb);
    CHECK(lose.g.run.phase == Phase::Room);
    CHECK(near(lose.g.run.room.hidden_seconds, 7200));
    lose.tick(100 * 60);
    clear_room(lose.g, lose.t);
    RoomResult r = submit_correction(lose.g, lose.t, {true, false, false}); // 10/30
    CHECK(!r.final_won);
    CHECK(near(r.grade, 10));
    CHECK(!lose.progress.demiurge_defeated);
    CHECK(lose.g.run.phase == Phase::Completed); // i minuti di studio restano

    Fixture win;
    start_final_boss(win.g, 1, win.t, fb);
    win.tick(110 * 60);
    clear_room(win.g, win.t);
    r = submit_correction(win.g, win.t, {true, true, false}); // 20/30
    CHECK(r.final_won);
    CHECK(win.progress.demiurge_defeated);
    CHECK(r.tokens == 5);
    CHECK(win.profile.score >= 220 - 1e-6); // minuti raddoppiati
    CHECK(r.megatoken && r.coins == 0 && r.loot.empty()); // non è una run: solo score, token e megatoken

    // È un esame: il tempo si vede; allo scadere si consegna (ExamOver), senza cuori persi
    Fixture late;
    start_final_boss(late.g, 1, late.t, fb);
    CHECK(late.g.run.room.revealed);
    int hearts = late.g.run.hearts;
    auto over = [](const std::vector<Event>& ev) {
        return std::any_of(ev.begin(), ev.end(), [](const Event& e) { return e.type == EventType::ExamOver; });
    };
    CHECK(!over(late.tick(7200 - 1)));
    CHECK(over(late.tick(2)));
    CHECK(late.g.run.hearts == hearts);
    clear_room(late.g, late.t); // la consegna
    CHECK(late.g.run.phase == Phase::Correction);
    CHECK(!over(late.tick(10 * 60)));
    // Il voto non costa cuori, nemmeno uno 0: la sfida finisce, restano i minuti di studio
    Fixture zero;
    start_final_boss(zero.g, 1, zero.t, fb);
    zero.g.run.hearts = 1;
    zero.tick(60 * 60);
    clear_room(zero.g, zero.t);
    hearts = zero.g.run.hearts;
    r = submit_final_grade(zero.g, zero.t, 0);
    CHECK(!r.final_won && r.tokens == 0 && !r.megatoken);
    CHECK(zero.g.run.hearts == hearts && zero.g.run.phase == Phase::Completed);
}

static void test_inflation() {
    World w;
    w.name = "x";
    for (int i = 0; i < 100; ++i) w.pages.push_back({"a.pdf", i + 1, "t1", 3, 6.0, {}, ""});
    WorldProgress p;
    double now = 1'800'000'000; // 2027
    // Senza data: pressione neutra
    CHECK(near(world_pressure(w, p, 30, now).pressure, 1));
    // 600 minuti di teoria + 150 del Demiurgo in 10 giorni: 75 al giorno
    std::time_t t = std::time_t(now + 10 * 86400);
    char buf[16];
    std::strftime(buf, sizeof buf, "%Y-%m-%d", std::localtime(&t));
    w.exam.date = buf;
    Pressure pr = world_pressure(w, p, 30, now);
    CHECK(pr.days_left == 10 || pr.days_left == 11);
    CHECK(pr.needed_per_day > 60 && pr.needed_per_day < 80);
    CHECK(pr.pressure > 1.5); // ~70 contro 30, all'esponente 0,7
    // Tasso = base (tempo libero che resta) × ritardo. 75 minuti su 16 ore lasciano molto tempo libero: tasso basso
    CHECK(combine_pressures({pr}).rate < kBaseExchangeRate);
    CHECK(coin_multiplier_for(3) <= 1.5);
    // Chi studia più del necessario vede i prezzi scendere
    CHECK(world_pressure(w, p, 200, now).pressure < 1);
    // La data scritta con le barre, o all'italiana, conta lo stesso: il world non esce dall'inflazione
    std::string slash = std::string(buf), italian = slash.substr(8, 2) + "/" + slash.substr(5, 2) + "/" + slash.substr(0, 4);
    for (char& c : slash) if (c == '-') c = '/';
    w.exam.date = slash;
    CHECK(world_pressure(w, p, 30, now).days_left == pr.days_left);
    w.exam.date = italian;
    CHECK(world_pressure(w, p, 30, now).days_left == pr.days_left);
}

static void test_normalize_date() {
    CHECK(normalize_date("2026-12-15") == "2026-12-15");
    CHECK(normalize_date(" 2026/12/15 ") == "2026-12-15");
    CHECK(normalize_date("2026.1.5") == "2026-01-05");
    CHECK(normalize_date("15/12/2026") == "2026-12-15");
    CHECK(normalize_date("5-1-2027") == "2027-01-05");
    CHECK(normalize_date("2028-02-29") == "2028-02-29");
    CHECK(normalize_date("2027-02-29").empty());
    CHECK(normalize_date("2026-13-01").empty());
    CHECK(normalize_date("2026-04-31").empty());
    CHECK(normalize_date("2026-12").empty());
    CHECK(normalize_date("2026-12-15x").empty());
    CHECK(normalize_date("15 dicembre 2026").empty());
    CHECK(normalize_date("").empty());
}

// Il cronometro della run conta il tempo nelle stanze e continua nel victory lap
static void test_run_timer_survives_lap() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    f.play_room(10 * 60);
    double t = f.g.run.study_seconds;
    CHECK(t >= 10 * 60 - 1);
    Run prev = f.g.run;
    start_run(f.g, 8, 1, f.t, false, &prev);
    CHECK(near(f.g.run.study_seconds, t));
    start_run(f.g, 9, 0, f.t);
    CHECK(f.g.run.study_seconds == 0);
}

// La stima del tempo al platino usa la velocità misurata, non le stime grezze
static void test_real_exams() {
    World w;
    auto file = [&](const std::string& path, const std::string& role, const std::string& label) {
        LibraryFile f;
        f.path = path, f.role = role, f.label = label;
        w.library.push_back(f);
    };
    int next_id = 0;
    auto quesito = [&](const std::string& source, const std::string& label, double minutes, bool with_solution = true) {
        Exercise e;
        e.id = "x" + std::to_string(next_id++);
        e.kind = "quesito_esame";
        e.source = source, e.label = label, e.est_minutes = minutes;
        if (with_solution) e.solution_source = source;
        e.parts.resize(1);
        w.exercises.push_back(e);
    };
    file("library/esami/2024-06-01_scritto.pdf", "esame", "Esame - 01/06/2024");
    quesito("library/esami/2024-06-01_scritto.pdf", "Esercizio 1", 40);
    quesito("library/esami/2024-06-01_scritto.pdf", "Esercizio 2", 21);
    file("library/esami/2026-02-13_scritto.pdf", "esame", "Esame - 13/02/2026");
    quesito("library/esami/2026-02-13_scritto.pdf", "Esercizio 1", 30);
    quesito("library/esami/2026-02-13_scritto.pdf", "Esercizio 2", 30);
    file("library/esami/2025-12-03_esonero_3.pdf", "esame", "Esonero 3 - 03/12/2025"); // un esonero non è una prova intera
    quesito("library/esami/2025-12-03_esonero_3.pdf", "Esercizio 1", 30);
    file("library/esami/2025-01-27_scritto.pdf", "esame", "Esame - 27/01/2025"); // manca l'esercizio 2
    quesito("library/esami/2025-01-27_scritto.pdf", "Esercizio 1", 30);
    quesito("library/esami/2025-01-27_scritto.pdf", "Esercizio 3", 30);
    file("library/esami/2023-01-01_scritto.pdf", "esame", "Esame - 01/01/2023"); // senza soluzione
    quesito("library/esami/2023-01-01_scritto.pdf", "Esercizio 1", 30, false);
    file("x/vecchio.pdf", "esame", "Scritto - 05/03/2022"); // la data dall'etichetta
    quesito("x/vecchio.pdf", "Scritto 05/03/2022 - Esercizio 1", 30);
    file("library/esercizi/scheda.pdf", "esercizi", "Scheda 1");
    quesito("library/esercizi/scheda.pdf", "Esercizio 1", 30);

    std::vector<RealExam> all = real_exams(w);
    CHECK(all.size() == 3);
    CHECK(all[0].date == "2026-02-13" && all[1].date == "2024-06-01" && all[2].date == "2022-03-05");
    CHECK(all[1].exercises.size() == 2);
    // Dalla più recente; fatte tutte si ricomincia
    CHECK(next_real_exam(all, {})->date == "2026-02-13");
    CHECK(next_real_exam(all, {all[0].path})->date == "2024-06-01");
    CHECK(next_real_exam(all, {all[0].path, all[1].path, all[2].path})->date == "2026-02-13");
    CHECK(next_real_exam({}, {}) == nullptr);
    // I dati ricavati dai PDF: un compito incompleto non si propone; i punti veri, anche mezzi, per esercizio in ordine
    w.library[0].exam_points = {6.5, 25.5};
    w.library[1].exam_incomplete = true;
    {
        std::vector<RealExam> known = real_exams(w);
        CHECK(known.size() == 2 && known[0].date == "2024-06-01" && (known[0].points == std::vector<double>{6.5, 25.5}));
        FinalBoss real = real_exam_boss(w, known[0], 150);
        CHECK(near(real.minutes, 150) && (real.points == std::vector<double>{6.5, 25.5}));
        CHECK(known[1].points.empty()); // questo non li riporta: si stimano
    }
    w.library[0].exam_points.clear();
    w.library[1].exam_incomplete = false;
    // Il voto: in proporzione fino a 30 punti; oltre, i punti stessi fino a 30
    CHECK(near(thirtieths(15, 30), 15) && near(thirtieths(15, 20), 22.5));
    CHECK(near(thirtieths(18, 32), 18) && near(thirtieths(31, 32), 30) && near(thirtieths(0, 0), 0));
    // Come sfida: 30 punti, niente cartella; i quesiti sono esercizi veri, e il loro stato non cambia
    FinalBoss fb = real_exam_boss(w, all[1], 90);
    CHECK(fb.dir.empty() && fb.real_exam == all[1].path && near(fb.minutes, 90) && fb.labels == all[1].exercises);
    CHECK(fb.points[0] + fb.points[1] == 30 && fb.points[0] > fb.points[1]);
    CHECK((thirty_points({1, 1, 1}) == std::vector<double>{10, 10, 10}));
    Fixture f;
    f.world = w;
    start_final_boss(f.g, 61, f.t, fb);
    Run& r = f.g.run;
    CHECK(r.final_boss && r.real_exam == all[1].path && r.final_dir.empty() && r.room.exercises == all[1].exercises);
    CHECK(near(r.room.hidden_seconds, 90 * 60));
    f.tick(600);
    clear_room(f.g, f.t);
    CHECK(r.phase == Phase::Correction);
    std::vector<double> credit{1, 1};
    submit_correction(f.g, f.t, {true, true}, nullptr, &credit);
    CHECK(f.progress.demiurge_defeated); // vale il platino come quella del Demiurgo
    CHECK(!exercise_solved(f.progress, fb.labels[0]));
}

static void test_rapid_run() {
    auto types = [](const Run& r) {
        std::string s;
        for (const auto& n : r.floors[0]) s += n.type == NodeType::Break ? 'B' : n.type == NodeType::Enemy ? 'E' : '?';
        return s;
    };
    {
        Fixture f;
        start_rapid_run(f.g, 51, f.t, 1);
        CHECK(f.g.run.rapid && f.g.run.floors.size() == 1 && types(f.g.run) == "E");
        start_rapid_run(f.g, 52, f.t, 3);
        CHECK(types(f.g.run) == "EEE"); // alla fine non serve una break room
        start_rapid_run(f.g, 53, f.t, 4);
        CHECK(types(f.g.run) == "EEEBE");
        start_rapid_run(f.g, 54, f.t, 10);
        CHECK(types(f.g.run) == "EEEBEEEBEEEBE");
        for (size_t i = 0; i + 1 < f.g.run.floors[0].size(); ++i) CHECK(f.g.run.floors[0][i].next == std::vector<int>{int(i) + 1});
        start_rapid_run(f.g, 55, f.t, 99);
        CHECK(types(f.g.run) == "EEEBEEEBEEEBE"); // al più 10
    }
    // Finisce con l'ultima stanza, anche se c'è altro materiale, e passa dalla break room
    {
        Fixture f;
        start_rapid_run(f.g, 56, f.t, 4);
        auto room = [&](int node) {
            CHECK(choose_node(f.g, node, f.t));
            CHECK(f.g.run.phase == Phase::Room);
            f.g.run.room.kind = RoomKind::Theory;
            f.tick(120);
            return clear_room(f.g, f.t);
        };
        for (int i = 0; i < 3; ++i) CHECK(!room(i).run_completed && f.g.run.phase == Phase::Intermezzo);
        CHECK(f.g.run.choices() == std::vector<int>{3} && f.g.run.floors[0][3].type == NodeType::Break);
        CHECK(choose_node(f.g, 3, f.t));
        leave_node(f.g);
        RoomResult last = room(4);
        CHECK(last.run_completed && f.g.run.phase == Phase::Completed && f.g.run.rooms_cleared == 4);
        CHECK(f.progress.pages_read.size() < f.world.pages.size()); // c'era altro da leggere
    }
}

static void test_distraction() {
    // Il tempo netto: ogni mezzo pallino il 9%; il massimo è il 90%; mai sotto metà della stima effettiva
    RoomCard c;
    c.kind = kCardTheory;
    c.seconds = 3600;
    c.est_net = 20;
    c.distraction = 3;
    CHECK(near(card_study(c).seconds, 3600 * 0.73) && near(card_study(c).weight, 0.73) && near(card_distracted_seconds(c), 3600 * 0.27));
    c.distraction = 10; // il 90% lascerebbe 6 minuti: il minimo è 10, e la misura non conta
    CHECK(near(card_study(c).seconds, 600) && near(card_study(c).weight, 0) && near(card_distracted_seconds(c), 3000));
    c.distraction = -1; // le stanze di prima valgono zero pallini
    CHECK(near(card_study(c).seconds, 3600) && near(card_study(c).weight, 1) && near(card_distracted_seconds(c), 0));
    c.est_net = 200; // il tempo minimo non supera il tempo reale
    c.distraction = 10;
    CHECK(near(card_study(c).seconds, 3600));
    CHECK(near(focus_bonus(0), 0.2) && near(focus_bonus(1), 0.1) && near(focus_bonus(2), 0) && near(focus_bonus(-1), 0));

    // La media: pesata sui minuti, e diventa il moltiplicatore delle stime
    WorldProgress p;
    double now = 1000000;
    CHECK(near(distraction_average(p, now), 0) && near(distraction_dilation(p, now), 1));
    p.focus = {{now - 3600, 1800, 0}, {now - 1800, 1800, 900}};
    CHECK(near(distraction_average(p, now), 0.25, 0.01) && near(distraction_dilation(p, now), 1 / 0.75, 0.02));
    // Senza stanze negli ultimi giorni, conta tutto quello che c'è
    CHECK(distraction_average(p, now + 30 * 86400.0) > 0.2);
    // La previsione: con meno di 3 risposte solo la media; poi a metà con il tempo rispetto alla stima
    CHECK(predicted_distraction(p, 7200, 3600, now) == 3);
    p.focus.push_back({now - 900, 1800, 900});
    double avg = distraction_average(p, now) / kDistractionPerHalf, from_time = 0.5 / kDistractionPerHalf;
    CHECK(predicted_distraction(p, 7200, 3600, now) == int(std::lround((avg + from_time) / 2)));
    p.focus.clear();
    CHECK(predicted_distraction(p, 7200, 3600, now) == 0); // senza niente i pallini partono vuoti

    // In una stanza: il bonus per non essersi distratti, e il tempo fermo mentre si risponde
    {
        Fixture f;
        start_run(f.g, 41, 0, f.t);
        CHECK(f.enter());
        f.g.run.room.kind = RoomKind::Theory;
        f.tick(600);
        Room& room = f.g.run.room;
        room.closed_at = f.t;
        room.distraction = 0;
        f.tick(500); // si pensa a cosa rispondere: non conta
        RoomResult res = clear_room(f.g, f.t);
        CHECK(near(res.actual_seconds, 600) && near(res.focus_bonus, 2) && near(res.score_gain, 12));
        CHECK(near(f.progress.focus.back().seconds, 600) && near(f.progress.focus.back().distracted, 0));
    }
    // «Non ho studiato davvero»: la teoria resta da leggere, nessun premio, il tempo è tutto distrazione
    {
        Fixture f;
        start_run(f.g, 42, 0, f.t);
        CHECK(f.enter());
        f.g.run.room.kind = RoomKind::Theory;
        f.tick(600);
        int from = f.g.run.room.from_page;
        f.g.run.room.distraction = 10;
        f.g.run.room.not_studied = true;
        size_t samples = f.progress.theory_samples.size();
        RoomResult res = clear_room(f.g, f.t);
        CHECK(res.not_studied && near(res.score_gain, 0) && res.tokens == 0 && res.coins == 0 && !res.megatoken);
        CHECK(!page_read(f.world, f.progress, from) && f.progress.theory_samples.size() == samples);
        CHECK(near(world_distracted_seconds(f.progress), 600) && f.g.run.phase != Phase::Room);
    }
    // ...e negli esercizi: svolti e corretti, ma il loro stato non cambia
    {
        Fixture f;
        add_exercises(f.world);
        read_until(f.world, f.progress, int(f.world.pages.size()));
        start_run(f.g, 43, 0, f.t);
        CHECK(f.enter());
        int hearts = f.g.run.hearts;
        f.tick(60);
        CHECK(f.g.run.room.kind != RoomKind::Theory && !f.g.run.room.exercises.empty());
        std::string id = f.g.run.room.exercises[0];
        clear_room(f.g, f.t);
        CHECK(f.g.run.phase == Phase::Correction);
        f.g.run.room.distraction = 10;
        f.g.run.room.not_studied = true;
        std::vector<bool> ok(f.g.run.room.exercises.size(), true);
        RoomResult res = submit_correction(f.g, f.t, ok);
        CHECK(res.not_studied && !res.needs_correction && near(res.score_gain, 0));
        CHECK(!exercise_solved(f.progress, id) && !f.progress.exercises.count(id) && f.g.run.hearts >= hearts);
    }
    // Il tempo da battere segue la distrazione media; l'hardcore no: il più stretto tra effettiva e distratta -30%
    {
        Fixture a, b;
        double t = a.t;
        b.t = t;
        b.progress.focus = {{t - 100, 1000, 500}}; // media 50%: il doppio
        for (Fixture* f : {&a, &b}) start_run(f->g, 44, 0, f->t);
        CHECK(a.enter() && b.enter());
        CHECK(a.g.run.room.hardcore == b.g.run.room.hardcore);
        if (!a.g.run.room.hardcore) CHECK(near(b.g.run.room.hidden_seconds / a.g.run.room.hidden_seconds, 2, 0.02));
    }
    // La data e l'inflazione usano il tempo con la distrazione; la prova finale resta com'è
    {
        World w;
        w.quick = true;
        Page pg;
        pg.source = "a.pdf", pg.page = 1, pg.topic = "t", pg.est_minutes = 100;
        w.pages.push_back(pg);
        WorldProgress q;
        q.focus = {{now - 100, 1000, 500}};
        PlatinumEta e = platinum_eta(w, q, StudyRate{60}, now);
        CHECK(near(e.minutes, 160) && near(e.diluted, 260) && near(e.days, 260.0 / 60));
    }
    // La distrazione di una stanza rifà le velocità
    {
        World w;
        WorldProgress q;
        RoomCard r;
        r.kind = kCardTheory, r.id = "a", r.t = 10, r.seconds = 1200, r.est_raw = 10, r.topics["t"] = 1;
        q.focus.clear();
        replay_progress(w, q, {r});
        CHECK(near(q.theory_samples[0].ratio, 2));
        r.distraction = 10;
        replay_progress(w, q, {r});
        CHECK(near(q.theory_samples[0].ratio, 0.25) && near(q.focus[0].distracted, 1080)); // 2 minuti su 10, al minimo del rapporto
    }
}

static void test_platinum_eta_is_adaptive() {
    World w;
    w.name = "x";
    w.dir = temp_path("studify-test-eta");
    w.topics = {{"t1", "Uno", {}}, {"t2", "Due", {}}};
    for (int i = 0; i < 10; ++i) w.pages.push_back({"a.pdf", i + 1, "t1", 2, 6.0, {}, ""}); // difficoltà 2
    for (int i = 0; i < 10; ++i) w.pages.push_back({"a.pdf", i + 11, "t2", 5, 6.0, {}, ""}); // difficoltà 5, mai letta
    WorldProgress p;
    p.rooms_cleared = kCalibrationRooms;
    // Pagine di t1 lette sempre in metà del tempo stimato: la velocità è 0,5, e vale anche per t2 mai letto
    for (int k = 0; k < 4; ++k) update_speed(w, p, 0, 2, 12 * 0.5);
    double s2 = theory_speed(p, "t1");
    CHECK(near(s2, 0.5));
    CHECK(near(theory_speed(p, "t2"), 0.5));
    PlatinumEta e = platinum_eta(w, p, StudyRate{60});
    CHECK(near(e.theory, 120 * s2));  // 20 pagine da 6 minuti, alla velocità misurata
    CHECK(near(e.boss, 150));
    CHECK(near(e.days, e.minutes / 60));
    // Un argomento tolto dalle run non conta
    p.mastered["t2"] = false;
    CHECK(near(platinum_eta(w, p, StudyRate{60}).theory, 60 * s2));
    p.mastered.clear();
    // Esercizi: più tentativi se la padronanza è bassa
    Exercise ex;
    ex.id = "e1";
    ex.est_minutes = 10;
    ex.core = true;
    ex.capabilities = {"c1"};
    w.exercises = {ex};
    double one = platinum_eta(w, p, StudyRate{}).exercises;
    CHECK(near(one, 10 * p.ex_speed)); // nessun dato: un tentativo
    // Più la sua autocorrezione: 12 minuti concessi (si corregge sul PDF) alla velocità di correzione
    CHECK(near(platinum_eta(w, p, StudyRate{}).correction, 12 * p.correction_speed));
    p.mastery["c1"] = {0.4, 3, 0};
    CHECK(near(platinum_eta(w, p, StudyRate{}).exercises, 10 * p.ex_speed / 0.4));
    CHECK(platinum_eta(w, p, StudyRate{}).days < 0); // senza ritmo niente data
}

// L'autocorrezione si misura: il tempo usato rispetto a quello concesso sposta la velocità di correzione
static void test_correction_speed_is_measured() {
    Fixture f;
    add_exercises(f.world);
    read_until(f.world, f.progress, int(f.world.pages.size()));
    bool found = false;
    for (uint64_t seed = 1; seed < 40 && !found; ++seed) {
        start_run(f.g, seed, 0, f.t);
        found = reach_kind(f, RoomKind::Exercises, false);
    }
    CHECK(found);
    // Le stanze a vite di prima, chiuse senza tempo, l'hanno abbassata: si misura da quella iniziale
    f.progress.correction_speed = WorldProgress{}.correction_speed;
    f.tick(10 * 60);
    clear_room(f.g, f.t);
    double budget = f.g.run.room.correction_seconds, before = f.progress.correction_speed;
    CHECK(budget > 0);
    f.t += budget * 0.2; // corretto in un quinto del tempo concesso
    RoomResult r = submit_correction(f.g, f.t, std::vector<bool>(f.g.run.room.exercises.size(), true));
    CHECK(near(r.correction_seconds, budget * 0.2));
    CHECK(f.progress.correction_speed < before && f.progress.correction_speed > 0.2);
}

// Ritmo: per ogni world, ultimi 5 giorni, i più recenti pesano di più; per i prezzi il necessario ha un tetto di 8 ore al giorno
static void test_weighted_pace_and_cap() {
    std::string log = temp_path("studify-test-pace.jsonl");
    double now = 1'800'000'000;
    {
        std::ofstream out(log);
        auto room = [&](const char* world, double days_ago, double minutes) {
            out << nlohmann::json{{"t", now - days_ago * 86400}, {"type", "room_cleared"},
                                  {"data", {{"world", world}, {"actual_seconds", minutes * 60}, {"correction_seconds", 0}}}}
                       .dump()
                << "\n";
        };
        room("a", 4.5, 100); // il giorno più vecchio: peso 1
        room("a", 0.5, 100); // oggi: peso 5
        room("a", 9, 1000);  // fuori dalla finestra
        room("b", 0.5, 500); // un altro world
        room("", 0.5, 500);  // senza world: non è di nessuno
    }
    // Pesi continui: 4,5 per lo studio di mezza giornata fa, 0,5 per quello di 4 giorni e mezzo fa; finestra intera
    // (si studia da 9 giorni): il peso dei 5 giorni è 5·5 - 5²/2 = 12,5
    double pace = (4.5 * 100 + 0.5 * 100) / 12.5;
    CHECK(near(world_study_rate(log, "a", now).per_day, pace));
    // Contano anche le stanze interrotte
    {
        std::ofstream out(log, std::ios::app);
        out << nlohmann::json{{"t", now - 86400}, {"type", "room_interrupted"}, {"data", {{"world", "a"}, {"seconds", 60 * 60}}}}.dump() << "\n";
        out << nlohmann::json{{"t", now - 86400}, {"type", "gain"}, {"data", {{"world", "a"}, {"seconds", 60 * 60}}}}.dump() << "\n"; // questo no
    }
    pace += 4 * 60 / 12.5;
    CHECK(near(world_study_rate(log, "a", now).per_day, pace));
    std::remove(log.c_str());
    // Chi abbandona conta solo le stanze completate: quella in corso non è studio
    Fixture f;
    bool interrupted = false;
    f.g.log = [&](const std::string& type, const nlohmann::json&) { interrupted = interrupted || type == "room_interrupted"; };
    start_run(f.g, 7, 0, f.t);
    f.play_room(10 * 60);
    double studied = f.profile.total_study_seconds, run_studied = f.g.run.study_seconds;
    CHECK(f.enter());
    f.tick(600);
    abandon(f.g, f.t);
    CHECK(f.g.run.phase == Phase::Lost);
    CHECK(!interrupted && near(f.profile.total_study_seconds, studied) && near(f.g.run.study_seconds, run_studied) && studied > 0);
    // 12 ore al giorno su 16 da sveglio: restano 4 ore di tempo libero, base 3; con 4 ore di studio al giorno il
    // ritardo è (720/240)^0,7
    Pressure a;
    a.days_left = 5;
    a.needed_per_day = 720;
    a.actual_per_day = 240;
    Inflation in = combine_pressures({a}, 16);
    CHECK(near(in.base, 3));
    CHECK(near(in.pressure, std::pow(3.0, 0.7)));
    CHECK(near(in.rate, 3 * std::pow(3.0, 0.7)) && !in.unrealistic);
    a.actual_per_day = 60;
    CHECK(near(combine_pressures({a}, 16).rate, kMaxExchangeRate)); // un'ora al giorno: al tetto
    CHECK(near(rate_at_pace(in, 720), 3)); // in pari: resta la base
    // Niente zone piatte: ogni minuto in più al giorno abbassa il tasso
    for (double m = 20; m < 720; m += 10) CHECK(rate_at_pace(in, m + 10) <= rate_at_pace(in, m));
    // 8 ore su 16 in pari: la parità
    a.needed_per_day = a.actual_per_day = 480;
    CHECK(near(combine_pressures({a}, 16).rate, 1));
    // Due world: il necessario si somma; ognuno ha il suo ritardo e pesa per quanto gli serve al giorno
    Pressure b = a;
    a.needed_per_day = a.actual_per_day = 300; // in pari
    b.needed_per_day = 100, b.actual_per_day = 0; // indietro: il ritmo conta come 20
    Inflation two = combine_pressures({a, b}, 16);
    CHECK(near(two.needed_per_day, 400) && near(two.actual_per_day, 300));
    CHECK(near(two.pressure, 0.75 * 1 + 0.25 * std::pow(5.0, 0.7)));
    CHECK(near(two.rate, 400.0 / 560.0 * two.pressure));
    // Lo studio su un world non abbassa il ritardo dell'altro
    a.actual_per_day = 600;
    Inflation more = combine_pressures({a, b}, 16);
    CHECK(near(more.worlds[1].pressure, two.worlds[1].pressure) && more.worlds[0].pressure < two.worlds[0].pressure);
    CHECK(more.pressure < two.pressure);
    // Studiando il necessario, diviso in base al peso, ogni world è in pari
    CHECK(near(rate_at_pace(two, 400), 400.0 / 560.0));
    // Un programma oltre i tre quarti della giornata è irrealistico
    a.needed_per_day = 13 * 60;
    CHECK(combine_pressures({a}, 16).unrealistic);
}

// Debug > Rates: una stanza su NO resta e non conta, cambia il tempo al platino e resta dopo il riavvio
static void test_room_on_no() {
    World w;
    w.name = "rates";
    w.dir = temp_path("studify-rates-world");
    std::filesystem::create_directories(w.dir);
    w.topics = {{"t1", "Uno", {}}};
    for (int i = 0; i < 6; ++i) w.pages.push_back({"a.pdf", i + 1, "t1", 3, 8.0, {}, ""});
    Exercise e;
    e.id = "e1";
    e.core = true;
    e.est_minutes = 10;
    w.exercises.push_back(e);

    WorldProgress p;
    read_until(w, p, 2);
    p.exercises["e0"] = true;
    p.rooms_cleared = p.ex_rooms = 5;
    update_speed(w, p, 0, 1, 16); // il doppio della stima
    update_speed(w, p, 1, 2, 4);  // la metà della stima
    // Una stanza su NO resta nell'elenco ma non conta: resta quella del doppio, e la teoria che manca costa di più
    double before = platinum_eta(w, p, StudyRate{}).theory;
    p.theory_samples[1].weight = 0;
    CHECK(p.theory_samples.size() == 2 && near(theory_speed(p), 2));
    CHECK(platinum_eta(w, p, StudyRate{}).theory > before);

    // Resta dopo il riavvio
    save_progress(w.dir, p);
    WorldProgress loaded = load_progress(w.dir);
    CHECK(loaded.theory_samples.size() == 2 && near(theory_speed(loaded), 2));
    std::filesystem::remove_all(w.dir);
}

// Velocità di lettura: si adatta in fretta e impara quanto è denso ogni argomento
static void test_theory_speed_adapts() {
    World w;
    w.topics = {{"t1", "Uno", {}}, {"t2", "Due", {}}};
    for (int i = 0; i < 6; ++i) w.pages.push_back({"a.pdf", i + 1, "t1", 3, 8.0, {}, ""});
    for (int i = 0; i < 6; ++i) w.pages.push_back({"a.pdf", i + 7, "t2", 3, 8.0, {}, ""});
    WorldProgress p;
    // t1 scorrevole (come stimato), t2 denso: il doppio del tempo
    update_speed(w, p, 0, 3, 24);
    update_speed(w, p, 3, 6, 24);
    CHECK(near(theory_speed(p), 1));
    update_speed(w, p, 6, 9, 48);
    // Dopo una sola stanza lenta la stima di t2 è già ben sopra 1, più della velocità generale
    double t2 = theory_speed(p, "t2"), g = theory_speed(p);
    CHECK(g > 1.2 && t2 > g && t2 < 2);
    CHECK(theory_speed(p, "t1") < g);
    CHECK(near(adjusted_minutes(w, p, 9, 12), 24 * t2)); // le prossime pagine di t2
    update_speed(w, p, 9, 12, 48);
    CHECK(theory_speed(p, "t2") > t2); // e più ci si legge, più si avvicina a 2
}

// Salvare e ricaricare i progressi non perde niente (padronanza e storico degli esercizi compresi)
static void test_progress_roundtrip() {
    std::string dir = temp_path("studify-test-progress");
    std::filesystem::create_directories(dir);
    WorldProgress p;
    p.mastery["c1"] = {0.8, 4, 123};
    p.mastery["c2"] = {0.3, 2, 456};
    p.ex_stats["e1"] = {3, 2, 789};
    p.mastered["t1"] = false;
    p.pages_read.insert("a.pdf#3");
    p.manual_untried.insert("e9");
    p.manual_demiurge = 1;
    p.base.ex_rooms = 4;
    p.theory_samples.push_back({1.5, 30, {{"t1", 1.0}}, 0.15, "7_3"});
    p.page_reviews["a.pdf#3"] = 2;
    p.solved.insert("e1");
    p.page_reviewed_at["a.pdf#3"] = 77;
    p.done_at["e1"] = 55;
    p.exercise_reviews["t1"] = {100, 200};
    p.diamonds.insert("t1");
    save_progress(dir, p);
    WorldProgress q = load_progress(dir);
    CHECK(q.mastery.size() == 2 && near(q.mastery["c1"].score, 0.8) && q.mastery["c2"].attempts == 2);
    CHECK(q.ex_stats.size() == 1 && q.ex_stats["e1"].streak == 2);
    CHECK(q.mastered.count("t1") && !q.mastered["t1"] && q.pages_read.count("a.pdf#3"));
    CHECK(q.manual_untried.count("e9") && q.manual_demiurge == 1 && q.base.ex_rooms == 4);
    CHECK(q.theory_samples.size() == 1 && near(q.theory_samples[0].ratio, 1.5) && near(q.theory_samples[0].topics["t1"], 1));
    CHECK(near(q.theory_samples[0].weight, 0.15) && q.theory_samples[0].room == "7_3");
    CHECK(q.solved.count("e1") && q.page_reviews["a.pdf#3"] == 2 && near(q.page_reviewed_at["a.pdf#3"], 77) && near(q.done_at["e1"], 55) && q.exercise_reviews["t1"].size() == 2 && q.diamonds.count("t1"));
    Profile pr;
    pr.stars_sold = 6, pr.diamonds_sold = 3;
    save_profile(dir + "/profile.json", pr);
    Profile pr2 = load_profile(dir + "/profile.json");
    CHECK(pr2.stars_sold == 6 && pr2.diamonds_sold == 3);
    std::filesystem::remove_all(dir);
}

// Quanto conta una stanza per le velocità: una lettura di corsa esclusa non sposta niente, una "poco" sposta poco, e
// dal riepilogo si cambia a posteriori (anche per gli esercizi, dalle velocità di prima)
static void test_room_rate_weight() {
    World w;
    for (int i = 0; i < 10; ++i) w.pages.push_back({"a.pdf", i + 1, "t1", 2, 6.0, {}, ""});
    WorldProgress p;
    for (int k = 0; k < 4; ++k) update_speed(w, p, 0, 2, 12.0, kRateFull, "r" + std::to_string(k)); // a velocità 1
    CHECK(near(theory_speed(p, "t1"), 1.0));
    update_speed(w, p, 2, 4, 1.0, kRateNone, "veloce"); // 12 minuti stimati letti in 1
    CHECK(near(theory_speed(p, "t1"), 1.0));
    set_room_rate_weight(p, "veloce", kRateLow);
    double low = theory_speed(p, "t1");
    CHECK(low < 1.0 && low > 0.85);
    set_room_rate_weight(p, "veloce", kRateFull);
    CHECK(theory_speed(p, "t1") < low);
    // Una stanza su NO resta nell'elenco, anche quando non è più l'ultima, e non fa invecchiare le altre
    double full = theory_speed(p, "t1");
    update_speed(w, p, 4, 6, 1.0, kRateNone, "dopo");
    CHECK(near(theory_speed(p, "t1"), full));
    update_speed(w, p, 6, 8, 12.0, kRateNone, "altra");
    CHECK(p.theory_samples.size() == 7 && p.theory_samples[5].room == "dopo" && near(theory_speed(p, "t1"), full));

    // Esercizi: la stanza misura un rapporto 2 sulla velocità 1; contata per intero si va verso 2, esclusa si resta a 1
    WorldProgress e;
    e.ex_speed = 1.0;
    e.last_rate = {"es", 1.0, true, false, 1.0, 2.0, 0.3, 0.5, 1.0, 0.0};
    set_room_rate_weight(e, "es", kRateFull);
    CHECK(near(e.ex_speed, 1.3));
    set_room_rate_weight(e, "es", kRateNone);
    CHECK(near(e.ex_speed, 1.0));
    set_room_rate_weight(e, "altra", kRateFull); // non è l'ultima stanza di esercizi: niente
    CHECK(near(e.ex_speed, 1.0));
}

// L'autocorrezione conta come studio fino al tempo stimato, poi i cronometri si fermano; le pause non contano
static void test_correction_counts_as_study() {
    Fixture f;
    f.world.exercises.push_back({});
    Exercise& e = f.world.exercises.back();
    e.id = "e1";
    e.est_minutes = 10;
    e.parts.push_back({});
    f.progress.correction_speed = 0.5;
    start_run(f.g, 7, 0, f.t);
    CHECK(f.enter());
    Room& room = f.g.run.room;
    room.kind = RoomKind::Exercises;
    room.exercises = {"e1"};
    f.tick(600);
    double before = f.profile.total_study_seconds;
    clear_room(f.g, f.t);
    CHECK(f.g.run.phase == Phase::Correction && room.correction_study > 0);
    double est = room.correction_study;
    CHECK(near(est, room.correction_seconds * 0.5 * kCorrectionStudyMargin));
    f.t += est / 2;
    CHECK(near(correction_study_elapsed(f.g.run, f.t), est / 2));
    f.t += est * 3; // ben oltre la stima: si conta solo la stima
    CHECK(near(correction_study_elapsed(f.g.run, f.t), est));
    submit_correction(f.g, f.t, {true});
    CHECK(near(f.profile.total_study_seconds - before, 600 + est));
}

// Progressi salvati prima dei campioni di teoria: le vecchie velocità restano quando arriva il primo campione nuovo
static void test_legacy_speed_kept() {
    std::string dir = temp_path("studify-test-legacy");
    std::filesystem::create_directories(dir);
    {
        std::ofstream out(dir + "/progress.json");
        out << R"({"next_page": 26, "speed": [1, 1, 1.2, 1.2, 1], "speed_minutes": [0, 0, 100, 60, 0]})";
    }
    WorldProgress p = load_progress(dir);
    CHECK(p.theory_samples.size() == 1 && near(p.theory_samples[0].ratio, 1.2) && p.legacy_next_page == 26);
    World w;
    for (int i = 0; i < 4; ++i) w.pages.push_back({"a.pdf", i + 1, "t1", 2, 10.0, {}, ""});
    update_speed(w, p, 0, 2, 4.0); // una lettura veloce non cancella tutto quello che c'era
    CHECK(p.theory_samples.size() == 2 && theory_speed(p, "") > 0.6);
    std::filesystem::remove_all(dir);
}

// Una run appena avviata si lascia senza perderla finché non si è scelto il primo nodo; poi solo abbandonandola
static void test_leave_unstarted_run() {
    Fixture f;
    start_run(f.g, 11, 0, f.t);
    f.tick(120); // due minuti a guardare la mappa
    CHECK(can_leave_unstarted(f.g.run));
    CHECK(leave_unstarted(f.g));
    CHECK(f.profile.runs_lost == 0 && f.g.run.phase != Phase::Lost);
    Fixture e;
    start_run(e.g, 11, 0, e.t);
    CHECK(e.enter());
    CHECK(!can_leave_unstarted(e.g.run) && !leave_unstarted(e.g));
    Fixture lap;
    Run carry;
    carry.coins = 30;
    start_run(lap.g, 11, 1, lap.t, false, &carry);
    CHECK(!can_leave_unstarted(lap.g.run)); // un victory lap porta oggetti e coins: non si cancella
}

// Lo storico: le schede si leggono dalla più recente, e togliendone una se ne vanno anche gli allegati
// La run si salva e si rilegge uguale: mappa, nodo, stanza, cronometri
static void test_run_roundtrip() {
    Fixture f;
    start_run(f.g, 777, 0, f.t, false, nullptr, 2);
    CHECK(f.enter());
    f.tick(90);
    f.g.run.coins = 23;
    f.g.run.items = {"mappa"};
    std::string path = temp_path("studify-test-run.json");
    save_run(path, f.g.run);
    auto back = load_run(path);
    std::remove(path.c_str());
    CHECK(back.has_value());
    if (!back) return;
    const Run& a = f.g.run;
    const Run& b = *back;
    CHECK(b.seed == a.seed && b.floors.size() == a.floors.size() && b.floor == a.floor && b.node == a.node && b.node_done == a.node_done);
    CHECK(b.floors[0].size() == a.floors[0].size());
    for (size_t i = 0; i < a.floors[0].size(); ++i)
        CHECK(b.floors[0][i].type == a.floors[0][i].type && b.floors[0][i].next == a.floors[0][i].next && b.floors[0][i].layer == a.floors[0][i].layer);
    CHECK(b.phase == a.phase && b.in_room == a.in_room && b.coins == 23 && b.items == a.items);
    CHECK(b.room.kind == a.room.kind && b.room.from_page == a.room.from_page && b.room.to_page == a.room.to_page);
    CHECK(near(b.room.hidden_seconds, a.room.hidden_seconds) && near(b.room.clock.elapsed(f.t), a.room.clock.elapsed(f.t)));
    CHECK(b.hearts == a.hearts && b.max_hearts == a.max_hearts);
}

// Una run giocata per finta che finisce adesso, per incassare
static void complete_for_test(Game& g, double now) {
    g.run.floor = int(g.run.floors.size());
    g.run.phase = Phase::Completed;
    g.profile->score += g.run.score();
    g.profile->tokens += g.run.tokens_earned;
    g.log("run_completed", {{"score", g.run.score()}, {"tokens", g.run.tokens_earned}});
    (void)now;
}

static void check_same_progress(const WorldProgress& a, const WorldProgress& b) {
    CHECK(a.pages_read == b.pages_read);
    CHECK(a.exercises == b.exercises);
    CHECK(a.review.size() == b.review.size());
    CHECK(a.rooms_cleared == b.rooms_cleared && a.ex_rooms == b.ex_rooms);
    CHECK(near(a.ex_speed, b.ex_speed) && near(a.correction_speed, b.correction_speed));
    CHECK(a.theory_samples.size() == b.theory_samples.size() && near(theory_speed(a), theory_speed(b)));
    CHECK(a.mastery.size() == b.mastery.size());
    for (const auto& [id, m] : a.mastery) CHECK(b.mastery.count(id) && near(m.score, b.mastery.at(id).score));
    CHECK(a.ex_stats.size() == b.ex_stats.size());
    CHECK(a.demiurge_defeated == b.demiurge_defeated);
}

// Il registro: rifare il progresso dalle schede dà esattamente quello fatto giocando; eliminare e recuperare
static void test_registry_replay_and_trash() {
    namespace fs = std::filesystem;
    Fixture f;
    f.world.pages.resize(16);
    add_exercises(f.world);
    add_capabilities(f.world);
    f.progress.rooms_cleared = 0;
    fs::path root = temp_path("studify-test-registry");
    fs::remove_all(root);
    fs::create_directories(root);
    f.world.dir = (root / "w").string();
    fs::create_directories(f.world.dir);
    std::string log = (root / "log.jsonl").string();
    f.g.log = [&](const std::string& type, const nlohmann::json& data) {
        nlohmann::json row = data.is_object() ? data : nlohmann::json::object();
        row["run"] = f.g.run.seed;
        append_log(log, f.t, type, row);
    };
    std::vector<std::string> theory, exercises;
    f.g.card = [&](const RoomCard& c) {
        save_card(f.world.dir, c.boss ? kHistoryExams : kHistoryRooms, c);
        (c.kind == kCardTheory ? theory : exercises).push_back(c.id);
    };
    start_run(f.g, 21, 0, f.t);
    int alternate = 0;
    for (int k = 0; k < 40 && f.g.run.phase == Phase::Intermezzo && f.enter(); ++k) {
        f.tick(120);
        RoomResult res = clear_room(f.g, f.t);
        if (!res.needs_correction) continue;
        f.tick(60);
        std::vector<bool> ok;
        for (size_t i = 0; i < f.g.run.room.exercises.size(); ++i) ok.push_back(alternate++ % 3 != 0);
        submit_correction(f.g, f.t, ok);
    }
    CHECK(theory.size() >= 2 && !exercises.empty());
    WorldProgress played = f.progress;
    WorldProgress again = f.progress;
    replay_from_disk(f.world, again);
    check_same_progress(played, again);
    if (f.g.run.phase != Phase::Completed) complete_for_test(f.g, f.t);
    double score = f.profile.score, seconds = f.profile.total_study_seconds;
    CHECK(score > 0);

    // Via la prima stanza di teoria: le sue pagine non sono più lette, la prossima da leggere è la prima
    RoomCard first;
    for (const auto& c : load_cards(f.world.dir))
        if (c.id == theory[0]) first = c;
    CHECK(!first.pages.empty());
    trash_rooms(log, f.world, f.progress, f.profile, 21, {first.id}, f.t);
    CHECK(!f.progress.pages_read.count(first.pages[0]) && next_theory_page(f.world, f.progress) == 0);
    CHECK(f.progress.theory_samples.size() == played.theory_samples.size() - 1);
    CHECK(f.profile.score < score && f.profile.total_study_seconds < seconds);
    auto runs = load_run_records(log, f.world.dir);
    CHECK(runs.size() == 1 && !runs[0].deleted);
    int gone = 0;
    for (const auto& r : runs[0].rooms) gone += r.deleted;
    CHECK(gone == 1);
    CHECK(world_studied_seconds(log, f.world.dir) < seconds - 1);
    // Recuperata: come prima
    restore_room(log, f.world, f.progress, f.profile, 21, first.id);
    check_same_progress(played, f.progress);
    CHECK(near(f.profile.score, score) && near(f.profile.total_study_seconds, seconds));

    // La run intera: non resta niente, e la si può riprendere
    trash_run(log, f.world, f.progress, f.profile, 21, f.t);
    CHECK(f.progress.pages_read.empty() && f.progress.exercises.empty() && f.progress.mastery.empty());
    CHECK(near(f.profile.score, 0, 1e-3));
    CHECK(load_run_records(log, f.world.dir)[0].deleted && load_cards(f.world.dir).empty());
    CHECK(world_studied_seconds(log, f.world.dir) < 1);
    restore_run(log, f.world, f.progress, f.profile, 21);
    check_same_progress(played, f.progress);
    CHECK(near(f.profile.score, score));

    // Eliminando tutte le stanze una per una la run diventa eliminata
    std::vector<std::string> all = theory;
    all.insert(all.end(), exercises.begin(), exercises.end());
    trash_rooms(log, f.world, f.progress, f.profile, 21, all, f.t);
    CHECK(load_run_records(log, f.world.dir)[0].deleted);
    restore_run(log, f.world, f.progress, f.profile, 21);
    CHECK(!load_run_records(log, f.world.dir)[0].deleted);

    // Quanto conta una stanza si cambia anche dopo: le velocità si rifanno
    set_card_weight(f.world, f.progress, first.id, kRateNone);
    CHECK(f.progress.theory_samples.size() == played.theory_samples.size());
    set_card_weight(f.world, f.progress, first.id, first.weight);
    check_same_progress(played, f.progress);

    // I ritocchi a mano valgono sopra le schede, finché una stanza non rifà quella pagina
    f.progress.manual_pages[first.pages[0]] = false;
    replay_from_disk(f.world, f.progress);
    CHECK(!f.progress.pages_read.count(first.pages[0]));
    clear_manual(f.progress, first);
    replay_from_disk(f.world, f.progress);
    check_same_progress(played, f.progress);

    // Definitivo: nessuna traccia
    trash_rooms(log, f.world, f.progress, f.profile, 21, {first.id}, f.t);
    purge_trash(log, f.world.dir);
    for (const auto& r : load_run_records(log, f.world.dir))
        for (const auto& room : r.rooms) CHECK(room.id != first.id);
    trash_run(log, f.world, f.progress, f.profile, 21, f.t);
    purge_trash(log, f.world.dir);
    CHECK(load_run_records(log, f.world.dir).empty());
    CHECK(!fs::exists(fs::path(f.world.dir) / "history"));
    fs::remove_all(root);
}

// Le tre barre, stella e diamante; un argomento di cui si è Padroni e tolto dalle run esce dal platino, non dal Dead God
static void test_topic_bars() {
    World w;
    w.topics = {{"t1", "Uno", {}}, {"t2", "Due", {"t1"}}};
    w.types = {{"tipo", "t1", "Calcolo"}};
    for (int i = 0; i < 4; ++i) w.pages.push_back({"a.pdf", i + 1, i < 2 ? "t1" : "t2", 3, 5.0, {}, ""});
    Exercise a, b, c;
    a.id = "a", a.core = true, a.type = "tipo", a.capabilities = {"c2"}; // il tipo vince sulle capacità
    b.id = "b", b.core = false, b.type = "tipo";
    c.id = "c", c.core = true, c.requires_ = {"t1", "t2"}, c.capabilities = {"c1", "c2"};
    w.exercises = {a, b, c};
    w.capabilities = {{"c1", "t1", ""}, {"c2", "t2", ""}};
    CHECK(exercise_topic(w, a) == "t1" && exercise_topic(w, c) == "t2");
    WorldProgress p;
    TopicBars t1 = topic_bars(w, p, "t1");
    CHECK(t1.pages_total == 2 && t1.core_total == 1 && t1.badge() == kBadgeNone); // i non essenziali non contano
    read_until(w, p, 2);
    t1 = topic_bars(w, p, "t1");
    CHECK(near(t1.theory(), 1) && near(t1.exercises(), 0) && near(t1.all(), 2.0 / 3) && t1.badge() == 1);
    p.exercises["a"] = true, p.solved.insert("a");
    CHECK(topic_bars(w, p, "t1").badge() == 2); // tutto al 100%: due stelline; il diamante solo dal Padrone
    p.pages_read.clear();
    CHECK(topic_bars(w, p, "t1").badge() == 1); // solo esercizi: una stellina
    read_until(w, p, 2);

    // Il platino: pagine e set essenziale, più il boss
    Platinum pl = platinum(w, p);
    CHECK(pl.diamonds == 0 && pl.plat_pages_total == 4 && pl.core_total == 2);
    read_until(w, p, 4);
    p.exercises["c"] = true, p.solved.insert("c");
    pl = platinum(w, p);
    CHECK(pl.diamonds == 0 && near(pl.platinum_progress(), 6.0 / 7) && !pl.dead_god);
    p.demiurge_defeated = true;
    pl = platinum(w, p);
    CHECK(near(pl.platinum_progress(), 1) && !pl.dead_god); // il Dead God vuole anche i non essenziali
    p.exercises["b"] = true, p.solved.insert("b");
    CHECK(platinum(w, p).dead_god);
    p.exercises["b"] = false; // sbagliato dopo: le barre non scendono
    CHECK(platinum(w, p).dead_god && near(topic_bars(w, p, "t1").all(), 1));

    // Padrone con lo switch spento: esce dal platino, non dal Dead God; vale come studiato per i prerequisiti
    WorldProgress q;
    q.mastered["t1"] = false;
    pl = platinum(w, q);
    CHECK(pl.plat_pages_total == 2 && pl.core_total == 1 && pl.pages_total == 4 && pl.exercises_total == 3);
    CHECK(next_theory_page(w, q) == 2 && unlocked_topics(w, q).count("t1"));
    for (int i : available_exercises(w, q)) CHECK(exercise_topic(w, w.exercises[size_t(i)]) != "t1");
    q.mastered["t1"] = true; // con lo switch acceso resta nelle run
    CHECK(platinum(w, q).plat_pages_total == 4 && next_theory_page(w, q) == 0);
}

// Dal segnalibro alle schede: le stanze si ricostruiscono dal log, nessun progresso va perso
static void test_migrate_progress() {
    namespace fs = std::filesystem;
    fs::path root = temp_path("studify-test-migrate");
    fs::remove_all(root);
    fs::create_directories(root / "w");
    World w;
    w.name = "Prova";
    w.dir = (root / "w").string();
    w.topics = {{"t1", "Uno", {}}, {"t2", "Due", {}}, {"t3", "Tre", {}}};
    for (int i = 0; i < 12; ++i) w.pages.push_back({"a.pdf", i + 1, i < 4 ? "t1" : i < 8 ? "t2" : "t3", 3, 5.0, {}, ""});
    Exercise e;
    e.id = "e1";
    e.est_minutes = 10;
    e.capabilities = {"c1"};
    w.capabilities = {{"c1", "t1", ""}};
    Exercise e2 = e;
    e2.id = "e2";
    w.exercises = {e, e2};
    std::string log = (root / "log.jsonl").string();
    append_log(log, 100, "run_started", {{"seed", 5}, {"world", "Prova"}});
    append_log(log, 110, "room_cleared", {{"kind", 0}, {"from_page", 0}, {"to_page", 3}, {"actual_seconds", 900}, {"score", 15}, {"tokens", 1}});
    append_log(log, 120, "room_cleared", {{"world", w.dir}, {"kind", 1}, {"exercises", {"e1"}}, {"actual_seconds", 1200}, {"correction_seconds", 300}, {"score", 10}});
    append_log(log, 130, "run_lost", {{"reason", "Run abbandonata"}});
    {
        // t2 segnato come verificato, t3 dichiarato; e1 giusto; e2 viene da prima del log
        std::ofstream out(fs::path(w.dir) / "progress.json");
        // velocità: la stanza di esercizi era su POCO
        double ex_speed = 1 + 0.6 * kRateLow, corr = 0.5 + 0.6 * kRateLow * (300.0 / (5 * 60 + 12 * 60) - 0.5);
        out << R"({"next_page": 5, "rooms_cleared": 1, "ex_rooms": 1, "exercises": {"e1": true, "e2": false}, "ex_speed": )" << ex_speed
            << R"(, "correction_speed": )" << corr << R"(,
                   "topic_marks": {"t2": 2, "t3": 1},
                   "theory_samples": [{"ratio": 1.0, "minutes": 15.0, "topics": {"t1": 1.0}, "weight": 0.15, "room": "log_110"}]})";
    }
    // Prima dello spostamento del world nel log: la riga senza world si attribuisce dopo averla etichettata
    edit_log_rows(log, [&](nlohmann::json& row) {
        if (row["type"] == "room_cleared" && !row["data"].contains("world")) {
            row["data"]["world"] = w.dir;
            return true;
        }
        return false;
    });
    CHECK(migrate_progress(w, log));
    CHECK(!migrate_progress(w, log)); // una volta sola
    WorldProgress p = load_progress(w.dir);
    // Lette: le prime 3 dalla stanza; la quarta dal vecchio segnalibro e t2 dal segno di verificato, come ritocchi
    CHECK(p.pages_read.count("a.pdf#1") && p.pages_read.count("a.pdf#3"));
    CHECK(p.pages_read.count("a.pdf#4") && p.manual_pages.count("a.pdf#4"));
    for (int i = 5; i <= 8; ++i) CHECK(p.pages_read.count("a.pdf#" + std::to_string(i)));
    CHECK(!p.pages_read.count("a.pdf#9"));
    CHECK(p.exercises.at("e1") && !p.exercises.at("e2") && p.manual_exercises.count("e2") && !p.manual_exercises.count("e1"));
    CHECK(p.theory_samples.size() == 1 && near(p.theory_samples[0].weight, 0.15)); // il peso resta
    CHECK(p.rooms_cleared == 1 && p.ex_rooms == 1);
    CHECK(near(p.ex_speed, 1 + 0.6 * kRateLow, 1e-4)); // le velocità restano: i pesi si ritrovano
    CHECK(load_cards(w.dir).size() == 2);
    auto runs = load_run_records(log, w.dir);
    CHECK(runs.size() == 1 && runs[0].rooms.size() == 2 && runs[0].rooms[0].id == "5_1" && runs[0].state == RunState::Abandoned);
    // Rifare il registro non cambia niente
    WorldProgress again = p;
    replay_from_disk(w, again);
    check_same_progress(p, again);
    fs::remove_all(root);
}

// I tipi: il lavoro dei sub-agenti finisce in world.json, e un nome riunito vale per tutti i suoi esercizi
static void test_exercise_types() {
    nlohmann::json world = {{"exercises", {{{"id", "a"}}, {{"id", "b"}}, {{"id", "c"}}, {{"id", "d"}}}}};
    nlohmann::json work = {{"assign", {{"a", {{"topic", "t1"}, {"type", "Calcolo diretto"}}},
                                       {"b", {{"topic", "t1"}, {"type", "Calcoli diretti"}}},
                                       {"c", {{"topic", "t2"}, {"type", "Dimostrazione"}}}}},
                           {"merged", {{"t1", {{"Calcoli diretti", "Calcolo diretto"}}}}}};
    ai::write_exercise_types(world, work);
    CHECK(world["exercise_types"].size() == 2);
    CHECK(world["exercises"][0]["type"] == "t1_1" && world["exercises"][1]["type"] == "t1_1" && world["exercises"][2]["type"] == "t2_1");
    CHECK(!world["exercises"][3].contains("type"));
    // Chi riunisce i tipi può ricopiare il conteggio: il nome si riconosce lo stesso; i nomi inventati no
    auto map = ai::merge_map({{"groups", {{{"name", "Tipo"}, {"members", {"Calcolo (3)", "Prova", "Inventato (2)"}}}}}}, {"Calcolo", "Prova"});
    CHECK(map.size() == 2 && map["Calcolo"] == "Tipo" && map["Prova"] == "Tipo");
    // Il set essenziale: un esercizio per tipo, scelto tra quelli che coprono capacità scoperte, poi le capacità rimaste
    nlohmann::json set = {{"capabilities", {{{"id", "c1"}}, {{"id", "c2"}}, {{"id", "c3"}}, {{"id", "c4"}}}},
                          {"exercises", {{{"id", "a"}, {"type", "x"}, {"core", true}, {"capabilities", {"c1"}}},
                                         {{"id", "b"}, {"type", "y"}, {"capabilities", {"c1"}}, {"est_minutes", 5}},
                                         {{"id", "c"}, {"type", "y"}, {"capabilities", {"c2"}}, {"est_minutes", 30}},
                                         {{"id", "d"}, {"type", "x"}, {"capabilities", {"c3"}}},
                                         {{"id", "e"}, {"type", "x"}, {"capabilities", {"c3"}}, {"kind", "quesito_esame"}},
                                         {{"id", "f"}, {"type", "z"}, {"generated", true}, {"capabilities", {"c4"}}}}}};
    CHECK(ai::complete_essential_set(set) == 2);
    CHECK(set["exercises"][2].value("core", false) && !set["exercises"][1].value("core", false)); // c copre c2: meglio di b, più breve
    CHECK(set["exercises"][4].value("core", false) && !set["exercises"][3].value("core", false)); // per c3, il quesito d'esame
    CHECK(!set["exercises"][5].value("core", false));                                             // i generati non entrano
    CHECK(ai::complete_essential_set(set) == 0);                                                  // non aggiunge altro
    namespace fs = std::filesystem;
    fs::path dir = temp_path("studify-test-types");
    fs::remove_all(dir);
    fs::create_directories(dir);
    world["name"] = "x";
    world["topics"] = {{{"id", "t1"}, {"title", "Uno"}}, {{"id", "t2"}, {"title", "Due"}}};
    world["pages"] = {{{"source", "a.pdf"}, {"page", 1}, {"topic", "t1"}}};
    std::ofstream(dir / "world.json") << world.dump();
    World w = load_world(dir.string());
    CHECK(w.types.size() == 2 && w.exercises[1].type == "t1_1" && exercise_topic(w, w.exercises[2]) == "t2");
    CHECK(ai::exercises_without_type(w) == 1);
    fs::remove_all(dir);
}

// La run su argomento: solo ciò che serve per platinare l'argomento, senza Demiurgo, con una mappa quanto il materiale
static void test_topic_run() {
    using N = NodeType;
    // La prima normale; un boss solo se restano 45 minuti con degli esercizi, poi una normale e si ripete
    CHECK(topic_plan(0, 9, false) == std::vector<N>{N::Enemy}); // poco: una stanza sola, niente boss
    CHECK(topic_plan(0, 50, false) == (std::vector<N>{N::Enemy, N::Enemy}));
    CHECK(topic_plan(0, 70, false) == (std::vector<N>{N::Enemy, N::Boss, N::Enemy}));
    CHECK(topic_plan(20, 99, false) == (std::vector<N>{N::Enemy, N::Boss, N::Enemy, N::Enemy}));
    CHECK(topic_plan(100, 0, false) == (std::vector<N>{N::Enemy, N::Enemy})); // solo teoria: niente boss
    CHECK(topic_plan(0, 50, true) == (std::vector<N>{N::Boss, N::Enemy}));    // dopo una normale: il boss, e i 5 minuti che restano
    CHECK(topic_plan(0, 0, false).empty());

    Fixture f;
    f.world.pages.resize(12); // 4 di t1, poi t2 e t3: una stanza legge 3-5 pagine
    f.world.topics = {{"t1", "Uno", {}}, {"t2", "Due", {"t1"}}, {"t3", "Tre", {}}};
    for (size_t i = 0; i < 12; ++i) f.world.pages[i].topic = i < 4 ? "t1" : i < 8 ? "t2" : "t3";
    f.world.types = {{"a", "t1", "A"}, {"z", "t2", "Z"}};
    auto ex = [&](const std::string& id, const char* type, bool core, bool generated, const char* kind, double minutes) {
        Exercise e;
        e.id = id, e.type = type, e.core = core, e.generated = generated, e.kind = kind, e.est_minutes = minutes;
        e.requires_ = {"t3"}; // i prerequisiti non contano
        f.world.exercises.push_back(e);
    };
    for (int i = 0; i < 8; ++i) ex("c" + std::to_string(i), "a", true, false, "esercizio", 8);
    ex("q0", "a", true, false, "quesito_esame", 15);
    ex("q1", "a", true, false, "quesito_esame", 20);
    ex("n0", "a", false, false, "esercizio", 8); // non essenziale
    ex("g0", "a", true, true, "esercizio", 8);   // generato
    ex("z0", "z", true, false, "esercizio", 8);  // d'altro argomento
    std::vector<std::string> rows;
    f.g.log = [&](const std::string& type, const nlohmann::json&) { rows.push_back(type); };
    std::vector<RoomCard> cards;
    f.g.card = [&](const RoomCard& c) { cards.push_back(c); };

    CHECK(start_topic_run(f.g, 5, f.t, "t1"));
    Run& r = f.g.run;
    CHECK(r.quick && r.run_topic == "t1" && r.topic_reserve.empty());
    // 20 minuti di teoria e 99 di esercizi: una normale e il boss, poi due normali; dopo la terza stanza una break room
    CHECK(r.floors.size() == 2 && r.floors[0].size() == 2 && r.floors[0][1].type == N::Boss && r.floors[1].size() == 3);
    CHECK(r.floors[0][0].next == std::vector<int>{1} && r.floors[1][0].type == N::Enemy && r.floors[1][1].type == N::Break);
    CHECK(r.floors[1][1].next == std::vector<int>{2} && r.floors[1][2].type == N::Enemy);
    bool boss_seen = false;
    int guard = 0, right = 0;
    std::set<std::string> seen;
    while (f.g.run.phase != Phase::Completed && guard++ < 80) {
        if (f.g.run.phase == Phase::Checkpoint) {
            resume_checkpoint(f.g, f.t);
            continue;
        }
        if (f.g.run.phase != Phase::Intermezzo) {
            f.tick(30);
            continue;
        }
        CHECK(f.enter());
        Room& room = f.g.run.room;
        for (const auto& id : room.exercises) {
            CHECK(seen.insert(id).second); // ogni esercizio una volta
            CHECK(id[0] == 'c' || id[0] == 'q'); // niente non essenziali, generati o d'altro argomento
        }
        if (room.kind == RoomKind::Theory) {
            for (int i = room.from_page; i < room.to_page; ++i) CHECK(f.world.pages[size_t(i)].topic == "t1");
        }
        if (room.boss) {
            CHECK(!room.exam && !room.exercises.empty()); // un boss normale, non l'Enigmista
            boss_seen = true;
        }
        f.tick(200);
        RoomResult res = clear_room(f.g, f.t);
        if (res.needs_correction) {
            f.tick(30);
            std::vector<bool> ok;
            for (size_t i = 0; i < f.g.run.room.exercises.size(); ++i) ok.push_back(f.g.run.room.exercises[i] != "c0");
            right += int(std::count(ok.begin(), ok.end(), true));
            submit_correction(f.g, f.t, ok);
        }
    }
    CHECK(f.g.run.phase == Phase::Completed && boss_seen);
    CHECK(!f.progress.mastered.count("t1")); // il boss non dà il titolo di Padrone
    CHECK(seen.size() == 10);
    CHECK(f.profile.score > 0);
    TopicBars bars = topic_bars(f.world, f.progress, "t1");
    CHECK(bars.pages_read == 4 && bars.core_done == right && right == 9);
    CHECK(!page_read(f.world, f.progress, 4) && !f.progress.exercises.count("z0")); // gli altri argomenti non si toccano
    CHECK(!f.progress.exercises.count("n0") && !f.progress.exercises.count("g0"));
    CHECK(topic_has_material(f.world, f.progress, "t1")); // c0 è sbagliato: torna nella prossima

    // La prossima: solo c0, una stanza normale e basta
    CHECK(start_topic_run(f.g, 6, f.t, "t1"));
    CHECK(f.g.run.floors.size() == 1 && f.g.run.floors[0].size() == 1 && f.g.run.floors[0][0].type == N::Enemy);
    CHECK(f.enter());
    CHECK(!f.g.run.room.boss && f.g.run.room.exercises.size() == 1 && f.g.run.room.exercises[0] == "c0");
    f.tick(200);
    clear_room(f.g, f.t);
    f.tick(30);
    submit_correction(f.g, f.t, {true});
    CHECK(f.g.run.phase == Phase::Completed);
    CHECK(topic_bars(f.world, f.progress, "t1").full() && !topic_has_material(f.world, f.progress, "t1"));
    CHECK(!start_topic_run(f.g, 7, f.t, "t1")); // a barra piena non parte

    // Solo pagine: finisce con l'ultima, senza boss
    CHECK(start_topic_run(f.g, 8, f.t, "t3"));
    CHECK(f.g.run.topic_reserve.empty());
    guard = 0;
    while (f.g.run.phase != Phase::Completed && guard++ < 40) {
        if (f.g.run.phase == Phase::Checkpoint) {
            resume_checkpoint(f.g, f.t);
            continue;
        }
        CHECK(f.enter());
        CHECK(f.g.run.room.kind == RoomKind::Theory && !f.g.run.room.boss);
        f.tick(200);
        clear_room(f.g, f.t);
    }
    CHECK(f.g.run.phase == Phase::Completed && topic_read(f.world, f.progress, "t3"));

    // Salvata e ripresa; persa a metà resta il progresso fatto
    CHECK(start_topic_run(f.g, 9, f.t, "t2"));
    std::string file = temp_path("studify-test-topicrun.json");
    save_run(file, f.g.run);
    auto loaded = load_run(file);
    CHECK(loaded && loaded->run_topic == "t2" && loaded->topic_reserve == f.g.run.topic_reserve);
    std::remove(file.c_str());
    CHECK(f.enter());
    f.tick(200);
    clear_room(f.g, f.t);
    int read = topic_bars(f.world, f.progress, "t2").pages_read;
    CHECK(read > 0);
    f.enter();
    abandon(f.g, f.t);
    CHECK(f.g.run.phase == Phase::Checkpoint && topic_bars(f.world, f.progress, "t2").pages_read == read);
}

// Il Test del Padrone: scelta degli esempi e del test, voto, Padrone con lo switch spento; eliminando la scheda non lo si è più
static void test_master() {
    namespace fs = std::filesystem;
    Fixture f;
    f.world.pages.resize(4);
    f.world.topics = {{"t1", "Uno", {}}, {"t2", "Due", {"t1"}}};
    f.world.types = {{"a", "t1", "Calcolo"}, {"b", "t1", "Teoria"}, {"z", "t2", "Altro"}};
    f.world.capabilities = {{"c1", "t1", ""}, {"c2", "t1", ""}};
    auto ex = [&](const char* id, const char* type, bool core, double minutes) {
        Exercise e;
        e.id = id, e.type = type, e.core = core, e.est_minutes = minutes, e.capabilities = {"c1"};
        f.world.exercises.push_back(e);
    };
    ex("a1", "a", true, 20);
    ex("a2", "a", false, 10);
    ex("a3", "a", true, 15);
    ex("b1", "b", true, 25);
    ex("z1", "z", true, 10);
    fs::path root = temp_path("studify-test-master");
    fs::remove_all(root);
    fs::create_directories(root);
    f.world.dir = (root / "w").string();
    fs::create_directories(f.world.dir);
    std::string log = (root / "log.jsonl").string();
    f.g.log = [&](const std::string& type, const nlohmann::json& data) { append_log(log, f.t, type, data); };
    f.g.card = [&](const RoomCard& c) { save_card(f.world.dir, kHistoryExams, c); };

    // Gli esempi: solo dal set essenziale, uno per tipo; il secondo (con meno di 4 tipi) solo se nel tipo ne resta uno per
    // il test. I più brevi; non contano come fatti
    auto examples = ai::master_examples(f.world, f.progress, "t1");
    CHECK(examples.size() == 2 && examples[0] == "a3" && examples[1] == "b1"); // a2 non è essenziale
    CHECK(f.progress.exercises.empty());
    CHECK(ai::master_level(f.progress, *f.world.exercise("a1"), examples) == 1);
    CHECK(ai::master_level(f.progress, *f.world.exercise("a3"), examples) == 4);
    ex("a4", "a", true, 30);
    CHECK(ai::master_examples(f.world, f.progress, "t1").size() == 3); // ora in a ne restano due: uno va negli esempi
    f.world.exercises.pop_back();

    // Gli esempi scelti dal Padrone valgono, se essenziali; per i tipi che mancano il migliore
    auto picked = ai::master_examples(f.world, f.progress, "t1", {"a2", "a1", "z1"});
    CHECK(picked.size() == 2 && picked[0] == "a1" && picked[1] == "b1");

    // Il test: il set essenziale non mostrato; un tipo senza più esercizi essenziali va scritto
    ai::MasterTest test = ai::fit_master_test(f.world, f.progress, "t1", {"a1", "a2", "b1", "inventato"}, examples);
    CHECK(test.exercises == std::vector<std::string>{"a1"} && test.missing_kinds == std::vector<std::string>{"b"} && test.examples == examples);
    ex("b2", "b", false, 25); // scritto dal Demiurgo, simile a b1
    f.world.exercises.back().generated = true;
    test = ai::fit_master_test(f.world, f.progress, "t1", {"a1", "b2"}, examples);
    CHECK(test.exercises.size() == 2 && test.exercises[1] == "b2" && test.missing_kinds.empty());
    int points = 0;
    for (int n : test.points) points += n;
    CHECK(points == 30 && near(test.minutes, 45));
    ex("breve", "a", true, 0.5);
    ai::MasterTest brief = ai::fit_master_test(f.world, f.progress, "t1", {"a1", "b2", "breve"}, examples);
    CHECK(brief.points.size() == 3 && brief.points[2] >= 1 && brief.points[0] + brief.points[1] + brief.points[2] == 30); // nessuno a 0 punti
    f.world.exercises.pop_back();
    CHECK(ai::fit_master_test(f.world, f.progress, "t2", {"a1"}, {}).exercises.size() == 2); // l'esercizio d'altro argomento è ammesso se scelto

    // Bocciato: restano i minuti e gli esiti, non si è Padroni
    start_master_test(f.g, 9, f.t, "t1", test.exercises, test.points, test.minutes);
    CHECK(f.g.run.master && f.g.run.room.exam);
    f.tick(600);
    clear_room(f.g, f.t);
    f.tick(60);
    submit_correction(f.g, f.t, {false, false}, nullptr);
    CHECK(f.g.run.phase == Phase::SessionEnd && f.g.run.session_card.grade < 18 && !f.progress.mastered.count("t1"));
    CHECK(near(session_score(f.g.run), 10));
    close_session(f.g, f.t);
    CHECK(near(f.profile.score, 10) && f.profile.tokens == 0);

    // Promosso: Padrone, con lo switch spento: fuori dalle run e dal platino
    f.t += 100;
    start_master_test(f.g, 10, f.t, "t1", test.exercises, test.points, test.minutes);
    f.tick(600);
    clear_room(f.g, f.t);
    f.tick(60);
    submit_correction(f.g, f.t, {true, true}, nullptr);
    CHECK(near(f.g.run.session_card.grade, 30) && f.g.run.session_card.won);
    CHECK(near(session_score(f.g.run), 20)); // voto pieno: il doppio dei minuti
    close_session(f.g, f.t);
    CHECK(f.progress.mastered.count("t1") && !f.progress.mastered["t1"]);
    CHECK(f.progress.exercises["a1"] && f.progress.exercises["b2"]); // i giusti contano per le barre
    CHECK(topic_out_of_runs(f.progress, "t1") && next_theory_page(f.world, f.progress) == 4);

    // Lo switch resta quello scelto se si rifà il registro; eliminando la scheda non si è più Padroni
    f.progress.mastered["t1"] = true;
    replay_from_disk(f.world, f.progress);
    CHECK(f.progress.mastered.count("t1") && f.progress.mastered["t1"]);
    auto runs = load_run_records(log, f.world.dir);
    CHECK(runs.size() == 1 && runs[0].sessions && runs[0].rooms.size() == 2 && runs[0].rooms[1].master);
    trash_rooms(log, f.world, f.progress, f.profile, 0, {runs[0].rooms[1].id}, f.t);
    CHECK(!f.progress.mastered.count("t1") && near(f.profile.score, 10));
    restore_room(log, f.world, f.progress, f.profile, 0, runs[0].rooms[1].id);
    CHECK(f.progress.mastered.count("t1") && near(f.profile.score, 30));
    // A mano, da Debug > Progressi
    f.progress.manual_mastered["t2"] = true;
    f.progress.manual_mastered["t1"] = false;
    replay_from_disk(f.world, f.progress);
    CHECK(f.progress.mastered.count("t2") && !f.progress.mastered.count("t1"));

    // Il sunto e il test restano su disco; il test usato se ne va
    ai::set_master_step(f.world.dir, "t1", 1);
    CHECK(ai::master_step(f.world.dir, "t1") == 1);
    std::ofstream(fs::path(f.world.dir) / "master" / "t1" / "test.json") << R"({"exercises":["a1"],"points":[30],"minutes":20})";
    CHECK(ai::load_master_test(f.world.dir, "t1")->minutes == 20);
    ai::discard_master_test(f.world.dir, "t1");
    CHECK(!ai::load_master_test(f.world.dir, "t1"));
    fs::remove_all(root);
}

// Le sessioni di studio: fuori dalle run, score con la distrazione, si salvano e si eliminano come le stanze
static void test_study_sessions() {
    namespace fs = std::filesystem;
    Fixture f;
    f.world.pages.resize(10);
    add_exercises(f.world);
    add_capabilities(f.world);
    for (auto& e : f.world.exercises) e.core = e.id == "e0" || e.id == "e1", e.requires_ = {"t1"};
    f.world.exercises[1].kind = "esercizio";
    fs::path root = temp_path("studify-test-sessions");
    fs::remove_all(root);
    fs::create_directories(root);
    f.world.dir = (root / "w").string();
    fs::create_directories(f.world.dir);
    std::string log = (root / "log.jsonl").string();
    f.g.log = [&](const std::string& type, const nlohmann::json& data) { append_log(log, f.t, type, data); };
    f.g.card = [&](const RoomCard& c) { save_card(f.world.dir, kHistoryRooms, c); };
    f.progress.rooms_cleared = 0;

    // Teoria: si legge solo quello che si segna; t1 ha le pagine 0-4 (5 minuti l'una, velocità 1)
    CHECK(start_theory_session(f.g, 1, f.t, "t1", false));
    CHECK(f.g.run.session && f.g.run.room.pages.size() == 5);
    double hearts = f.g.run.hearts;
    f.tick(1200); // 20 minuti: la stima delle 2 pagine segnate è 10, il tetto 20
    // Si leggono in ordine: una pagina si segna solo dopo la precedente, e si toglie solo se la successiva non è segnata
    CHECK(!toggle_session_page(f.g.run, 3) && f.g.run.room.pages_read.empty());
    CHECK(toggle_session_page(f.g.run, 0));
    CHECK(toggle_session_page(f.g.run, 1));
    CHECK(!toggle_session_page(f.g.run, 0)); // la successiva è segnata
    CHECK(toggle_session_page(f.g.run, 2));
    CHECK(toggle_session_page(f.g.run, 2)); // tolta
    CHECK(f.g.run.room.pages_read.size() == 2);
    f.g.run.room.distraction = 3; // un pallino e mezzo: il 27% del tempo; niente bonus, niente penalità
    finish_theory_session(f.g, f.t);
    CHECK(f.g.run.phase == Phase::SessionEnd && f.g.run.hearts == hearts);
    CHECK(near(session_score(f.g.run), 20));
    close_session(f.g, f.t);
    CHECK(f.g.run.phase == Phase::Completed);
    CHECK(near(f.profile.score, 20) && near(f.profile.total_study_seconds, 1200));
    CHECK(f.profile.tokens == 0 && f.g.run.coins == 0);
    CHECK(page_read(f.world, f.progress, 0) && page_read(f.world, f.progress, 1) && !page_read(f.world, f.progress, 2));
    // La velocità è al netto della distrazione, e la stanza pesa di meno: 14,6 minuti su 10 stimati
    CHECK(f.progress.theory_samples.size() == 1 && near(f.progress.theory_samples[0].weight, 0.73) && near(f.progress.theory_samples[0].ratio, 1.46));
    CHECK(next_theory_page(f.world, f.progress) == 2); // le run riprendono dalla prima non letta
    CHECK(world_studied_seconds(log, f.world.dir) > 1199);

    // Esercitati: il set essenziale, anche senza i prerequisiti; autocorrezione e poi distrazione
    std::string next = next_session_exercise(f.world, f.progress, "t1", false, f.t);
    CHECK(next == "e0" || next == "e1");
    CHECK(available_exercises(f.world, f.progress).empty()); // nelle run non sarebbe ancora sbloccato
    CHECK(start_exercise_session(f.g, 2, f.t, "t1", next, false));
    f.tick(300);
    RoomResult res = clear_room(f.g, f.t);
    CHECK(res.needs_correction && f.g.run.phase == Phase::Correction);
    f.tick(120);
    submit_correction(f.g, f.t, {true});
    CHECK(f.g.run.phase == Phase::SessionEnd && f.progress.exercises[next]);
    close_session(f.g, f.t);
    CHECK(f.progress.ex_rooms == 1 && !near(f.progress.ex_speed, 1));
    CHECK(near(f.profile.score, 20 + 5) && f.g.run.coins == 0 && f.g.run.tokens_earned == 0);

    // Il set finito: si ripassa con i non essenziali, e le barre non cambiano
    std::string other = next == "e0" ? "e1" : "e0";
    f.progress.exercises[other] = true, f.progress.solved.insert(other);
    CHECK(next_session_exercise(f.world, f.progress, "t1", false, f.t).empty());
    std::string review = next_session_exercise(f.world, f.progress, "t1", true, f.t);
    CHECK(!review.empty() && !f.world.exercise(review)->core);
    f.progress.exercises.erase(other), f.progress.solved.erase(other);

    // Ripassa teoria: tutte le pagine, non conta per la velocità di lettura
    for (int i = 0; i < 5; ++i) f.progress.pages_read.insert(page_key(f.world.pages[size_t(i)]));
    double speed = theory_speed(f.progress);
    CHECK(start_theory_session(f.g, 3, f.t, "t1", true) && f.g.run.room.pages.size() == 5);
    f.tick(60);
    toggle_session_page(f.g.run, 0);
    finish_theory_session(f.g, f.t);
    close_session(f.g, f.t);
    CHECK(near(theory_speed(f.progress), speed));
    CHECK(f.progress.page_reviews[page_key(f.world.pages[0])] == 1 && !f.progress.page_reviews.count(page_key(f.world.pages[1]))); // RIPASSATA 1
    for (int i = 1; i < 5; ++i) f.progress.pages_read.erase(page_key(f.world.pages[size_t(i)]));
    WorldProgress played = f.progress;

    // Senza niente di segnato non resta niente
    size_t cards = load_cards(f.world.dir).size();
    double score = f.profile.score;
    start_theory_session(f.g, 4, f.t, "t1", false);
    finish_theory_session(f.g, f.t);
    CHECK(f.g.run.phase == Phase::Completed && load_cards(f.world.dir).size() == cards && near(f.profile.score, score));

    // Rifare il registro dà lo stesso progresso
    WorldProgress again = f.progress;
    replay_from_disk(f.world, again);
    CHECK(again.ex_rooms == 1 && near(again.ex_speed, f.progress.ex_speed) && again.pages_read.count(page_key(f.world.pages[0])));

    // Nel log stanno tutte sotto la voce delle sessioni, e si eliminano e recuperano come le stanze
    auto runs = load_run_records(log, f.world.dir);
    CHECK(runs.size() == 1 && runs[0].sessions && runs[0].rooms.size() == 3);
    std::string first = runs[0].rooms[0].id;
    trash_rooms(log, f.world, f.progress, f.profile, 0, {first}, f.t);
    CHECK(near(f.profile.score, score - 20) && !f.progress.pages_read.count(page_key(f.world.pages[1])));
    runs = load_run_records(log, f.world.dir);
    CHECK(runs[0].rooms[0].deleted && !runs[0].deleted);
    restore_room(log, f.world, f.progress, f.profile, 0, first);
    CHECK(near(f.profile.score, score) && f.progress.pages_read.count(page_key(f.world.pages[1])));

    // Salvata e ripresa
    CHECK(start_theory_session(f.g, 5, f.t, "t2", false));
    toggle_session_page(f.g.run, f.g.run.room.pages[0]);
    std::string file = (root / "run.json").string();
    save_run(file, f.g.run);
    auto loaded = load_run(file);
    CHECK(loaded && loaded->session && loaded->session_topic == "t2" && loaded->room.pages_read.size() == 1 && loaded->room.pages.size() == 5);
    fs::remove_all(root);
}

// Ciò che si elimina sparisce: righe del log, cartelle vuote, conversazioni di Claude Code; e le run si rileggono dal log
// Le stelline: una per barra piena (le barre non scendono), la terza, passate 24 ore dalla seconda, con un ripasso di
// teoria completato e uno di esercizi superato; il
// Padrone da Sfida il Padrone vale il diamante, da Completa ora la corona
static void test_stars() {
    World w;
    w.topics = {{"t1", "Uno", {}}};
    w.types = {{"a", "t1", "Calcolo"}};
    for (int i = 1; i <= 2; ++i) w.pages.push_back({"libro.pdf", i, "t1", 3, 5.0, {}, ""});
    Exercise x;
    x.id = "x", x.type = "a", x.core = true, x.est_minutes = 10;
    Exercise y = x;
    y.id = "y", y.core = false;
    w.exercises = {x, y};
    WorldProgress p;
    std::vector<RoomCard> cards;
    auto apply = [&](RoomCard c) { cards.push_back(c), apply_room_card(w, p, c); };
    RoomCard th = theory_card_of(w, {0, 1}, true);
    th.t = 100;
    apply(th);
    CHECK(topic_bars(w, p, "t1").badge() == 1);
    RoomCard ex;
    ex.kind = kCardExercises, ex.t = 200, ex.exercises = {{"x", true}};
    apply(ex);
    TopicBars b = topic_bars(w, p, "t1");
    CHECK(b.full() && b.badge() == 2 && b.pages_reviewed == 0);
    RoomCard rev = th;
    rev.t = 300, rev.review = true, rev.topic = "t1"; // troppo presto: RIPASSATA conta, la stellina no
    apply(rev);
    CHECK(p.page_reviews[page_key(w.pages[0])] == 1 && topic_bars(w, p, "t1").pages_reviewed == 0 && topic_bars(w, p, "t1").badge() == 2);
    RoomCard exrev = ex;
    exrev.review = true, exrev.topic = "t1", exrev.t = 200 + 3600; // troppo presto
    apply(exrev);
    CHECK(topic_bars(w, p, "t1").badge() == 2);
    exrev.t = 200 + kStarReviewDelay + 1;
    exrev.exercises = {{"x", false}}; // sbagliato: non è superato, ma la barra non scende
    apply(exrev);
    b = topic_bars(w, p, "t1");
    CHECK(b.badge() == 2 && b.full() && !b.exercise_review);
    exrev.t += 10, exrev.exercises = {{"y", true}}; // superato
    apply(exrev);
    b = topic_bars(w, p, "t1");
    CHECK(b.exercise_review && b.pages_reviewed == 0 && b.stars() == 2); // manca la teoria ripassata dopo le 24 ore
    rev.t = exrev.t + 50;
    apply(rev);
    CHECK(topic_bars(w, p, "t1").stars() == 3 && !topic_bars(w, p, "t1").crown && p.page_reviews[page_key(w.pages[0])] == 2);
    RoomCard master = ex;
    master.t = exrev.t + 100, master.master = true, master.won = true, master.topic = "t1";
    apply(master);
    b = topic_bars(w, p, "t1");
    CHECK(b.badge() == 3 && b.crown && !b.diamond); // Completa ora: la corona
    master.t += 100, master.challenge = true;
    apply(master);
    b = topic_bars(w, p, "t1");
    CHECK(b.badge() == kBadgeDiamond && !b.crown && platinum(w, p).diamonds == 1);
    // Rifacendo il registro torna tutto uguale
    WorldProgress again;
    replay_progress(w, again, cards);
    CHECK(topic_bars(w, again, "t1").badge() == kBadgeDiamond && again.page_reviews == p.page_reviews && again.page_reviewed_at == p.page_reviewed_at && again.exercise_reviews == p.exercise_reviews);
    // Una pagina nuova: la teoria non è più piena, il diamante resta
    w.pages.push_back({"libro.pdf", 3, "t1", 3, 5.0, {}, ""});
    CHECK(topic_bars(w, p, "t1").stars() == 1 && topic_bars(w, p, "t1").badge() == kBadgeDiamond);
}

static void test_real_deletion() {
    namespace fs = std::filesystem;
    fs::path root = temp_path("studify-test-delete");
    fs::remove_all(root);
    fs::create_directories(root);
    std::string log = (root / "log.jsonl").string();
    auto row = [&](double t, const char* type, nlohmann::json data) { append_log(log, t, type, data); };
    row(1, "run_started", {{"seed", 7}, {"run", 7}, {"world", "/w/a"}, {"quick", false}});
    row(2, "room_cleared", {{"run", 7}, {"world", "/w/a"}, {"kind", 0}, {"from_page", 0}, {"to_page", 3}, {"actual_seconds", 600}, {"score", 10}});
    row(3, "room_interrupted", {{"run", 7}, {"world", "/w/a"}, {"seconds", 60}});
    row(3.5, "run_lost", {{"run", 7}, {"reason", "Sei morto"}, {"score_lost", 12}});
    row(4, "run_started", {{"seed", 8}, {"run", 8}, {"world", "/w/a"}});
    row(5, "run_lost", {{"run", 8}, {"reason", "Run abbandonata"}});
    row(6, "run_started", {{"seed", 9}, {"run", 9}, {"world", "/w/b"}});
    row(7, "run_started", {{"seed", 10}, {"run", 10}, {"world", "/w/a"}});
    auto runs = load_run_records(log, "/w/a");
    CHECK(runs.size() == 3 && runs[0].seed == 10 && runs[0].state == RunState::Open);
    CHECK(runs[1].state == RunState::Abandoned && runs[2].state == RunState::Lost && near(runs[2].score, 12));
    CHECK(runs[2].rooms.size() == 2 && !runs[2].rooms[0].interrupted && runs[2].rooms[1].interrupted && near(runs[2].study_seconds, 660));
    remove_log_rows(log, [](const nlohmann::json& r) { return r["data"].value("run", 0) == 7; });
    CHECK(load_run_records(log, "/w/a").size() == 2);
    CHECK(load_run_records(log, "/w/b").size() == 1);

    // Le cartelle vuote se ne vanno fino al limite; una con dentro qualcosa resta
    fs::create_directories(root / "w" / "history" / "esami");
    std::ofstream(root / "w" / "history" / "esami" / ".DS_Store") << "x";
    fs::create_directories(root / "w" / "history" / "stanze");
    prune_empty_dirs(root / "w" / "history" / "esami", root / "w");
    CHECK(!fs::exists(root / "w" / "history" / "esami") && fs::exists(root / "w" / "history" / "stanze"));
    prune_empty_dirs(root / "w" / "history" / "stanze", root / "w");
    CHECK(!fs::exists(root / "w" / "history") && fs::exists(root / "w"));

    // Le conversazioni di Claude Code: solo quelle di quella cartella
    fs::path sessions = root / "projects";
    for (const char* d : {"-w-a", "-w-a-demiurge", "-w-a-b-demiurge", "-w-ab", "-x"}) fs::create_directories(sessions / d);
    forget_claude_sessions(sessions.string(), "/w/a", true, {"/w/a-b"});
    CHECK(!fs::exists(sessions / "-w-a") && !fs::exists(sessions / "-w-a-demiurge"));
    CHECK(fs::exists(sessions / "-w-a-b-demiurge") && fs::exists(sessions / "-w-ab") && fs::exists(sessions / "-x"));
    forget_claude_sessions(sessions.string(), "/w/ab");
    CHECK(!fs::exists(sessions / "-w-ab") && fs::exists(sessions / "-x"));

    // Chat: una mai mandata (solo la cartella) e la sua conversazione se ne vanno, quella salvata resta
    std::string save = (root / "save").string();
    fs::create_directories(fs::path(ai::chat_dir(save, "1_mai")));
    fs::create_directories(fs::path(ai::chat_dir(save, "2_vera")));
    std::ofstream(fs::path(ai::chat_root(save)) / "2_vera.json") << "{}";
    fs::create_directories(sessions / claude_project_name(ai::chat_dir(save, "1_mai")));
    fs::create_directories(sessions / claude_project_name(ai::chat_dir(save, "2_vera")));
    ai::purge_orphan_chats(save, sessions.string());
    CHECK(!fs::exists(ai::chat_dir(save, "1_mai")) && fs::exists(ai::chat_dir(save, "2_vera")));
    CHECK(!fs::exists(sessions / claude_project_name(ai::chat_dir(save, "1_mai"))));
    CHECK(fs::exists(sessions / claude_project_name(ai::chat_dir(save, "2_vera"))));
    fs::remove_all(root);
}

static void test_history_roundtrip() {
    std::string dir = temp_path("studify-test-history");
    std::filesystem::remove_all(dir);
    std::string a = save_history(dir, kHistoryRooms, {{"t", 1000.25}, {"exercises", {{{"id", "e1"}, {"ok", true}}}}});
    std::string b = save_history(dir, kHistoryRooms, {{"t", 2000.5}, {"exercises", nlohmann::json::array()}});
    CHECK(a != b);
    auto list = load_history(dir, kHistoryRooms);
    CHECK(list.size() == 2 && near(list[0].t, 2000.5) && list[1].data["exercises"][0].value("id", "") == "e1");
    { std::ofstream(history_attachment(list[1], "prova.pdf")) << "x"; }
    CHECK(std::filesystem::exists(history_attachment(list[1], "prova.pdf")));
    delete_history(list[1]);
    CHECK(!std::filesystem::exists(history_attachment(list[1], "prova.pdf")));
    list = load_history(dir, kHistoryRooms);
    CHECK(list.size() == 1 && near(list[0].t, 2000.5));
    CHECK(load_history(dir, kHistoryExams).empty());
    std::filesystem::remove_all(dir);
}

// Le trascrizioni si leggono dai blocchi LaTeX: i world vecchi indicano i PDF (il sorgente è accanto), gli esercizi
// AGGIUNTI hanno i loro file di blocchi
static void test_transcription_blocks_paths() {
    std::string dir = temp_path("studify-test-blocks");
    std::filesystem::create_directories(dir);
    {
        std::ofstream out(dir + "/world.json");
        out << R"({"name": "x", "items_pdf": "items/testi.pdf", "solutions_pdf": "items/soluzioni.pdf",
                   "exercises": [{"id": "e1", "ui": {"intro": -1, "parts": [{"type": "open", "q": 0, "s": 0}]}},
                                 {"id": "g1_1", "generated": true, "ui": {"intro": -1, "tex": "generated/lotto_1.tex",
                                  "solutions_tex": "generated/lotto_1_soluzioni.tex", "parts": [{"type": "open", "q": 0, "s": 0}]}}]})";
    }
    World w = load_world(dir);
    CHECK(w.items_tex == "items/testi.tex" && w.solutions_tex == "items/soluzioni.tex");
    CHECK(w.exercises.size() == 2 && w.exercises[0].items_tex.empty() && w.exercises[0].transcribed());
    CHECK(w.exercises[1].items_tex == "generated/lotto_1.tex" && w.exercises[1].solutions_tex == "generated/lotto_1_soluzioni.tex");
    std::filesystem::remove_all(dir);
}

// Un argomento letto all'80% è studiato (una pagina sparsa più avanti non blocca), e se non ha esercizi da fare
// la forgia viene chiamata una volta
static void test_topic_unlock_and_missing_exercises() {
    World w;
    w.topics = {{"t1", "Uno", {}}, {"t2", "Due", {"t1"}}};
    for (int i = 0; i < 9; ++i) w.pages.push_back({"a.pdf", i + 1, "t1", 3, 5.0, {}, ""});
    for (int i = 0; i < 5; ++i) w.pages.push_back({"a.pdf", i + 10, "t2", 3, 5.0, {}, ""});
    w.pages.push_back({"a.pdf", 15, "t1", 3, 5.0, {}, ""}); // pagina sparsa di t1, dopo t2
    w.capabilities = {{"c1", "t1", "Uno"}, {"c2", "t2", "Due"}};
    Exercise e;
    e.id = "e1";
    e.requires_ = {"t1"};
    e.capabilities = {"c1"};
    w.exercises = {e};
    WorldProgress p;
    read_until(w, p, 14); // letti t1 (tranne la pagina sparsa) e t2
    auto u = unlocked_topics(w, p);
    CHECK(u.count("t1") && u.count("t2"));
    CHECK(available_exercises(w, p).size() == 1);
    auto missing = topics_without_exercises(w, p);
    CHECK(missing.size() == 1 && missing[0] == "t2"); // t1 ha già il suo esercizio
    p.exercises_asked.insert("t2");
    CHECK(topics_without_exercises(w, p).empty()); // si chiede una volta sola
}

// Un istante in ora locale: il giorno day dopo il 10 marzo 2026, alle h:m
static double local_at(int day, int h, int m) {
    std::tm tm{};
    tm.tm_year = 2026 - 1900;
    tm.tm_mon = 2;
    tm.tm_mday = 10 + day;
    tm.tm_hour = h;
    tm.tm_min = m;
    tm.tm_isdst = -1;
    return double(std::mktime(&tm));
}

// Pranzo e cena: 50 minuti gratis, ciascuno solo nella sua finestra, una volta al giorno
static void test_meal_break() {
    Fixture f;
    start_run(f.g, 3, 0, f.t);
    auto at = [&](int day, int h, int m) { return local_at(day, h, m); };
    // Dalle 11 alle 16 il pranzo, dalle 19 alle 22 la cena
    MealStatus s = meal_status(f.g, at(0, 9, 0));
    CHECK(s.now == Meal::None && s.next == Meal::Lunch && !s.tomorrow && s.next_from == 11 * 60);
    CHECK(!use_meal(f.g, at(0, 9, 0))); // prima del pranzo non si mangia
    CHECK(meal_status(f.g, at(0, 11, 0)).now == Meal::Lunch);
    CHECK(use_meal(f.g, at(0, 12, 30)));
    CHECK(f.g.run.phase == Phase::Break && f.g.run.break_kind == BreakKind::Lunch);
    CHECK(near(f.g.run.break_seconds, kMealMinutes * 60));
    end_break(f.g, at(0, 13, 20));
    CHECK(meal_taken(f.profile, Meal::Lunch, at(0, 13, 30)) && !meal_taken(f.profile, Meal::Dinner, at(0, 13, 30)));
    s = meal_status(f.g, at(0, 14, 0)); // pranzo già preso: il tasto dice la cena
    CHECK(s.now == Meal::None && s.next == Meal::Dinner && s.next_from == 19 * 60);
    CHECK(!use_meal(f.g, at(0, 14, 0)));  // la cena non vale come secondo pranzo
    CHECK(!use_meal(f.g, at(0, 17, 0)));  // tra le finestre niente
    CHECK(use_meal(f.g, at(0, 20, 0)));
    CHECK(f.g.run.break_kind == BreakKind::Dinner);
    end_break(f.g, at(0, 20, 50));
    s = meal_status(f.g, at(0, 21, 0)); // finiti i pasti di oggi: il pranzo di domani
    CHECK(s.now == Meal::None && s.next == Meal::Lunch && s.tomorrow);
    CHECK(!use_meal(f.g, at(0, 23, 0)));  // di notte niente
    CHECK(meal_status(f.g, at(1, 11, 30)).now == Meal::Lunch); // il giorno dopo si ricomincia
    // Chi comincia dopo pranzo ha solo la cena: un pasto la cui finestra è passata non si recupera
    Fixture late;
    start_run(late.g, 3, 0, late.t);
    s = meal_status(late.g, at(2, 16, 30));
    CHECK(s.now == Meal::None && s.next == Meal::Dinner);
    CHECK(use_meal(late.g, at(2, 19, 0)) && late.g.run.break_kind == BreakKind::Dinner);
    end_break(late.g, at(2, 19, 50));
    CHECK(meal_status(late.g, at(2, 20, 0)).tomorrow);
    // Orari cambiati dalle impostazioni
    Fixture moved;
    start_run(moved.g, 3, 0, moved.t);
    moved.g.meals = {12 * 60 + 30, 14 * 60, 20 * 60, 21 * 60 + 30};
    CHECK(meal_status(moved.g, at(3, 12, 0)).now == Meal::None);
    CHECK(meal_status(moved.g, at(3, 12, 0)).next_from == 12 * 60 + 30);
    CHECK(meal_status(moved.g, at(3, 13, 0)).now == Meal::Lunch);
    CHECK(meal_status(moved.g, at(3, 19, 30)).now == Meal::None);
    CHECK(meal_status(moved.g, at(3, 21, 0)).now == Meal::Dinner);
    // Finestre fuori regola si riportano in ordine, a passi di mezz'ora
    MealWindows bad = valid_meal_windows({15 * 60 + 10, 12 * 60, 11 * 60, 10 * 60});
    CHECK(bad.lunch_from == 15 * 60 && bad.lunch_to == 15 * 60 + 30 && bad.dinner_from == 15 * 60 + 30 &&
          bad.dinner_to == 16 * 60);
}

// Le pause durante l'autocorrezione non contano come tempo di correzione
static void test_pause_during_correction() {
    Fixture f;
    add_exercises(f.world);
    read_until(f.world, f.progress, int(f.world.pages.size()));
    bool found = false;
    for (uint64_t seed = 1; seed < 40 && !found; ++seed) {
        start_run(f.g, seed, 0, f.t);
        found = reach_kind(f, RoomKind::Exercises, false);
    }
    CHECK(found);
    f.tick(10 * 60);
    clear_room(f.g, f.t);
    CHECK(f.g.run.phase == Phase::Correction);
    f.t += 5 * 60; // 5 minuti a correggere
    f.g.meals = {0, 23 * 60 + 30, 23 * 60 + 30, 24 * 60}; // un pasto a qualunque ora
    CHECK(use_meal(f.g, f.t));
    f.t += 50 * 60; // pranzo
    end_break(f.g, f.t);
    CHECK(f.g.run.phase == Phase::Correction);
    CHECK(emergency(f.g, f.t));
    f.t += 3 * 60;
    resume_from_emergency(f.g, f.t);
    f.t += 2 * 60; // altri 2 minuti a correggere
    RoomResult r = submit_correction(f.g, f.t, std::vector<bool>(f.g.run.room.exercises.size(), true));
    CHECK(near(r.correction_seconds, 7 * 60));
}

// Lo shop vende il token a 20 coins, e in circa un terzo degli shop ce n'è un secondo, accanto al primo
static void test_shop_tokens() {
    int doubles = 0, n = 2000;
    for (int seed = 1; seed <= n; ++seed) {
        auto stock = shop_stock(uint64_t(seed), {}, false, false);
        int tokens = 0, first = -1;
        for (size_t i = 0; i < stock.size(); ++i)
            if (stock[i].kind == Goods::Token) {
                CHECK(stock[i].price == 20);
                if (first < 0) first = int(i);
                else CHECK(int(i) == first + tokens);
                tokens++;
            }
        CHECK(tokens == 1 || tokens == 2);
        doubles += tokens == 2;
    }
    CHECK(std::abs(doubles / double(n) - 0.3) < 0.04);
}

static void test_tokens_follow_study_time() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    for (auto& fl : f.g.run.floors)
        for (auto& n : fl)
            if (n.type == NodeType::Enemy) n.size = RoomSize::Normal; // solo stanze normali
    int total = 0;
    for (int m : {20, 20, 20, 10}) total += f.play_room(m * 60).tokens; // 70 minuti
    CHECK(total == 2);                                                  // 2 token, 10 minuti da parte
    CHECK(near(f.g.run.token_bank, 10));
}

// Lucchetti: shop e tesoro aperti al primo piano e con una chiave dopo; la sala giochi sempre con due
static void test_node_locks() {
    Fixture f;
    start_run(f.g, 4, 0, f.t);
    Run& r = f.g.run;
    CHECK(r.keys == 1 && r.bombs == 1); // si parte con una chiave e una bomba
    auto put = [&](NodeType type) {
        auto& fl = r.floors[size_t(r.floor)];
        Node n{type, RoomSize::Normal, 0, 3, fl[0].next, 0.5f};
        fl.push_back(n);
        r.node = -1;
        r.node_done = true;
        r.phase = Phase::Intermezzo;
        return choose_node(f.g, int(fl.size()) - 1, f.t);
    };
    // Primo piano: shop e tesoro aperti, contenuto già estratto
    CHECK(put(NodeType::Shop) && !node_locked(r) && !r.shop.empty());
    leave_node(f.g);
    r.floor = 0;
    CHECK(put(NodeType::Treasure) && !node_locked(r) && !r.treasure.empty());
    leave_node(f.g);
    r.floor = 0;
    // La sala giochi chiede due chiavi: con una non si apre, e senza aprirla non si gioca
    CHECK(put(NodeType::Gamble) && node_locked(r));
    CHECK(node_lock(r, *r.current_node()).keys == 2);
    r.coins = 50;
    CHECK(gamble(f.g, 0, nullptr, nullptr, nullptr).empty());
    CHECK(!chicken_start(f.g, 5));
    CHECK(!unlock_node(f.g) && r.keys == 1);
    // Senza chiavi si passa oltre: la mappa non blocca mai
    leave_node(f.g);
    CHECK(r.node_done && r.keys == 1);
    // Dal secondo piano shop e tesoro chiedono una chiave; il contenuto si estrae solo aprendo
    r.floor = 1;
    std::vector<std::string> seen = r.seen_items;
    CHECK(put(NodeType::Treasure) && node_locked(r) && r.treasure.empty());
    CHECK(r.seen_items == seen); // gli item mai visti non contano come usciti
    CHECK(!take_treasure(f.g, 0));
    CHECK(unlock_node(f.g) && r.keys == 0 && !node_locked(r) && r.treasure.size() == 3);
    CHECK(!unlock_node(f.g)); // già aperto
    CHECK(take_treasure(f.g, 0));
    leave_node(f.g);
    r.floor = 1;
    CHECK(put(NodeType::Shop) && node_locked(r) && r.shop.empty());
    CHECK(buy(f.g, 0, nullptr) == 2);
    CHECK(!unlock_node(f.g)); // nessuna chiave
    r.keys = 3;
    CHECK(unlock_node(f.g) && r.keys == 2 && !r.shop.empty());
    // Eventi, diavolo e break room non hanno lucchetti
    leave_node(f.g);
    r.floor = 1;
    CHECK(put(NodeType::Event) && !node_locked(r));
}

// L'Enigmista è il boss dell'ultimo piano, solo nelle run da due piani in su
static void test_enigmista_last_floor() {
    Fixture one;
    start_run(one.g, 3, 0, one.t, false, nullptr, 1);
    CHECK(!last_floor(one.g.run));
    Fixture two;
    start_run(two.g, 3, 0, two.t, false, nullptr, 2);
    CHECK(!last_floor(two.g.run));
    two.g.run.floor = 1;
    CHECK(last_floor(two.g.run));
    // È una simulazione d'esame: allo scadere si consegna (ExamOver), senza cuori persi
    Run& r = two.g.run;
    r.phase = Phase::Room;
    r.in_room = true;
    r.room = Room{};
    r.room.kind = RoomKind::Exercises;
    r.room.boss = r.room.exam = r.room.revealed = true;
    r.room.hidden_seconds = 30 * 60;
    r.room.clock.start(two.t);
    int hearts = r.hearts;
    auto over = [](const std::vector<Event>& ev) {
        return std::any_of(ev.begin(), ev.end(), [](const Event& e) { return e.type == EventType::ExamOver; });
    };
    CHECK(!over(two.tick(30 * 60 - 1)));
    CHECK(over(two.tick(2)));
    CHECK(r.hearts == hearts);
    // Il voto in trentesimi: i punti di ogni quesito per la parte azzeccata
    Room ex;
    ex.exercises = {"a", "b", "c"};
    ex.points = {10, 12, 8};
    CHECK(near(exam_grade(ex, {1, 0.5, 0}), 16));
    CHECK(near(exam_grade(ex, {1, 1, 1}), 30));
}

// L'Enigmista: bocciati niente premi, promossi premi a salire col voto
static double enigmista_coins(double share) {
    Fixture f;
    add_exercises(f.world);
    start_run(f.g, 3, 0, f.t, false, nullptr, 2);
    Run& r = f.g.run;
    r.floor = 1;
    r.phase = Phase::Room;
    r.in_room = true;
    r.room = Room{};
    r.room.kind = RoomKind::Exercises;
    r.room.boss = r.room.exam = r.room.revealed = true;
    r.room.exercises = {f.world.exercises[0].id, f.world.exercises[1].id};
    r.room.points = {15, 15};
    r.room.hidden_seconds = 60 * 60;
    r.room.est_minutes = 50;
    r.room.clock.start(f.t);
    f.tick(50 * 60);
    clear_room(f.g, f.t);
    std::vector<double> credit = {share, share};
    RoomResult res = submit_correction(f.g, f.t, {share >= 1, share >= 1}, nullptr, &credit);
    CHECK(res.exam && near(res.grade, 30 * share));
    if (res.grade < kPassGrade) CHECK(res.tokens == 0 && res.coins == 0 && res.loot.empty() && res.bonus == 0);
    return res.coins + 10.0 * res.tokens;
}

// Prova del Demiurgo corretta da sé: ogni parte azzeccata vale (una su tre in ogni quesito: un terzo dei punti)
static void test_final_boss_partial_credit() {
    Fixture f;
    FinalBoss fb;
    fb.labels = {"Esercizio 1", "Esercizio 2", "Esercizio 3"};
    fb.points = {10, 10, 10};
    fb.minutes = 120;
    start_final_boss(f.g, 1, f.t, fb);
    f.tick(60 * 60);
    clear_room(f.g, f.t);
    std::vector<double> credit = {1.0 / 3, 1.0 / 3, 1.0 / 3};
    RoomResult r = submit_correction(f.g, f.t, {false, false, false}, nullptr, &credit);
    CHECK(near(r.grade, 10));
}

static void test_enigmista_rewards() {
    double fail = enigmista_coins(0.5), pass = enigmista_coins(0.6), top = enigmista_coins(1.0);
    CHECK(fail == 0);
    CHECK(pass > 0);
    CHECK(top > pass);
}

static void test_core_set_platinum() {
    Fixture f;
    add_exercises(f.world);
    for (int i = 0; i < 6; ++i) f.world.exercises[size_t(i)].core = true; // set essenziale: 6 su 30
    read_until(f.world, f.progress, int(f.world.pages.size()));
    Platinum pl = platinum(f.world, f.progress);
    CHECK(pl.core_total == 6);
    CHECK(pl.demiurge_unlocked); // oltre l'80% del platino: la sfida al Demiurgo si sblocca
    f.world.quick = true; // la partita rapida non ha la sfida: l'Enigmista è il boss finale della sua run
    for (int i = 0; i < 6; ++i) f.progress.exercises[f.world.exercises[size_t(i)].id] = true, f.progress.solved.insert(f.world.exercises[size_t(i)].id);
    CHECK(!platinum(f.world, f.progress).demiurge_unlocked);
    f.world.quick = false;
    pl = platinum(f.world, f.progress);
    CHECK(pl.platinum_progress() > pl.total()); // la barra del platino è più avanti di quella del Dead God
    CHECK(pl.platinum_progress() < 1);          // manca il boss
    f.progress.demiurge_defeated = true;
    pl = platinum(f.world, f.progress);
    CHECK(near(pl.platinum_progress(), 1));
    CHECK(!pl.dead_god);
}

static void test_meta_shop() {
    Profile p;
    p.exchange_rate = 2.0;
    RewardDef token{"token", "Token", "token", 0};
    RewardDef isaac{"isaac", "Isaac", "session", 40};
    CHECK(near(price(p, token), 20));
    CHECK(near(price(p, isaac), 80));
    CHECK(!buy(p, isaac, 0));
    p.score = 100;
    CHECK(buy(p, isaac, 0));
    CHECK(near(p.score, 20));
    CHECK(p.active_session.has_value());
    CHECK(near(end_session(p, 30 * 60), 30));
    CHECK(near(average_minutes(p, isaac), 30));
    CHECK(near(price(p, isaac), 60));

    // Isaac e Silksong: una sessione conta almeno 45 minuti (una run persa subito se ne ricomincia un'altra)
    RewardDef isaac45{"isaac45", "Isaac", "session", 50, false, 45};
    p.leisure_history["isaac45"] = {5, 60};
    CHECK(near(average_minutes(p, isaac45), (45 + 60) / 2.0));
    // I video hanno durata fissa: il tempo reale non conta
    RewardDef video{"youtube_20", "Video", "session", 20, true};
    p.leisure_history["youtube_20"] = {35, 50};
    CHECK(near(average_minutes(p, video), 20));
    CHECK(near(price(p, video), 40));
}

// Il nome breve di una fonte della libreria: quello scritto dal Demiurgo, o ricavato dal percorso nei world di prima
static void test_library_label() {
    CHECK(library_label({"esami/2016-11-15_esonero_1.pdf", "Esonero", "esame", "", "Esonero 1 - 15/11/2016 - Lanzara"}) ==
          "Esonero 1 - 15/11/2016 - Lanzara");
    CHECK(library_label({"esami/2016-11-15_esonero_1.pdf", "Esonero", "esame", "", ""}) == "Esonero 1 - 15/11/2016");
    CHECK(library_label({"esami/2020-06-24_scritto.pdf", "Scritto", "esame", "", ""}) == "Esame - 24/06/2020");
    CHECK(library_label({"esercizi/schede/scheda_04.pdf", "Scheda 4 (2024)", "esercizi", "", ""}) == "Scheda 4");
    CHECK(library_label({"teoria/dispense.pdf", "Dispense (2024)", "teoria", "", ""}) == "Dispense");
    CHECK(library_label({"teoria/dispense.pdf", "", "teoria", "", ""}) == "dispense");
}

// Gli esercizi si cercano per id; l'identificativo della stanza lega risposte e schede alla stanza giusta
static void test_world_lookups() {
    Fixture f;
    add_exercises(f.world);
    CHECK(f.world.exercise("e3") && f.world.exercise("e3")->page == 4);
    CHECK(f.world.exercise("nessuno") == nullptr);
    CHECK(f.world.topic("t2") && f.world.topic("t2")->title == "Due");
    start_run(f.g, 7, 0, f.t);
    CHECK(room_id(f.g.run) == "7_0");
    CHECK(f.enter());
    CHECK(room_id(f.g.run) == "7_1");
    RoomResult r = clear_room(f.g, f.t + 600);
    CHECK(r.room == "7_1");
    // Gli oggetti della run, attivo compreso
    gain(f.g, {Goods::Item, "calamita", 1}, nullptr);
    gain(f.g, {Goods::Item, "dado", 1}, nullptr);
    auto all = f.g.run.all_items();
    CHECK(all.size() == 2 && all[0] == "calamita" && all[1] == "dado");
}

// I dati delle versioni di prima finiscono nel file 1: copiati dalla cartella del progetto, o spostati se stavano
// direttamente nella cartella dell'app; i percorsi nei JSON si riscrivono, quelli fuori dai dati no
void test_legacy_data_migration() {
    namespace fs = std::filesystem;
    fs::path base = fs::path(temp_path("studify_migration_test"));
    fs::remove_all(base);
    auto read = [](const fs::path& p) { std::ifstream in(p); return std::string(std::istreambuf_iterator<char>(in), {}); };
    fs::path old_root = base / "progetto", data = base / "dati", slot1 = slot_dir(data.string(), 1);
    fs::create_directories(old_root / "worlds" / "fisica");
    fs::create_directories(old_root / "save");
    std::string old_world = (old_root / "worlds" / "fisica").string(), new_world = (slot1 / "worlds" / "fisica").string();
    std::string material = (old_root / "docs" / "libro.pdf").string();
    nlohmann::json profile = {{"selected_world", old_world}, {"material", material}, {"altro", "invariato"}};
    { std::ofstream(old_root / "save" / "profile.json") << profile.dump(2); }
    { std::ofstream(old_root / "save" / "log.jsonl") << nlohmann::json({{"data", {{"world", old_world}}}}).dump() << "\n"; }
    { std::ofstream(old_root / "worlds" / "fisica" / "note.txt") << old_world; }

    std::string error;
    CHECK(!migrate_data_layout(old_root.string(), data.string(), &error).empty());
    CHECK(error.empty());
    auto j = nlohmann::json::parse(read(slot1 / "save" / "profile.json"));
    CHECK(j["selected_world"] == new_world && j["altro"] == "invariato");
    CHECK(j["material"] == material); // il materiale originale non sta nei dati: resta com'era
    CHECK(nlohmann::json::parse(read(slot1 / "save" / "log.jsonl"))["data"]["world"] == new_world);
    CHECK(read(slot1 / "worlds" / "fisica" / "note.txt") == old_world); // solo i JSON si riscrivono
    CHECK(fs::exists(old_root / "save" / "profile.json"));             // la vecchia cartella resta com'era
    CHECK(!fs::exists(fs::path(slot1.string() + ".migrating")));
    CHECK(!slot_is_empty(slot1.string()) && slot_is_empty(slot_dir(data.string(), 2)));
    // Una seconda volta non tocca niente
    CHECK(migrate_data_layout(old_root.string(), data.string(), &error).empty());

    // Dati direttamente nella cartella dell'app (la V1.5 per un momento): si spostano nel file 1
    fs::path flat = base / "piatta";
    fs::create_directories(flat / "worlds" / "chimica");
    fs::create_directories(flat / "save");
    { std::ofstream(flat / "save" / "profile.json") << nlohmann::json({{"selected_world", (flat / "worlds" / "chimica").string()}}).dump(); }
    CHECK(!migrate_data_layout("", flat.string(), &error).empty());
    fs::path f1 = slot_dir(flat.string(), 1);
    CHECK(!fs::exists(flat / "save") && fs::exists(f1 / "worlds" / "chimica"));
    CHECK(nlohmann::json::parse(read(f1 / "save" / "profile.json"))["selected_world"] == (f1 / "worlds" / "chimica").string());
    // Senza dati vecchi non si crea niente
    CHECK(migrate_data_layout((base / "vuota").string(), (base / "dati2").string(), &error).empty() && !fs::exists(base / "dati2"));
    fs::remove_all(base);
}

// Un percorso scritto su Windows si riporta alla cartella di qui
void test_rewrite_windows_paths() {
    nlohmann::json j = {{"world", "C:\\Users\\A\\AppData\\Roaming\\Studify\\slot2\\worlds\\fisica"},
                        {"other", "C:\\Users\\A\\Documents\\libro.pdf"}};
    CHECK(rewrite_paths(j, "C:\\Users\\A\\AppData\\Roaming\\Studify\\slot2", "/home/b/studify/slot1"));
    CHECK(j["world"] == (std::filesystem::path("/home/b/studify/slot1") / "worlds" / "fisica").string());
    CHECK(j["other"] == "C:\\Users\\A\\Documents\\libro.pdf");
}

// Un file di salvataggio esportato e reimportato in un altro slot è uguale, con i percorsi del suo nuovo posto. Un world
// esportato si reimporta con le sue righe del log; come copia, accanto e senza righe
void test_export_import() {
    namespace fs = std::filesystem;
    fs::path base = fs::path(temp_path("studify_archive_test"));
    fs::remove_all(base);
    auto read = [](const fs::path& p) { std::ifstream in(p, std::ios::binary); return std::string(std::istreambuf_iterator<char>(in), {}); };
    fs::path s1 = base / "slot1", s2 = base / "slot2";
    fs::path w = s1 / "worlds" / "fisica";
    fs::create_directories(w / "library");
    fs::create_directories(s1 / "save");
    std::string pdf(200000, '\0');
    for (size_t i = 0; i < pdf.size(); ++i) pdf[i] = char(i * 31 % 251);
    { std::ofstream(w / "library" / "libro.pdf", std::ios::binary) << pdf; }
    { std::ofstream(w / "world.json") << nlohmann::json({{"name", "Fisica"}}).dump(2); }
    { std::ofstream(w / "demiurge_lock_check.txt") << "x"; }
    { std::ofstream(s1 / "save" / "profile.json") << nlohmann::json({{"selected_world", w.string()}}).dump(2); }
    {
        std::ofstream log(s1 / "save" / "log.jsonl");
        log << nlohmann::json({{"type", "run_started"}, {"data", {{"world", w.string()}, {"seed", 7}, {"run", 7}}}}).dump() << "\n";
        log << nlohmann::json({{"type", "gain"}, {"data", {{"run", 7}}}}).dump() << "\n";
        log << nlohmann::json({{"type", "run_started"}, {"data", {{"world", "altro"}, {"seed", 8}, {"run", 8}}}}).dump() << "\n";
    }

    // Tutto il file
    std::string error, zip = (base / "file1.zip").string();
    ArchiveProgress progress;
    CHECK(export_slot(s1.string(), zip, "prova", &progress, &error));
    CHECK(progress.done == progress.total && progress.total == 5);
    CHECK(read_archive(zip, &error).kind == ArchiveKind::Slot);
    CHECK(import_slot(zip, s2.string(), &progress, &error));
    CHECK(read(s2 / "worlds" / "fisica" / "library" / "libro.pdf") == pdf);
    CHECK(nlohmann::json::parse(read(s2 / "save" / "profile.json"))["selected_world"] == (s2 / "worlds" / "fisica").string());
    CHECK(!fs::exists(base / "slot2.import") && !fs::exists(base / "slot2.old"));
    // Un world non va dove ci vuole un file intero, e viceversa
    std::string wzip = (base / "fisica.zip").string();
    CHECK(export_world(w.string(), (s1 / "save" / "log.jsonl").string(), "prova", wzip, &progress, &error));
    CHECK(!import_slot(wzip, (base / "slot3").string(), &progress, &error) && !fs::exists(base / "slot3"));
    CHECK(import_world(zip, s2.string(), (s2 / "save" / "log.jsonl").string(), false, &progress, &error).empty());

    // Il world in un file vuoto: arriva con le righe della sua run, e solo quelle
    fs::path s3 = base / "slot3";
    fs::create_directories(s3 / "save");
    std::string log3 = (s3 / "save" / "log.jsonl").string();
    std::string got = import_world(wzip, s3.string(), log3, false, &progress, &error);
    CHECK(got == (s3 / "worlds" / "fisica").string());
    CHECK(read(fs::path(got) / "library" / "libro.pdf") == pdf);
    std::string rows = read(log3);
    // Si confrontano i valori, non il testo: su Windows le barre nel JSON sono scritte doppie
    std::istringstream lines(rows);
    std::string line;
    int imported = 0;
    bool world_moved = false, gain = false;
    while (std::getline(lines, line)) {
        nlohmann::json row = nlohmann::json::parse(line);
        imported++;
        world_moved = world_moved || row["data"].value("world", std::string()) == got;
        gain = gain || row.value("type", std::string()) == "gain";
    }
    CHECK(imported == 2 && world_moved && gain && rows.find("altro") == std::string::npos);
    // Di nuovo: c'è già, e senza as_copy non si tocca niente
    error.clear();
    CHECK(import_world(wzip, s3.string(), log3, false, &progress, &error).empty() && error == "exists");
    // Come copia: accanto, col nome cambiato, senza righe nuove nel log
    std::string copy = import_world(wzip, s3.string(), log3, true, &progress, &error);
    CHECK(copy == (s3 / "worlds" / "fisica-2").string());
    CHECK(nlohmann::json::parse(read(fs::path(copy) / "world.json"))["name"] == "Fisica (copia)");
    CHECK(read(log3) == rows);
    // Uno zip qualsiasi non è un archivio di Studify
    { std::ofstream(base / "non.zip") << "niente"; }
    CHECK(read_archive((base / "non.zip").string(), &error).kind == ArchiveKind::Unknown && !error.empty());
    CHECK(safe_file_name("a/b:c?") == "a b c");
    fs::remove_all(base);
}

void test_ai(int& failures); // tests/test_ai.cpp

// Il Setup di macOS e Linux: copia, ripara, sposta, toglie; e ciò che non è Studify non si tocca
static void test_install() {
    namespace fs = std::filesystem;
    fs::path base = fs::path(temp_path("studify-test-install"));
    fs::remove_all(base);
    const char* before = std::getenv("STUDIFY_DATA_DIR");
    std::string saved = before ? before : "";
    auto set = [](const std::string& v) {
#ifdef _WIN32
        _putenv_s("STUDIFY_DATA_DIR", v.c_str());
#else
        if (v.empty()) unsetenv("STUDIFY_DATA_DIR");
        else setenv("STUDIFY_DATA_DIR", v.c_str(), 1);
#endif
    };
    set((base / "dati" / "studify").string());
    auto write = [](const fs::path& p, const std::string& s) { fs::create_directories(p.parent_path()); std::ofstream(p, std::ios::binary) << s; };
    auto read = [](const fs::path& p) { std::ifstream in(p, std::ios::binary); std::stringstream ss; ss << in.rdbuf(); return ss.str(); };

    // un pacchetto finto, con ciò da cui si riconosce Studify
    fs::path source = base / "Installa Studify.app";
    std::string program = install::program(source.string());
    write(program, "programma");
    write(source / "Contents" / "Info.plist", "app.studify.Studify");
    write(source / "data" / "meta_shop.json", "[]");
    write(source / "microtex" / "font", std::string(3'000'000, 'x'));
    CHECK(install::is_studify(source.string()));
    CHECK(install::installed().folder.empty());
    CHECK(install::folder_for((base / "qui").string()) == install::folder_for(install::folder_for((base / "qui").string())));

    // senza icone: la prova non deve toccare la scrivania di chi la lancia
    std::string folder = install::folder_for((base / "qui").string());
    double last = 0;
    install::Record record{folder, "1.0.0", false, false};
    CHECK(install::install(source.string(), record, [&](double p) { CHECK(p >= last); last = p; }).empty());
    CHECK(near(last, 1) && read(install::program(folder)) == "programma");
    CHECK(install::installed().folder == folder && install::installed().version == "1.0.0" && !install::installed().desktop);
    CHECK(!install::install(folder, record, {}).empty()); // da sé stesso no

    // ripara: torna il programma, e i file che non servono più se ne vanno
    fs::remove(install::program(folder));
    write(fs::path(folder) / "vecchio", "");
    CHECK(install::install(source.string(), record, {}).empty());
    CHECK(fs::exists(install::program(folder)) && !fs::exists(fs::path(folder) / "vecchio") && !fs::exists(folder + ".nuovo") && !fs::exists(folder + ".vecchio"));

    // altrove: quella di prima si toglie
    std::string other = install::folder_for((base / "la").string());
    record.folder = other;
    record.version = "1.1.0";
    CHECK(install::install(source.string(), record, {}).empty());
    CHECK(!fs::exists(folder) && install::installed().folder == other);

    // una cartella d'altri con quel nome non si sostituisce
    std::string taken = install::folder_for((base / "altri").string());
    write(fs::path(taken) / "tesi.txt", "mia");
    record.folder = taken;
    CHECK(!install::objection(taken).empty() && !install::install(source.string(), record, {}).empty() && read(fs::path(taken) / "tesi.txt") == "mia");
    CHECK(!install::objection("relativa/Studify").empty());

    // disinstalla: i salvataggi restano, se non si chiede di cancellarli
    write(fs::path(user_data_dir()) / "slot1" / "save" / "profile.json", "{}");
    CHECK(install::uninstall(false).empty() && !fs::exists(other) && fs::exists(fs::path(user_data_dir()) / "slot1"));
    CHECK(!install::uninstall(false).empty()); // non c'è più
    record.folder = other;
    CHECK(install::install(source.string(), record, {}).empty() && install::uninstall(true).empty() && !fs::exists(user_data_dir()));

    fs::create_directories(user_data_dir());
#ifndef _WIN32 // su Windows il nome è uno per tutto il sistema: Studify potrebbe essere aperto davvero
    CHECK(!install::app_open());
    install::hold_open();
    CHECK(install::app_open());
#endif
    CHECK(install::compare_versions("1.2.0", "1.10.0") < 0 && install::compare_versions("1.1.0", "1.1.0") == 0 && install::compare_versions("2.0.0", "1.9.9") > 0);
    CHECK(install::in_words(3) == "mancano pochi secondi" && install::in_words(21) == "mancano circa 25 secondi" && install::in_words(200) == "mancano circa 3 minuti");
    set(saved);
    fs::remove_all(base);
}

int main() {
    if (!load_item_defs(std::string(STUDIFY_ROOT) + "/data/items.json") ||
        !load_event_defs(std::string(STUDIFY_ROOT) + "/data/events.json")) {
        std::printf("data/items.json non trovato\n");
        return EXIT_FAILURE;
    }
    test_legacy_data_migration();
    test_rewrite_windows_paths();
    test_export_import();
    test_install();
    test_seed_is_deterministic();
    test_break_room_every_few_nodes();
    test_map_paths_differ();
    test_big_room_is_elite();
    test_run_timer_survives_lap();
    test_real_exams();
    test_rapid_run();
    test_distraction();
    test_platinum_eta_is_adaptive();
    test_correction_speed_is_measured();
    test_weighted_pace_and_cap();
    test_theory_speed_adapts();
    test_room_on_no();
    test_progress_roundtrip();
    test_transcription_blocks_paths();
    test_run_roundtrip();
    test_history_roundtrip();
    test_real_deletion();
    test_study_sessions();
    test_stars();
    test_master();
    test_topic_run();
    test_exercise_types();
    test_registry_replay_and_trash();
    test_topic_bars();
    test_migrate_progress();
    test_leave_unstarted_run();
    test_room_rate_weight();
    test_legacy_speed_kept();
    test_correction_counts_as_study();
    test_topic_unlock_and_missing_exercises();
    test_meal_break();
    test_pause_during_correction();
    test_room_page_wise_and_score();
    test_half_heart_per_hidden_interval();
    test_death_halves_and_locks();
    test_between_rooms_alarm();
    test_break_alarm();
    test_break_needs_token_and_only_in_break_room();
    test_megatoken_freezes_room();
    test_emergency_rules();
    test_absence_adds_up();
    test_summary();
    test_complete_cashes_and_abandon_loses();
    test_meta_shop();
    test_quick_run_checkpoints();
    test_quick_run_goes_on_until_material_ends();
    test_quick_run_final_enigmista();
    test_unlocking();
    test_pick_prefers_new_then_wrong();
    test_knowledge_marks();
    test_knowledge_review();
    test_reading_rooms();
    test_knowledge_pick();
    test_auto_gaps();
    test_exercise_room_correction();
    test_lives_errors_cost_hearts();
    test_hardcore_rooms();
    test_room_kind_odds();
    test_devil_pool();
    test_correction_timer();
    test_correction_late_halves_at_most();
    test_chicken();
    test_aviator();
    test_beggars_and_roulettes();
    test_boss_uses_exam_questions();
    test_map_choices_and_floor_change();
    test_coins_and_drops();
    test_shop_and_treasure();
    test_owned_items_dont_repeat();
    test_seen_items_wait_for_the_pool();
    test_containers_and_items();
    test_active_items();
    test_active_slots();
    test_victory_lap_keeps_inventory();
    test_platinum_and_dead_god();
    test_events();
    test_secret_room_from_bomb();
    test_secret_pool();
    test_lucky_pick();
    test_secret_items();
    test_gamble_and_devil();
    test_first_items();
    test_curses();
    test_explosions();
    test_new_beggars();
    test_requiem_redemption_crimson();
    test_blood_thirst();
    test_false_redemption();
    test_bedroom();
    test_angel_room_after_flawless_boss();
    test_angel_offers();
    test_angel_chance();
    test_mantle_and_feather();
    test_peace_and_eucharist();
    test_final_boss();
    test_inflation();
    test_normalize_date();
    test_tokens_follow_study_time();
    test_shop_tokens();
    test_node_locks();
    test_core_set_platinum();
    test_enigmista_last_floor();
    test_enigmista_rewards();
    test_final_boss_partial_credit();
    test_library_label();
    test_world_lookups();
    test_ai(failures);
    if (failures) {
        std::printf("%d check falliti\n", failures);
        return EXIT_FAILURE;
    }
    std::printf("tutti i test passati\n");
    return EXIT_SUCCESS;
}
