// Il giro di aggiornamento di un world già costruito (modifiche dalle impostazioni del world): integra il materiale
// nuovo (ricognizione, piano, indici e trascrizioni dei soli file nuovi), poi rifà verifica e assemblaggio su tutto.
// Le fasi che riusa sono in demiurge.cpp.
#include "ai/demiurge.hpp"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <thread>
#include <tuple>

#include "ai/common.hpp"
#include "ai/demiurge_internal.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace st::ai {

// ------------------------------------------------------------------ aggiornamento di un world già costruito

bool Demiurge::update(const WorldUpdate& u) {
    std::string prefix = "agg" + std::to_string(u.round) + "_";
    fs::path udir = fs::path(dir_) / "updates" / ("giro_" + std::to_string(u.round));
    {
        std::lock_guard lk(mu_);
        st_.finished = false;
    }
    log("Il Demiurgo di " + meta_.name + " applica le modifiche" + (u.material.empty() ? "" : " e studia il materiale nuovo"));
    // World costruito prima della cernita: gli esercizi raccolti si ricavano da world.json, con i loro id
    // (i progressi sono legati a quelli; ricalcolarli dagli indici darebbe una numerazione diversa)
    fs::path items_path = fs::path(dir_) / "items.json";
    if (!fs::exists(items_path)) {
        json w = *read_json(fs::path(world_dir_) / "world.json");
        std::map<std::string, std::string> file_of; // library/... -> id del file
        for (const auto& l : w.value("library", json::array()))
            if (!str(l, "path").empty()) file_of[str(l, "path")] = str(l, "id");
        json items = json::array();
        for (const auto& e : w.value("exercises", json::array())) {
            if (e.value("generated", false) || !file_of.count(str(e, "source"))) continue;
            json sol = e.value("solution", json::object());
            items.push_back({{"id", str(e, "id")}, {"file", file_of[str(e, "source")]}, {"page", num(e, "page")},
                             {"end_page", num(e, "end_page")}, {"label", str(e, "label")}, {"kind", str(e, "kind")},
                             {"statement", str(e, "statement")}, {"topics", e.value("requires", json::array())},
                             {"capabilities", e.value("capabilities", json::array())}, {"difficulty", num(e, "difficulty")},
                             {"est_minutes", e.value("est_minutes", 10.0)}, {"in_scope", true},
                             {"solution_file", file_of.count(str(sol, "source")) ? file_of[str(sol, "source")] : ""},
                             {"solution_page", num(sol, "page")}, {"solution_end_page", num(sol, "end_page")}});
        }
        write_json(items_path, items);
        log("Esercizi del world: " + std::to_string(items.size()) + ", con i loro id");
    }
    // Una volta sola per giro: la verifica di prima si mette da parte (alla fine se ne fa una nuova, su tutto)
    // e si ricorda quali esercizi c'erano già
    if (!fs::exists(udir / "avviato")) {
        fs::create_directories(udir);
        std::error_code ec;
        if (fs::exists(fs::path(dir_) / "verify.json")) fs::rename(fs::path(dir_) / "verify.json", udir / "verify_prima.json", ec);
        if (fs::exists(fs::path(dir_) / "items.json"))
            fs::copy_file(fs::path(dir_) / "items.json", udir / "items_prima.json", fs::copy_options::overwrite_existing, ec);
        std::ofstream(udir / "avviato") << std::to_string(now_s());
    }
    if (!u.material.empty() && !add_material(u, udir, prefix)) return false;
    if (!shape(prefix) || !verify() || !assemble()) return false;

    // Giro applicato
    fs::path mpath = fs::path(dir_) / "meta.json";
    json m = read_json(mpath).value_or(json::object());
    for (auto& x : m["updates"])
        if (x.value("round", 0) == u.round) x["done"] = true;
    write_json(mpath, m);
    log("Modifiche applicate");
    return true;
}

