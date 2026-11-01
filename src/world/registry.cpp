#include "world/registry.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>

#include "save/save.hpp"

namespace st {

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

constexpr const char* kCardKinds[] = {kHistoryRooms, kHistoryExams, kHistoryEvaluations};

std::vector<HistoryEntry> all_entries(const std::string& world_dir) {
    std::vector<HistoryEntry> out;
    for (const char* kind : kCardKinds)
        for (auto& e : load_history(world_dir, kind, true))
            if (e.data.contains("id")) out.push_back(std::move(e));
    return out;
}

void write_entry(const HistoryEntry& e) {
    fs::path tmp = e.path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary);
        out << e.data.dump(1, ' ', false, json::error_handler_t::replace);
    }
    std::error_code ec;
    fs::rename(tmp, e.path, ec);
}

double study_of(const json& d) { return d.value("seconds", 0.0) + d.value("correction_study", 0.0); }

struct Cashed {
    double score = 0;
    int tokens = 0, megatokens = 0;
};

// Quanto la run ha incassato nel profilo (alla fine, o ai checkpoint della partita rapida)
Cashed cashed_of(const std::string& log_path, uint64_t run) {
    Cashed c;
    std::ifstream in(log_path);
    std::string line;
    while (std::getline(in, line)) {
        if (line.find("\"run_completed\"") == std::string::npos && line.find("\"checkpoint\"") == std::string::npos) continue;
        try {
            json j = json::parse(line);
            const json& d = j.at("data");
            if (d.value("run", uint64_t(0)) != run) continue;
            c.score += d.value("score", 0.0);
            c.tokens += d.value("tokens", 0);
            c.megatokens += d.value("megatokens", 0);
        } catch (const json::exception&) {
        }
    }
    return c;
}

void flag_rows(const std::string& log_path, const std::function<bool(const json& row)>& which, bool deleted) {
    edit_log_rows(log_path, [&](json& row) {
        if (!which(row)) return false;
        if (deleted) row["data"]["deleted"] = true;
        else row["data"].erase("deleted");
        return true;
    });
}

bool row_of_run(const json& row, uint64_t run) { return row.at("data").value("run", uint64_t(0)) == run; }
bool start_row(const json& row) {
    std::string t = row.value("type", std::string());
    return t == "run_started" || t == "final_boss_started";
}

void give_back(Profile& profile, const json& gone, int sign) {
    profile.score += sign * gone.value("score", 0.0);
    profile.tokens += sign * gone.value("tokens", 0);
    profile.megatokens += sign * gone.value("megatokens", 0);
    profile.total_study_seconds = std::max(0.0, profile.total_study_seconds + sign * gone.value("seconds", 0.0));
    profile.rooms_cleared = std::max(0, profile.rooms_cleared + sign * gone.value("rooms", 0));
}

} // namespace

json card_to_json(const RoomCard& c) {
    json ex = json::array(), caps = json::array();
    for (const auto& [id, ok] : c.exercises) ex.push_back({{"id", id}, {"ok", ok}});
    for (const auto& [id, ok] : c.capabilities) caps.push_back({{"id", id}, {"ok", ok}});
    return {{"id", c.id},
            {"seed", c.run},
            {"t", c.t},
            {"kind", c.kind},
            {"boss", c.boss},
            {"weight", c.weight},
            {"seconds", c.seconds},
            {"correction_seconds", c.correction_seconds},
            {"correction_study", c.correction_study},
            {"correction_allowed", c.correction_allowed},
            {"pages", c.pages},
            {"review_topic", c.review_topic},
            {"from_page", c.from_page},
            {"to_page", c.to_page},
            {"est_raw", c.est_raw},
            {"topics", c.topics},
            {"exercises", ex},
            {"won", c.won},
            {"topic", c.topic},
            {"fraction", c.fraction},
            {"capabilities", caps},
            {"score", c.score},
            {"tokens", c.tokens},
            {"megatoken", c.megatoken},
            {"speed_before", c.speed_before},
            {"speed_after", c.speed_after},
            {"distraction", c.distraction},
            {"master", c.master},
            {"challenge", c.challenge},
            {"review", c.review},
            {"grade", c.grade}};
}

