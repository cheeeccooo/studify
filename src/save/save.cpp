#include "save/save.hpp"

#include "world/registry.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
using nlohmann::json;

namespace st {

namespace {

void write_atomic(const std::string& path, const json& j) {
    fs::create_directories(fs::path(path).parent_path());
    std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp);
        out << j.dump(2);
    }
    fs::rename(tmp, path);
}

std::optional<json> read_json(const std::string& path) {
    std::ifstream in(path);
    if (!in) return std::nullopt;
    try {
        return json::parse(in);
    } catch (const json::exception&) {
        return std::nullopt;
    }
}

json timer_to_json(const PausableTimer& t) { return {{"accumulated", t.accumulated}, {"since", t.since}}; }
PausableTimer timer_from_json(const json& j) {
    PausableTimer t;
    t.accumulated = j.value("accumulated", 0.0);
    t.since = j.value("since", -1.0);
    return t;
}

} // namespace

void save_profile(const std::string& path, const Profile& p) {
    json j = {
        {"score", p.score},
        {"tokens", p.tokens},
        {"megatokens", p.megatokens},
        {"stars_sold", p.stars_sold},
        {"diamonds_sold", p.diamonds_sold},
        {"meals_day", p.meals_day},
        {"meals_taken", p.meals_taken},
        {"streak_seen", p.streak_seen},
        {"total_study_seconds", p.total_study_seconds},
        {"rooms_cleared", p.rooms_cleared},
        {"runs_completed", p.runs_completed},
        {"runs_lost", p.runs_lost},
        {"exchange_rate", p.exchange_rate},
        {"selected_world", p.selected_world},
        {"leisure_history", p.leisure_history},
    };
    if (p.active_session)
        j["active_session"] = {{"reward_id", p.active_session->reward_id},
                               {"start", p.active_session->start},
                               {"price", p.active_session->price}};
    write_atomic(path, j);
}

Profile load_profile(const std::string& path) {
    Profile p;
    auto j = read_json(path);
    if (!j) return p;
    p.score = j->value("score", 0.0);
    p.tokens = j->value("tokens", 0);
    p.megatokens = j->value("megatokens", 0);
    p.stars_sold = j->value("stars_sold", 0);
    p.diamonds_sold = j->value("diamonds_sold", 0);
    p.meals_day = j->value("meals_day", std::string());
    // Prima dei pasti con un nome c'era un conteggio: un'uscita già usata quel giorno conta come pranzo
    p.meals_taken = j->contains("meals_taken") ? j->value("meals_taken", 0) : j->value("meals_used", 0) > 0 ? 1 : 0;
    p.streak_seen = j->value("streak_seen", 0);
    p.total_study_seconds = j->value("total_study_seconds", 0.0);
    p.rooms_cleared = j->value("rooms_cleared", 0);
    p.runs_completed = j->value("runs_completed", 0);
    p.runs_lost = j->value("runs_lost", 0);
    p.exchange_rate = j->value("exchange_rate", 1.0);
    p.selected_world = j->value("selected_world", "");
    p.leisure_history = j->value("leisure_history", std::map<std::string, std::vector<double>>{});
    if (j->contains("active_session")) {
        const auto& s = (*j)["active_session"];
        p.active_session = LeisureSession{s.value("reward_id", ""), s.value("start", 0.0), s.value("price", 0.0)};
    }
    return p;
}

void save_settings(const std::string& path, const Settings& s) {
    write_atomic(path, {{"volume", s.volume},
                        {"fullscreen", s.fullscreen},
                        {"claude_command", s.claude_command},
                        {"model_think", s.model_think},
                        {"model_bulk", s.model_bulk},
                        {"model_fast", s.model_fast},
                        {"parallel_jobs", s.parallel_jobs},
                        {"awake_hours", s.awake_hours},
                        {"lunch_from", s.meals.lunch_from},
                        {"lunch_to", s.meals.lunch_to},
                        {"dinner_from", s.meals.dinner_from},
                        {"dinner_to", s.meals.dinner_to},

                        {"pdf_spread", s.pdf_spread},
                        {"debug", s.debug}});
}

Settings load_settings(const std::string& path) {
    Settings s;
    auto j = read_json(path);
    if (!j) return s;
    s.volume = j->value("volume", s.volume);
    s.fullscreen = j->value("fullscreen", s.fullscreen);
    s.claude_command = j->value("claude_command", s.claude_command);
    s.model_think = j->value("model_think", s.model_think);
    s.model_bulk = j->value("model_bulk", s.model_bulk);
    s.model_fast = j->value("model_fast", s.model_fast);
    s.parallel_jobs = std::clamp(j->value("parallel_jobs", s.parallel_jobs), 1, 16);
    s.awake_hours = std::clamp(j->value("awake_hours", s.awake_hours), 10, 20);
    s.meals.lunch_from = j->value("lunch_from", s.meals.lunch_from);
    s.meals.lunch_to = j->value("lunch_to", s.meals.lunch_to);
    s.meals.dinner_from = j->value("dinner_from", s.meals.dinner_from);
    s.meals.dinner_to = j->value("dinner_to", s.meals.dinner_to);
    s.meals = valid_meal_windows(s.meals);
    s.pdf_spread = j->value("pdf_spread", s.pdf_spread);
    s.debug = j->value("debug", s.debug);
    return s;
}

