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

bool has_master_summary(const std::string& world_dir, const std::string& topic) {
    std::error_code ec;
    return fs::exists(master_dir(world_dir, topic) / "sunto.json", ec);
}

std::vector<std::string> load_master_examples(const std::string& world_dir, const std::string& topic) {
    auto j = read_json(master_dir(world_dir, topic) / "esempi.json");
    return j ? j->value("examples", std::vector<std::string>{}) : std::vector<std::string>{};
}

std::optional<MasterTest> load_master_test(const std::string& world_dir, const std::string& topic) {
    auto j = read_json(master_dir(world_dir, topic) / "test.json");
    if (!j) return std::nullopt;
    MasterTest t;
    t.exercises = j->value("exercises", std::vector<std::string>{});
    t.points = j->value("points", std::vector<int>{});
    t.minutes = j->value("minutes", 0.0);
    t.examples = j->value("examples", std::vector<std::string>{});
    if (t.exercises.empty() || t.points.size() != t.exercises.size()) return std::nullopt;
    // Un test di prima con un esercizio a 0 punti: un punto dal più ricco
    for (int& p : t.points)
        if (p <= 0 && t.exercises.size() <= 30) {
            auto rich = std::max_element(t.points.begin(), t.points.end());
            if (*rich > 1) --*rich, p = 1;
        }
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

std::vector<std::string> master_kinds(const World& w, const std::string& topic) {
    std::vector<std::string> out;
    for (const auto& t : w.types)
        if (t.topic == topic) out.push_back(t.id);
    if (w.types.empty())
        for (const auto& c : w.capabilities)
            if (c.topic == topic) out.push_back(c.id);
    return out;
}

std::string master_kind(const World& w, const Exercise& e, const std::string& topic) {
    if (!w.types.empty()) {
        for (const auto& t : w.types)
            if (t.id == e.type && t.topic == topic) return t.id;
        return std::string();
    }
    for (const auto& c : e.capabilities)
        for (const auto& cap : w.capabilities)
            if (cap.id == c && cap.topic == topic) return c;
    return std::string();
}

std::vector<std::string> master_examples(const World& w, const WorldProgress& p, const std::string& topic, const std::vector<std::string>& picks) {
    // Il migliore da mostrare: con il testo trascritto, il più breve (com'è andato non conta: mostrarlo non cambia niente)
    auto better = [&](const Exercise& a, const Exercise& b) {
        auto rank = [&](const Exercise& e) { return std::make_tuple(e.transcribed(), -e.est_minutes); };
        return rank(a) > rank(b);
    };
    (void)p;
    std::vector<std::string> kinds = master_kinds(w, topic);
    // Con pochi tipi due esempi per tipo, finché non se ne hanno kMinExamples
    size_t per_kind = kinds.size() < kMinExamples ? 2 : 1;
    std::map<std::string, std::vector<const Exercise*>> chosen;
    std::set<std::string> taken;
    auto core_of = [&](const std::string& k) {
        int n = 0;
        for (const auto& e : w.exercises) n += e.core && !e.generated && master_kind(w, e, topic) == k;
        return n;
    };
    // Un secondo esempio solo se nel tipo resta un esercizio essenziale per il test
    auto room_for = [&](const std::string& k) { return chosen[k].empty() || (chosen[k].size() < per_kind && core_of(k) > int(chosen[k].size()) + 1); };
    for (const auto& id : picks) // quelli scelti dal Padrone, nel suo ordine (solo dal set essenziale)
        if (const Exercise* e = w.exercise(id); e && e->core && !e->generated) {
            std::string k = master_kind(w, *e, topic);
            if (!k.empty() && room_for(k) && taken.insert(e->id).second) chosen[k].push_back(e);
        }
    auto best_left = [&](const std::string& k) {
        const Exercise* best = nullptr;
        for (const auto& e : w.exercises)
            if (e.core && !e.generated && master_kind(w, e, topic) == k && !taken.count(e.id) && (!best || better(e, *best))) best = &e;
        return best;
    };
    size_t total = 0;
    for (const auto& k : kinds) { // almeno uno per tipo
        if (chosen[k].empty())
            if (const Exercise* e = best_left(k)) chosen[k].push_back(e), taken.insert(e->id);
        total += chosen[k].size();
    }
    for (const auto& k : kinds) { // e un secondo, se sono pochi
        if (total >= kMinExamples || !room_for(k)) continue;
        if (const Exercise* e = best_left(k)) chosen[k].push_back(e), taken.insert(e->id), total++;
    }
    std::vector<std::string> out;
    for (const auto& k : kinds)
        for (const Exercise* e : chosen[k]) out.push_back(e->id);
    return out;
}

MasterTest fit_master_test(const World& w, const WorldProgress& p, const std::string& topic, const std::vector<std::string>& picks,
                           const std::vector<std::string>& examples) {
    MasterTest t;
    t.examples = examples;
    double sum = 0;
    std::set<std::string> taken, covered;
    auto add = [&](const Exercise& e) {
        if (taken.count(e.id)) return;
        taken.insert(e.id);
        covered.insert(master_kind(w, e, topic));
        t.exercises.push_back(e.id);
        sum += e.est_minutes;
    };
    auto shown = [&](const std::string& id) { return std::find(examples.begin(), examples.end(), id) != examples.end(); };
    // Il set essenziale non mostrato negli esempi, e gli esercizi scritti apposta dal Demiurgo
    auto usable = [&](const Exercise& e) { return e.generated || (e.core && !shown(e.id)); };
    for (const auto& id : picks)
        if (const Exercise* e = w.exercise(id); e && usable(*e)) add(*e);
    // Almeno un esercizio per tipo: per quelli che mancano il preferito del set essenziale; se non ne restano, il tipo va
    // scritto (missing_kinds)
    for (const auto& k : master_kinds(w, topic)) {
        if (covered.count(k)) continue;
        const Exercise* best = nullptr;
        for (const auto& e : w.exercises)
            if (usable(e) && master_kind(w, e, topic) == k && (!best || master_level(p, e, examples) < master_level(p, *best, examples))) best = &e;
        if (best) add(*best);
        else t.missing_kinds.push_back(k);
    }
    t.minutes = std::max(5.0, std::ceil(sum / 5) * 5);
    // 30 punti: almeno uno a esercizio, il resto in proporzione ai minuti, interi ai resti più grandi
    size_t n = t.exercises.size();
    int base = n <= 30 ? 1 : 0, left = 30 - base * int(n);
    std::vector<std::pair<double, size_t>> rest;
    t.points.assign(n, base);
    int given = 0;
    for (size_t i = 0; i < n; ++i) {
        double exact = sum > 0 ? left * w.exercise(t.exercises[i])->est_minutes / sum : 0;
        int whole = int(std::floor(exact));
        t.points[i] += whole;
        given += whole;
        rest.emplace_back(whole - exact, i);
    }
    std::sort(rest.begin(), rest.end());
    for (size_t k = 0; given < left && !rest.empty(); ++k, ++given) t.points[rest[k % rest.size()].second]++;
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
            std::vector<std::string> examples; // nessuno ancora: i livelli senza gli esempi
            std::string types, rows;
            std::map<std::string, std::string> type_name;
            for (const auto& ty : w.types) {
                type_name[ty.id] = ty.name;
                if (ty.topic == topic) types += "- " + ty.name + " (" + ty.id + ")\n";
            }
            // Solo il set essenziale dell'argomento: è quello che Completa ora deve far padroneggiare
            for (const auto& e : w.exercises) {
                if (!e.core || e.generated || master_kind(w, e, topic).empty()) continue;
                std::string text = e.statement;
                if (text.size() > 280) text.resize(280);
                std::string list;
                for (const auto& c : e.capabilities) list += (list.empty() ? "" : ",") + c;
                rows += "- " + e.id + " | " + std::to_string(master_level(progress, e, examples)) + " | " + (type_name.count(e.type) ? type_name[e.type] + " (" + e.type + ")" : std::string("-")) + " | " + list + " | " +
                        std::to_string(int(std::lround(e.est_minutes))) + " | " + std::to_string(e.difficulty) + " | " +
                        (e.kind == "quesito_esame" ? "esame" : "no") + " | " + text + "\n";
            }
            AgentCall call;
            call.tag = "test";
            call.prompt = prompt_text(root, "master_test", {{"IDENTITY", prompt_text(root, "identity_padrone", {{"SUBJECT", w.name}})},
                                                            {"TOPIC", title}, {"TYPES", types.empty() ? "(nessuno)" : types}, {"CAPABILITIES", caps.empty() ? "(nessuna)" : caps},
                                                            {"CANDIDATES", rows.empty() ? "(nessuno)" : rows},
                                                            {"MIN_EXAMPLES", std::to_string(kMinExamples)}});
            call.schema = schemas.at("master_test");
            call.model = settings.model_think;
            call.work_dir = dir.string();
            call.timeout_seconds = 15 * 60;
            auto out = ask(call);
            if (!out) return res;
            std::vector<std::string> picks = out->value("picks", std::vector<std::string>{});
            examples = master_examples(w, progress, topic, out->value("examples", std::vector<std::string>{}));
            write_json(dir / "esempi.json", {{"examples", examples}}); // si leggono subito, anche mentre il test si prepara
            // I tipi di cui non resta un esercizio essenziale per il test: il Demiurgo ne scrive di simili, mentre si legge
            MasterTest test = fit_master_test(w, progress, topic, picks, examples);
            if (!test.missing_kinds.empty() && !(cancel && cancel->load())) {
                std::map<std::string, std::string> models;
                std::vector<std::string> focus;
                for (const auto& k : test.missing_kinds)
                    for (const auto& id : examples)
                        if (const Exercise* e = w.exercise(id); e && master_kind(w, *e, topic) == k && !e->capabilities.empty()) {
                            std::string& m = models[e->capabilities.front()];
                            if (m.empty()) focus.push_back(e->capabilities.front());
                            m += (m.empty() ? "" : " / ") + e->statement;
                            break;
                        }
                std::set<std::string> before;
                for (const auto& e : w.exercises) before.insert(e.id);
                std::vector<std::string> allowed;
                for (const auto& tp : w.topics) allowed.push_back(tp.id);
                BossForge forge(root, world_dir, settings, ForgeMode::Gaps);
                forge.set_focus(focus, false, allowed);
                forge.set_models(models);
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
                        if (!before.count(e.id)) picks.push_back(e.id); // i nuovi entrano nel test
                    test = fit_master_test(w, progress, topic, picks, examples);
                }
            }
            if (test.exercises.empty()) {
                res.error = "Su questo argomento non ci sono esercizi per un test";
                return res;
            }
            write_json(dir / "test.json", {{"exercises", test.exercises}, {"points", test.points}, {"minutes", test.minutes}, {"examples", test.examples}});
        }
        res.ok = true;
    } catch (const std::exception& e) {
        res.error = e.what();
    }
    return res;
}

} // namespace st::ai
