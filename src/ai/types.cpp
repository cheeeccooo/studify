#include "ai/types.hpp"

#include <algorithm>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <tuple>
#include <vector>

#include "ai/agent.hpp"
#include "ai/common.hpp"
#include "ai/demiurge.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace st::ai {

namespace {

constexpr size_t kLotSize = 40;
constexpr int kMaxTypes = 8;
constexpr int kMergeAbove = 3; // sopra questi nomi su un argomento si cercano i doppioni

// Lavora in parallelo; il primo che fallisce ferma gli altri
void in_parallel(int workers, size_t jobs, const std::function<bool(size_t)>& job) {
    std::atomic<size_t> next{0};
    std::atomic<bool> ok{true};
    std::vector<std::thread> pool;
    for (int i = 0; i < std::max(1, std::min<int>(workers, int(jobs))); ++i)
        pool.emplace_back([&] {
            while (ok) {
                size_t k = next++;
                if (k >= jobs) break;
                if (!job(k)) ok = false;
            }
        });
    for (auto& t : pool) t.join();
}

} // namespace

int exercises_without_type(const World& w) {
    return int(std::count_if(w.exercises.begin(), w.exercises.end(), [](const Exercise& e) { return e.type.empty(); }));
}

int complete_essential_set(json& world) {
    json& exercises = world["exercises"];
    std::set<std::string> covered_types, covered_caps;
    for (const auto& e : exercises) {
        if (!e.value("core", false)) continue;
        if (!e.value("type", std::string()).empty()) covered_types.insert(e.value("type", std::string()));
        for (const auto& c : e.value("capabilities", std::vector<std::string>{})) covered_caps.insert(c);
    }
    // L'esercizio migliore da aggiungere: quello che copre più capacità ancora scoperte; a parità un quesito d'esame, poi
    // uno con la soluzione, poi il più breve
    auto better = [&](const json& a, const json& b) {
        auto gain = [&](const json& e) {
            int n = 0;
            for (const auto& c : e.value("capabilities", std::vector<std::string>{})) n += !covered_caps.count(c);
            return n;
        };
        auto rank = [&](const json& e) {
            return std::make_tuple(gain(e), e.value("kind", std::string()) == "quesito_esame", e.contains("solution") && !e["solution"].value("source", std::string()).empty(),
                                   -e.value("est_minutes", 10.0));
        };
        return rank(a) > rank(b);
    };
    int added = 0;
    auto add_best = [&](const std::function<bool(const json&)>& eligible) {
        json* best = nullptr;
        for (auto& e : exercises)
            if (!e.value("generated", false) && !e.value("core", false) && eligible(e) && (!best || better(e, *best))) best = &e;
        if (!best) return;
        (*best)["core"] = true;
        added++;
        if (!best->value("type", std::string()).empty()) covered_types.insert(best->value("type", std::string()));
        for (const auto& c : best->value("capabilities", std::vector<std::string>{})) covered_caps.insert(c);
    };
    // Prima i tipi: ogni metodo va visto almeno una volta. Si cominciano dai tipi con più esercizi: contano di più
    std::map<std::string, int> sizes;
    for (const auto& e : exercises)
        if (!e.value("generated", false) && !e.value("type", std::string()).empty()) sizes[e.value("type", std::string())]++;
    std::vector<std::pair<int, std::string>> order;
    for (const auto& [type, n] : sizes) order.emplace_back(-n, type);
    std::sort(order.begin(), order.end());
    for (const auto& [n, type] : order)
        if (!covered_types.count(type)) add_best([&, t = type](const json& e) { return e.value("type", std::string()) == t; });
    // Poi le capacità rimaste scoperte
    for (const auto& c : world.value("capabilities", json::array())) {
        std::string id = c.value("id", std::string());
        if (covered_caps.count(id)) continue;
        add_best([&](const json& e) {
            auto caps = e.value("capabilities", std::vector<std::string>{});
            return std::find(caps.begin(), caps.end(), id) != caps.end();
        });
    }
    return added;
}

json merge_map(const json& output, const std::set<std::string>& names) {
    json map = json::object();
    for (const auto& g : output.value("groups", json::array()))
        for (std::string m : g.value("members", std::vector<std::string>{})) {
            // Il conteggio accanto al nome a volte viene ricopiato: "Lavoro lungo una curva (3)", "... : 3 esercizi"
            if (!names.count(m)) {
                size_t par = m.rfind(" (");
                if (par != std::string::npos && !m.empty() && m.back() == ')') m.resize(par);
            }
            if (!names.count(m))
                if (size_t colon = m.rfind(": "); colon != std::string::npos) m.resize(colon);
            if (names.count(m)) map[m] = g.value("name", m);
        }
    return map;
}