static nlohmann::json focus_json(const std::vector<FocusSample>& focus) {
    nlohmann::json out = nlohmann::json::array();
    for (const auto& f : focus) out.push_back({f.t, f.seconds, f.distracted});
    return out;
}

static json samples_json(const std::vector<TheorySample>& samples) {
    json a = json::array();
    for (const auto& s : samples)
        a.push_back({{"ratio", s.ratio}, {"minutes", s.minutes}, {"topics", s.topics}, {"weight", s.weight}, {"room", s.room}});
    return a;
}

static std::vector<TheorySample> samples_from(const json& a) {
    std::vector<TheorySample> out;
    for (const auto& s : a)
        out.push_back({s.value("ratio", 1.0), s.value("minutes", 0.0), s.value("topics", std::map<std::string, double>{}),
                       s.value("weight", 1.0), s.value("room", std::string())});
    return out;
}

void save_progress(const std::string& world_dir, const WorldProgress& p) {
    json mastery = json::object(), stats = json::object();
    for (const auto& [id, m] : p.mastery) mastery[id] = {{"score", m.score}, {"attempts", m.attempts}, {"last", m.last}};
    for (const auto& [id, s] : p.ex_stats) stats[id] = {{"attempts", s.attempts}, {"streak", s.streak}, {"last", s.last}};
    write_atomic((fs::path(world_dir) / "progress.json").string(),
                 {{"version", 2},
                  {"pages_read", p.pages_read},
                  {"rooms_cleared", p.rooms_cleared},
                  {"theory_samples", samples_json(p.theory_samples)},
                  {"exercises", p.exercises},
                  {"solved", p.solved},
                  {"exercises_read", p.exercises_read},
                  {"focus", focus_json(p.focus)},
                  {"read_speed", p.read_speed},
                  {"read_rooms", p.read_rooms},
                  {"ex_speed", p.ex_speed},
                  {"ex_rooms", p.ex_rooms},
                  {"correction_speed", p.correction_speed},
                  {"last_rate", {{"room", p.last_rate.room}, {"weight", p.last_rate.weight}, {"ex", p.last_rate.ex},
                                 {"corr", p.last_rate.corr}, {"ex_before", p.last_rate.ex_before}, {"ex_ratio", p.last_rate.ex_ratio},
                                 {"ex_alpha", p.last_rate.ex_alpha}, {"corr_before", p.last_rate.corr_before},
                                 {"corr_ratio", p.last_rate.corr_ratio}, {"corr_alpha", p.last_rate.corr_alpha}}},
                  {"demiurge_defeated", p.demiurge_defeated},
                  {"mastered", p.mastered},
                  {"exercises_asked", p.exercises_asked},
                  {"review", p.review},
                  {"mastery", mastery},
                  {"ex_stats", stats},
                  {"auto_gaps_at", p.auto_gaps_at},
                  {"page_reviews", p.page_reviews},
                  {"page_reviewed_at", p.page_reviewed_at},
                  {"done_at", p.done_at},
                  {"exercise_reviews", p.exercise_reviews},
                  {"diamonds", p.diamonds},
                  {"base", {{"theory_samples", samples_json(p.base.theory_samples)},
                            {"ex_speed", p.base.ex_speed},
                            {"correction_speed", p.base.correction_speed},
                            {"ex_rooms", p.base.ex_rooms},
                            {"rooms_cleared", p.base.rooms_cleared}}},
                  {"manual_pages", p.manual_pages},
                  {"manual_exercises", p.manual_exercises},
                  {"manual_untried", p.manual_untried},
                  {"manual_demiurge", p.manual_demiurge},
                  {"manual_mastered", p.manual_mastered}});
}