bool card_from_json(const json& j, RoomCard& c) {
    if (!j.contains("id") || !j.contains("kind") || !j["kind"].is_string()) return false;
    c.id = j.value("id", std::string());
    c.run = j.value("seed", uint64_t(0));
    c.t = j.value("t", 0.0);
    c.kind = j.value("kind", std::string());
    c.boss = j.value("boss", false);
    c.weight = j.value("weight", 1.0);
    c.seconds = j.value("seconds", 0.0);
    c.correction_seconds = j.value("correction_seconds", 0.0);
    c.correction_study = j.value("correction_study", 0.0);
    c.correction_allowed = j.value("correction_allowed", 0.0);
    c.pages = j.value("pages", std::vector<std::string>{});
    c.review_topic = j.value("review_topic", std::string());
    c.from_page = j.value("from_page", 0);
    c.to_page = j.value("to_page", 0);
    c.est_raw = j.value("est_raw", 0.0);
    c.topics = j.value("topics", std::map<std::string, double>{});
    for (const auto& x : j.value("exercises", json::array())) c.exercises.emplace_back(x.value("id", std::string()), x.value("ok", false));
    c.won = j.value("won", false);
    c.topic = j.value("topic", std::string());
    c.fraction = j.value("fraction", 0.0);
    for (const auto& x : j.value("capabilities", json::array())) c.capabilities.emplace_back(x.value("id", std::string()), x.value("ok", false));
    c.score = j.value("score", 0.0);
    c.tokens = j.value("tokens", 0);
    c.megatoken = j.value("megatoken", false);
    c.speed_before = j.value("speed_before", 0.0);
    c.speed_after = j.value("speed_after", 0.0);
    c.distraction = j.value("distraction", -1);
    c.master = j.value("master", false);
    c.challenge = j.value("challenge", false);
    c.review = j.value("review", false);
    c.grade = j.value("grade", 0.0);
    return true;
}

std::string save_card(const std::string& world_dir, const std::string& kind, const RoomCard& c, json record) {
    json card = card_to_json(c);
    // Le risposte date stanno nelle voci degli esercizi di chi registra: restano quelle
    if (record.contains("exercises")) card.erase("exercises");
    if (!record.is_object()) record = json::object();
    record.update(card);
    return save_history(world_dir, kind, record);
}

std::vector<RoomCard> load_cards(const std::string& world_dir) {
    std::vector<RoomCard> out;
    for (const auto& e : all_entries(world_dir)) {
        RoomCard c;
        if (!e.data.contains("deleted") && card_from_json(e.data, c)) out.push_back(std::move(c));
    }
    std::sort(out.begin(), out.end(), [](const RoomCard& a, const RoomCard& b) { return a.t < b.t; });
    return out;
}

void replay_from_disk(const World& w, WorldProgress& p) { replay_progress(w, p, load_cards(w.dir)); }

void set_card_weight(const World& w, WorldProgress& p, const std::string& id, double weight) {
    for (auto& e : all_entries(w.dir))
        if (e.data.value("id", std::string()) == id) {
            e.data["weight"] = weight;
            write_entry(e);
        }
    replay_from_disk(w, p);
}

void trash_rooms(const std::string& log_path, const World& w, WorldProgress& p, Profile& profile, uint64_t run, const std::vector<std::string>& ids, double now) {
    std::vector<HistoryEntry> mine;
    double all_score = 0;
    int all_tokens = 0, all_mega = 0;
    for (auto& e : all_entries(w.dir)) {
        if (e.data.value("seed", uint64_t(0)) != run) continue;
        all_score += e.data.value("score", 0.0);
        all_tokens += e.data.value("tokens", 0);
        all_mega += e.data.value("megatoken", false) ? 1 : 0;
        mine.push_back(std::move(e));
    }
    Cashed cashed = cashed_of(log_path, run);
    std::set<std::string> chosen(ids.begin(), ids.end());
    for (auto& e : mine) {
        if (!chosen.count(e.data.value("id", std::string())) || e.data.contains("deleted")) continue;
        // Di quello che la run ha incassato, la parte di questa stanza
        // Le sessioni di studio (run 0) incassano subito tutto il loro score
        double score = run == 0 ? e.data.value("score", 0.0) : all_score > 0 ? cashed.score * e.data.value("score", 0.0) / all_score : 0;
        int tokens = all_tokens > 0 ? int(std::lround(double(cashed.tokens) * e.data.value("tokens", 0) / all_tokens)) : 0;
        int mega = all_mega > 0 && e.data.value("megatoken", false) ? int(std::lround(double(cashed.megatokens) / all_mega)) : 0;
        json gone = {{"at", now}, {"score", score}, {"tokens", tokens}, {"megatokens", mega}, {"seconds", study_of(e.data)}, {"rooms", 1}};
        e.data["deleted"] = gone;
        give_back(profile, gone, -1);
        write_entry(e);
    }
    flag_rows(log_path, [&](const json& row) { return row_of_run(row, run) && (row.value("type", std::string()) == "room_cleared" || row.value("type", std::string()) == "study_session") && chosen.count(row.at("data").value("room", std::string())) > 0; }, true);
    // Eliminate tutte le stanze, la run diventa eliminata
    int left = 0, rooms = 0;
    for (const auto& r : load_run_records(log_path, w.dir))
        if (r.seed == run)
            for (const auto& room : r.rooms) {
                rooms += !room.interrupted;
                left += !room.interrupted && !room.deleted;
            }
    if (rooms > 0 && left == 0) flag_rows(log_path, [&](const json& row) { return row_of_run(row, run) && start_row(row); }, true);
    replay_from_disk(w, p);
}

