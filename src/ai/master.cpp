#include "ai/master.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <set>
#include <thread>

#include <nlohmann/json.hpp>

#include "ai/agent.hpp"
#include "ai/common.hpp"
#include "ai/demiurge.hpp"
#include "ai/forge.hpp"
#include "ai/types.hpp"
#include "save/save.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace st::ai {

namespace {

fs::path master_dir(const std::string& world_dir, const std::string& topic) { return fs::path(world_dir) / "master" / topic; }

void forget_if_empty(const std::string& world_dir, const std::string& topic) {
    prune_empty_dirs(master_dir(world_dir, topic), world_dir);
}

} // namespace

std::optional<std::string> load_master_summary(const std::string& world_dir, const std::string& topic) {
    auto j = read_json(master_dir(world_dir, topic) / "sunto.json");
    if (!j || j->value("tex", std::string()).empty()) return std::nullopt;
    return j->value("tex", std::string());
}

std::optional<MasterTest> load_master_test(const std::string& world_dir, const std::string& topic) {
    auto j = read_json(master_dir(world_dir, topic) / "test.json");
    if (!j) return std::nullopt;
    MasterTest t;
    t.exercises = j->value("exercises", std::vector<std::string>{});
    t.points = j->value("points", std::vector<int>{});
    t.minutes = j->value("minutes", 0.0);
    if (t.exercises.empty() || t.points.size() != t.exercises.size()) return std::nullopt;
    return t;
}

void discard_master_test(const std::string& world_dir, const std::string& topic) {
    std::error_code ec;
    fs::remove(master_dir(world_dir, topic) / "test.json", ec);
    forget_if_empty(world_dir, topic);
}

int master_step(const std::string& world_dir, const std::string& topic) {
    auto j = read_json(master_dir(world_dir, topic) / "step.json");
    return j ? std::clamp(j->value("step", 0), 0, 2) : 0;
}

void set_master_step(const std::string& world_dir, const std::string& topic, int step) {
    fs::create_directories(master_dir(world_dir, topic));
    write_json(master_dir(world_dir, topic) / "step.json", {{"step", step}});
}

int master_level(const WorldProgress& p, const Exercise& e, const std::vector<std::string>& examples) {
    auto it = p.exercises.find(e.id);
    if (it != p.exercises.end() && it->second) return 4;
    if (std::find(examples.begin(), examples.end(), e.id) != examples.end()) return 4;
    if (it != p.exercises.end()) return 3;
    return e.core ? 1 : 2;
}

std::vector<std::string> master_examples(const World& w, const WorldProgress& p, const std::string& topic) {
    // Il migliore da mostrare: con il testo trascritto, non essenziale, non ancora fatto giusto, il più breve
    auto better = [&](const Exercise& a, const Exercise& b) {
        auto solved = [&](const Exercise& e) {
            auto it = p.exercises.find(e.id);
            return it != p.exercises.end() && it->second;
        };
        auto rank = [&](const Exercise& e) { return std::make_tuple(e.transcribed(), !e.core, !e.generated, !solved(e), -e.est_minutes); };
        return rank(a) > rank(b);
    };
    std::map<std::string, const Exercise*> best;
    std::vector<std::string> order;
    for (const auto& e : w.exercises) {
        if (exercise_topic(w, e) != topic) continue;
        std::string key = e.type;
        if (key.empty()) { // senza tipi: la prima capacità
            for (const auto& c : e.capabilities) {
                bool mine = false;
                for (const auto& cap : w.capabilities) mine = mine || (cap.id == c && cap.topic == topic);
                if (mine) {
                    key = c;
                    break;
                }
            }
        }
        if (!best.count(key)) order.push_back(key), best[key] = &e;
        else if (better(e, *best[key])) best[key] = &e;
    }
    std::vector<std::string> out;
    for (const auto& k : order) out.push_back(best[k]->id);
    return out;
}