WorldProgress load_progress(const std::string& world_dir) {
    WorldProgress p;
    auto j = read_json((fs::path(world_dir) / "progress.json").string());
    if (!j) return p;
    p.pages_read = j->value("pages_read", std::set<std::string>{});
    p.legacy_next_page = j->value("next_page", 0);
    p.rooms_cleared = j->value("rooms_cleared", 0);
    p.theory_samples = samples_from(j->value("theory_samples", json::array()));
    // Salvataggi di prima dei campioni: le velocità per difficoltà diventano un campione, "le stanze di prima"
    if (p.theory_samples.empty() && j->contains("speed") && j->contains("speed_minutes")) {
        auto speed = (*j)["speed"].get<std::array<double, 5>>();
        auto spent = (*j)["speed_minutes"].get<std::array<double, 5>>();
        double minutes = 0, weighted = 0;
        for (size_t d = 0; d < 5; ++d) minutes += spent[d], weighted += spent[d] * speed[d];
        if (minutes > 0) p.theory_samples.push_back({std::clamp(weighted / minutes, 0.25, 4.0), minutes, {}, 1.0, "precedenti"});
    }
    p.exercises = j->value("exercises", std::map<std::string, bool>{});
    p.exercises_read = j->value("exercises_read", std::set<std::string>{});
    for (const auto& f : j->value("focus", nlohmann::json::array()))
        if (f.is_array() && f.size() == 3) p.focus.push_back({f[0].get<double>(), f[1].get<double>(), f[2].get<double>()});
    p.read_speed = j->value("read_speed", 1.0);
    p.read_rooms = j->value("read_rooms", 0);
    if (j->contains("solved")) p.solved = j->value("solved", std::set<std::string>{});
    else // salvataggio di prima: i giusti di adesso
        for (const auto& [id, ok] : p.exercises)
            if (ok) p.solved.insert(id);
    p.ex_speed = j->value("ex_speed", 1.0);
    p.ex_rooms = j->value("ex_rooms", 0);
    p.correction_speed = j->value("correction_speed", 0.5);
    if (j->contains("last_rate")) {
        const json& l = (*j)["last_rate"];
        p.last_rate = {l.value("room", std::string()), l.value("weight", 1.0), l.value("ex", false), l.value("corr", false),
                       l.value("ex_before", 1.0), l.value("ex_ratio", 1.0), l.value("ex_alpha", 0.0),
                       l.value("corr_before", 0.5), l.value("corr_ratio", 1.0), l.value("corr_alpha", 0.0)};
    }
    p.demiurge_defeated = j->value("demiurge_defeated", false);
    p.legacy_marks = j->value("topic_marks", std::map<std::string, int>{});
    p.mastered = j->value("mastered", std::map<std::string, bool>{});
    p.exercises_asked = j->value("exercises_asked", std::set<std::string>{});
    p.review = j->value("review", std::map<std::string, double>{});
    // Le copie vanno tenute in una variabile: items() di un temporaneo si riferisce a un oggetto già distrutto
    const json mastery = j->value("mastery", json::object()), stats = j->value("ex_stats", json::object());
    for (const auto& [id, m] : mastery.items()) p.mastery[id] = {m.value("score", 0.5), m.value("attempts", 0), m.value("last", 0.0)};
    p.auto_gaps_at = j->value("auto_gaps_at", 0.0);
    p.page_reviews = j->value("page_reviews", std::map<std::string, int>{});
    p.page_reviewed_at = j->value("page_reviewed_at", std::map<std::string, double>{});
    p.done_at = j->value("done_at", std::map<std::string, double>{});
    p.exercise_reviews = j->value("exercise_reviews", std::map<std::string, std::vector<double>>{});
    p.diamonds = j->value("diamonds", std::set<std::string>{});
    if (j->contains("base")) {
        const json& b = (*j)["base"];
        p.base.theory_samples = samples_from(b.value("theory_samples", json::array()));
        p.base.ex_speed = b.value("ex_speed", 1.0);
        p.base.correction_speed = b.value("correction_speed", 0.5);
        p.base.ex_rooms = b.value("ex_rooms", 0);
        p.base.rooms_cleared = b.value("rooms_cleared", 0);
    }
    p.manual_pages = j->value("manual_pages", std::map<std::string, bool>{});
    p.manual_exercises = j->value("manual_exercises", std::map<std::string, bool>{});
    p.manual_untried = j->value("manual_untried", std::set<std::string>{});
    p.manual_demiurge = j->value("manual_demiurge", -1);
    p.manual_mastered = j->value("manual_mastered", std::map<std::string, bool>{});
    for (const auto& [id, s] : stats.items())
        p.ex_stats[id] = {s.value("attempts", 0), s.value("streak", 0), s.value("last", 0.0)};
    return p;
}

json node_to_json(const Node& n) {
    return {{"type", int(n.type)}, {"size", int(n.size)}, {"layer", n.layer}, {"lane", n.lane}, {"next", n.next}, {"roll", n.roll}, {"hardcore", n.hardcore}};
}