void write_exercise_types(json& world, const json& work) {
    json types = json::array();
    std::map<std::string, std::string> id_of; // argomento|nome -> id
    std::map<std::string, std::map<std::string, std::string>> merged = work.value("merged", std::map<std::string, std::map<std::string, std::string>>{});
    const json assign = work.value("assign", json::object());
    auto type_id = [&](const std::string& topic, const std::string& raw) {
        std::string name = raw;
        if (auto t = merged.find(topic); t != merged.end())
            if (auto n = t->second.find(raw); n != t->second.end()) name = n->second;
        auto [it, fresh] = id_of.emplace(topic + "|" + name, "");
        if (fresh) {
            int k = 1;
            for (const auto& t : types) k += t.value("topic", std::string()) == topic;
            it->second = topic + "_" + std::to_string(k);
            types.push_back({{"id", it->second}, {"topic", topic}, {"name", name}});
        }
        return it->second;
    };
    for (auto& e : world["exercises"]) {
        auto a = assign.find(e.value("id", std::string()));
        if (a != assign.end()) e["type"] = type_id(a->value("topic", std::string()), a->value("type", std::string()));
    }
    world["exercise_types"] = types;
}

TypesResult assign_exercise_types(const std::string& root, const std::string& world_dir, const Settings& settings,
                                  const std::function<void(const std::string&)>& log, std::atomic<bool>* cancel) {
    TypesResult res;
    auto say = [&](const std::string& s) {
        if (log) log(s);
    };
    try {
        fs::path world_path = fs::path(world_dir) / "world.json", work_dir = fs::path(world_dir) / "demiurge", work_path = work_dir / "types.json";
        auto world = read_json(world_path);
        if (!world) throw std::runtime_error("world.json mancante");
        fs::create_directories(work_dir);
        json work = read_json(work_path).value_or(json::object());
        if (!work.contains("assign")) work["assign"] = json::object();
        auto schemas = load_schemas(root);
        bool quick = fs::path(world_dir).parent_path().filename() == "quick";
        std::string subject = world->value("name", std::string()), agent = quick ? "l'Enigmista" : "il Demiurgo", identity = agent_identity(root, quick, subject);

        std::set<std::string> topic_ids;
        std::string topics, capabilities;
        for (const auto& t : world->value("topics", json::array())) {
            topic_ids.insert(t.value("id", std::string()));
            topics += "- " + t.value("id", std::string()) + ": " + t.value("title", std::string()) + "\n";
        }
        for (const auto& c : world->value("capabilities", json::array()))
            capabilities += "- " + c.value("id", std::string()) + " (" + c.value("topic", std::string()) + "): " + c.value("text", std::string()) + "\n";

        // I lotti: solo gli esercizi non ancora fatti
        std::vector<json> missing;
        std::map<std::string, std::string> fallback; // se il sub-agente sbaglia l'argomento: il più avanzato dei prerequisiti
        for (const auto& e : (*world)["exercises"]) {
            std::string id = e.value("id", std::string());
            auto req = e.value("requires", std::vector<std::string>{});
            fallback[id] = req.empty() ? (topic_ids.empty() ? "" : *topic_ids.begin()) : req.back();
            if (!work["assign"].contains(id)) missing.push_back(e);
        }
        std::vector<std::vector<json>> lots;
        for (size_t i = 0; i < missing.size(); i += kLotSize)
            lots.emplace_back(missing.begin() + std::ptrdiff_t(i), missing.begin() + std::ptrdiff_t(std::min(i + kLotSize, missing.size())));
        say("Tipi degli esercizi: " + std::to_string(missing.size()) + " da assegnare, " + std::to_string(lots.size()) + " lotti");

        std::mutex mu;
        std::string error;
        bool limited = false;
        std::atomic<int> done{0};
        auto stop = [&] { return cancel && cancel->load(); };
        in_parallel(settings.parallel_jobs, lots.size(), [&](size_t k) {
            if (stop()) return false;
            std::string rows, known;
            for (const auto& e : lots[k]) {
                std::string text = e.value("statement", std::string());
                if (text.size() > 400) text.resize(400);
                rows += "- " + e.value("id", std::string()) + " | " + e.value("requires", json::array()).dump() + " | " +
                        e.value("capabilities", json::array()).dump() + " | " + text + "\n";
            }
            {
                std::lock_guard lk(mu);
                std::set<std::string> names;
                for (const auto& [id, a] : work["assign"].items()) names.insert(a.value("type", std::string()));
                if (!names.empty()) {
                    known = "- Nomi già usati in altri lotti: se il tipo è lo stesso, riusali così come sono:";
                    for (const auto& n : names) known += " \"" + n + "\";";
                    known += "\n";
                }
            }
            AgentCall call;
            call.tag = "types_" + std::to_string(k);
            call.prompt = prompt_text(root, "types", {{"AGENT", agent}, {"IDENTITY", identity}, {"TOPICS", topics}, {"CAPABILITIES", capabilities}, {"EXERCISES", rows}, {"KNOWN", known}});
            call.schema = schemas.at("types");
            call.model = settings.model_bulk;
            call.work_dir = work_dir.string();
            call.timeout_seconds = 15 * 60;
            AgentResult r = run_agent(settings.claude_command, call, cancel);
            std::lock_guard lk(mu);
            if (r.limited) limited = true;
            if (!r.ok) {
                if (error.empty()) error = r.error.empty() ? "Un lotto non è andato a buon fine" : r.error;
                return false;
            }
            std::set<std::string> expected;
            for (const auto& e : lots[k]) expected.insert(e.value("id", std::string()));
            for (const auto& item : r.output.value("items", json::array())) {
                std::string id = item.value("id", std::string()), topic = item.value("topic", std::string()), type = item.value("type", std::string());
                if (!expected.count(id) || type.empty()) continue;
                if (!topic_ids.count(topic)) topic = fallback[id];
                work["assign"][id] = {{"topic", topic}, {"type", type}};
            }
            write_json(work_path, work);
            say("Tipi degli esercizi: lotto " + std::to_string(++done) + " di " + std::to_string(lots.size()));
            return true;
        });
        if (stop()) throw std::runtime_error("Fermato: si riprende da qui");
        res.limited = limited;
        if (!error.empty()) throw std::runtime_error(error);

        // Un sub-agente può aver saltato qualche esercizio: si ritentano al prossimo giro; intanto si scrive il resto
        // Per ogni argomento i nomi si riuniscono se sono troppi
        std::map<std::string, std::map<std::string, int>> names;
        for (const auto& [id, a] : work["assign"].items()) names[a.value("topic", std::string())][a.value("type", std::string())]++;
        std::vector<std::string> crowded;
        json merged = json::object();
        const json done_before = work.value("merged", json::object());
        for (const auto& [topic, count] : names) {
            // Troppi nomi, o un tipo con un esercizio solo: si riuniscono
            bool lonely = std::any_of(count.begin(), count.end(), [](const auto& c) { return c.second == 1; });
            if (int(count.size()) <= 1 || (int(count.size()) <= kMergeAbove && !lonely)) continue;
            // Già riuniti, se li conosce tutti: non si rifà
            bool known = done_before.contains(topic);
            for (const auto& [name, n] : count) known = known && done_before[topic].contains(name);
            if (!known) crowded.push_back(topic);
        }
        in_parallel(settings.parallel_jobs, crowded.size(), [&](size_t k) {
            if (stop()) return false;
            const std::string& topic = crowded[k];
            std::string rows, title = topic;
            for (const auto& t : world->value("topics", json::array()))
                if (t.value("id", std::string()) == topic) title = t.value("title", topic);
            std::set<std::string> originals;
            for (const auto& [name, n] : names[topic]) {
                // Con il testo di un suo esercizio, per giudicare che cosa chiede davvero
                std::string sample;
                for (const auto& [id, a] : work["assign"].items())
                    if (a.value("topic", std::string()) == topic && a.value("type", std::string()) == name)
                        for (const auto& e : (*world)["exercises"])
                            if (e.value("id", std::string()) == id && sample.empty()) sample = e.value("statement", std::string());
                if (sample.size() > 200) sample.resize(200);
                rows += "- " + name + ": " + std::to_string(n) + (n == 1 ? " esercizio\n" : " esercizi\n");
                if (!sample.empty()) rows += "  esempio: " + sample + "\n";
                originals.insert(name);
            }
            AgentCall call;
            call.tag = "types_merge_" + topic;
            call.prompt = prompt_text(root, "types_merge", {{"AGENT", agent}, {"IDENTITY", identity}, {"TOPIC", title}, {"TYPES", rows}, {"MAX", std::to_string(kMaxTypes)}});
            call.schema = schemas.at("types_merge");
            call.model = settings.model_think;
            call.work_dir = work_dir.string();
            call.timeout_seconds = 10 * 60;
            AgentResult r = run_agent(settings.claude_command, call, cancel);
            std::lock_guard lk(mu);
            if (r.limited) res.limited = true;
            if (!r.ok) {
                if (error.empty()) error = r.error.empty() ? "La riunione dei tipi non è andata a buon fine" : r.error;
                return false;
            }
            json map = merge_map(r.output, originals);
            merged[topic] = map;
            return true;
        });
        if (stop()) throw std::runtime_error("Fermato: si riprende da qui");
        if (!error.empty()) throw std::runtime_error(error);
        for (const auto& [topic, map] : merged.items()) work["merged"][topic] = map;
        write_json(work_path, work);

        write_exercise_types(*world, work);
        int added = complete_essential_set(*world);
        if (added > 0) say("Set essenziale: " + std::to_string(added) + " esercizi aggiunti per coprire tipi e capacità");
        write_json(world_path, *world);
        res.types = int((*world)["exercise_types"].size());
        res.exercises = int(work["assign"].size());
        res.ok = true;
        say("Tipi degli esercizi: " + std::to_string(res.types) + " tipi su " + std::to_string(res.exercises) + " esercizi");
    } catch (const std::exception& e) {
        res.error = e.what();
    }
    return res;
}

} // namespace st::ai