MasterTest fit_master_test(const World& w, const WorldProgress& p, const std::string& topic, const std::vector<std::string>& picks,
                           const std::vector<std::string>& examples) {
    MasterTest t;
    double sum = 0;
    std::set<std::string> taken;
    auto add = [&](const Exercise& e) {
        if (taken.count(e.id) || sum + e.est_minutes > kMasterMaxMinutes) return;
        taken.insert(e.id);
        t.exercises.push_back(e.id);
        sum += e.est_minutes;
    };
    for (const auto& id : picks)
        if (const Exercise* e = w.exercise(id)) add(*e);
    if (sum < kMasterMinMinutes) {
        std::vector<const Exercise*> rest;
        for (const auto& e : w.exercises)
            if (exercise_topic(w, e) == topic && !taken.count(e.id)) rest.push_back(&e);
        std::stable_sort(rest.begin(), rest.end(), [&](const Exercise* a, const Exercise* b) { return master_level(p, *a, examples) < master_level(p, *b, examples); });
        for (const Exercise* e : rest) {
            if (sum >= kMasterMinMinutes) break;
            add(*e);
        }
    }
    t.minutes = std::max(5.0, std::ceil(sum / 5) * 5);
    // 30 punti in proporzione ai minuti, interi ai resti più grandi
    std::vector<std::pair<double, size_t>> rest;
    t.points.assign(t.exercises.size(), 0);
    int given = 0;
    for (size_t i = 0; i < t.exercises.size(); ++i) {
        double exact = sum > 0 ? 30 * w.exercise(t.exercises[i])->est_minutes / sum : 0;
        t.points[i] = int(std::floor(exact));
        given += t.points[i];
        rest.emplace_back(t.points[i] - exact, i);
    }
    std::sort(rest.begin(), rest.end());
    for (size_t k = 0; given < 30 && !rest.empty(); ++k, ++given) t.points[rest[k % rest.size()].second]++;
    return t;
}