// index: la posizione nel piano, per il formato della prima versione (un array [tipo, taglia] per nodo: piano lineare)
Node node_from_json(const json& n, int index) {
    Node node;
    if (n.is_array()) {
        node.type = NodeType(n[0].get<int>());
        node.size = RoomSize(n[1].get<int>());
        node.layer = index;
        node.lane = 1.5f;
        node.next = {index + 1};
        return node;
    }
    node.type = NodeType(n.value("type", 0));
    node.size = RoomSize(n.value("size", 0));
    node.layer = n.value("layer", 0);
    node.lane = n.value("lane", 0.f);
    node.next = n.value("next", std::vector<int>{});
    node.roll = n.value("roll", 0.f);
    node.hardcore = n.value("hardcore", false);
    return node;
}

std::vector<std::vector<Node>> floors_from_json(const json& floors) {
    std::vector<std::vector<Node>> out;
    for (const auto& f : floors) {
        std::vector<Node> fl;
        for (const auto& n : f) fl.push_back(node_from_json(n, int(fl.size())));
        if (!fl.empty() && f.size() > 0 && f[0].is_array()) fl.back().next.clear(); // formato lineare: l'ultimo è il boss
        out.push_back(fl);
    }
    return out;
}

json room_to_json(const Room& room) {
    return {
        {"kind", int(room.kind)}, {"boss", room.boss}, {"exercises", room.exercises},
        {"from_page", room.from_page}, {"to_page", room.to_page}, {"pages", room.pages}, {"pages_read", room.pages_read}, {"size", int(room.size)},
        {"est_minutes", room.est_minutes}, {"hidden_seconds", room.hidden_seconds},
        {"calibration", room.calibration}, {"clock", timer_to_json(room.clock)},
        {"halves_lost", room.halves_lost}, {"revealed", room.revealed}, {"exam", room.exam}, {"damage", room.damage}, {"feather_used", room.feather_used}, {"erasers", room.erasers},
        {"blood_seconds", room.blood_seconds}, {"blood_correction", room.blood_correction},
        {"points", room.points}, {"hardcore", room.hardcore}, {"rate_weight", room.rate_weight},
        {"correction_start", room.correction_start}, {"correction_seconds", room.correction_seconds},
        {"correction_paused", room.correction_paused}, {"correction_study", room.correction_study},
    };
}

Room room_from_json(const json& room) {
    Room r;
    r.kind = RoomKind(room.value("kind", 0));
    r.boss = room.value("boss", false);
    r.exercises = room.value("exercises", std::vector<std::string>{});
    r.from_page = room.value("from_page", 0);
    r.pages = room.value("pages", std::vector<int>{});
    r.pages_read = room.value("pages_read", std::vector<int>{});
    r.to_page = room.value("to_page", 0);
    r.size = RoomSize(room.value("size", 0));
    r.est_minutes = room.value("est_minutes", 0.0);
    r.hidden_seconds = room.value("hidden_seconds", 0.0);
    r.calibration = room.value("calibration", false);
    r.clock = timer_from_json(room.at("clock"));
    r.halves_lost = room.value("halves_lost", 0);
    r.revealed = room.value("revealed", false);
    r.exam = room.value("exam", false);
    r.damage = room.value("damage", 0);
    r.feather_used = room.value("feather_used", false);
    r.erasers = room.value("erasers", 0);
    r.blood_seconds = room.value("blood_seconds", 0.0);
    r.blood_correction = room.value("blood_correction", 0.0);
    r.points = room.value("points", std::vector<double>{});
    r.hardcore = room.value("hardcore", false);
    r.rate_weight = room.value("rate_weight", 1.0);
    r.correction_start = room.value("correction_start", 0.0);
    r.correction_paused = room.value("correction_paused", 0.0);
    r.correction_study = room.value("correction_study", 0.0);
    r.correction_seconds = room.value("correction_seconds", 0.0);
    return r;
}

static json offers_json(const std::vector<Offer>& offers) {
    json out = json::array();
    for (const auto& o : offers) out.push_back({{"kind", int(o.kind)}, {"item", o.item}, {"amount", o.amount}});
    return out;
}

static std::vector<Offer> offers_from_json(const json& j) {
    std::vector<Offer> out;
    for (const auto& o : j) out.push_back({Goods(o.value("kind", 0)), o.value("item", ""), o.value("amount", 1)});
    return out;
}