bool Demiurge::add_material(const WorldUpdate& u, const fs::path& udir, const std::string& prefix) {
    if (auto saved = read_json(fs::path(dir_) / "files.json"))
        for (const auto& f : *saved) files_.emplace_back(f.at("id"), f.at("path"));
    fs::path new_path = udir / "files.json";
    std::vector<std::string> new_ids;
    if (auto saved = read_json(new_path)) {
        for (const auto& id : *saved) new_ids.push_back(id.get<std::string>());
    } else {
        // Copia dentro il world: gli originali possono spostarsi o sparire
        std::vector<std::string> found;
        for (const auto& m : u.material) {
            std::error_code ec;
            if (fs::is_directory(m, ec)) {
                for (const auto& e : fs::recursive_directory_iterator(m, fs::directory_options::skip_permission_denied, ec)) {
                    if (!e.is_regular_file() || !is_material(e.path())) continue;
                    bool hidden = false;
                    for (const auto& part : fs::relative(e.path(), m))
                        if (!part.empty() && part.string()[0] == '.') hidden = true;
                    if (!hidden) found.push_back(e.path().string());
                }
            } else if (fs::is_regular_file(m, ec) && is_material(m)) {
                found.push_back(m);
            }
        }
        std::sort(found.begin(), found.end());
        fs::path mat = udir / "materiale";
        fs::create_directories(mat);
        std::vector<std::string> paths;
        for (const auto& f : found) {
            fs::path src = f, dst = mat / src.filename();
            for (int n = 2; fs::exists(dst); ++n) dst = mat / (src.stem().string() + "_" + std::to_string(n) + src.extension().string());
            std::error_code ec;
            fs::copy_file(src, dst, ec);
            if (!ec) paths.push_back(dst.string());
        }
        if (paths.empty()) {
            fail("Nel materiale aggiunto non c'è nessun file utilizzabile (PDF, .tex, .md, .txt, foto)");
            return false;
        }
        if (!photos(paths, udir / "foto", prefix)) return false;
        // Id nuovi in coda a quelli che ci sono: gli altri non cambiano
        int last = 0;
        for (const auto& f : files_) last = std::max(last, std::atoi(f.first.c_str() + 1));
        char id[16];
        for (const auto& p : paths) {
            auto known = std::find_if(files_.begin(), files_.end(), [&](const auto& f) { return f.second == p; });
            if (known != files_.end()) { // ripresa dopo un'interruzione
                new_ids.push_back(known->first);
                continue;
            }
            std::snprintf(id, sizeof id, "f%03d", ++last);
            files_.emplace_back(id, p);
            new_ids.push_back(id);
        }
        json all = json::array();
        for (const auto& [fid, path] : files_) all.push_back({{"id", fid}, {"path", path}});
        write_json(fs::path(dir_) / "files.json", all);
        write_json(new_path, new_ids);
        log("Materiale nuovo: " + std::to_string(new_ids.size()) + " file");
    }
    if (!survey_files(new_ids, prefix) || !integrate(udir, prefix, new_ids) || !index() || !collect()) return false;
    // Da trascrivere: solo gli esercizi raccolti adesso
    std::set<std::string> before, fresh;
    json old_items = read_json(udir / "items_prima.json").value_or(json::array());
    json items = *read_json(fs::path(dir_) / "items.json");
    for (const auto& x : old_items) before.insert(str(x, "id"));
    for (const auto& x : items)
        if (!before.count(str(x, "id"))) fresh.insert(str(x, "id"));
    return fresh.empty() || transcribe(&fresh, prefix);
}

