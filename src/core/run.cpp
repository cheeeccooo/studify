#include "core/run.hpp"

#include <algorithm>
#include <cmath>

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
            // L'ultima stanza del piano è grande: segnaposto del boss finché non arriva la tappa 4.
            bool big = e == enemies - 1 || rng.chance(0.15);
            fl.push_back({NodeType::Enemy, big ? RoomSize::Big : RoomSize::Normal});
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
        break;
    }
    return events;
}

bool can_enter_room(const Game& g) {
    const Run& r = g.run;
    const Node* n = r.next_node();
    return r.phase == Phase::Intermezzo && n && n->type == NodeType::Enemy &&
           g.progress->next_page < int(g.world->pages.size());
}

bool enter_room(Game& g, double now) {
    if (!can_enter_room(g)) return false;
    Run& r = g.run;
    checkpoint_between(r, now);
    r.between.stop(now);

    Rng rng(r.seed, kSaltRoom + uint64_t(r.rooms_generated++));
    const Node* n = r.next_node();
    bool calibration = g.progress->rooms_cleared < kCalibrationRooms;
    double lap_scale = 1.0 + 0.15 * r.lap;
    double target = (n->size == RoomSize::Big ? rng.range(30, 45) : rng.range(15, 25)) * lap_scale;
    double random_factor = rng.range(0.85, 1.30) * std::max(0.8, 1.0 - 0.05 * r.lap);

    // Obiettivo page-wise: si avanza dalla prima pagina non fatta finché non si copre il target.
    int from = g.progress->next_page;
    int to = from;
    double est = 0;
    int total = int(g.world->pages.size());
    while (to < total && est < target) {
        est += adjusted_minutes(*g.world, *g.progress, to, to + 1);
        to++;
    }

    Room room;
    room.from_page = from;
    room.to_page = to;
    room.size = n->size;
    room.est_minutes = est;
    room.calibration = calibration;
    room.hidden_seconds = est * 60.0 * (calibration ? 1.4 : random_factor);
    room.clock.start(now);
    r.room = room;
    r.in_room = true;
    r.phase = Phase::Room;
    g.log("room_entered", {{"from_page", from}, {"to_page", to}, {"est_minutes", est},
                           {"hidden_seconds", room.hidden_seconds}, {"calibration", calibration},
                           {"big", n->size == RoomSize::Big}});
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
    res.beaten = res.actual_seconds <= room.hidden_seconds;
    res.score_gain = res.actual_seconds / 60.0;
    res.tokens = room.size == RoomSize::Big ? 2 : 1;
    Rng drop(r.seed, kSaltDrop + uint64_t(r.rooms_cleared));
    res.megatoken = drop.chance(room.size == RoomSize::Big ? 0.03 : 0.01);
    res.from_page = room.from_page;
    res.to_page = room.to_page;

    r.score_unlocked += res.score_gain;
    r.tokens_earned += res.tokens;
    if (res.megatoken) r.megatokens_earned++;
    r.rooms_cleared++;
    r.emergency_streak = 0;
    r.in_room = false;

    update_speed(*g.world, *g.progress, room.from_page, room.to_page, res.actual_seconds / 60.0);
    g.progress->next_page = room.to_page;
    g.progress->rooms_cleared++;
    g.profile->total_study_seconds += res.actual_seconds;
    g.profile->rooms_cleared++;

    g.log("room_cleared", {{"from_page", room.from_page}, {"to_page", room.to_page},
                           {"actual_seconds", res.actual_seconds}, {"hidden_seconds", room.hidden_seconds},
                           {"est_minutes", room.est_minutes}, {"beaten", res.beaten},
                           {"halves_lost", room.halves_lost}, {"tokens", res.tokens}, {"megatoken", res.megatoken}});

    bool world_done = g.progress->next_page >= int(g.world->pages.size());
    int floor_before = r.floor;
    if (!advance(r) || world_done) {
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