static json run_to_json(const Run& r) {
    json floors = json::array();
    for (const auto& f : r.floors) {
        json fl = json::array();
        for (const auto& n : f) fl.push_back(node_to_json(n));
        floors.push_back(fl);
    }
    json shop = json::array();
    for (const auto& o : r.shop)
        shop.push_back({{"kind", int(o.kind)}, {"item", o.item}, {"amount", o.amount}, {"price", o.price}, {"sold", o.sold}});
    json angel_offer = json::array();
    for (const auto& o : r.angel_offer)
        angel_offer.push_back({{"kind", int(o.kind)}, {"item", o.item}, {"amount", o.amount}});
    json devil = json::array();
    for (const auto& d : r.devil)
        devil.push_back({{"item", d.item}, {"taken", d.taken}});
    json room = room_to_json(r.room);
    json j = {
        {"seed", std::to_string(r.seed)}, // stringa: un uint64 non sta in un double JSON
        {"lap", r.lap},
        {"quick", r.quick},
        {"checkpoints", r.checkpoints},
        {"cashed", r.cashed},
        {"world_dir", r.world_dir},
        {"started_at", r.started_at},
        {"floors", floors},
        {"floor", r.floor},
        {"node", r.node},
        {"node_done", r.node_done},
        {"coins", r.coins},
        {"token_bank", r.token_bank},
        {"keys", r.keys},
        {"bombs", r.bombs},
        {"items", r.items},
        {"active", r.active},
        {"seen_items", r.seen_items},
        {"charge", r.charge},
        {"active2", r.active2},
        {"charge2", r.charge2},
        {"pending_active", r.pending_active},
        {"shield_floor", r.shield_floor},
        {"shop", shop},
        {"treasure", r.treasure},
        {"event", r.event},
        {"event_result", r.event_result},
        {"seen_events", r.seen_events},
        {"secret", r.secret},
        {"treasure_taken", r.treasure_taken},
        {"secret_door", r.secret_door},
        {"secret_offer", offers_json(r.secret_offer)},
        {"secret_taken", r.secret_taken},
        {"rolls", r.rolls},
        {"break_used", r.break_used},
        {"node_open", r.node_open},
        {"bed", r.bed},
        {"crowbar", r.crowbar},
        {"pact_free_used", r.pact_free_used},
        {"compass_floor", r.compass_floor},
        {"compass_layer", r.compass_layer},
        {"exploded", r.exploded},
        {"shop_factor", r.shop_factor},
        {"curses_next", r.curses_next},
        {"curses", r.curses},
        {"revealed_floor", r.revealed_floor},
        {"devil", devil},
        {"angel", r.angel},
        {"angel_offer", angel_offer},
        {"angel_taken", r.angel_taken},
        {"angel_offered", r.angel_offered},
        {"floor_damage", r.floor_damage},
        {"nodes_entered", r.nodes_entered},
        {"mantle_used", r.mantle_used},
        {"plays", r.plays},
        {"sigil_used", r.sigil_used},
        {"beggar_paid", r.beggar_paid}, {"beggar_need", r.beggar_need}, {"blood_paid", r.blood_paid},
        {"blood_need", r.blood_need},
        {"key_paid", r.key_paid}, {"key_need", r.key_need}, {"bomb_paid", r.bomb_paid}, {"bomb_need", r.bomb_need},
        {"mini", int(r.mini)}, {"mini_bet", r.mini_bet}, {"mini_lane", r.mini_lane}, {"mini_crash", r.mini_crash},
        {"mini_start", r.mini_start},
        {"run_topic", r.run_topic},
        {"rapid", r.rapid},
        {"topic_used", r.topic_used},
        {"topic_reserve", r.topic_reserve},
        {"session", r.session},
        {"session_topic", r.session_topic},
        {"session_review", r.session_review},
        {"master", r.master},
        {"challenge", r.challenge},
        {"final_floor", r.final_floor},
        {"debug", r.debug},
        {"read_exercises", r.read_exercises},
        {"theory_only", r.theory_only},
        {"session_card", card_to_json(r.session_card)},
        {"final_boss", r.final_boss},
        {"final_dir", r.final_dir},
        {"real_exam", r.real_exam},
        {"final_target", r.final_target},
        {"rooms_generated", r.rooms_generated},
        {"phase", int(r.phase)},
        {"hearts", r.hearts},
        {"max_hearts", r.max_hearts},
        {"deaths", r.deaths},
        {"score_unlocked", r.score_unlocked},
        {"score_locked", r.score_locked},
        {"tokens_earned", r.tokens_earned},
        {"megatokens_earned", r.megatokens_earned},
        {"rooms_cleared", r.rooms_cleared},
        {"study_seconds", r.study_seconds},
        {"room", room},
        {"in_room", r.in_room},
        {"between", timer_to_json(r.between)},
        {"between_limit", r.between_limit},
        {"break_kind", int(r.break_kind)},
        {"break_start", r.break_start},
        {"break_seconds", r.break_seconds},
        {"break_return", int(r.break_return)},
        {"emergency_start", r.emergency_start},
        {"emergency_return", int(r.emergency_return)},
        {"emergency_streak", r.emergency_streak},
        {"alive_at", r.alive_at},
        {"absence_seconds", r.absence_seconds},
        {"alarm_start", r.alarm_start},
        {"alarm_phase", int(r.alarm_phase)},
        {"alarm_prompt", r.alarm_prompt},
        {"alarm_key", r.alarm_key},
        {"alarm_misses", r.alarm_misses},
        {"alarm_typed", r.alarm_typed},
        {"alarm_typed_at", r.alarm_typed_at},
        {"alarms", r.alarms},
        {"last_chance", r.last_chance},
        {"end_reason", r.end_reason},
        {"blood_end", r.blood_end},
        {"blood_mark", r.blood_mark},
        {"mark_hearts", r.mark_hearts},
        {"mark_deaths", r.mark_deaths},
        {"mark_unlocked", r.mark_unlocked},
        {"mark_locked", r.mark_locked},
        {"mark_sigil", r.mark_sigil},
        {"node_damage", r.node_damage},
        {"snap_tokens", r.snap_tokens},
        {"snap_megatokens", r.snap_megatokens},
        {"false_redemption_floor", r.false_redemption_floor},
        {"crimson_floor", r.crimson_floor},
        {"borrowed", r.borrowed},
    };
    if (r.node_snapshot) j["node_snapshot"] = run_to_json(*r.node_snapshot); // False redemption: la run di prima del nodo
    return j;
}