MasterResult prepare_master(const std::string& root, const std::string& world_dir, const WorldProgress& progress, const Settings& settings,
                            const std::string& topic, bool want_summary, std::atomic<bool>* cancel) {
    MasterResult res;
    auto ask = [&](AgentCall& call) -> std::optional<json> {
        AgentResult r = run_agent(settings.claude_command, call, cancel);
        if (r.limited) {
            res.limited = true;
            res.error = "Limite di Claude raggiunto: riprova dopo il reset";
            return std::nullopt;
        }
        if (!r.ok) {
            res.error = r.error.empty() ? "Claude non ha risposto" : r.error;
            return std::nullopt;
        }
        return r.output;
    };
    try {
        World w = load_world(world_dir);
        const Topic* t = w.topic(topic);
        fs::path dir = master_dir(world_dir, topic);
        fs::create_directories(dir);
        auto schemas = load_schemas(root);
        std::string caps, title = t ? t->title : topic;
        for (const auto& c : w.capabilities)
            if (c.topic == topic) caps += "- " + c.id + ": " + c.text + "\n";

        if (want_summary && !load_master_summary(world_dir, topic)) {
            std::map<std::string, std::pair<int, int>> ranges;
            for (const auto& pg : w.pages) {
                if (pg.topic != topic) continue;
                auto [it, fresh] = ranges.emplace(pg.source, std::make_pair(pg.page, pg.page));
                if (!fresh) it->second.first = std::min(it->second.first, pg.page), it->second.second = std::max(it->second.second, pg.page);
            }
            std::string pages;
            for (const auto& [src, r] : ranges) pages += "- `" + src + "`, pagine " + std::to_string(r.first) + "-" + std::to_string(r.second) + "\n";
            AgentCall call;
            call.tag = "sunto";
            call.prompt = prompt_text(root, "master_summary", {{"AGENT", w.quick ? "l'Enigmista" : "il Demiurgo"}, {"IDENTITY", agent_identity(root, w.quick, w.name)},
                                                               {"TOPIC", title}, {"CAPABILITIES", caps.empty() ? "(nessuna)" : caps}, {"PAGES", pages.empty() ? "(nessuna)" : pages}});
            call.schema = schemas.at("master_summary");
            call.model = settings.model_think;
            call.read_dirs = {world_dir};
            call.work_dir = dir.string();
            call.timeout_seconds = 20 * 60;
            auto out = ask(call);
            if (!out) return res;
            write_json(dir / "sunto.json", *out);
        }

        if (!load_master_test(world_dir, topic)) {
            std::vector<std::string> examples = master_examples(w, progress, topic);
            std::string types, rows;
            std::map<std::string, std::string> type_name;
            for (const auto& ty : w.types) {
                type_name[ty.id] = ty.name;
                if (ty.topic == topic) types += "- " + ty.name + "\n";
            }
            for (const auto& e : w.exercises) {
                if (exercise_topic(w, e) != topic) continue;
                std::string text = e.statement;
                if (text.size() > 280) text.resize(280);
                std::string list;
                for (const auto& c : e.capabilities) list += (list.empty() ? "" : ",") + c;
                rows += "- " + e.id + " | " + std::to_string(master_level(progress, e, examples)) + " | " + type_name[e.type] + " | " + list + " | " +
                        std::to_string(int(std::lround(e.est_minutes))) + " | " + std::to_string(e.difficulty) + " | " +
                        (e.kind == "quesito_esame" ? "esame" : "no") + " | " + text + "\n";
            }
            AgentCall call;
            call.tag = "test";
            call.prompt = prompt_text(root, "master_test", {{"IDENTITY", prompt_text(root, "identity_padrone", {{"SUBJECT", w.name}})},
                                                            {"TOPIC", title}, {"TYPES", types.empty() ? "(nessuno)" : types}, {"CAPABILITIES", caps.empty() ? "(nessuna)" : caps},
                                                            {"CANDIDATES", rows.empty() ? "(nessuno)" : rows},
                                                            {"MIN", std::to_string(int(kMasterMinMinutes))}, {"MAX", std::to_string(int(kMasterMaxMinutes))}});
            call.schema = schemas.at("master_test");
            call.model = settings.model_think;
            call.work_dir = dir.string();
            call.timeout_seconds = 15 * 60;
            auto out = ask(call);
            if (!out) return res;
            std::vector<std::string> picks = out->value("picks", std::vector<std::string>{});
            // Il Demiurgo scrive ciò che manca; i nuovi entrano nel test
            std::vector<std::string> missing;
            std::set<std::string> known_caps;
            for (const auto& c : w.capabilities) known_caps.insert(c.id);
            for (const auto& c : out->value("new_capabilities", std::vector<std::string>{}))
                if (known_caps.count(c)) missing.push_back(c);
            if (!missing.empty() && !(cancel && cancel->load())) {
                std::set<std::string> before;
                for (const auto& e : w.exercises) before.insert(e.id);
                std::vector<std::string> allowed;
                for (const auto& tp : w.topics) allowed.push_back(tp.id);
                BossForge forge(root, world_dir, settings, ForgeMode::Gaps);
                forge.set_focus(missing, true, allowed);
                forge.start();
                while (forge.status().running) {
                    if (cancel && cancel->load()) forge.stop();
                    std::this_thread::sleep_for(std::chrono::milliseconds(500));
                }
                World fresh = load_world(world_dir);
                if (fresh.exercises.size() != w.exercises.size()) {
                    res.world_changed = true;
                    if (!w.types.empty()) assign_exercise_types(root, world_dir, settings, {}, cancel);
                    w = load_world(world_dir);
                    for (const auto& e : w.exercises)
                        if (!before.count(e.id)) picks.push_back(e.id);
                }
            }
            MasterTest test = fit_master_test(w, progress, topic, picks, examples);
            if (test.exercises.empty()) {
                res.error = "Su questo argomento non ci sono esercizi per un test";
                return res;
            }
            write_json(dir / "test.json", {{"exercises", test.exercises}, {"points", test.points}, {"minutes", test.minutes}});
        }
        res.ok = true;
    } catch (const std::exception& e) {
        res.error = e.what();
    }
    return res;
}

} // namespace st::ai
