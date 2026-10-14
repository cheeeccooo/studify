// Test delle regole della run: il tempo è iniettato, quindi si simulano ore in microsecondi.
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "core/run.hpp"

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

struct Fixture {
    World world;
    WorldProgress progress;
    Profile profile;
    Game g;
    double t = 1'000'000;

    Fixture() {
        world.name = "test";
        world.dir = "/tmp/test-world";
        for (int i = 1; i <= 400; ++i) world.pages.push_back({"libro.pdf", i, "t1", 3, 5.0, {}, ""});
        progress.rooms_cleared = kCalibrationRooms; // niente calibrazione: fattore casuale
        g.world = &world;
        g.progress = &progress;
        g.profile = &profile;
    }
    std::vector<Event> tick(double dt) { t += dt; return update(g, t); }
    // Porta la run all'Intermezzo con il prossimo nodo nemico (salta le break room).
    void skip_breaks() {
        while (g.run.next_node() && g.run.next_node()->type == NodeType::Break) skip_break_room(g, t);
    }
    RoomResult play_room(double seconds) {
        skip_breaks();
        bool ok = enter_room(g, t);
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
    auto a = generate_floors(42), b = generate_floors(42);
    CHECK(a.size() == b.size());
    for (size_t f = 0; f < a.size(); ++f) {
        CHECK(a[f].size() == b[f].size());
        CHECK(a[f].back().type == NodeType::Enemy);
        CHECK(a[f].back().size == RoomSize::Big);
    }
    CHECK(a.size() >= 2 && a.size() <= 4);
}

static void test_break_room_every_few_nodes() {
    for (uint64_t seed = 0; seed < 200; ++seed) {
        int since = 0;
        for (const auto& f : generate_floors(seed))
            for (const auto& n : f) {
                since = n.type == NodeType::Break ? 0 : since + 1;
                CHECK(since <= 3);
            }
    }
}

static void test_penalty_curve() {
    CHECK(near(penalty_multiplier(0, kChooseGrace), 1));
    CHECK(near(penalty_multiplier(5 * 60, kChooseGrace), 1));
    CHECK(near(penalty_multiplier(7.5 * 60, kChooseGrace), 0.625));
    CHECK(near(penalty_multiplier(10 * 60, kChooseGrace), 0.25));
    CHECK(near(penalty_multiplier(14 * 60, kChooseGrace), 0.25));
}

static void test_room_page_wise_and_score() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    f.skip_breaks();
    CHECK(enter_room(f.g, f.t));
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
    CHECK(f.progress.next_page == to);
    CHECK(f.g.run.tokens_earned >= 1);
    CHECK(f.g.run.phase == Phase::Intermezzo);
    CHECK(near(f.profile.total_study_seconds, 10.5 * 60));
}

static void test_half_heart_per_hidden_interval() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    f.skip_breaks();
    enter_room(f.g, f.t);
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
    f.skip_breaks();
    enter_room(f.g, f.t);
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

static void test_between_rooms_penalty_and_loss() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    f.g.run.score_unlocked = 100;
    f.tick(4 * 60);
    CHECK(near(f.g.run.score(), 100));
    f.tick(3.5 * 60); // 7,5 minuti
    CHECK(near(f.g.run.score(), 62.5));
    f.tick(1 * 60);   // 8,5: la riduzione non si somma, segue la curva
    CHECK(near(f.g.run.score(), 100 * penalty_multiplier(8.5 * 60, kChooseGrace)));
    f.tick(2 * 60);
    CHECK(near(f.g.run.score(), 25));
    auto ev = f.tick(5 * 60);
    CHECK(count(ev, EventType::RunLost) == 1);
    CHECK(f.g.run.phase == Phase::Lost);
    CHECK(near(f.profile.score, 0));
}

static void test_break_overrun() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    while (f.g.run.next_node()->type != NodeType::Break) f.play_room(60 * 5);
    double before = f.g.run.score();
    int tokens = f.g.run.tokens_earned;
    CHECK(take_break(f.g, f.t));
    CHECK(f.g.run.tokens_earned == tokens - 1);
    CHECK(f.g.run.phase == Phase::Break);
    auto ev = f.tick(10 * 60);
    CHECK(count(ev, EventType::BreakAlarm) == 1);
    f.tick(5 * 60); // tolleranza piena
    CHECK(near(f.g.run.score(), before));
    f.tick(2.5 * 60);
    CHECK(near(f.g.run.score(), before * 0.625));
    end_break(f.g, f.t);
    CHECK(f.g.run.phase == Phase::Intermezzo);
    CHECK(near(f.g.run.score(), before * 0.625));
}

static void test_break_needs_token_and_only_in_break_room() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    f.skip_breaks();
    CHECK(!take_break(f.g, f.t)); // non è una break room
    while (f.g.run.next_node()->type != NodeType::Break) f.play_room(60 * 5);
    f.g.run.tokens_earned = 0;
    CHECK(!take_break(f.g, f.t));
    f.profile.tokens = 1;
    CHECK(take_break(f.g, f.t));
    CHECK(f.profile.tokens == 0);
}

static void test_megatoken_freezes_room() {
    Fixture f;
    start_run(f.g, 7, 0, f.t);
    f.profile.megatokens = 1;
    f.skip_breaks();
    enter_room(f.g, f.t);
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
    f.skip_breaks();
    enter_room(f.g, f.t);
    CHECK(emergency(f.g, f.t));
    f.tick(4 * 60);
    resume_from_emergency(f.g, f.t);
    CHECK(f.g.run.phase == Phase::Room);
    CHECK(near(room_elapsed(f.g.run, f.t), 0));
    CHECK(emergency(f.g, f.t));
    resume_from_emergency(f.g, f.t);
    CHECK(emergency(f.g, f.t)); // terza di fila
    CHECK(f.g.run.phase == Phase::Lost);

    Fixture late;
    start_run(late.g, 7, 0, late.t);
    emergency(late.g, late.t);
    late.tick(5 * 60 + 1);
    CHECK(late.g.run.phase == Phase::Lost);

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
    CHECK(f.g.run.node == 0);
    CHECK(near(f.g.run.score(), 0));
    CHECK(near(f.profile.score, cashed));
    CHECK(f.profile.runs_lost == 0);

    // Più di 15 minuti fuori dalle stanze: perso il piano, non la partita
    resume_checkpoint(f.g, f.t);
    f.tick(16 * 60);
    CHECK(f.g.run.phase == Phase::Checkpoint);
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
    CHECK(f.progress.next_page == 40);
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
}

void test_ai(int& failures); // tests/test_ai.cpp

int main() {
    test_seed_is_deterministic();
    test_break_room_every_few_nodes();
    test_penalty_curve();
    test_room_page_wise_and_score();
    test_half_heart_per_hidden_interval();
    test_death_halves_and_locks();
    test_between_rooms_penalty_and_loss();
    test_break_overrun();
    test_break_needs_token_and_only_in_break_room();
    test_megatoken_freezes_room();
    test_emergency_rules();
    test_complete_cashes_and_abandon_loses();
    test_meta_shop();
    test_quick_run_checkpoints();
    test_quick_run_goes_on_until_material_ends();
    test_ai(failures);
    if (failures) {
        std::printf("%d check falliti\n", failures);
        return EXIT_FAILURE;
    }
    std::printf("tutti i test passati\n");
    return EXIT_SUCCESS;
}