void save_run(const std::string& path, const Run& r) { write_atomic(path, run_to_json(r)); }

static Run run_from_json(const json& j) {
    Run r;
    r.seed = std::stoull(j.value("seed", std::string("0")));
    r.lap = j.value("lap", 0);
    r.quick = j.value("quick", false);
    r.checkpoints = j.value("checkpoints", 0);
    r.cashed = j.value("cashed", 0.0);
    r.world_dir = j.value("world_dir", "");
    r.started_at = j.value("started_at", 0.0);
    r.floors = floors_from_json(j.at("floors"));
    r.floor = j.value("floor", 0);
    if (j.contains("node_done")) {
        r.node = j.value("node", -1);
        r.node_done = j.value("node_done", true);
    } else { // prima versione: "node" era il prossimo nodo da affrontare
        r.node = j.value("node", 0) - 1;
        r.node_done = true;
    }
    r.coins = j.value("coins", 0);
    r.token_bank = j.value("token_bank", 0.0);
    r.keys = j.value("keys", 0);
    r.bombs = j.value("bombs", 0);
    r.items = j.value("items", std::vector<std::string>{});
    r.active = j.value("active", "");
    r.seen_items = j.value("seen_items", std::vector<std::string>{});
    if (r.seen_items.empty()) r.seen_items = r.all_items(); // una run salvata prima: almeno quelli posseduti sono usciti
    r.charge = j.value("charge", 0);
    r.active2 = j.value("active2", "");
    r.charge2 = j.value("charge2", 0);
    r.pending_active = j.value("pending_active", std::vector<std::string>{});
    r.shield_floor = j.value("shield_floor", -1);
    for (const auto& o : j.value("shop", json::array()))
        r.shop.push_back({Goods(o.value("kind", 0)), o.value("item", ""), o.value("amount", 1), o.value("price", 0),
                          o.value("sold", false)});
    r.treasure = j.value("treasure", std::vector<std::string>{});
    r.event = j.value("event", "");
    r.event_result = j.value("event_result", "");
    r.seen_events = j.value("seen_events", std::vector<std::string>{});
    r.secret = j.value("secret", false);
    r.treasure_taken = j.value("treasure_taken", -1);
    r.secret_door = j.value("secret_door", r.secret);
    r.secret_offer = offers_from_json(j.value("secret_offer", json::array()));
    r.secret_taken = j.value("secret_taken", -1);
    r.rolls = j.value("rolls", 0);
    if (r.secret && !j.contains("secret_offer")) { // una stanza segreta di prima: i suoi item, come carte
        for (const auto& id : r.treasure) r.secret_offer.push_back({Goods::Item, id, 1});
        r.treasure.clear();
    }
    r.break_used = j.value("break_used", false);
    r.node_open = j.value("node_open", true);
    r.bed = j.value("bed", 0);
    r.crowbar = j.value("crowbar", false);
    r.pact_free_used = j.value("pact_free_used", false);
    r.compass_floor = j.value("compass_floor", -1);
    r.compass_layer = j.value("compass_layer", -1);
    r.exploded = j.value("exploded", std::vector<int>{});
    r.shop_factor = j.value("shop_factor", 1.0);
    r.curses_next = j.value("curses_next", 0);
    r.curses = j.value("curses", 0); // una run di prima dei lucchetti: chi è dentro un nodo lo trova aperto
    r.revealed_floor = j.value("revealed_floor", -1);
    for (const auto& d : j.value("devil", json::array()))
        r.devil.push_back({d.value("item", ""), d.value("taken", false)}); // i prezzi di prima non servono più
    r.angel = j.value("angel", false);
    for (const auto& o : j.value("angel_offer", json::array()))
        r.angel_offer.push_back({Goods(o.value("kind", 0)), o.value("item", ""), o.value("amount", 1)});
    if (r.angel && !j.contains("angel_offer")) // un'angel room di prima: l'Aureola, o una cassa se la si ha già
        r.angel_offer.push_back(r.has("aureola") ? Offer{Goods::Chest, "", 1} : Offer{Goods::Item, "aureola", 1});
    r.angel_taken = j.value("angel_taken", -1);
    r.angel_offered = j.value("angel_offered", std::vector<std::string>{});
    r.floor_damage = j.value("floor_damage", 0);
    r.nodes_entered = j.value("nodes_entered", 0);
    r.mantle_used = j.value("mantle_used", -1);
    r.plays = j.value("plays", 0);
    r.sigil_used = j.value("sigil_used", false);
    r.beggar_paid = j.value("beggar_paid", 0);
    r.beggar_need = j.value("beggar_need", 0);
    r.blood_paid = j.value("blood_paid", 0);
    r.blood_need = j.value("blood_need", 0);
    r.key_paid = j.value("key_paid", 0);
    r.key_need = j.value("key_need", 0);
    r.bomb_paid = j.value("bomb_paid", 0);
    r.bomb_need = j.value("bomb_need", 0);
    r.mini = MiniGame(j.value("mini", 0));
    r.mini_bet = j.value("mini_bet", 0);
    r.mini_lane = j.value("mini_lane", 0);
    r.mini_crash = j.value("mini_crash", 0.0);
    r.mini_start = j.value("mini_start", 0.0);
    r.run_topic = j.value("run_topic", std::string());
    r.rapid = j.value("rapid", false);
    r.topic_used = j.value("topic_used", std::vector<std::string>{});
    r.topic_reserve = j.value("topic_reserve", std::vector<std::string>{});
    r.session = j.value("session", false);
    r.session_topic = j.value("session_topic", std::string());
    r.session_review = j.value("session_review", false);
    r.master = j.value("master", false);
    r.challenge = j.value("challenge", false);
    r.final_floor = j.value("final_floor", false);
    r.debug = j.value("debug", false);
    r.read_exercises = j.value("read_exercises", false);
    r.theory_only = j.value("theory_only", false);
    if (j.contains("session_card")) card_from_json(j["session_card"], r.session_card);
    r.final_boss = j.value("final_boss", false);
    r.final_dir = j.value("final_dir", "");
    r.real_exam = j.value("real_exam", "");
    r.final_target = j.value("final_target", 18);
    r.rooms_generated = j.value("rooms_generated", 0);
    r.phase = Phase(j.value("phase", 0));
    r.hearts = j.value("hearts", kStartHalves);
    r.max_hearts = j.value("max_hearts", kStartHalves);
    r.deaths = j.value("deaths", 0);
    r.score_unlocked = j.value("score_unlocked", 0.0);
    r.score_locked = j.value("score_locked", 0.0);
    r.tokens_earned = j.value("tokens_earned", 0);
    r.megatokens_earned = j.value("megatokens_earned", 0);
    r.rooms_cleared = j.value("rooms_cleared", 0);
    r.study_seconds = j.value("study_seconds", 0.0);
    r.room = room_from_json(j.at("room"));
    r.in_room = j.value("in_room", false);
    r.between = timer_from_json(j.at("between"));
    r.between_limit = j.value("between_limit", 0.0);
    r.break_kind = BreakKind(j.value("break_kind", 0));
    r.break_start = j.value("break_start", 0.0);
    r.break_seconds = j.value("break_seconds", 0.0);
    r.break_return = Phase(j.value("break_return", 0));
    r.emergency_start = j.value("emergency_start", 0.0);
    r.emergency_return = Phase(j.value("emergency_return", 0));
    r.emergency_streak = j.value("emergency_streak", 0);
    r.alive_at = j.value("alive_at", 0.0);
    r.absence_seconds = j.value("absence_seconds", 0.0);
    r.alarm_start = j.value("alarm_start", 0.0);
    r.alarm_phase = Phase(j.value("alarm_phase", 0));
    r.alarm_prompt = j.value("alarm_prompt", 0.0);
    r.alarm_key = j.value("alarm_key", 0);
    r.alarm_misses = j.value("alarm_misses", 0);
    r.alarm_typed = j.value("alarm_typed", -1);
    r.alarm_typed_at = j.value("alarm_typed_at", 0.0);
    r.alarms = j.value("alarms", 0);
    r.last_chance = j.value("last_chance", 0.0);
    r.end_reason = j.value("end_reason", "");
    r.blood_end = j.value("blood_end", 0.0);
    r.blood_mark = j.value("blood_mark", 0.0);
    r.mark_hearts = j.value("mark_hearts", r.hearts);
    r.mark_deaths = j.value("mark_deaths", r.deaths);
    r.mark_unlocked = j.value("mark_unlocked", r.score_unlocked);
    r.mark_locked = j.value("mark_locked", r.score_locked);
    r.mark_sigil = j.value("mark_sigil", r.sigil_used);
    r.node_damage = j.value("node_damage", 0);
    r.snap_tokens = j.value("snap_tokens", 0);
    r.snap_megatokens = j.value("snap_megatokens", 0);
    r.false_redemption_floor = j.value("false_redemption_floor", -1);
    r.crimson_floor = j.value("crimson_floor", -1);
    r.borrowed = j.value("borrowed", 0);
    if (j.contains("node_snapshot")) r.node_snapshot = std::make_shared<Run>(run_from_json(j.at("node_snapshot")));
    return r;
}

