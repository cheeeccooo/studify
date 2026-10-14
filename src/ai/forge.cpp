#include "ai/forge.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#include <nlohmann/json.hpp>

#include "ai/agent.hpp"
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
    return ss.str();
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

BossForge::BossForge(std::string root, std::string world_dir, Settings settings, bool enigmista)
    : root_(std::move(root)), world_dir_(std::move(world_dir)), settings_(std::move(settings)), enigmista_(enigmista) {
    dir_ = (fs::path(world_dir_) / "boss").string();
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

bool BossForge::compile(const std::string& name, std::string* log_tail) {
    std::string latexmk = find_tex("latexmk"), pdflatex = find_tex("pdflatex");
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
    auto fail = [&](const std::string& e) {
        std::lock_guard lk(mu_);
        st_.failed = true;
        st_.running = false;
        st_.error = e;
    };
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

        // Chiamata con attesa sul limite di utilizzo e fino a 3 tentativi per gli altri errori
        auto ask = [&](AgentCall& c) -> std::optional<json> {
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
        };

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

} // namespace st::ai