bool Demiurge::integrate(const fs::path& udir, const std::string& prefix, const std::vector<std::string>& new_ids) {
    set_phase(Phase::Plan, 1);
    json inventory = *read_json(fs::path(dir_) / "inventory.json");
    json plan = *read_json(fs::path(dir_) / "plan.json");
    json prog = *read_json(fs::path(dir_) / "program.json");
    std::set<std::string> fresh(new_ids.begin(), new_ids.end());
    std::map<std::string, json> inv;
    json new_inv = json::array();
    for (const auto& f : inventory) {
        inv[str(f, "id")] = f;
        if (fresh.count(str(f, "id"))) new_inv.push_back(f);
    }
    // Ciò che il world ha già: libreria, ordine della teoria, argomenti e capacità (gli id restano quelli)
    json current = {{"files", json::array()},
                    {"theory_order", plan.value("theory_order", json::array())},
                    {"topics", prog.value("topics", json::array())},
                    {"capabilities", prog.value("capabilities", json::array())}};
    for (const auto& p : plan.value("files", json::array())) {
        if (!str(p, "exclude_reason").empty() || !str(p, "duplicate_of").empty() || fresh.count(str(p, "id"))) continue;
        const json& f = inv[str(p, "id")];
        current["files"].push_back({{"id", str(p, "id")}, {"role", str(p, "role")}, {"title", str(f, "title")},
                                    {"library_path", str(p, "library_path")}, {"pages", num(f, "pages")}});
    }
    fs::path out = udir / "integrazione.json";
    if (!call(prefix + "integrazione", "integrate", "integrate",
              vars({{"CURRENT", current.dump(1)}, {"NEW", new_inv.dump(1)}}), settings_.model_think, out.string()))
        return false;
    progress();
    json in = *read_json(out);

    // Unione nel piano, nel programma e nei task. Si può rifare dopo un'interruzione: aggiunge solo ciò che manca.
    json files = json::array();
    for (const auto& p : plan.value("files", json::array()))
        if (!fresh.count(str(p, "id"))) files.push_back(p);
    std::map<std::string, std::string> role, solutions_of;
    for (const auto& p : in.value("files", json::array())) {
        if (!fresh.count(str(p, "id"))) continue;
        files.push_back(p);
        if (!str(p, "exclude_reason").empty() || !str(p, "duplicate_of").empty()) continue;
        role[str(p, "id")] = str(p, "role");
        if (!str(p, "solutions_of").empty()) solutions_of[str(p, "id")] = str(p, "solutions_of");
    }
    plan["files"] = files;
    // Ordine della teoria: quello proposto, senza perdere nessun file che c'era
    std::set<std::string> theory_ids;
    for (const auto& p : files)
        if ((str(p, "role") == "teoria" || str(p, "role") == "teoria_cartacea") && str(p, "exclude_reason").empty() &&
            str(p, "duplicate_of").empty())
            theory_ids.insert(str(p, "id"));
    json order = json::array();
    std::set<std::string> placed;
    auto place = [&](const json& id) {
        if (id.is_string() && theory_ids.count(id.get<std::string>()) && placed.insert(id.get<std::string>()).second) order.push_back(id);
    };
    for (const auto& id : in.value("theory_order", json::array())) place(id);
    for (const auto& id : plan.value("theory_order", json::array())) place(id);
    for (const auto& id : new_ids) place(id);
    plan["theory_order"] = order;
    std::string notes = str(in, "notes");
    if (!notes.empty() && plan.value("notes", std::string()).find(notes) == std::string::npos)
        plan["notes"] = plan.value("notes", std::string()) + "\nMATERIALE AGGIUNTO. " + notes;
    write_json(fs::path(dir_) / "plan.json", plan);

    for (const char* key : {"topics", "capabilities"}) {
        std::set<std::string> have;
        for (const auto& x : prog[key]) have.insert(str(x, "id"));
        for (const auto& x : in.value(key, json::array()))
            if (have.insert(str(x, "id")).second) prog[key].push_back(x);
    }
    write_json(fs::path(dir_) / "program.json", prog);

    std::vector<std::string> theory;
    for (const auto& id : order)
        if (role.count(id.get<std::string>()) && role[id.get<std::string>()] == "teoria") theory.push_back(id.get<std::string>());
    auto pages_of = [&](const std::string& id) { return num(inv[id], "pages"); };
    int added = 0;
    json fresh_tasks = complete_tasks(in.value("tasks", json::array()), role, solutions_of, theory, pages_of, &added);
    // Soluzioni nuove di esercizi che c'erano già: si rileggono insieme (la cernita le abbina senza cambiare gli id)
    std::set<std::string> in_tasks;
    for (const auto& t : fresh_tasks)
        for (const auto& it : t["items"]) in_tasks.insert(str(it, "file"));
    for (const auto& [sid, of] : solutions_of)
        if (!fresh.count(of) && inv.count(of) && !in_tasks.count(of))
            fresh_tasks.push_back({{"kind", "exercises"},
                                   {"items", json::array({{{"file", of}, {"from", 1}, {"to", std::max(1, pages_of(of))}},
                                                          {{"file", sid}, {"from", 1}, {"to", std::max(1, pages_of(sid))}}})},
                                   {"focus", "Le soluzioni sono nel secondo file, arrivato dopo: abbinale agli esercizi del primo."}});
    json tasks = read_json(fs::path(dir_) / "tasks.json").value_or(json::array());
    std::set<std::string> have;
    for (const auto& t : tasks) have.insert(str(t, "id"));
    char id[32];
    for (size_t i = 0; i < fresh_tasks.size(); ++i) {
        std::snprintf(id, sizeof id, "%sk%03zu", prefix.c_str(), i + 1);
        if (have.count(id)) continue;
        fresh_tasks[i]["id"] = id;
        tasks.push_back(fresh_tasks[i]);
    }
    write_json(fs::path(dir_) / "tasks.json", tasks);
    log("Integrazione: " + std::to_string(role.size()) + " file nuovi in libreria, " + std::to_string(fresh_tasks.size()) +
        " lavori per i sub-agenti");
    return true;
}

} // namespace st::ai