std::optional<Run> load_run(const std::string& path) {
    auto jo = read_json(path);
    if (!jo) return std::nullopt;
    return run_from_json(*jo);
}

void delete_run(const std::string& path) {
    std::error_code ec;
    fs::remove(path, ec);
}

void append_log(const std::string& path, double now, const std::string& type, const json& data) {
    fs::create_directories(fs::path(path).parent_path());
    std::ofstream out(path, std::ios::app);
    out << json{{"t", now}, {"type", type}, {"data", data}}.dump() << '\n';
}

void remove_log_rows(const std::string& path, const std::function<bool(const json& row)>& remove) {
    std::vector<std::string> kept;
    {
        std::ifstream in(path);
        if (!in) return;
        std::string line;
        while (std::getline(in, line)) {
            bool drop = false;
            try {
                drop = remove(json::parse(line));
            } catch (const json::exception&) {
            }
            if (!drop) kept.push_back(line);
        }
    }
    fs::path tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary);
        for (const auto& l : kept) out << l << '\n';
    }
    std::error_code ec;
    fs::rename(tmp, path, ec);
}

void edit_log_rows(const std::string& path, const std::function<bool(json& row)>& edit) {
    std::vector<std::string> rows;
    bool changed = false;
    {
        std::ifstream in(path);
        if (!in) return;
        std::string line;
        while (std::getline(in, line)) {
            try {
                json j = json::parse(line);
                if (edit(j)) line = j.dump(-1, ' ', false, json::error_handler_t::replace), changed = true;
            } catch (const json::exception&) {
            }
            rows.push_back(line);
        }
    }
    if (!changed) return;
    fs::path tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary);
        for (const auto& l : rows) out << l << '\n';
    }
    std::error_code ec;
    fs::rename(tmp, path, ec);
}

