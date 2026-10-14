#include "core/run.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>

#include "core/rng.hpp"

namespace st {

namespace {

// Salt dei vari stream casuali, così aggiungere un uso del seed non sposta gli altri.
constexpr uint64_t kSaltFloors = 1;
constexpr uint64_t kSaltRoom = 1000;
constexpr uint64_t kSaltDrop = 500000;

void apply_multiplier(Run& r, double m, double& applied) {
    if (m >= applied) return;
    double f = m / applied;
    r.score_unlocked *= f;
    r.score_locked *= f;
    applied = m;
}

void checkpoint_between(Run& r, double now) {
    apply_multiplier(r, penalty_multiplier(r.between.elapsed(now), kChooseGrace), r.between_applied);
}

void pause_current(Run& r, double now) {
    if (r.phase == Phase::Room) {
        r.room.clock.stop(now);
    } else if (r.phase == Phase::Intermezzo) {
        checkpoint_between(r, now);
        r.between.stop(now);
    }
}

void resume(Run& r, Phase to, double now) {
    r.phase = to;
    if (to == Phase::Room) r.room.clock.start(now);
    else if (to == Phase::Intermezzo) r.between.start(now);
}

void lose(Game& g, const std::string& reason, double now, std::vector<Event>* events = nullptr) {
    Run& r = g.run;
    if (r.in_room) {
        // Lo studio fatto resta studio: il cronometro totale lo conta comunque.
        g.profile->total_study_seconds += r.room.clock.elapsed(now);
        r.room.clock.stop(now);
        r.in_room = false;
    }
    if (r.quick) {
        // Partita rapida: si perde solo il piano in corso e si riparte dal suo inizio.
        g.log("floor_lost", {{"reason", reason}, {"score_lost", r.score()}, {"tokens_lost", r.tokens_earned}, {"floor", r.floor}});
        r.score_unlocked = r.score_locked = 0;
        r.tokens_earned = r.megatokens_earned = 0;
        r.hearts = r.max_hearts;
        r.node = 0;
        r.phase = Phase::Checkpoint;
        r.between.reset();
        r.end_reason = reason;
        if (events) events->push_back({EventType::FloorLost});
        return;
    }
    r.phase = Phase::Lost;
    r.end_reason = reason;
    g.profile->runs_lost++;
    g.log("run_lost", {{"reason", reason}, {"score_lost", r.score()}, {"tokens_lost", r.tokens_earned},
                       {"megatokens_lost", r.megatokens_earned}, {"rooms", r.rooms_cleared}});
    if (events) events->push_back({EventType::RunLost});
}

void complete(Game& g, double now) {
    Run& r = g.run;
    r.phase = Phase::Completed;
    g.profile->score += r.score();
    g.profile->tokens += r.tokens_earned;
    g.profile->megatokens += r.megatokens_earned;
    g.profile->runs_completed++;
    g.log("run_completed", {{"score", r.score()}, {"tokens", r.tokens_earned}, {"megatokens", r.megatokens_earned},
                            {"rooms", r.rooms_cleared}, {"deaths", r.deaths}, {"lap", r.lap},
                            {"minutes", (now - r.started_at) / 60}});
}

void die(Game& g, std::vector<Event>& events) {
    Run& r = g.run;
    double lost = r.score_unlocked / 2;
    r.score_locked += r.score_unlocked - lost;
    r.score_unlocked = 0;
    r.hearts = r.max_hearts;
    r.deaths++;
    g.log("death", {{"score_lost", lost}, {"score_locked", r.score_locked}});
    events.push_back({EventType::Death, lost});
}

// Avanza al prossimo nodo; ritorna false se la run è finita.
bool advance(Run& r) {
    r.node++;
    while (r.floor < int(r.floors.size()) && r.node >= int(r.floors[r.floor].size())) {
        r.floor++;
        r.node = 0;
    }
    if (r.quick && r.floor >= int(r.floors.size())) {
        // La partita rapida non finisce con i piani ma con il materiale: se ne generano altri.
        for (auto& f : generate_floors(mix64(r.seed + r.floors.size()))) r.floors.push_back(f);
    }
    return r.floor < int(r.floors.size());
}

void checkpoint(Game& g, RoomResult& res);

// Premi comuni a ogni stanza e passaggio al nodo successivo.
void finish_room(Game& g, double now, RoomResult& res) {
    Run& r = g.run;
    Room& room = r.room;
    res.kind = room.kind;
    res.boss = room.boss;
    res.hidden_seconds = room.hidden_seconds;
    res.tokens = room.boss ? 3 : (room.size == RoomSize::Big ? 2 : 1);
    if (res.flawless) res.tokens++;
    Rng drop(r.seed, kSaltDrop + uint64_t(r.rooms_cleared));
    res.megatoken = drop.chance(room.boss ? 0.06 : room.size == RoomSize::Big ? 0.03 : 0.01);
    res.from_page = room.from_page;
    res.to_page = room.to_page;

    r.score_unlocked += res.score_gain;
    r.tokens_earned += res.tokens;
    if (res.megatoken) r.megatokens_earned++;
    r.rooms_cleared++;
    r.emergency_streak = 0;
    r.in_room = false;
    g.profile->total_study_seconds += res.actual_seconds;
    g.profile->rooms_cleared++;

    g.log("room_cleared", {{"kind", int(room.kind)}, {"boss", room.boss}, {"from_page", room.from_page},
                           {"to_page", room.to_page}, {"exercises", room.exercises}, {"correct", res.correct},
                           {"actual_seconds", res.actual_seconds}, {"hidden_seconds", room.hidden_seconds},
                           {"est_minutes", room.est_minutes}, {"beaten", res.beaten}, {"halves_lost", room.halves_lost},
                           {"score", res.score_gain}, {"tokens", res.tokens}, {"megatoken", res.megatoken}});

    int floor_before = r.floor;
    if (!advance(r) || world_exhausted(*g.world, *g.progress)) {
        complete(g, now);
        res.run_completed = true;
    } else if (r.quick && r.floor != floor_before) {
        checkpoint(g, res);
    } else {
        r.phase = Phase::Intermezzo;
        r.between.reset();
        r.between_applied = 1.0;
        r.between.start(now);
    }
}

// Partita rapida: a fine piano lo score viene incassato e si può salvare e uscire.
void checkpoint(Game& g, RoomResult& res) {
    Run& r = g.run;
    res.checkpoint = true;
    res.cashed = r.score();
    r.cashed += r.score();
    g.profile->score += r.score();
    g.profile->tokens += r.tokens_earned;
    g.profile->megatokens += r.megatokens_earned;
    g.log("checkpoint", {{"score", r.score()}, {"tokens", r.tokens_earned}, {"floor", r.floor}});
    r.score_unlocked = r.score_locked = 0;
    r.tokens_earned = r.megatokens_earned = 0;
    r.checkpoints++;
    r.phase = Phase::Checkpoint;
    r.between.reset();
    r.end_reason.clear();
}

void start_break(Run& r, BreakKind kind, double seconds, Phase back, double now) {
    r.phase = Phase::Break;
    r.break_kind = kind;
    r.break_start = now;
    r.break_seconds = seconds;
    r.alarm_fired = false;
    r.overrun_applied = 1.0;
    r.break_return = back;
}

} // namespace

const Node* Run::next_node() const {
    if (floor >= int(floors.size()) || node >= int(floors[floor].size())) return nullptr;
    return &floors[floor][node];
}

std::vector<std::vector<Node>> generate_floors(uint64_t seed) {
    Rng rng(seed, kSaltFloors);
    std::vector<std::vector<Node>> floors;
    int n_floors = rng.irange(2, 4);
    int since_break = 0;
    int gap = rng.irange(2, 3); // una break room ogni 2-3 stanze, cioè ogni 3-4 nodi
    for (int f = 0; f < n_floors; ++f) {
        std::vector<Node> fl;
        int enemies = rng.irange(3, 5);
        for (int e = 0; e < enemies; ++e) {
            if (since_break >= gap) {
                fl.push_back({NodeType::Break, RoomSize::Normal});
                since_break = 0;
                gap = rng.irange(2, 3);
            }
            if (e == enemies - 1) {
                fl.push_back({NodeType::Boss, RoomSize::Big}); // il piano finisce con il boss
            } else {
                bool big = rng.chance(0.15);
                fl.push_back({NodeType::Enemy, big ? RoomSize::Big : RoomSize::Normal});
            }
            since_break++;
        }
        floors.push_back(fl);
    }
    return floors;
}

double penalty_multiplier(double t, double grace) {
    if (t <= grace) return 1.0;
    if (t >= kQuarterAt) return 0.25;
    return 1.0 - 0.75 * (t - grace) / (kQuarterAt - grace);
}

void start_run(Game& g, uint64_t seed, int lap, double now, bool quick) {
    Run r;
    r.seed = seed;
    r.lap = lap;
    r.quick = quick;
    r.world_dir = g.world->dir;
    r.started_at = now;
    r.floors = generate_floors(seed);
    r.phase = Phase::Intermezzo;
    r.between.start(now);
    g.run = r;
    g.log("run_started", {{"seed", seed}, {"lap", lap}, {"world", g.world->name}, {"quick", quick}});
}

void resume_checkpoint(Game& g, double now) {
    Run& r = g.run;
    if (r.phase != Phase::Checkpoint) return;
    r.phase = Phase::Intermezzo;
    r.between.reset();
    r.between_applied = 1.0;
    r.between.start(now);
    r.emergency_streak = 0;
}

std::vector<Event> update(Game& g, double now) {
    std::vector<Event> events;
    Run& r = g.run;
    switch (r.phase) {
    case Phase::Room: {
        if (r.room.hidden_seconds <= 0) break; // hardcore: nessun tempo da battere
        double elapsed = r.room.clock.elapsed(now);
        int intervals = int(std::floor(elapsed / r.room.hidden_seconds));
        while (r.room.halves_lost < intervals) {
            r.room.halves_lost++;
            r.hearts--;
            if (r.room.halves_lost == 1) events.push_back({EventType::TimeRevealed, r.room.hidden_seconds});
            events.push_back({EventType::HalfHeartLost});
            g.log("half_heart_lost", {{"hearts", r.hearts}, {"room_seconds", elapsed}});
            if (r.hearts <= 0) die(g, events);
        }
        break;
    }
    case Phase::Intermezzo: {
        checkpoint_between(r, now);
        if (r.between.elapsed(now) >= kLostAt) lose(g, "Più di 15 minuti fuori dalle stanze", now, &events);
        break;
    }
    case Phase::Break: {
        double end = r.break_start + r.break_seconds;
        if (now < end) break;
        if (!r.alarm_fired) {
            r.alarm_fired = true;
            events.push_back({EventType::BreakAlarm});
        }
        double over = now - end;
        apply_multiplier(r, penalty_multiplier(over, kOverrunGrace), r.overrun_applied);
        if (over >= kLostAt) lose(g, "Break sforato di più di 15 minuti", now, &events);
        break;
    }
    case Phase::Emergency:
        if (now - r.emergency_start >= kEmergencyMax) lose(g, "Non sei tornato entro 5 minuti dall'uscita di emergenza", now, &events);
        break;
    case Phase::Completed:
    case Phase::Lost:
    case Phase::Checkpoint:
    case Phase::Correction:
        break;
    }
    return events;
}

namespace {

bool theory_left(const Game& g) { return g.progress->next_page < int(g.world->pages.size()); }

// Esercizi di un tipo non ancora risolti (mai provati o sbagliati)
bool has_open_exercises(const Game& g, const std::string& kind) {
    for (int i : available_exercises(*g.world, *g.progress, kind)) {
        auto it = g.progress->exercises.find(g.world->exercises[size_t(i)].id);
        if (it == g.progress->exercises.end() || !it->second) return true;
    }
    return false;
}

const Exercise* find_exercise(const World& w, const std::string& id) {
    for (const auto& e : w.exercises)
        if (e.id == id) return &e;
    return nullptr;
}

} // namespace

std::vector<int> pick_exercises(const World& w, const WorldProgress& p, const std::vector<int>& available,
                                double target_minutes, uint64_t seed) {
    // Tre gruppi: mai provati, sbagliati, già giusti. Dentro ogni gruppo ordine casuale dal seed.
    std::vector<std::pair<uint64_t, int>> ranked;
    for (int i : available) {
        auto it = p.exercises.find(w.exercises[size_t(i)].id);
        uint64_t group = it == p.exercises.end() ? 0 : (it->second ? 2 : 1);
        ranked.emplace_back((group << 60) | (mix64(seed ^ uint64_t(i)) >> 4), i);
    }
    std::sort(ranked.begin(), ranked.end());
    std::vector<int> out;
    double minutes = 0;
    for (const auto& [key, i] : ranked) {
        if (minutes >= target_minutes) break;
        // Un esercizio enorme non deve riempire da solo una stanza piccola, se c'è altro
        double m = w.exercises[size_t(i)].est_minutes;
        if (!out.empty() && minutes + m > target_minutes * 1.35) continue;
        out.push_back(i);
        minutes += m;
    }
    // Nel PDF della stanza seguono l'ordine dei file
    std::sort(out.begin(), out.end(), [&](int a, int b) {
        const auto &x = w.exercises[size_t(a)], &y = w.exercises[size_t(b)];
        return std::tie(x.source, x.page, x.id) < std::tie(y.source, y.page, y.id);
    });
    return out;
}

bool can_enter_room(const Game& g) {
    const Run& r = g.run;
    const Node* n = r.next_node();
    return r.phase == Phase::Intermezzo && n && (n->type == NodeType::Enemy || n->type == NodeType::Boss) &&
           (theory_left(g) || !available_exercises(*g.world, *g.progress).empty());
}

bool enter_room(Game& g, double now) {
    if (!can_enter_room(g)) return false;
    Run& r = g.run;
    checkpoint_between(r, now);
    r.between.stop(now);

    Rng rng(r.seed, kSaltRoom + uint64_t(r.rooms_generated++));
    const Node* n = r.next_node();
    double lap_scale = 1.0 + 0.15 * r.lap;
    double random_factor = rng.range(0.85, 1.30) * std::max(0.8, 1.0 - 0.05 * r.lap);

    Room room;
    room.size = n->size;
    room.boss = n->type == NodeType::Boss;

    // Tipo della stanza: si scopre entrando
    std::vector<int> exams = available_exercises(*g.world, *g.progress, "quesito_esame");
    std::vector<int> exercises = available_exercises(*g.world, *g.progress, "esercizio");
    std::vector<int> any = available_exercises(*g.world, *g.progress);
    bool theory = theory_left(g);
    double roll = rng.uniform();
    if (room.boss) {
        if (any.empty()) {
            room.boss = false; // niente da mettere nel boss: stanza grande di teoria
            room.size = RoomSize::Big;
            room.kind = RoomKind::Theory;
        } else {
            room.kind = roll < 0.3 ? RoomKind::Hardcore : RoomKind::Exercises;
        }
    } else if (any.empty() || (theory && !has_open_exercises(g, "") && roll < 0.85)) {
        room.kind = theory ? RoomKind::Theory : RoomKind::Exercises;
    } else if (!theory) {
        room.kind = roll < 0.25 ? RoomKind::Hardcore : RoomKind::Exercises;
    } else {
        room.kind = roll < 0.55 ? RoomKind::Theory : roll < 0.85 ? RoomKind::Exercises : RoomKind::Hardcore;
    }

    double est = 0;
    bool calibration = false;
    if (room.kind == RoomKind::Theory) {
        // Obiettivo page-wise: si avanza dalla prima pagina non fatta finché non si copre il target.
        double target = (room.size == RoomSize::Big ? rng.range(30, 45) : rng.range(15, 25)) * lap_scale;
        int from = g.progress->next_page, to = from, total = int(g.world->pages.size());
        while (to < total && est < target) {
            est += adjusted_minutes(*g.world, *g.progress, to, to + 1);
            to++;
        }
        room.from_page = from;
        room.to_page = to;
        calibration = g.progress->rooms_cleared < kCalibrationRooms;
    } else {
        double target = (room.boss ? rng.range(45, 60) : room.size == RoomSize::Big ? rng.range(30, 45) : rng.range(15, 25)) * lap_scale;
        // Il boss usa i quesiti d'esame; le altre stanze gli esercizi. Se un tipo manca si usa l'altro.
        const std::vector<int>& pool = room.boss ? (exams.empty() ? any : exams) : (exercises.empty() ? any : exercises);
        for (int i : pick_exercises(*g.world, *g.progress, pool, target, rng.next())) {
            room.exercises.push_back(g.world->exercises[size_t(i)].id);
            est += g.world->exercises[size_t(i)].est_minutes;
        }
        est *= g.progress->ex_speed;
        calibration = g.progress->ex_rooms < kCalibrationRooms;
    }
    room.est_minutes = est;
    room.calibration = calibration;
    // L'hardcore non ha tempo: si paga sbagliando
    room.hidden_seconds = room.kind == RoomKind::Hardcore ? 0 : est * 60.0 * (calibration ? 1.4 : random_factor);
    room.clock.start(now);
    r.room = room;
    r.in_room = true;
    r.phase = Phase::Room;
    g.log("room_entered", {{"kind", int(room.kind)}, {"boss", room.boss}, {"from_page", room.from_page},
                           {"to_page", room.to_page}, {"exercises", room.exercises}, {"est_minutes", est},
                           {"hidden_seconds", room.hidden_seconds}, {"calibration", calibration},
                           {"big", room.size == RoomSize::Big}});
    return true;
}

bool can_clear(const Game& g, double now) {
    return g.run.phase == Phase::Room && g.run.room.clock.elapsed(now) >= kMinRoomSeconds;
}

RoomResult clear_room(Game& g, double now) {
    RoomResult res;
    Run& r = g.run;
    if (r.phase != Phase::Room) return res;
    update(g, now); // cuori persi fino a questo istante

    Room& room = r.room;
    room.clock.stop(now);
    res.actual_seconds = room.clock.elapsed(now);
    res.hidden_seconds = room.hidden_seconds;
    res.beaten = room.kind == RoomKind::Hardcore || res.actual_seconds <= room.hidden_seconds;
    res.kind = room.kind;
    res.boss = room.boss;

    if (room.kind != RoomKind::Theory) {
        r.phase = Phase::Correction;
        res.needs_correction = true;
        res.questions = int(room.exercises.size());
        g.log("correction_started", {{"exercises", room.exercises}, {"actual_seconds", res.actual_seconds}});
        return res;
    }

    res.score_gain = res.actual_seconds / 60.0;
    update_speed(*g.world, *g.progress, room.from_page, room.to_page, res.actual_seconds / 60.0);
    g.progress->next_page = room.to_page;
    g.progress->rooms_cleared++;
    finish_room(g, now, res);
    return res;
}

RoomResult submit_correction(Game& g, double now, const std::vector<bool>& correct, std::vector<Event>* events) {
    RoomResult res;
    Run& r = g.run;
    if (r.phase != Phase::Correction) return res;
    Room& room = r.room;
    res.actual_seconds = room.clock.elapsed(now);
    res.hidden_seconds = room.hidden_seconds;
    res.beaten = room.kind == RoomKind::Hardcore || res.actual_seconds <= room.hidden_seconds;
    res.questions = int(room.exercises.size());
    for (size_t i = 0; i < room.exercises.size(); ++i) {
        bool ok = i < correct.size() && correct[i];
        res.correct += ok;
        g.progress->exercises[room.exercises[i]] = ok;
    }
    double minutes = res.actual_seconds / 60.0;
    int n = std::max(1, res.questions);

    if (room.kind == RoomKind::Hardcore) {
        // Ogni errore costa mezzo cuore, prima di incassare la stanza
        std::vector<Event> local;
        for (int i = 0; i < res.questions - res.correct; ++i) {
            r.hearts--;
            room.halves_lost++;
            local.push_back({EventType::HalfHeartLost});
            if (r.hearts <= 0) die(g, local);
        }
        if (events) events->insert(events->end(), local.begin(), local.end());
        double capped = std::min(minutes, room.est_minutes * 1.5); // oltre 1,5 volte la stima i minuti non contano
        res.score_gain = capped / n * res.correct;
        res.flawless = res.questions > 0 && res.correct == res.questions;
        if (res.flawless) res.bonus = res.score_gain * 0.5;
    } else {
        res.score_gain = minutes;
        res.bonus = minutes * 0.5 * res.correct / n;
    }
    if (room.boss) res.bonus += res.score_gain * 0.25;
    res.score_gain += res.bonus;

    // Velocità personale sugli esercizi
    double est_raw = 0;
    for (const auto& id : room.exercises)
        if (const Exercise* e = find_exercise(*g.world, id)) est_raw += e->est_minutes;
    if (est_raw > 0 && minutes > 0) {
        double ratio = std::clamp(minutes / (est_raw * g.progress->ex_speed), 0.25, 4.0);
        double alpha = g.progress->ex_rooms < kCalibrationRooms ? 0.6 : 0.3;
        g.progress->ex_speed = std::clamp(g.progress->ex_speed * (1 + alpha * (ratio - 1)), 0.3, 4.0);
    }
    g.progress->ex_rooms++;
    g.log("correction_submitted", {{"correct", res.correct}, {"questions", res.questions}, {"bonus", res.bonus}});
    finish_room(g, now, res);
    return res;
}

// A run finita i token della run sono già nel profilo (o persi): non vanno contati due volte.
static bool run_over(const Run& r) { return r.phase == Phase::Completed || r.phase == Phase::Lost; }
int available_tokens(const Game& g) { return (run_over(g.run) ? 0 : g.run.tokens_earned) + g.profile->tokens; }
int available_megatokens(const Game& g) { return (run_over(g.run) ? 0 : g.run.megatokens_earned) + g.profile->megatokens; }

bool take_break(Game& g, double now) {
    Run& r = g.run;
    const Node* n = r.next_node();
    if (r.phase != Phase::Intermezzo || !n || n->type != NodeType::Break || available_tokens(g) <= 0) return false;
    pause_current(r, now);
    // Prima i token di questa run: sono quelli che si perderebbero abbandonando.
    if (r.tokens_earned > 0) r.tokens_earned--;
    else g.profile->tokens--;
    advance(r);
    start_break(r, BreakKind::Token, kTokenMinutes * 60, Phase::Intermezzo, now);
    g.log("break_started", {{"kind", "token"}});
    return true;
}

bool skip_break_room(Game& g, double) {
    Run& r = g.run;
    const Node* n = r.next_node();
    if (r.phase != Phase::Intermezzo || !n || n->type != NodeType::Break) return false;
    advance(r);
    return true;
}

bool use_megatoken(Game& g, double now) {
    Run& r = g.run;
    if ((r.phase != Phase::Room && r.phase != Phase::Intermezzo) || available_megatokens(g) <= 0) return false;
    Phase back = r.phase;
    pause_current(r, now);
    if (r.megatokens_earned > 0) r.megatokens_earned--;
    else g.profile->megatokens--;
    start_break(r, BreakKind::Megatoken, kMegatokenMinutes * 60, back, now);
    g.log("break_started", {{"kind", "megatoken"}, {"from_room", back == Phase::Room}});
    return true;
}

void end_break(Game& g, double now) {
    Run& r = g.run;
    if (r.phase != Phase::Break) return;
    update(g, now);
    if (r.phase != Phase::Break) return;
    g.log("break_ended", {{"overrun_seconds", overrun_elapsed(r, now)}});
    resume(r, r.break_return, now);
}

bool emergency(Game& g, double now) {
    Run& r = g.run;
    if (r.phase != Phase::Room && r.phase != Phase::Intermezzo) return false;
    r.emergency_streak++;
    g.log("emergency", {{"streak", r.emergency_streak}});
    if (r.emergency_streak >= kEmergencyStreakLimit) {
        lose(g, "Tre uscite di emergenza di fila", now);
        return true;
    }
    r.emergency_return = r.phase;
    pause_current(r, now);
    r.emergency_start = now;
    r.phase = Phase::Emergency;
    return true;
}

void resume_from_emergency(Game& g, double now) {
    Run& r = g.run;
    if (r.phase != Phase::Emergency) return;
    update(g, now);
    if (r.phase != Phase::Emergency) return;
    resume(r, r.emergency_return, now);
}

void abandon(Game& g, double now) {
    Phase p = g.run.phase;
    if (p == Phase::Completed || p == Phase::Lost || p == Phase::Checkpoint) return;
    lose(g, g.run.quick ? "Piano abbandonato" : "Run abbandonata", now);
}

double room_elapsed(const Run& r, double now) { return r.room.clock.elapsed(now); }
double between_elapsed(const Run& r, double now) { return r.between.elapsed(now); }
double break_remaining(const Run& r, double now) { return std::max(0.0, r.break_start + r.break_seconds - now); }
double overrun_elapsed(const Run& r, double now) { return std::max(0.0, now - (r.break_start + r.break_seconds)); }
bool time_revealed(const Run& r) { return r.room.halves_lost > 0; }

} // namespace st