void trash_run(const std::string& log_path, const World& w, WorldProgress& p, Profile& profile, uint64_t run, double now) {
    std::vector<std::string> ids;
    for (const auto& r : load_run_records(log_path, w.dir))
        if (r.seed == run)
            for (const auto& room : r.rooms)
                if (!room.interrupted && !room.deleted) ids.push_back(room.id);
    trash_rooms(log_path, w, p, profile, run, ids, now);
    // Anche la stanza lasciata a metà da una morte, che era contata come studio
    edit_log_rows(log_path, [&](json& row) {
        if (!row_of_run(row, run)) return false;
        if (row.value("type", std::string()) == "room_interrupted" && !row["data"].value("deleted", false)) {
            profile.total_study_seconds = std::max(0.0, profile.total_study_seconds - row["data"].value("seconds", 0.0));
            row["data"]["deleted"] = true;
            return true;
        }
        if (start_row(row)) {
            row["data"]["deleted"] = true;
            return true;
        }
        return false;
    });
}

void restore_room(const std::string& log_path, const World& w, WorldProgress& p, Profile& profile, uint64_t run, const std::string& id) {
    for (auto& e : all_entries(w.dir))
        if (e.data.value("seed", uint64_t(0)) == run && e.data.value("id", std::string()) == id && e.data.contains("deleted")) {
            give_back(profile, e.data["deleted"], 1);
            e.data.erase("deleted");
            write_entry(e);
        }
    flag_rows(log_path, [&](const json& row) { return row_of_run(row, run) && row.at("data").value("room", std::string()) == id; }, false);
    replay_from_disk(w, p);
}

void restore_run(const std::string& log_path, const World& w, WorldProgress& p, Profile& profile, uint64_t run) {
    for (auto& e : all_entries(w.dir))
        if (e.data.value("seed", uint64_t(0)) == run && e.data.contains("deleted")) {
            give_back(profile, e.data["deleted"], 1);
            e.data.erase("deleted");
            write_entry(e);
        }
    edit_log_rows(log_path, [&](json& row) {
        if (!row_of_run(row, run) || !row["data"].value("deleted", false)) return false;
        if (row.value("type", std::string()) == "room_interrupted") profile.total_study_seconds += row["data"].value("seconds", 0.0);
        row["data"].erase("deleted");
        return true;
    });
    replay_from_disk(w, p);
}

void purge_room(const std::string& log_path, const std::string& world_dir, const std::string& id) {
    for (const auto& e : all_entries(world_dir))
        if (e.data.value("id", std::string()) == id && e.data.contains("deleted")) delete_history(e);
    remove_log_rows(log_path, [&](const json& row) { return row.at("data").value("room", std::string()) == id && row.at("data").value("deleted", false); });
}

void purge_run(const std::string& log_path, const std::string& world_dir, uint64_t run) {
    for (const auto& e : all_entries(world_dir))
        if (e.data.value("seed", uint64_t(0)) == run) delete_history(e);
    remove_log_rows(log_path, [&](const json& row) { return row_of_run(row, run); });
    std::error_code ec;
    std::string prefix = std::to_string(run) + "_";
    std::vector<fs::path> sheets;
    for (const auto& f : fs::directory_iterator(fs::path(world_dir) / "rooms", ec))
        if (f.path().filename().string().rfind(prefix, 0) == 0) sheets.push_back(f.path());
    for (const auto& f : sheets) fs::remove(f, ec);
    prune_empty_dirs(fs::path(world_dir) / "rooms", world_dir);
}

void purge_trash(const std::string& log_path, const std::string& world_dir) {
    for (const auto& r : load_run_records(log_path, world_dir)) {
        if (r.deleted) {
            purge_run(log_path, world_dir, r.seed);
            continue;
        }
        for (const auto& room : r.rooms)
            if (room.deleted) purge_room(log_path, world_dir, room.id);
    }
}

void delete_all_cards(const std::string& world_dir) {
    for (const auto& e : all_entries(world_dir)) delete_history(e);
}