void prune_empty_dirs(const fs::path& dir, const fs::path& stop) {
    std::error_code ec;
    for (fs::path d = dir; !d.empty() && d != stop && d != d.parent_path(); d = d.parent_path()) {
        fs::remove(d / ".DS_Store", ec);
        if (!fs::is_empty(d, ec) || ec || !fs::remove(d, ec)) return;
    }
}

std::string claude_projects_dir() {
    if (const char* c = std::getenv("CLAUDE_CONFIG_DIR"); c && *c) return (fs::path(c) / "projects").string();
    const char* home = std::getenv("HOME");
    if (!home || !*home) home = std::getenv("USERPROFILE");
    return home && *home ? (fs::path(home) / ".claude" / "projects").string() : std::string();
}

std::string claude_project_name(const std::string& dir) {
    std::string out = dir;
    for (char& c : out)
        if (!std::isalnum(static_cast<unsigned char>(c))) c = '-';
    return out;
}

void forget_claude_sessions(const std::string& projects_dir, const std::string& dir, bool subdirs, const std::vector<std::string>& keep) {
    if (projects_dir.empty() || dir.empty()) return;
    std::string name = claude_project_name(dir);
    auto within = [](const std::string& s, const std::string& base) { return s == base || s.rfind(base + "-", 0) == 0; };
    std::error_code ec;
    std::vector<fs::path> gone;
    for (const auto& e : fs::directory_iterator(projects_dir, ec)) {
        std::string s = e.path().filename().string();
        if (subdirs ? !within(s, name) : s != name) continue;
        bool other = std::any_of(keep.begin(), keep.end(), [&](const std::string& k) { return within(s, claude_project_name(k)); });
        if (!other) gone.push_back(e.path());
    }
    for (const auto& g : gone) fs::remove_all(g, ec);
}

} // namespace st
