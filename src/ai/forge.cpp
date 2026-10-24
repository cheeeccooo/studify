#include "ai/forge.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <sstream>
#include <vector>

#include <nlohmann/json.hpp>

#include "ai/agent.hpp"
#include "ai/demiurge.hpp"
#include "ai/process.hpp"
#include "world/world.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace st::ai {

namespace {

double now_s() {
    return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string read_text(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    std::string text = ss.str();
    // {{NOTATION}} nei prompt: le regole di notazione comuni, in notation.md accanto
    if (size_t k = text.find("{{NOTATION}}"); k != std::string::npos && p.filename() != "notation.md")
        text.replace(k, 12, read_text(p.parent_path() / "notation.md"));
    return text;
}

void write_text(const fs::path& p, const std::string& s) {
    std::ofstream out(p, std::ios::binary);
    out << s;
}

std::string fill(std::string text, const std::vector<std::pair<std::string, std::string>>& vars) {
    for (const auto& [k, v] : vars) {
        std::string key = "{{" + k + "}}";
        for (size_t pos = text.find(key); pos != std::string::npos; pos = text.find(key, pos + v.size()))
            text.replace(pos, key.size(), v);
    }
    return text;
}

std::string last_lines(const std::string& s, int n) {
    size_t pos = s.size();
    for (int i = 0; i < n && pos > 0; ++i) {
        pos = s.rfind('\n', pos - 1);
        if (pos == std::string::npos) return s;
    }
    return s.substr(pos);
}

} // namespace

std::string find_tex(const std::string& name) {
    std::string found = proc::find_executable(name);
    if (!found.empty()) return found;
    std::vector<fs::path> dirs = {"/Library/TeX/texbin", "/usr/local/texlive", "/usr/texbin"};
#ifdef _WIN32
    dirs.push_back("C:/texlive");
    // MiKTeX, per tutti gli utenti o solo per questo
    dirs.push_back("C:/Program Files/MiKTeX/miktex/bin/x64");
    if (const char* local = std::getenv("LOCALAPPDATA")) dirs.push_back(fs::path(local) / "Programs" / "MiKTeX" / "miktex" / "bin" / "x64");
#endif
    std::error_code ec;
    for (const auto& d : dirs) {
        if (!fs::exists(d, ec)) continue;
        fs::path direct = d / name;
        if (fs::exists(direct, ec)) return direct.string();
        // TeX Live installato a mano: <radice>/<anno>/bin/<piattaforma>/
        for (const auto& year : fs::directory_iterator(d, ec)) {
            fs::path bin = year.path() / "bin";
            if (!fs::exists(bin, ec)) continue;
            for (const auto& plat : fs::directory_iterator(bin, ec))
                for (const char* ext : {"", ".exe"}) {
                    fs::path exe = plat.path() / (name + ext);
                    if (fs::exists(exe, ec)) return exe.string();
                }
        }
    }
    return "";
}

std::string find_latexmk() {
    static std::mutex mu;
    static std::optional<std::string> cached;
    std::lock_guard lk(mu);
    if (!cached) {
        cached = find_tex("latexmk");
        if (!cached->empty()) {
            fs::path out = fs::temp_directory_path() / "studify_latexmk.txt";
            auto r = proc::run({*cached, "-v"}, "", "", out.string(), out.string(), nullptr, 60);
            if (!r.started || r.exit_code != 0) cached = "";
        }
    }
    return *cached;
}

std::optional<FinalBoss> load_final_boss(const std::string& world_dir) {
    fs::path dir = fs::path(world_dir) / "boss";
    std::ifstream in(dir / "boss.json");
    if (!in) return std::nullopt;
    try {
        json j = json::parse(in);
        FinalBoss fb;
        fb.dir = dir.string();
        fb.title = j.value("title", "La prova");
        fb.minutes = j.value("minutes", 120.0);
        fb.enigmista = j.value("enigmista", false);
        for (const auto& q : j.at("questions")) {
            fb.labels.push_back(q.value("label", "Esercizio"));
            fb.points.push_back(q.value("points", 1));
        }
        if (!fs::exists(dir / "prova.pdf") || !fs::exists(dir / "soluzioni.pdf") || fb.labels.empty()) return std::nullopt;
        return fb;
    } catch (const json::exception&) {
        return std::nullopt;
    }
}

void discard_final_boss(const std::string& world_dir) {
    std::error_code ec;
    fs::remove(fs::path(world_dir) / "boss" / "boss.json", ec);
}

BossForge::BossForge(std::string root, std::string world_dir, Settings settings, ForgeMode mode)
    : root_(std::move(root)), world_dir_(std::move(world_dir)), settings_(std::move(settings)), mode_(mode),
      enigmista_(mode == ForgeMode::Enigmista) {
    dir_ = (fs::path(world_dir_) / (mode == ForgeMode::Gaps ? "generated" : "boss")).string();
}

void BossForge::fail(const std::string& e) {
    std::lock_guard lk(mu_);
    st_.failed = true;
    st_.running = false;
    st_.error = e;
}

std::optional<json> BossForge::ask(AgentCall& c) {
    for (int attempt = 0; attempt < 3 && !cancel_;) {
        AgentResult r = run_agent(settings_.claude_command, c, &cancel_);
        if (r.limited) {
            {
                std::lock_guard lk(mu_);
                st_.waiting_until = r.reset_at;
                st_.step = "Limite di Claude raggiunto: riprendo da solo";
            }
            while (!cancel_ && now_s() < r.reset_at) std::this_thread::sleep_for(std::chrono::seconds(1));
            std::lock_guard lk(mu_);
            st_.waiting_until = 0;
            continue;
        }
        ++attempt;
        if (r.ok) return r.output;
        if (r.error.rfind("Claude Code non trovato", 0) == 0) {
            fail(r.error);
            return std::nullopt;
        }
    }
    return std::nullopt;
}

BossForge::~BossForge() { stop(); }

void BossForge::start() {
    if (thread_.joinable()) {
        if (status().running) return;
        thread_.join();
    }
    cancel_ = false;
    {
        std::lock_guard lk(mu_);
        st_ = ForgeStatus{};
        st_.running = true;
    }
    thread_ = std::thread([this] { run(); });
}

void BossForge::stop() {
    cancel_ = true;
    if (thread_.joinable()) thread_.join();
}

ForgeStatus BossForge::status() const {
    std::lock_guard lk(mu_);
    return st_;
}

void BossForge::set_step(const std::string& s) {
    std::lock_guard lk(mu_);
    st_.step = s;
}

bool compile_tex(const std::string& dir, const std::string& name) {
    std::string pdflatex = find_tex("pdflatex");
    if (pdflatex.empty()) return false;
    std::error_code ec;
    fs::remove(fs::path(dir) / (name + ".pdf"), ec);
    fs::path out = fs::path(dir) / (name + ".out.txt");
    for (int pass = 0; pass < 2; ++pass)
        proc::run({pdflatex, "-interaction=nonstopmode", name + ".tex"}, dir, "", out.string(), out.string(), nullptr, 300);
    return fs::exists(fs::path(dir) / (name + ".pdf"));
}

bool BossForge::compile(const std::string& name, std::string* log_tail) {
    std::string latexmk = find_latexmk(), pdflatex = find_tex("pdflatex");
    fs::path out = fs::path(dir_) / (name + ".out.txt");
    bool ok = false;
    if (!latexmk.empty()) {
        auto r = proc::run({latexmk, "-pdf", "-interaction=nonstopmode", "-halt-on-error", name + ".tex"}, dir_, "",
                           out.string(), out.string(), &cancel_, 300);
        ok = r.started && r.exit_code == 0;
    } else if (!pdflatex.empty()) {
        for (int pass = 0; pass < 2; ++pass) { // due passate per i riferimenti
            auto r = proc::run({pdflatex, "-interaction=nonstopmode", "-halt-on-error", name + ".tex"}, dir_, "",
                               out.string(), out.string(), &cancel_, 300);
            ok = r.started && r.exit_code == 0;
            if (!ok) break;
        }
    } else {
        *log_tail = "TeX Live non trovato: installalo (lo fa l'installer di Studify)";
        return false;
    }
    if (!ok) *log_tail = last_lines(read_text(fs::path(dir_) / (name + ".log")), 40);
    return ok && fs::exists(fs::path(dir_) / (name + ".pdf"));
}

void BossForge::run() {
    if (mode_ == ForgeMode::Gaps) {
        run_gaps();
        std::lock_guard lk(mu_);
        st_.running = false;
        return;
    }
    try {
        fs::create_directories(dir_);
        World w = load_world(world_dir_);
        auto schemas = json::parse(read_text(fs::path(root_) / "data" / "demiurge" / "schemas.json"));

        std::string topics, caps, exams;
        for (const auto& t : w.topics) topics += "- " + t.title + "\n";
        for (const auto& c : w.capabilities) caps += "- " + c.text + "\n";
        int n_exams = 0;
        for (const auto& l : w.library)
            if (l.role == "esame" && n_exams++ < 14) exams += "- `" + w.resolve(l.path) + "` (" + l.title + ")\n";
        if (exams.empty()) exams = "(nessuna prova d'esame originale: ispirati agli esercizi della libreria)\n";

        int minutes = enigmista_ ? 90 : 150;
        std::vector<std::pair<std::string, std::string>> vars = {
            {"IDENTITY", agent_identity(root_, enigmista_, w.name)},
            {"BOSS", enigmista_ ? "l'Enigmista" : "il Demiurgo di " + w.name},
            {"WHO", enigmista_ ? "il guardiano enigmatico che chiude la partita rapida"
                               : "l'AI orchestratrice che ha costruito questo world e conosce tutto il materiale del corso"},
            {"SCOPE", enigmista_ ? "il materiale di questa partita rapida" : "l'intero programma di " + w.name},
            {"TOPICS", topics},
            {"CAPABILITIES", caps.empty() ? "(non elencate)\n" : caps},
            {"EXAMS", exams},
            {"N", enigmista_ ? "4" : "5"},
            {"MINUTES", std::to_string(minutes)}};

        AgentCall call;
        call.tag = "prova";
        call.prompt = fill(read_text(fs::path(root_) / "data" / "demiurge" / "final_boss.md"), vars);
        call.schema = schemas.at("final_boss");
        call.model = settings_.model_think;
        call.read_dirs = {world_dir_};
        call.work_dir = dir_;
        call.timeout_seconds = 30 * 60;

        set_step(enigmista_ ? "L'Enigmista scrive i suoi enigmi" : "Il Demiurgo scrive la sua prova");
        auto out = ask(call);
        if (!out) {
            if (!cancel_ && !status().failed) fail("Claude non ha prodotto la prova");
            std::lock_guard lk(mu_);
            st_.running = false;
            return;
        }
        json j = *out;
        for (int fix = 0; fix <= 2 && !cancel_; ++fix) {
            write_text(fs::path(dir_) / "prova.tex", j.value("exam_tex", ""));
            write_text(fs::path(dir_) / "soluzioni.tex", j.value("solutions_tex", ""));
            set_step("Compilo il PDF con LaTeX");
            std::string log;
            std::string broken;
            if (!compile("prova", &log)) broken = "prova";
            else if (!compile("soluzioni", &log)) broken = "soluzioni";
            if (broken.empty()) {
                json meta = {{"title", j.value("title", "La prova")}, {"minutes", j.value("minutes", minutes)},
                             {"questions", j.value("questions", json::array())}, {"enigmista", enigmista_},
                             {"created", now_s()}};
                write_text(fs::path(dir_) / "boss.json", meta.dump(1));
                // File di servizio di LaTeX: restano solo .tex, .pdf e .log
                std::error_code ec;
                for (const char* name : {"prova", "soluzioni"})
                    for (const char* ext : {".aux", ".fls", ".fdb_latexmk", ".out.txt", ".out"})
                        fs::remove(fs::path(dir_) / (std::string(name) + ext), ec);
                std::lock_guard lk(mu_);
                st_.ready = true;
                st_.running = false;
                st_.step = "Pronta";
                return;
            }
            if (log.rfind("TeX Live non trovato", 0) == 0 || fix == 2) {
                fail("La prova non compila: " + last_lines(log, 6));
                return;
            }
            // Il Demiurgo corregge il proprio LaTeX
            set_step("Il LaTeX non compila: lo correggo");
            json previous = j;
            previous.erase("exam_tex");
            previous.erase("solutions_tex");
            AgentCall fixcall = call;
            fixcall.tag = "prova_correzione_" + std::to_string(fix + 1);
            fixcall.prompt = fill(read_text(fs::path(root_) / "data" / "demiurge" / "final_boss_fix.md"),
                                  {{"WHICH", broken},
                                   {"TEX", j.value(broken == "prova" ? "exam_tex" : "solutions_tex", "")},
                                   {"LOG", log},
                                   {"PREVIOUS", previous.dump(1)}});
            fixcall.model = settings_.model_bulk;
            auto fixed = ask(fixcall);
            if (!fixed) {
                if (!cancel_ && !status().failed) fail("Claude non è riuscito a correggere il LaTeX");
                return;
            }
            j = *fixed;
        }
    } catch (const std::exception& e) {
        fail(e.what());
        return;
    }
    std::lock_guard lk(mu_);
    st_.running = false;
}

namespace {

} // namespace

void BossForge::run_gaps() {
    try {
        fs::create_directories(dir_);
        fs::path wpath = fs::path(world_dir_) / "world.json";
        json wj = json::parse(read_text(wpath));
        World w = load_world(world_dir_);
        auto schemas = json::parse(read_text(fs::path(root_) / "data" / "demiurge" / "schemas.json"));

        // Lacune: quelle segnalate dal Demiurgo, senza quelle già colmate da lotti precedenti
        std::map<std::string, int> covered;
        for (const auto& e : w.exercises)
            if (e.generated)
                for (const auto& c : e.capabilities) covered[c]++;
        std::string gaps;
        int n_gaps = 0;
        // Lacune dello studente: capacità d'esame che sbaglia e su cui non restano esercizi
        for (const auto& cap : focus_) {
            if (n_gaps >= 6) break;
            std::string text = cap;
            for (const auto& c : w.capabilities)
                if (c.id == cap) text = c.text;
            gaps += "- `" + cap + "` " + text +
                    (focus_new_ ? "\n  Problema: lo studente ha appena studiato questo argomento, ma nel materiale non c'è nessun esercizio "
                                  "che possa fare adesso (quelli che ci sono richiedono argomenti che non ha ancora studiato).\n"
                                  "  Proposta: esercizi su questo argomento, dal più guidato al più completo, che usino solo gli "
                                  "argomenti già studiati.\n"
                     : w.quick ? "\n  Problema: lo studente sbaglia gli esercizi su questa capacità e non ne restano di nuovi.\n"
                               "  Proposta: esercizi su questo materiale, dal più guidato al più completo.\n"
                             : "\n  Problema: lo studente sbaglia gli esercizi su questa capacità, che esce spesso all'esame, e non ne "
                               "restano di nuovi.\n  Proposta: esercizi in stile esame del professore, dal più guidato al più completo.\n");
            n_gaps++;
        }
        for (const auto& g : focus_.empty() ? wj.value("gaps", json::array()) : json::array()) {
            std::string cap = g.value("capability", "");
            if (covered[cap] >= 2 || n_gaps >= 6) continue;
            std::string text = cap;
            for (const auto& c : w.capabilities)
                if (c.id == cap) text = c.text;
            gaps += "- `" + cap + "` " + text + "\n  Problema: " + g.value("problem", "") + "\n  Proposta: " +
                    g.value("proposal", "") + "\n";
            n_gaps++;
        }
        if (n_gaps == 0) {
            fail("Nessuna lacuna da colmare: il materiale copre già tutte le capacità");
            return;
        }
        std::string topics, caps, library;
        for (const auto& t : w.topics) topics += "- `" + t.id + "`: " + t.title + "\n";
        for (const auto& c : w.capabilities) caps += "- `" + c.id + "`: " + c.text + "\n";
        int shown = 0;
        for (const auto& l : w.library)
            if ((l.role == "esercizi" || l.role == "esame" || l.role == "teoria") && shown++ < 20)
                library += "- `" + w.resolve(l.path) + "` (" + l.role + ": " + l.title + ")\n";

        std::string allowed;
        for (const auto& t : allowed_) allowed += (allowed.empty() ? "`" : ", `") + t + "`";

        int batch = 1;
        while (fs::exists(fs::path(dir_) / ("lotto_" + std::to_string(batch) + ".tex")) ||
               fs::exists(fs::path(dir_) / ("lotto_" + std::to_string(batch) + ".pdf")))
            batch++;
        std::string name = "lotto_" + std::to_string(batch), sname = name + "_soluzioni";

        AgentCall call;
        call.tag = name;
        call.prompt = fill(read_text(fs::path(root_) / "data" / "demiurge" / "gaps.md"),
                           {{"IDENTITY", agent_identity(root_, w.quick, w.name)}, {"SUBJECT", w.name},
                            {"AGENT", w.quick ? "l'**Enigmista**" : "il **Demiurgo di " + w.name + "**"},
                            {"STYLE", w.quick ? "Prendi notazione, stile e livello dalla teoria caricata, e dalle schede o prove "
                                                "che ci sono tra i file, se ci sono. Gli esercizi nuovi devono sembrare nati dallo "
                                                "stesso materiale."
                                              : "Leggi un paio di schede di esercizi e una prova d'esame per prendere notazione, "
                                                "stile e livello. Gli esercizi nuovi devono sembrare scritti dagli stessi docenti."},
                            {"LEVEL", w.quick ? "Livello adatto a padroneggiare questo materiale: non c'è un esame da preparare."
                                              : "Livello e stile **da esame del professore** (guarda le prove d'esame), non da libro "
                                                "di testo: lo scopo è superare quell'esame."},
                            {"SPACE", w.quick ? "la partita rapida" : "il world"}, {"GAPS", gaps}, {"TOPICS", topics}, {"CAPABILITIES", caps},
                            {"LIBRARY", library}, {"N", std::to_string(std::min(8, n_gaps * 2))},
                            {"ALLOWED", allowed.empty() ? std::string()
                                                        : "## Argomenti che lo studente ha già studiato\n\nGli esercizi possono "
                                                          "richiedere **solo** questi (in `topics` metti solo questi id): " + allowed + "\n"}});
        call.schema = schemas.at("gaps");
        call.model = settings_.model_think;
        call.read_dirs = {world_dir_};
        call.work_dir = dir_;
        call.timeout_seconds = 30 * 60;

        set_step(focus_.empty() ? "Il Demiurgo scrive esercizi per le lacune" : "Il Demiurgo scrive esercizi sui tuoi punti deboli");
        auto out = ask(call);
        if (!out) {
            if (!cancel_ && !status().failed) fail("Claude non ha prodotto gli esercizi");
            return;
        }
        // Ogni esercizio è un blocco di testo e uno di soluzione in generated/lotto_N.tex e lotto_N_soluzioni.tex: l'app
        // li disegna con le formule, come le trascrizioni. Non si compila niente.
        json ex = out->value("exercises", json::array());
        std::vector<std::string> qblocks, sblocks;
        std::set<std::string> topic_ids, cap_ids;
        for (const auto& t : w.topics) topic_ids.insert(t.id);
        for (const auto& c : w.capabilities) cap_ids.insert(c.id);
        json added = json::array();
        for (size_t i = 0; i < ex.size(); ++i) {
            std::string text = ex[i].value("statement_tex", std::string()), sol = ex[i].value("solution_tex", std::string());
            if (text.empty()) continue;
            json req = json::array(), cps = json::array();
            for (const auto& t : ex[i].value("topics", json::array()))
                if (t.is_string() && topic_ids.count(t.get<std::string>()) &&
                    (allowed_.empty() || std::find(allowed_.begin(), allowed_.end(), t.get<std::string>()) != allowed_.end()))
                    req.push_back(t);
            for (const auto& c : ex[i].value("capabilities", json::array()))
                if (c.is_string() && cap_ids.count(c.get<std::string>())) cps.push_back(c);
            json part = {{"type", "open"}, {"answer", false}, {"q", int(qblocks.size())}, {"s", int(sblocks.size())}, {"generated", true}};
            qblocks.push_back(text);
            sblocks.push_back(sol); // che sia scritta dall'AI lo dice l'intestazione della soluzione
            added.push_back({{"id", "g" + std::to_string(batch) + "_" + std::to_string(i + 1)},
                             {"source", "generated/" + name + ".tex"},
                             {"page", 0},
                             {"label", "AGGIUNTO: " + ex[i].value("label", std::string("esercizio"))},
                             {"kind", "esercizio"},
                             {"statement", ex[i].value("label", std::string())},
                             {"requires", req},
                             {"capabilities", cps},
                             {"difficulty", std::clamp(ex[i].value("difficulty", 3), 1, 5)},
                             {"est_minutes", ex[i].value("est_minutes", 15.0)},
                             {"generated", true},
                             {"ui", {{"intro", -1},
                                     {"tex", "generated/" + name + ".tex"},
                                     {"solutions_tex", "generated/" + sname + ".tex"},
                                     {"parts", json::array({part})}}}});
        }
        if (added.empty()) {
            fail("Claude non ha prodotto esercizi");
            return;
        }
        if (!write_latex_blocks(dir_, name, qblocks) || !write_latex_blocks(dir_, sname, sblocks)) {
            fail("Non riesco a scrivere gli esercizi in " + dir_);
            return;
        }
        for (const auto& e : added) wj["exercises"].push_back(e);
        fs::path tmp = wpath;
        tmp += ".tmp";
        write_text(tmp, wj.dump(1));
        fs::rename(tmp, wpath);
        std::lock_guard lk(mu_);
        st_.ready = true;
        st_.step = std::to_string(added.size()) + " esercizi AGGIUNTI nel world";
    } catch (const std::exception& e) {
        fail(e.what());
    }
}

namespace {
std::vector<OriginalPart> original_parts(const json& parts) {
    std::vector<OriginalPart> out;
    for (const auto& p : parts)
        if (p.is_string()) out.push_back({p.get<std::string>(), "", ""});
        else out.push_back({p.value("tex", std::string()), p.value("errata", std::string()), p.value("brief", std::string())});
    return out;
}
} // namespace

std::optional<std::vector<OriginalPart>> load_original(const std::string& world_dir, const std::string& exercise_id) {
    fs::path p = fs::path(world_dir) / "items" / "originali" / (exercise_id + ".json");
    if (!fs::exists(p)) return std::nullopt;
    try {
        return original_parts(json::parse(read_text(p)).value("parts", json::array()));
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

OriginalResult transcribe_original(const std::string& root, const std::string& world_dir, const Settings& settings, bool quick,
                                   const std::string& exercise_id, const std::string& label, const std::vector<std::string>& part_texts,
                                   const std::string& solution_pdf, int first_page, int last_page) {
    OriginalResult res;
    if (auto cached = load_original(world_dir, exercise_id)) {
        res.parts = *cached;
        return res;
    }
    try {
        fs::path dir = fs::path(world_dir) / "items" / "originali";
        fs::create_directories(dir);
        auto schemas = json::parse(read_text(fs::path(root) / "data" / "demiurge" / "schemas.json"));
        std::string parts;
        for (size_t i = 0; i < part_texts.size(); ++i) parts += std::string(1, char('a' + i)) + ") " + part_texts[i] + "\n";
        AgentCall call;
        call.tag = "originale_" + exercise_id;
        call.prompt = fill(read_text(fs::path(root) / "data" / "demiurge" / "original.md"),
                           {{"AGENT", quick ? "l'Enigmista" : "il Demiurgo"}, {"LABEL", label}, {"PARTS", parts},
                            {"PDF", solution_pdf},
                            {"PAGES", std::to_string(first_page) + (last_page > first_page ? "-" + std::to_string(last_page) : "")},
                            {"N", std::to_string(part_texts.size())}});
        call.schema = schemas.at("original");
        call.model = settings.model_bulk;
        call.read_dirs = {world_dir};
        call.work_dir = dir.string();
        call.timeout_seconds = 10 * 60;
        AgentResult r = run_agent(settings.claude_command, call, nullptr);
        if (r.limited) {
            res.error = "Limite di Claude raggiunto: riprova dopo il reset";
            return res;
        }
        if (!r.ok) {
            res.error = r.error.empty() ? "La trascrizione non è riuscita" : r.error;
            return res;
        }
        res.parts = original_parts(r.output.value("parts", json::array()));
        res.parts.resize(part_texts.size());
        json out = json::array();
        for (const auto& p : res.parts) out.push_back({{"tex", p.tex}, {"errata", p.errata}, {"brief", p.brief}});
        write_text(dir / (exercise_id + ".json"), json{{"parts", out}}.dump(1));
    } catch (const std::exception& e) {
        res.error = e.what();
    }
    return res;
}

FigureResult generate_figure(const std::string& root, const std::string& world_dir, const Settings& settings, bool quick,
                             const std::string& exercise_id, const std::string& source_pdf, int page, const float bbox[4],
                             const std::string& description) {
    FigureResult res;
    fs::path dir = fs::path(world_dir) / "figures";
    fs::path pdf = dir / (exercise_id + ".pdf");
    if (fs::exists(pdf)) {
        res.pdf = pdf.string();
        return res;
    }
    try {
        fs::create_directories(dir);
        auto schemas = json::parse(read_text(fs::path(root) / "data" / "demiurge" / "schemas.json"));
        char box[96];
        std::snprintf(box, sizeof box, "(%.2f, %.2f, %.2f, %.2f)", bbox[0], bbox[1], bbox[2], bbox[3]);
        AgentCall call;
        call.tag = "figura_" + exercise_id;
        call.prompt = fill(read_text(fs::path(root) / "data" / "demiurge" / "figure.md"),
                           {{"AGENT", quick ? "l'Enigmista" : "il Demiurgo"}, {"PAGE", std::to_string(page)},
                            {"PDF", source_pdf}, {"BBOX", box}, {"DESCRIPTION", description.empty() ? "(nessuna)" : description}});
        call.schema = schemas.at("figure");
        call.model = settings.model_bulk;
        call.read_dirs = {world_dir};
        call.work_dir = dir.string();
        call.timeout_seconds = 10 * 60;
        std::string last_error;
        for (int attempt = 0; attempt < 2; ++attempt) {
            if (attempt > 0)
                call.prompt += "\n\nIl tentativo precedente non compila. Fine del log:\n```\n" + last_error +
                               "\n```\nCorreggi e rispondi di nuovo.";
            AgentResult r = run_agent(settings.claude_command, call, nullptr);
            if (r.limited) {
                res.error = "Limite di Claude raggiunto: riprova dopo il reset";
                return res;
            }
            if (!r.ok) {
                res.error = r.error;
                return res;
            }
            std::string tex = "\\documentclass[tikz,border=8pt]{standalone}\n\\usepackage[utf8]{inputenc}\n"
                              "\\usepackage{amsmath,amssymb}\n\\usetikzlibrary{arrows.meta,calc,patterns,decorations.markings}\n"
                              "\\begin{document}\n" + r.output.value("tikz", std::string()) + "\n\\end{document}\n";
            write_text(dir / (exercise_id + ".tex"), tex);
            std::string latexmk = find_latexmk(), pdflatex = find_tex("pdflatex");
            std::string exe = !latexmk.empty() ? latexmk : pdflatex;
            if (exe.empty()) {
                res.error = "TeX Live non trovato";
                return res;
            }
            std::vector<std::string> argv = {exe};
            if (!latexmk.empty()) argv.push_back("-pdf");
            argv.insert(argv.end(), {"-interaction=nonstopmode", "-halt-on-error", exercise_id + ".tex"});
            fs::path out = dir / (exercise_id + ".out.txt");
            auto pr = proc::run(argv, dir.string(), "", out.string(), out.string(), nullptr, 300);
            if (pr.started && pr.exit_code == 0 && fs::exists(pdf)) {
                std::error_code ec;
                for (const char* ext : {".aux", ".fls", ".fdb_latexmk", ".out.txt", ".log"})
                    fs::remove(dir / (exercise_id + ext), ec);
                res.pdf = pdf.string();
                return res;
            }
            last_error = last_lines(read_text(dir / (exercise_id + ".log")), 30);
        }
        res.error = "Il disegno non compila";
    } catch (const std::exception& e) {
        res.error = e.what();
    }
    return res;
}

namespace {
PlacementTest placement_from_json(const json& j) {
    PlacementTest t;
    for (const auto& q : j.value("questions", json::array())) {
        PlacementQuestion pq;
        pq.text = q.value("text", std::string());
        pq.capability = q.value("capability", std::string());
        pq.solution = q.value("solution", std::string());
        pq.vf = q.value("vf", false);
        pq.answer = q.value("answer", false);
        if (!pq.text.empty()) t.questions.push_back(pq);
    }
    t.ok = !t.questions.empty();
    return t;
}
} // namespace

std::optional<PlacementTest> load_placement(const std::string& world_dir, const std::string& topic) {
    fs::path dir = fs::path(world_dir) / "tests", p = dir / (topic + ".json");
    if (!fs::exists(p)) return std::nullopt;
    try {
        json j = json::parse(read_text(p));
        PlacementTest t = placement_from_json(j);
        if (t.ok) return t;
    } catch (const std::exception&) {
    }
    return std::nullopt;
}

void record_placement_result(const std::string& world_dir, const std::string& topic, const json& result) {
    fs::path p = fs::path(world_dir) / "tests" / (topic + ".json");
    try {
        json j = json::parse(read_text(p));
        j["result"] = result;
        write_text(p, j.dump(1));
    } catch (const std::exception&) {
    }
}

void archive_placement(const std::string& world_dir, const std::string& topic) {
    fs::path dir = fs::path(world_dir) / "tests", done = dir / "fatte";
    std::error_code ec;
    fs::create_directories(done, ec);
    std::time_t t = std::time(nullptr);
    char stamp[32];
    std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", std::localtime(&t));
    for (const char* suffix : {".json"})
        if (fs::exists(dir / (topic + suffix)))
            fs::rename(dir / (topic + suffix), done / (topic + "_" + stamp + suffix), ec);
}

PlacementTest generate_placement(const std::string& root, const World& world, const Settings& settings, const std::string& topic) {
    PlacementTest res;
    try {
        fs::path dir = fs::path(world.dir) / "tests";
        fs::create_directories(dir);
        const Topic* t = world.topic(topic);
        std::string caps, pages;
        for (const auto& c : world.capabilities)
            if (c.topic == topic) caps += "- " + c.id + ": " + c.text + "\n";
        std::map<std::string, std::pair<int, int>> ranges; // file -> prima e ultima pagina dell'argomento
        for (const auto& pg : world.pages) {
            if (pg.topic != topic) continue;
            auto [it, fresh] = ranges.emplace(pg.source, std::make_pair(pg.page, pg.page));
            if (!fresh) it->second.first = std::min(it->second.first, pg.page), it->second.second = std::max(it->second.second, pg.page);
        }
        for (const auto& [src, r] : ranges)
            pages += "- `" + src + "`, pagine " + std::to_string(r.first) + "-" + std::to_string(r.second) + "\n";
        // Una valutazione non fatta si mette da parte; le domande già fatte non si ripetono
        if (fs::exists(dir / (topic + ".json"))) archive_placement(world.dir, topic);
        std::string previous;
        std::error_code ec;
        if (fs::exists(dir / "fatte", ec))
            for (const auto& e : fs::directory_iterator(dir / "fatte", ec)) {
                std::string name = e.path().filename().string();
                if (name.rfind(topic + "_", 0) != 0 || e.path().extension() != ".json") continue;
                try {
                    for (const auto& q : json::parse(read_text(e.path())).value("questions", json::array()))
                        previous += "- " + q.value("text", std::string()) + "\n";
                } catch (const std::exception&) {
                }
            }
        if (!previous.empty())
            previous = "## Domande già fatte in valutazioni precedenti\n\nNon ripeterle: verifica le stesse capacità con domande "
                       "diverse (altri numeri, altri casi, altri trabocchetti).\n\n" + previous;
        auto schemas = json::parse(read_text(fs::path(root) / "data" / "demiurge" / "schemas.json"));
        AgentCall call;
        call.tag = "test_" + topic;
        call.prompt = fill(read_text(fs::path(root) / "data" / "demiurge" / "placement.md"),
                           {{"IDENTITY", agent_identity(root, world.quick, world.name)},
                            {"AGENT", world.quick ? "l'Enigmista" : "il Demiurgo"}, {"TOPIC", t ? t->title : topic},
                            {"HOW_ASKED", world.quick ? "" : " e come lo chiede il professore"},
                            {"WHICH_MATTER", world.quick ? "" : ", soprattutto quelle che escono all'esame"},
                            {"CAPABILITIES", caps.empty() ? "(nessuna)" : caps}, {"PAGES", pages.empty() ? "(nessuna)" : pages},
                            {"PREVIOUS", previous}});
        call.schema = schemas.at("placement");
        call.model = settings.model_think;
        call.read_dirs = {world.dir};
        call.work_dir = dir.string();
        call.timeout_seconds = 15 * 60;
        AgentResult r = run_agent(settings.claude_command, call, nullptr);
        if (r.limited) {
            res.limited = true;
            res.error = "Limite di Claude raggiunto: riprova dopo il reset";
            return res;
        }
        if (!r.ok) {
            res.error = r.error.empty() ? "Il test non è stato preparato" : r.error;
            return res;
        }
        res = placement_from_json(r.output);
        if (!res.ok) {
            res.error = "La valutazione è vuota";
            return res;
        }
        // Il LaTeX lo disegna l'app: niente da compilare
        write_text(dir / (topic + ".json"), r.output.dump(1));
    } catch (const std::exception& e) {
        res.error = e.what();
    }
    return res;
}

GradeResult grade_exam(const std::string& root, const std::string& world_dir, const Settings& settings, bool quick,
                       const std::string& prova_pdf, const std::string& soluzioni_pdf, const std::vector<std::string>& labels,
                       const std::vector<int>& points, const std::vector<std::string>& files) {
    GradeResult res;
    try {
        // L'elaborato si copia dentro il world: gli agenti leggono solo lì
        std::time_t t = std::time(nullptr);
        char stamp[32];
        std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", std::localtime(&t));
        fs::path dir = fs::path(world_dir) / "boss" / "consegne" / stamp;
        fs::create_directories(dir);
        std::string subject = load_world(world_dir).name;
        std::string list;
        int k = 0;
        for (const auto& f : files) {
            fs::path src(f);
            char pre[8];
            std::snprintf(pre, sizeof pre, "%02d_", ++k);
            fs::path dst = dir / (pre + src.filename().string());
            fs::copy_file(src, dst, fs::copy_options::overwrite_existing);
            list += "  - `" + dst.string() + "`\n";
        }
        std::string pts;
        double total = 0;
        for (size_t i = 0; i < labels.size(); ++i) {
            int p = i < points.size() ? points[i] : 1;
            total += p;
            pts += (i ? "; " : "") + std::to_string(i + 1) + ". " + labels[i] + " (" + std::to_string(p) + " punti)";
        }
        auto schemas = json::parse(read_text(fs::path(root) / "data" / "demiurge" / "schemas.json"));
        AgentCall call;
        call.tag = std::string("correzione_") + stamp;
        call.prompt = fill(read_text(fs::path(root) / "data" / "demiurge" / "grade.md"),
                           {{"IDENTITY", agent_identity(root, quick, subject)},
                            {"AGENT", quick ? "l'Enigmista" : "il Demiurgo"}, {"PROVA", prova_pdf}, {"SOLUZIONI", soluzioni_pdf},
                            {"FEEDBACK", quick ? "cosa ripassare di questo materiale." : "cosa ripassare prima del vero esame."},
                            {"POINTS", pts}, {"FILES", list}});
        call.schema = schemas.at("grade");
        call.model = settings.model_think;
        call.read_dirs = {world_dir};
        call.work_dir = dir.string();
        call.timeout_seconds = 20 * 60;
        AgentResult r = run_agent(settings.claude_command, call, nullptr);
        if (r.limited) {
            res.limited = true;
            res.error = "Limite di Claude raggiunto: riprova dopo il reset";
            return res;
        }
        if (!r.ok) {
            res.error = r.error.empty() ? "La correzione non è andata a buon fine" : r.error;
            return res;
        }
        res.exercises = r.output.value("exercises", json::array());
        res.feedback = r.output.value("feedback", std::string());
        // Il voto si ricalcola dai punti, con i massimi della prova
        double got = 0, all = 0;
        for (size_t i = 0; i < res.exercises.size(); ++i) {
            double mx = i < points.size() ? double(points[i]) : res.exercises[i].value("max", 0.0);
            got += std::clamp(res.exercises[i].value("points", 0.0), 0.0, mx);
            all += mx;
        }
        if (all < total) all = total; // esercizi saltati nella risposta: valgono 0
        res.grade = all > 0 ? std::round(30.0 * got / all * 2) / 2 : 0;
        res.ok = true;
        write_text(dir / "voto.json", json{{"grade", res.grade}, {"exercises", res.exercises}, {"feedback", res.feedback}}.dump(1));
    } catch (const std::exception& e) {
        res.error = e.what();
    }
    return res;
}

} // namespace st::ai