namespace {

// Ogni riga di una run porta il suo seed, ogni stanza il suo id, e l'inizio il percorso del world
void tag_log(const std::string& log_path, const World& w) {
    uint64_t cur = 0;
    std::map<uint64_t, int> rooms;
    edit_log_rows(log_path, [&](json& row) {
        std::string t = row.value("type", std::string());
        json& d = row["data"];
        bool changed = false;
        if (t == "run_started") {
            cur = d.value("seed", uint64_t(0));
            if (d.value("world", std::string()) == w.name) d["world"] = w.dir, changed = true;
        }
        if (cur && !d.contains("run")) d["run"] = cur, changed = true;
        uint64_t run = d.value("run", uint64_t(0));
        if (t == "room_cleared" && run) {
            int k = ++rooms[run];
            if (!d.contains("room")) d["room"] = std::to_string(run) + "_" + std::to_string(k), changed = true;
        }
        if (t == "run_lost" || t == "run_completed" || t == "run_left_unstarted") cur = 0;
        return changed;
    });
}

} // namespace

bool migrate_progress(const World& w, const std::string& log_path) {
    fs::path file = fs::path(w.dir) / "progress.json";
    {
        std::ifstream in(file);
        if (!in) return false;
        try {
            if (json::parse(in).value("version", 0) >= 2) return false;
        } catch (const json::exception&) {
            return false;
        }
    }
    WorldProgress old = load_progress(w.dir);
    tag_log(log_path, w);

    std::vector<RoomCard> cards;
    std::map<std::string, json> extras;
    std::map<std::string, std::string> kinds;
    std::set<uint64_t> final_runs;
    int read_up_to = 0, exercise_rooms = 0, theory_rooms = 0;
    {
        std::ifstream in(log_path);
        std::string line;
        while (std::getline(in, line)) {
            try {
                json j = json::parse(line);
                const json& d = j.at("data");
                std::string type = j.value("type", std::string());
                double t = j.value("t", 0.0);
                if (type == "final_boss_started" && d.value("world", w.dir) == w.dir) final_runs.insert(d.value("run", uint64_t(0)));
                if (d.value("world", std::string()) != w.dir || d.value("deleted", false)) continue;
                if (type == "placement_test") {
                    RoomCard c;
                    c.kind = kCardEvaluation;
                    c.id = "valutazione_" + std::to_string(int64_t(t));
                    c.t = t;
                    c.topic = d.value("topic", std::string());
                    c.seconds = d.value("seconds", 0.0);
                    int n = d.value("questions", 0);
                    c.fraction = n ? double(d.value("right", 0)) / n : 0;
                    kinds[c.id] = kHistoryEvaluations;
                    cards.push_back(std::move(c));
                } else if (type == "room_cleared" && d.contains("room")) {
                    RoomCard c;
                    uint64_t run = d.value("run", uint64_t(0));
                    int kind = d.value("kind", 0);
                    int from = d.value("from_page", 0), to = d.value("to_page", 0);
                    if (final_runs.count(run)) {
                        c.kind = kCardFinal;
                        c.won = old.demiurge_defeated;
                    } else if (kind == int(0)) {
                        // Una stanza che torna su pagine già passate è un ripasso: non ha spostato il segno
                        bool review = from < read_up_to && to > from;
                        std::string topic = review && from < int(w.pages.size()) ? w.pages[size_t(from)].topic : "";
                        c = theory_card(w, from, to, topic);
                        if (!review) read_up_to = std::max(read_up_to, to);
                        c.weight = review ? kRateNone : kRateFull;
                        theory_rooms++;
                        // Il peso che aveva: il campione è della stessa stanza se ha lo stesso tempo
                        double minutes = d.value("actual_seconds", 0.0) / 60.0;
                        for (const auto& s : old.theory_samples)
                            if (std::fabs(s.minutes - minutes) < 1e-3) c.weight = s.weight;
                    } else {
                        c.kind = kind == 2 ? kCardLives : kCardExercises;
                        for (const auto& id : d.value("exercises", std::vector<std::string>{})) {
                            auto it = old.exercises.find(id);
                            c.exercises.emplace_back(id, it != old.exercises.end() && it->second);
                            const Exercise* e = w.exercise(id);
                            if (e) c.est_raw += e->est_minutes;
                            c.correction_allowed += (e ? exercise_correction_minutes(*e) : 12) * 60;
                        }
                        c.correction_allowed += 5 * 60;
                        c.correction_seconds = d.value("correction_seconds", 0.0);
                        c.correction_study = d.contains("correction_study_seconds") ? d.value("correction_study_seconds", 0.0) : c.correction_seconds;
                        c.weight = old.last_rate.room.rfind(std::to_string(run) + "_", 0) == 0 ? old.last_rate.weight : kRateFull;
                        exercise_rooms++;
                    }
                    c.id = d.value("room", std::string());
                    c.run = run;
                    c.t = t;
                    c.boss = d.value("boss", false);
                    c.seconds = d.value("actual_seconds", 0.0);
                    c.score = d.value("score", 0.0);
                    c.tokens = d.value("tokens", 0);
                    c.megatoken = d.value("megatoken", false);
                    kinds[c.id] = c.boss || c.kind == kCardFinal ? kHistoryExams : kHistoryRooms;
                    cards.push_back(std::move(c));
                }
            } catch (const json::exception&) {
            }
        }
    }

    // Quello che il log non sa fa da punto di partenza
    WorldProgress p;
    p.exercises_asked = old.exercises_asked;
    p.auto_gaps_at = old.auto_gaps_at;
    p.base.rooms_cleared = std::max(0, old.rooms_cleared - theory_rooms);
    p.base.ex_rooms = std::max(0, old.ex_rooms - exercise_rooms);
    if (p.base.ex_rooms > 0) p.base.ex_speed = old.ex_speed, p.base.correction_speed = old.correction_speed;
    if (p.base.rooms_cleared > 0)
        for (const auto& s : old.theory_samples) {
            bool known = std::any_of(cards.begin(), cards.end(), [&](const RoomCard& c) {
                return c.kind == kCardTheory && std::fabs(c.seconds / 60.0 - s.minutes) < 1e-3;
            });
            if (!known) p.base.theory_samples.push_back(s);
        }
    // Il log non dice quanto contava ogni stanza di esercizi (CONTA, POCO, NO): si cerca la scelta che ridà le velocità salvate
    std::vector<size_t> ex_cards;
    for (size_t i = 0; i < cards.size(); ++i)
        if (cards[i].kind == kCardExercises || cards[i].kind == kCardLives) ex_cards.push_back(i);
    if (p.base.ex_rooms == 0 && !ex_cards.empty()) {
        static const double weights[3] = {kRateFull, kRateLow, kRateNone};
        bool every = ex_cards.size() <= 7; // oltre sarebbero troppe: una scelta sola per tutte
        size_t combos = 3;
        if (every)
            for (size_t i = 1; i < ex_cards.size(); ++i) combos *= 3;
        double best = 1e18;
        size_t best_combo = 0;
        auto set_weights = [&](size_t combo) {
            for (size_t c = combo, i = 0; i < ex_cards.size(); ++i) {
                cards[ex_cards[i]].weight = weights[every ? c % 3 : combo];
                c /= 3;
            }
        };
        for (size_t combo = 0; combo < combos; ++combo) {
            set_weights(combo);
            WorldProgress t;
            replay_progress(w, t, cards);
            double d = std::fabs(t.ex_speed - old.ex_speed) + std::fabs(t.correction_speed - old.correction_speed);
            if (d < best - 1e-12) best = d, best_combo = combo;
        }
        set_weights(best_combo);
    }
    replay_progress(w, p, cards);
    for (int i = 0; i < int(w.pages.size()); ++i) {
        const Page& pg = w.pages[size_t(i)];
        auto m = old.legacy_marks.find(pg.topic);
        int mark = m == old.legacy_marks.end() ? 0 : m->second;
        bool counted = mark == 2 || (i < old.legacy_next_page && mark == 0);
        if (counted && !p.pages_read.count(page_key(pg))) p.manual_pages[page_key(pg)] = true;
    }
    for (const auto& [id, ok] : old.exercises) {
        auto it = p.exercises.find(id);
        if (it == p.exercises.end() || it->second != ok) p.manual_exercises[id] = ok;
    }
    if (old.demiurge_defeated && !p.demiurge_defeated) p.manual_demiurge = 1;
    replay_progress(w, p, cards);

    // Le schede: una stanza già nello storico tiene le risposte date
    auto existing = [&](const std::string& kind) { return load_history(w.dir, kind, true); };
    for (const auto& c : cards) {
        const std::string& kind = kinds[c.id];
        HistoryEntry match;
        bool found = false;
        for (auto& e : existing(kind))
            if (e.data.value("seed", uint64_t(0)) == c.run && std::fabs(e.t - c.t) < 5) match = std::move(e), found = true;
        if (found) {
            json rec = match.data;
            json card = card_to_json(c);
            if (rec.contains("exercises")) card.erase("exercises");
            rec.update(card);
            match.data = rec;
            write_entry(match);
        } else {
            save_card(w.dir, kind, c);
        }
    }
    save_progress(w.dir, p);
    return true;
}

} // namespace st
