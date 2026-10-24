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

#include "ai/agent.hpp"
#include "ai/forge.hpp"
#include "ai/process.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace st::ai {

namespace {

constexpr int kSurveyBatch = 8;     // file per sub-agente di ricognizione
constexpr int kMaxPagesPerTask = 20;
constexpr int kMaxExercisePages = 25;
constexpr int kMaxExerciseFiles = 4;
constexpr int kShapePages = 5;      // pagine di teoria per blocco della plasmatura
constexpr int kShapePaperPages = 15; // pagine stampate per blocco di un libro di carta (le pagine non si leggono: si va per sezione)

double now_s() {
    return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::optional<json> read_json(const fs::path& p) {
    std::ifstream in(p);
    if (!in) return std::nullopt;
    try {
        return json::parse(in);
    } catch (const json::exception&) {
        return std::nullopt;
    }
}

void write_json(const fs::path& p, const json& j) {
    fs::create_directories(p.parent_path());
    fs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream out(tmp);
        // Un testo UTF-8 non valido (per esempio tagliato a metà di una lettera) non deve far crashare l'app
        out << j.dump(1, ' ', false, json::error_handler_t::replace);
    }
    fs::rename(tmp, p);
}

std::string read_text(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) throw std::runtime_error("file mancante: " + p.string());
    std::stringstream ss;
    ss << in.rdbuf();
    std::string text = ss.str();
    // {{NOTATION}} nei prompt: le regole di notazione comuni, in notation.md accanto
    if (size_t k = text.find("{{NOTATION}}"); k != std::string::npos && p.filename() != "notation.md")
        text.replace(k, 12, read_text(p.parent_path() / "notation.md"));
    return text;
}

std::string fill(std::string text, const std::vector<std::pair<std::string, std::string>>& vars) {
    for (const auto& [k, v] : vars) {
        std::string key = "{{" + k + "}}";
        for (size_t pos = text.find(key); pos != std::string::npos; pos = text.find(key, pos + v.size()))
            text.replace(pos, key.size(), v);
    }
    return text;
}

// I primi n byte di s, senza spezzare un carattere UTF-8
std::string clip(const std::string& s, size_t n) {
    if (s.size() <= n) return s;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    return s.substr(0, n) + "...";
}

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool is_image(const fs::path& p) {
    std::string ext = lower(p.extension().string());
    return ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".heic";
}

bool is_material(const fs::path& p) {
    std::string ext = lower(p.extension().string());
    return ext == ".pdf" || ext == ".tex" || ext == ".md" || ext == ".txt" || is_image(p);
}

// Orientamento EXIF di un JPEG (1 normale, 3 capovolto, 6 ruotato di 90° in senso orario, 8 antiorario): le foto
// del telefono sono spesso salvate di lato con questo tag, che pdflatex ignora.
int exif_orientation(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::vector<unsigned char> b(size_t(128 * 1024));
    in.read(reinterpret_cast<char*>(b.data()), std::streamsize(b.size()));
    size_t n = size_t(in.gcount());
    if (n < 4 || b[0] != 0xFF || b[1] != 0xD8) return 1;
    for (size_t i = 2; i + 4 < n;) {
        if (b[i] != 0xFF) return 1;
        int marker = b[i + 1];
        size_t len = (size_t(b[i + 2]) << 8) | b[i + 3];
        if (marker == 0xE1 && i + 10 < n && std::equal(b.begin() + long(i) + 4, b.begin() + long(i) + 10, "Exif\0\0")) {
            size_t t = i + 10; // intestazione TIFF
            if (t + 8 > n) return 1;
            bool le = b[t] == 'I';
            auto u16 = [&](size_t o) { return le ? int(b[o] | (b[o + 1] << 8)) : int((b[o] << 8) | b[o + 1]); };
            auto u32 = [&](size_t o) {
                return le ? size_t(b[o]) | (size_t(b[o + 1]) << 8) | (size_t(b[o + 2]) << 16) | (size_t(b[o + 3]) << 24)
                          : (size_t(b[o]) << 24) | (size_t(b[o + 1]) << 16) | (size_t(b[o + 2]) << 8) | size_t(b[o + 3]);
            };
            size_t ifd = t + u32(t + 4);
            if (ifd + 2 > n) return 1;
            int entries = u16(ifd);
            for (int e = 0; e < entries; ++e) {
                size_t en = ifd + 2 + size_t(e) * 12;
                if (en + 12 > n) return 1;
                if (u16(en) == 0x0112) return u16(en + 8);
            }
            return 1;
        }
        if (marker == 0xDA) return 1; // inizio dei dati dell'immagine: niente EXIF
        i += 2 + len;
    }
    return 1;
}

// Il percorso viene dal modello: lo si accetta solo se resta dentro la libreria.
std::string sanitize_rel(const std::string& in) {
    std::string out;
    for (char c : in) {
        unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u) || c == '-' || c == '_' || c == '.' || c == '/') out += char(std::tolower(u));
        else if (c == ' ' || c == '\\') out += c == ' ' ? '_' : '/';
    }
    std::vector<std::string> parts;
    std::stringstream ss(out);
    std::string part;
    while (std::getline(ss, part, '/'))
        if (!part.empty() && part != "." && part != "..") parts.push_back(part);
    std::string res;
    for (const auto& p : parts) res += (res.empty() ? "" : "/") + p;
    return res;
}

std::string str(const json& j, const char* key) { return j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : ""; }
int num(const json& j, const char* key) { return j.contains(key) && j[key].is_number() ? j[key].get<int>() : 0; }

// Pagine di teoria indicizzate (contenuto, file in libreria come teoria digitale), nell'ordine di lettura del piano
std::vector<json> theory_pages(const fs::path& dir) {
    json plan = read_json(dir / "plan.json").value_or(json::object());
    std::set<std::string> theory, paper;
    for (const auto& p : plan.value("files", json::array()))
        if ((str(p, "role") == "teoria" || str(p, "role") == "teoria_cartacea") && str(p, "exclude_reason").empty() &&
            str(p, "duplicate_of").empty()) {
            theory.insert(str(p, "id"));
            if (str(p, "role") == "teoria_cartacea") paper.insert(str(p, "id"));
        }
    std::map<std::string, int> order;
    int k = 0;
    for (const auto& id : plan.value("theory_order", json::array()))
        if (id.is_string()) order.emplace(id.get<std::string>(), k++);
    std::vector<json> pages;
    std::set<std::pair<std::string, int>> seen;
    std::error_code ec;
    if (!fs::exists(dir / "index", ec)) return pages;
    for (const auto& e : fs::directory_iterator(dir / "index"))
        if (auto j = read_json(e.path()))
            for (const auto& p : j->value("pages", json::array()))
                if (theory.count(str(p, "file")) && str(p, "kind") == "contenuto" && p.value("est_minutes", 0.0) > 0 &&
                    seen.insert({str(p, "file"), num(p, "page")}).second) {
                    pages.push_back(p);
                    // Libro di carta: la pagina è un numero stampato, di cui si conosce solo la sezione dall'indice
                    if (paper.count(str(p, "file"))) pages.back()["paper"] = true;
                }
    auto rank = [&](const json& p) {
        auto it = order.find(str(p, "file"));
        return std::make_pair(it == order.end() ? 1 << 20 : it->second, num(p, "page"));
    };
    std::sort(pages.begin(), pages.end(), [&](const json& a, const json& b) { return rank(a) < rank(b); });
    return pages;
}

// Esercizi plasmati dall'Enigmista (demiurge/shape/): quelli rivisti, o quelli scritti se la revisione manca.
// Ogni esercizio ha l'id del suo blocco ("pu003_02") e resta sulle pagine del blocco.
json load_crafted(const fs::path& dir) {
    json out = json::array();
    fs::path sdir = dir / "shape";
    auto units = read_json(sdir / "units.json");
    if (!units) return out;
    for (const auto& u : *units) {
        std::string uid = str(u, "id");
        if (u.value("pages", json::array()).empty()) continue;
        std::string file = str(u["pages"][0], "file");
        int lo = 1 << 20, hi = 0;
        for (const auto& p : u["pages"]) lo = std::min(lo, num(p, "page")), hi = std::max(hi, num(p, "page"));
        // La stesura del blocco e, se è servita, la seconda passata su ciò che era rimasto scoperto (rivedute, se ci sono)
        json exercises = json::array();
        for (const std::string& name : {uid, uid + "_mancanti"}) {
            auto j = read_json(sdir / (name + "_rev.json"));
            if (!j) j = read_json(sdir / (name + ".json"));
            if (j)
                for (const auto& x : j->value("exercises", json::array())) exercises.push_back(x);
        }
        int n = 0;
        for (auto x : exercises) {
            if (x.value("parts", json::array()).empty()) continue;
            char id[64];
            std::snprintf(id, sizeof id, "p%s_%02d", uid.c_str(), ++n);
            int from = std::clamp(num(x, "from"), lo, hi), to = std::clamp(num(x, "to"), lo, hi);
            if (str(x, "file") != file) from = lo, to = hi;
            x["id"] = id;
            x["file"] = file;
            x["from"] = from;
            x["to"] = std::max(from, to);
            out.push_back(x);
        }
    }
    return out;
}

} // namespace

std::vector<std::vector<int>> shape_units(const std::vector<std::pair<std::string, std::string>>& pages, int max_pages) {
    max_pages = std::max(1, max_pages);
    std::vector<std::vector<int>> units;
    std::vector<int> cur;
    auto flush = [&] {
        if (!cur.empty()) units.push_back(cur);
        cur.clear();
    };
    for (size_t i = 0; i < pages.size();) {
        // Le pagine consecutive dello stesso argomento, nello stesso file
        size_t j = i;
        while (j < pages.size() && pages[j] == pages[i]) ++j;
        int n = int(j - i);
        if (!cur.empty() && pages[size_t(cur.back())].first != pages[i].first) flush();
        if (n > max_pages) {
            flush();
            int parts = (n + max_pages - 1) / max_pages;
            for (int k = 0; k < parts; ++k) {
                for (int p = int(i) + n * k / parts; p < int(i) + n * (k + 1) / parts; ++p) cur.push_back(p);
                flush();
            }
        } else {
            if (int(cur.size()) + n > max_pages) flush();
            for (size_t p = i; p < j; ++p) cur.push_back(int(p));
        }
        i = j;
    }
    flush();
    return units;
}

// ------------------------------------------------------------------ world e metadati

std::string slugify(const std::string& name) {
    std::string out;
    bool dash = false;
    for (char c : name) {
        unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u) && u < 128) {
            out += char(std::tolower(u));
            dash = false;
        } else if (u < 128 && !dash && !out.empty()) {
            out += '-';
            dash = true;
        }
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out.empty() ? "world" : out;
}

std::string create_world(const std::string& worlds_root, const WorldMeta& meta, std::string* error) {
    if (meta.name.empty()) {
        *error = "Manca il nome della materia";
        return "";
    }
    if (!meta.material_files.empty()) {
        for (const auto& f : meta.material_files)
            if (!fs::is_regular_file(f)) {
                *error = "File non trovato: " + f;
                return "";
            }
    } else if (meta.material_dir.empty() || !fs::is_directory(meta.material_dir)) {
        *error = "La cartella del materiale non esiste";
        return "";
    }
    fs::path dir = fs::path(worlds_root) / slugify(meta.name);
    if (fs::exists(dir)) {
        *error = "Esiste già un world con questo nome";
        return "";
    }
    json j = {{"name", meta.name},         {"material_dir", meta.material_dir}, {"exam_date", meta.exam_date},
              {"exam_type", meta.exam_type}, {"cfu", meta.cfu},                   {"target_grade", meta.target_grade},
              {"created", now_s()},          {"material_files", meta.material_files}, {"quick", meta.quick}};
    write_json(dir / "demiurge" / "meta.json", j);
    return dir.string();
}

std::optional<WorldMeta> load_meta(const std::string& world_dir) {
    auto j = read_json(fs::path(world_dir) / "demiurge" / "meta.json");
    if (!j) return std::nullopt;
    WorldMeta m;
    m.name = j->value("name", "");
    m.material_dir = j->value("material_dir", "");
    m.exam_date = j->value("exam_date", "");
    m.exam_type = j->value("exam_type", "");
    m.cfu = j->value("cfu", 0);
    m.target_grade = j->value("target_grade", 0);
    m.created = j->value("created", 0.0);
    m.material_files = j->value("material_files", std::vector<std::string>{});
    m.quick = j->value("quick", false) || fs::path(world_dir).parent_path().filename() == "quick";
    for (const auto& u : j->value("updates", json::array())) {
        WorldUpdate w;
        w.round = u.value("round", 0);
        w.material = u.value("material", std::vector<std::string>{});
        w.done = u.value("done", false);
        w.at = u.value("at", 0.0);
        m.updates.push_back(w);
    }
    return m;
}

bool save_meta(const std::string& world_dir, const WorldMeta& meta, std::string* error) {
    fs::path path = fs::path(world_dir) / "demiurge" / "meta.json";
    json j = read_json(path).value_or(json::object());
    j["name"] = meta.name;
    j["exam_date"] = meta.exam_date;
    j["exam_type"] = meta.exam_type;
    j["cfu"] = meta.cfu;
    j["target_grade"] = meta.target_grade;
    j["updates"] = json::array();
    for (const auto& u : meta.updates)
        j["updates"].push_back({{"round", u.round}, {"material", u.material}, {"done", u.done}, {"at", u.at}});
    try {
        write_json(path, j);
        // Nome ed esame valgono subito, senza aspettare il Demiurgo
        fs::path wpath = fs::path(world_dir) / "world.json";
        if (auto w = read_json(wpath)) {
            (*w)["name"] = meta.name;
            (*w)["exam"] = {{"date", meta.exam_date}, {"cfu", meta.cfu}, {"target_grade", meta.target_grade}, {"type", meta.exam_type}};
            write_json(wpath, *w);
        }
    } catch (const std::exception& e) {
        *error = std::string("Salvataggio non riuscito: ") + e.what();
        return false;
    }
    return true;
}

std::optional<WorldUpdate> pending_update(const std::string& world_dir) {
    auto m = load_meta(world_dir);
    if (!m) return std::nullopt;
    for (const auto& u : m->updates)
        if (!u.done) return u;
    return std::nullopt;
}

bool world_built(const std::string& world_dir) { return fs::exists(fs::path(world_dir) / "world.json"); }

namespace {
constexpr double kLockFresh = 20; // secondi: un lock più vecchio è di un processo morto
fs::path lock_path(const std::string& world_dir) { return fs::path(world_dir) / "demiurge" / "lock"; }
} // namespace

bool busy_elsewhere(const std::string& world_dir) {
    std::ifstream in(lock_path(world_dir));
    double t = 0;
    return in >> t && now_s() - t < kLockFresh;
}

std::string agent_name(bool quick, bool capital) {
    if (quick) return capital ? "L'Enigmista" : "l'Enigmista";
    return capital ? "Il Demiurgo" : "il Demiurgo";
}

std::string agent_identity(const std::string& root, bool quick, const std::string& subject) {
    return fill(read_text(fs::path(root) / "data" / "demiurge" / (quick ? "identity_enigmista.md" : "identity_demiurge.md")),
                {{"SUBJECT", subject}});
}

bool is_material_path(const std::string& path) { return is_material(path); }
bool is_image_path(const std::string& path) { return is_image(path); }

const char* phase_name(Phase p) {
    switch (p) {
    case Phase::Survey: return "Ricognizione del materiale";
    case Phase::Plan: return "Piano della libreria";
    case Phase::Program: return "Programma e capacità";
    case Phase::Index: return "Indicizzazione e cernita";
    case Phase::Transcribe: return "Trascrizione degli esercizi";
    case Phase::Shape: return "Plasmatura degli esercizi";
    case Phase::Verify: return "Verifica e set essenziale";
    case Phase::Assemble: return "Assemblaggio";
    case Phase::Done: return "Completato";
    }
    return "";
}

double build_progress(const Status& s) {
    if (s.finished) return 1;
    // Indicizzazione e trascrizione sono il grosso del lavoro
    const std::pair<Phase, double> weights[] = {{Phase::Survey, 5},     {Phase::Plan, 3},   {Phase::Program, 4}, {Phase::Index, 35},
                                                {Phase::Transcribe, 43}, {Phase::Shape, 30}, {Phase::Verify, 3},
                                                {Phase::Assemble, 7}};
    double total = 0, done = 0;
    for (const auto& [p, w] : weights) {
        total += w;
        if (int(p) < int(s.phase)) done += w;
        else if (p == s.phase && s.total > 0) done += w * std::min(1.0, double(s.done) / double(s.total));
    }
    return done / total;
}

std::map<Phase, std::string> phase_results(const std::string& world_dir) {
    fs::path d = fs::path(world_dir) / "demiurge";
    std::map<Phase, std::string> out;
    if (auto inv = read_json(d / "inventory.json")) out[Phase::Survey] = std::to_string(inv->size()) + " file classificati";
    if (auto plan = read_json(d / "plan.json")) {
        int in = 0, out_ = 0;
        for (const auto& f : plan->value("files", json::array()))
            (str(f, "exclude_reason").empty() && str(f, "duplicate_of").empty() ? in : out_)++;
        out[Phase::Plan] = std::to_string(in) + " file in libreria" + (out_ ? ", " + std::to_string(out_) + " esclusi" : "");
    }
    if (auto prog = read_json(d / "program.json")) {
        std::string t = std::to_string(prog->value("topics", json::array()).size()) + " argomenti e " +
                        std::to_string(prog->value("capabilities", json::array()).size()) + " capacità d'esame";
        if (auto tasks = read_json(d / "tasks.json")) t += ", " + std::to_string(tasks->size()) + " lavori";
        out[Phase::Program] = t;
    }
    if (auto items = read_json(d / "items.json")) out[Phase::Index] = std::to_string(items->size()) + " esercizi e quesiti in scope";
    std::error_code ec;
    if (fs::exists(d / "transcribe", ec)) {
        size_t n = 0;
        for (const auto& e : fs::directory_iterator(d / "transcribe", ec))
            if (auto j = read_json(e.path())) n += j->value("items", json::array()).size();
        if (n) out[Phase::Transcribe] = std::to_string(n) + " esercizi trascritti per l'app";
    }
    json crafted = load_crafted(d);
    if (!crafted.empty()) {
        size_t parts = 0;
        for (const auto& x : crafted) parts += x.value("parts", json::array()).size();
        out[Phase::Shape] = std::to_string(crafted.size()) + " esercizi plasmati, " + std::to_string(parts) + " domande";
    }
    if (auto v = read_json(d / "verify.json"))
        out[Phase::Verify] = std::to_string(v->value("core", json::array()).size()) + " nel set essenziale, " +
                             std::to_string(v->value("gaps", json::array()).size()) + " lacune";
    return out;
}

Status load_status(const std::string& world_dir) {
    Status s;
    auto j = read_json(fs::path(world_dir) / "demiurge" / "status.json");
    if (!j) return s;
    s.phase = Phase(j->value("phase", 0));
    s.done = j->value("done", 0);
    s.total = j->value("total", 0);
    s.finished = j->value("finished", false);
    s.failed = j->value("failed", false);
    s.error = j->value("error", "");
    s.cost_usd = j->value("cost_usd", 0.0);
    s.waiting_until = j->value("waiting_until", 0.0);
    s.active = j->value("active", 0);
    s.log = j->value("log", std::vector<std::string>{});
    return s;
}

// ------------------------------------------------------------------ orchestrazione

Demiurge::Demiurge(std::string root, std::string world_dir, Settings settings)
    : root_(std::move(root)), world_dir_(std::move(world_dir)), settings_(std::move(settings)) {
    dir_ = (fs::path(world_dir_) / "demiurge").string();
    if (auto m = load_meta(world_dir_)) meta_ = *m;
    st_ = load_status(world_dir_);
    st_.running = false;
}

Demiurge::~Demiurge() { stop(); }

void Demiurge::start(bool ignore_wait) {
    if (thread_.joinable()) {
        if (status().running) return;
        thread_.join();
    }
    if (heartbeat_.joinable()) heartbeat_.join();
    if (busy_elsewhere(world_dir_)) {
        std::lock_guard lk(mu_);
        st_.failed = true;
        st_.error = agent_name(meta_.quick) + " sta già lavorando qui in un'altra finestra";
        return;
    }
    cancel_ = false;
    {
        std::lock_guard lk(mu_);
        st_.running = true;
        st_.failed = false;
        st_.error.clear();
        // Un'attesa salvata da una sessione precedente vale ancora
        if (st_.waiting_until > now_s() && !ignore_wait) limit_until_ = st_.waiting_until;
        else st_.waiting_until = 0, limit_until_ = 0;
    }
    {
        std::ofstream(lock_path(world_dir_)) << std::to_string(now_s());
    }
    thread_ = std::thread([this] { run(); });
    heartbeat_ = std::thread([this] {
        while (status().running) {
            std::ofstream(lock_path(world_dir_)) << std::to_string(now_s());
            for (int i = 0; i < 25 && status().running; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
        std::error_code ec;
        fs::remove(lock_path(world_dir_), ec);
    });
}

void Demiurge::stop() {
    cancel_ = true;
    if (thread_.joinable()) thread_.join();
    if (heartbeat_.joinable()) heartbeat_.join();
}

Status Demiurge::status() const {
    std::lock_guard lk(mu_);
    return st_;
}

void Demiurge::set_phase(Phase p, int total) {
    {
        std::lock_guard lk(mu_);
        st_.phase = p;
        st_.done = 0;
        st_.total = total;
    }
    log(std::string("Fase: ") + phase_name(p));
}

void Demiurge::progress() {
    {
        std::lock_guard lk(mu_);
        st_.done++;
    }
    save_status();
}

void Demiurge::add_cost(double c) {
    std::lock_guard lk(mu_);
    st_.cost_usd += c;
}

void Demiurge::log(const std::string& line) {
    {
        std::lock_guard lk(mu_);
        st_.log.push_back(line);
        if (st_.log.size() > 12) st_.log.erase(st_.log.begin());
    }
    std::ofstream out(fs::path(dir_) / "log.txt", std::ios::app);
    out << line << '\n';
    save_status();
}

void Demiurge::fail(const std::string& error) {
    {
        std::lock_guard lk(mu_);
        st_.failed = true;
        st_.error = error;
    }
    log("ERRORE: " + error);
}

void Demiurge::save_status() {
    json j;
    {
        std::lock_guard lk(mu_);
        j = {{"phase", int(st_.phase)}, {"done", st_.done},       {"total", st_.total},       {"finished", st_.finished},
             {"failed", st_.failed},    {"error", st_.error},     {"cost_usd", st_.cost_usd}, {"log", st_.log},
             {"waiting_until", st_.waiting_until}, {"active", st_.active}};
    }
    static std::mutex file_mu;
    std::lock_guard lk(file_mu);
    write_json(fs::path(dir_) / "status.json", j);
}

void Demiurge::hit_limit(double reset_at) {
    double prev = limit_until_.load();
    while (reset_at > prev && !limit_until_.compare_exchange_weak(prev, reset_at)) {
    }
    if (reset_at <= prev) return; // un altro sub-agente l'ha già segnalato
    {
        std::lock_guard lk(mu_);
        st_.waiting_until = reset_at;
    }
    std::time_t t = std::time_t(reset_at);
    char when[32];
    std::strftime(when, sizeof when, "%d/%m alle %H:%M", std::localtime(&t));
    log("Limite di utilizzo di Claude raggiunto: " + agent_name(meta_.quick, false) + " riposa e riprende il " + when);
}

bool Demiurge::wait_for_limit() {
    bool waited = false;
    while (!cancelled() && now_s() < limit_until_.load()) {
        waited = true;
        std::this_thread::sleep_for(std::chrono::seconds(1));
    }
    if (waited && !cancelled()) {
        bool first = false;
        {
            std::lock_guard lk(mu_);
            first = st_.waiting_until > 0;
            st_.waiting_until = 0;
        }
        if (first) log(agent_name(meta_.quick) + " si risveglia: riprendo il lavoro");
    }
    return !cancelled();
}

std::vector<std::pair<std::string, std::string>> Demiurge::vars(std::vector<std::pair<std::string, std::string>> extra) const {
    std::string scope =
        meta_.quick
            ? "Questa è una **partita rapida**: lo scope è **solo la teoria caricata** (i file di teoria). Esercizi e "
              "quesiti d'esame che richiedono teoria non caricata sono fuori scope e vanno esclusi; un file di esercizi o "
              "d'esame che non contiene niente in scope viene tolto dalla libreria. Nel piano includi comunque i file di "
              "esercizi ed esami: la cernita dei singoli quesiti la fanno i sub-agenti. Le capacità sono ciò che lo "
              "studente deve saper fare con questo materiale, non con il corso intero; se non ci sono prove d'esame, "
              "ricavale dalla teoria stessa."
            : "Lo scope è il programma del corso. Ciò che non lo riguarda (altre materie, argomenti fuori programma) è "
              "fuori scope e va escluso; un file che non contiene niente in scope viene tolto dalla libreria.";
    std::vector<std::pair<std::string, std::string>> v = {
        {"IDENTITY", agent_identity(root_, meta_.quick, meta_.name)},
        {"SUBJECT", meta_.name},
        {"AGENT", meta_.quick ? "l'**Enigmista**" : "il **Demiurgo di " + meta_.name + "**"},
        {"SPACE", meta_.quick ? "la partita rapida" : "il world"},
        {"SCOPE_RULES", scope}};
    v.insert(v.end(), extra.begin(), extra.end());
    return v;
}

bool Demiurge::call(const std::string& tag, const std::string& template_name, const std::string& schema_name,
                    const std::vector<std::pair<std::string, std::string>>& vars, const std::string& model,
                    const std::string& out_path) {
    if (fs::exists(out_path)) return true; // fatto in una sessione precedente
    AgentCall c;
    c.tag = tag;
    c.prompt = fill(read_text(fs::path(root_) / "data" / "demiurge" / (template_name + ".md")), vars);
    c.schema = schemas_.at(schema_name);
    c.model = model;
    c.read_dirs = {meta_.material_dir};
    c.work_dir = dir_;
    std::string last;
    // I fallimenti per limite di utilizzo non contano come tentativi: si aspetta il reset e si riprova.
    for (int attempt = 0; attempt < 3 && wait_for_limit();) {
        {
            std::lock_guard lk(mu_);
            st_.active++;
        }
        AgentResult r = run_agent(settings_.claude_command, c, &cancel_);
        {
            std::lock_guard lk(mu_);
            st_.active--;
        }
        add_cost(r.cost_usd);
        if (r.limited) {
            hit_limit(r.reset_at);
            continue;
        }
        ++attempt;
        if (r.ok) {
            write_json(out_path, r.output);
            log(tag + " fatto in " + std::to_string(int(r.seconds)) + " s");
            return true;
        }
        last = r.error;
        if (!cancelled()) log(tag + ": tentativo " + std::to_string(attempt) + " fallito, " + r.error);
        if (last.rfind("Claude Code non trovato", 0) == 0) break;
    }
    if (!cancelled()) fail(tag + ": " + last);
    return false;
}

bool Demiurge::parallel(std::vector<std::function<bool()>> jobs) {
    std::atomic<size_t> next{0};
    std::atomic<bool> ok{true};
    int n = std::max(1, std::min<int>(settings_.parallel_jobs, int(jobs.size())));
    std::vector<std::thread> workers;
    for (int i = 0; i < n; ++i)
        workers.emplace_back([&] {
            while (ok && !cancelled()) {
                size_t k = next++;
                if (k >= jobs.size()) break;
                if (!jobs[k]()) ok = false;
                else progress();
            }
        });
    for (auto& w : workers) w.join();
    return ok && !cancelled();
}

void Demiurge::run() {
    bool ok = false;
    try {
        auto m = load_meta(world_dir_);
        if (!m) throw std::runtime_error("meta.json mancante");
        meta_ = *m;
        auto schemas = read_json(fs::path(root_) / "data" / "demiurge" / "schemas.json");
        if (!schemas) throw std::runtime_error("data/demiurge/schemas.json mancante");
        schemas_ = *schemas;
        auto up = world_built(world_dir_) ? pending_update(world_dir_) : std::nullopt;
        if (up) {
            ok = update(*up);
        } else {
            log(meta_.quick ? "L'Enigmista prepara la partita rapida " + meta_.name : "Il Demiurgo di " + meta_.name + " si è risvegliato");
            ok = survey() && plan() && program() && index() && collect() && transcribe() && shape() && verify() && assemble();
        }
    } catch (const std::exception& e) {
        fail(e.what());
    }
    {
        std::lock_guard lk(mu_);
        st_.running = false;
        st_.active = 0;
        if (ok) {
            st_.finished = true;
            st_.phase = Phase::Done;
        }
    }
    if (ok) log(meta_.quick ? "Partita rapida pronta" : "World pronto");
    else if (cancelled()) log(agent_name(meta_.quick) + " si è fermato: riprenderà da qui");
    save_status();
}

// ------------------------------------------------------------------ fasi

bool Demiurge::photos(std::vector<std::string>& paths, const fs::path& pdir, const std::string& prefix) {
    std::vector<std::string> images, others;
    for (const auto& p : paths) (is_image(p) ? images : others).push_back(p);
    if (images.empty()) return true;
    fs::path groups_path = pdir / "groups.json";
    json groups;
    if (auto saved = read_json(groups_path)) {
        groups = *saved;
    } else {
        // Copie con nomi semplici; le HEIC dell'iPhone diventano JPEG (con sips, su macOS)
        fs::create_directories(pdir / "img");
        std::vector<std::pair<std::string, fs::path>> imgs; // id, copia
        char id[16];
        for (size_t i = 0; i < images.size(); ++i) {
            std::snprintf(id, sizeof id, "p%03zu", i + 1);
            fs::path src = images[i];
            std::string ext = lower(src.extension().string());
            fs::path dst = pdir / "img" / (std::string(id) + (ext == ".heic" ? ".jpg" : ext == ".jpeg" ? ".jpg" : ext));
            std::error_code ec;
            if (ext == ".heic") {
                auto r = proc::run({"/usr/bin/sips", "-s", "format", "jpeg", src.string(), "--out", dst.string()}, "", "",
                                   (pdir / "sips.txt").string(), (pdir / "sips.txt").string(), &cancel_, 60);
                if (!r.started || r.exit_code != 0 || !fs::exists(dst)) {
                    log("Foto saltata (HEIC non convertibile qui): " + src.filename().string());
                    continue;
                }
            } else {
                fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
                if (ec) continue;
            }
            imgs.emplace_back(id, dst);
        }
        // Classificazione a lotti
        constexpr size_t kBatch = 12;
        int batches = int((imgs.size() + kBatch - 1) / kBatch);
        set_phase(Phase::Survey, batches);
        log("Foto: " + std::to_string(imgs.size()) + " da riconoscere");
        std::vector<std::function<bool()>> jobs;
        for (int bi = 0; bi < batches; ++bi) {
            jobs.push_back([this, bi, &imgs, pdir, prefix] {
                std::string list;
                for (size_t i = size_t(bi) * kBatch; i < std::min(imgs.size(), size_t(bi + 1) * kBatch); ++i)
                    list += "- `" + imgs[i].first + "`: `" + imgs[i].second.string() + "`\n";
                char tag[32];
                std::snprintf(tag, sizeof tag, "foto_%02d", bi + 1);
                bool ok = call(prefix + tag, "photos", "photos", vars({{"FILES", list}}), settings_.model_bulk,
                               (pdir / "sort" / (std::string(tag) + ".json")).string());
                progress();
                return ok;
            });
        }
        if (!parallel(jobs)) return false;
        std::map<std::string, json> info;
        for (const auto& e : fs::directory_iterator(pdir / "sort"))
            if (auto j = read_json(e.path()))
                for (const auto& im : j->value("images", json::array())) info[str(im, "id")] = im;
        // Gruppi: stesso libro e stesso tipo, in ordine di pagina stampata
        std::map<std::pair<std::string, std::string>, std::vector<std::pair<std::string, fs::path>>> by;
        int unreadable = 0;
        for (const auto& [pid, path] : imgs) {
            json im = info.count(pid) ? info[pid] : json{{"kind", "altro"}, {"source", "Foto"}};
            if (!im.value("readable", true)) unreadable++;
            std::string kind = str(im, "kind");
            if (kind == "riepilogo") kind = "formulario"; // si consultano insieme
            by[{str(im, "source").empty() ? "Foto" : str(im, "source"), kind.empty() ? "altro" : kind}].emplace_back(pid, path);
        }
        auto page_of = [&](const std::string& pid) {
            int p = info.count(pid) ? num(info[pid], "printed_page") : 0;
            return p > 0 ? p : 1 << 20;
        };
        std::string pdflatex = find_tex("pdflatex");
        if (pdflatex.empty()) {
            fail("Per usare le foto serve TeX Live (pdflatex)");
            return false;
        }
        groups = json::array();
        int g = 0;
        for (auto& [key, list] : by) {
            std::stable_sort(list.begin(), list.end(), [&](const auto& a, const auto& b) { return page_of(a.first) < page_of(b.first); });
            char name[32];
            std::snprintf(name, sizeof name, "gruppo_%02d", ++g);
            std::string tex = "\\documentclass{article}\n\\usepackage[a4paper,margin=6mm]{geometry}\n\\usepackage{graphicx}\n"
                              "\\pagestyle{empty}\n\\begin{document}\n\\centering\n";
            for (const auto& [pid, path] : list) {
                int o = exif_orientation(path);
                int angle = o == 3 ? 180 : o == 6 ? -90 : o == 8 ? 90 : 0;
                tex += "\\includegraphics[angle=" + std::to_string(angle) +
                       ",width=\\textwidth,height=\\textheight,keepaspectratio]{img/" + path.filename().string() + "}\n\\newpage\n";
            }
            tex += "\\end{document}\n";
            {
                std::ofstream out(pdir / (std::string(name) + ".tex"));
                out << tex;
            }
            auto r = proc::run({pdflatex, "-interaction=nonstopmode", "-halt-on-error", std::string(name) + ".tex"}, pdir.string(), "",
                               (pdir / (std::string(name) + ".out.txt")).string(), (pdir / (std::string(name) + ".out.txt")).string(),
                               &cancel_, 300);
            fs::path pdf = pdir / (std::string(name) + ".pdf");
            if (!r.started || r.exit_code != 0 || !fs::exists(pdf)) {
                log("Foto: il gruppo \"" + key.first + "\" (" + key.second + ") non si compila");
                continue;
            }
            // Un nome che dica alla ricognizione cosa contiene
            std::string slug;
            for (char c : key.first + "_" + key.second) {
                unsigned char u = static_cast<unsigned char>(c);
                slug += std::isalnum(u) ? char(std::tolower(u)) : '_';
            }
            fs::path named = pdir / (std::string(name) + "_" + slug.substr(0, 60) + ".pdf");
            fs::rename(pdf, named);
            json ids = json::array();
            for (const auto& [pid, path] : list) ids.push_back(pid);
            groups.push_back({{"pdf", named.string()}, {"source", key.first}, {"kind", key.second}, {"images", ids}});
        }
        write_json(groups_path, groups);
        log("Foto: " + std::to_string(groups.size()) + " documenti" +
            (unreadable ? " (" + std::to_string(unreadable) + " foto poco leggibili)" : ""));
    }
    paths = others;
    for (const auto& gr : groups) paths.push_back(str(gr, "pdf"));
    return true;
}

std::map<std::string, std::string> Demiurge::photo_notes() const {
    std::map<std::string, std::string> out;
    // Foto del materiale iniziale e di quello aggiunto con gli aggiornamenti
    std::vector<fs::path> lists = {fs::path(dir_) / "photos" / "groups.json"};
    std::error_code ec;
    if (fs::exists(fs::path(dir_) / "updates"))
        for (const auto& e : fs::directory_iterator(fs::path(dir_) / "updates", ec)) lists.push_back(e.path() / "foto" / "groups.json");
    for (const auto& list : lists) {
        auto groups = read_json(list);
        if (!groups) continue;
        for (const auto& g : *groups) {
            std::string kind = str(g, "kind");
            std::string what = kind == "indice" ? "indice del libro cartaceo" : kind == "esercizi" ? "pagine di esercizi"
                             : kind == "soluzioni" ? "soluzioni degli esercizi" : kind == "formulario" ? "formulari e riepiloghi"
                                                                                                       : kind;
            out[str(g, "pdf")] = "foto di carta raccolte in PDF: " + what + " di «" + str(g, "source") + "», " +
                                 std::to_string(g.value("images", json::array()).size()) + " foto";
        }
    }
    return out;
}

bool Demiurge::survey() {
    fs::path files_path = fs::path(dir_) / "files.json";
    if (auto saved = read_json(files_path)) {
        for (const auto& f : *saved) files_.emplace_back(f.at("id"), f.at("path"));
    } else {
        std::vector<std::string> paths;
        for (const auto& f : meta_.material_files)
            if (is_material(f)) paths.push_back(f);
        if (meta_.material_files.empty())
        for (const auto& e : fs::recursive_directory_iterator(meta_.material_dir, fs::directory_options::skip_permission_denied)) {
            if (!e.is_regular_file() || !is_material(e.path())) continue;
            fs::path rel = fs::relative(e.path(), meta_.material_dir);
            bool hidden = false;
            for (const auto& part : rel)
                if (!part.empty() && part.string()[0] == '.') hidden = true;
            if (!hidden) paths.push_back(e.path().string());
        }
        std::sort(paths.begin(), paths.end());
        if (!photos(paths, fs::path(dir_) / "photos", "")) return false;
        json arr = json::array();
        char id[16];
        for (size_t i = 0; i < paths.size(); ++i) {
            std::snprintf(id, sizeof id, "f%03zu", i + 1);
            files_.emplace_back(id, paths[i]);
            arr.push_back({{"id", id}, {"path", paths[i]}});
        }
        write_json(files_path, arr);
    }
    if (files_.empty()) {
        fail("Nessun file utilizzabile nella cartella (PDF, .tex, .md, .txt, foto)");
        return false;
    }
    std::vector<std::string> ids;
    for (const auto& f : files_) ids.push_back(f.first);
    return survey_files(ids, "");
}

bool Demiurge::survey_files(const std::vector<std::string>& ids, const std::string& prefix) {
    std::vector<std::pair<std::string, std::string>> list;
    for (const auto& id : ids)
        for (const auto& f : files_)
            if (f.first == id) list.push_back(f);
    bool any_pdf = std::any_of(list.begin(), list.end(), [](const auto& f) {
        std::string ext = fs::path(f.second).extension().string();
        for (auto& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
        return ext == ".pdf";
    });
    if (any_pdf) {
        std::string problem = pdf_render_problem();
        if (!problem.empty()) {
            fail(problem);
            return false;
        }
    }

    int batches = int((list.size() + kSurveyBatch - 1) / kSurveyBatch);
    set_phase(Phase::Survey, batches);
    std::vector<std::function<bool()>> jobs;
    auto notes = photo_notes();
    for (int b = 0; b < batches; ++b) {
        jobs.push_back([this, b, notes, list, prefix] {
            std::string files;
            for (size_t i = size_t(b) * kSurveyBatch; i < std::min(list.size(), size_t(b + 1) * kSurveyBatch); ++i) {
                auto note = notes.find(list[i].second);
                files += "- `" + list[i].first + "`: `" + list[i].second + "`" +
                         (note != notes.end() ? " (" + note->second + ")" : "") + "\n";
            }
            char tag[32];
            std::snprintf(tag, sizeof tag, "ricognizione_%02d", b + 1);
            return call(prefix + tag, "inventory", "inventory", vars({{"FILES", files}}), settings_.model_fast,
                        (fs::path(dir_) / "survey" / (prefix + tag + ".json")).string());
        });
    }
    if (!parallel(jobs)) return false;
    write_inventory();
    return true;
}

void Demiurge::write_inventory() {
    // Unione: ogni file deve comparire, anche se un sub-agente l'ha saltato.
    std::map<std::string, json> by_id;
    for (const auto& e : fs::directory_iterator(fs::path(dir_) / "survey"))
        if (auto j = read_json(e.path()))
            for (const auto& f : j->value("files", json::array())) by_id[str(f, "id")] = f;
    json inventory = json::array();
    for (const auto& [id, path] : files_) {
        json f = by_id.count(id) ? by_id[id]
                                 : json{{"id", id}, {"kind", "altro"}, {"title", fs::path(path).filename().string()},
                                        {"date", ""}, {"exam_type", ""}, {"pages", 0}, {"topics", json::array()},
                                        {"notes", "non classificato dalla ricognizione"}};
        f["path"] = path;
        inventory.push_back(f);
    }
    write_json(fs::path(dir_) / "inventory.json", inventory);
    log("Ricognizione: " + std::to_string(inventory.size()) + " file");
}

bool Demiurge::plan() {
    set_phase(Phase::Plan, 1);
    fs::path out = fs::path(dir_) / "plan.json";
    auto inventory = read_json(fs::path(dir_) / "inventory.json");
    if (!call("piano", "plan", "plan", vars({{"INVENTORY", inventory->dump(1)}}), settings_.model_think,
              out.string()))
        return false;
    progress();
    return true;
}

namespace {

// I task dell'orchestratore ripuliti (file sconosciuti, pagine oltre la fine), più quelli che servono a coprire ogni
// pagina di teoria e ogni file di esercizi o d'esame. role: i file da coprire (id -> ruolo).
json complete_tasks(const json& model_tasks, const std::map<std::string, std::string>& role,
                    const std::map<std::string, std::string>& solutions_of, const std::vector<std::string>& theory,
                    const std::function<int(const std::string&)>& pages_of, int* added) {
    std::map<std::string, std::vector<bool>> covered;
    std::set<std::string> ex_covered;
    json tasks = json::array();
    for (const auto& t : model_tasks) {
        json items = json::array();
        for (const auto& it : t.value("items", json::array())) {
            std::string id = str(it, "file");
            if (!role.count(id)) continue;
            bool paper = str(t, "kind") == "paper"; // pagine stampate del libro di carta, non del PDF dell'indice
            int pages = pages_of(id), from = std::max(1, num(it, "from")), to = num(it, "to");
            if (pages > 0 && !paper) to = std::min(to, pages);
            if (to < from) continue;
            items.push_back({{"file", id}, {"from", from}, {"to", to}});
            if (paper) {
                // niente da coprire nel PDF dell'indice
            } else if (str(t, "kind") == "pages") {
                auto& c = covered[id];
                if (int(c.size()) < to + 1) c.resize(size_t(to + 1), false);
                for (int p = from; p <= to; ++p) c[size_t(p)] = true;
            } else {
                ex_covered.insert(id);
            }
        }
        if (!items.empty()) tasks.push_back({{"kind", str(t, "kind")}, {"items", items}, {"focus", str(t, "focus")}});
    }
    for (const auto& id : theory) {
        int pages = pages_of(id);
        if (pages <= 0) pages = 40; // sconosciute: il sub-agente si ferma alla fine del file
        auto& c = covered[id];
        c.resize(size_t(std::max<int>(int(c.size()), pages + 1)), false);
        for (int p = 1; p <= pages;) {
            if (c[size_t(p)]) {
                ++p;
                continue;
            }
            int from = p;
            while (p <= pages && !c[size_t(p)] && p - from < kMaxPagesPerTask) ++p;
            tasks.push_back({{"kind", "pages"}, {"items", json::array({{{"file", id}, {"from", from}, {"to", p - 1}}})},
                             {"focus", "Pagine non assegnate dall'orchestratore."}});
            (*added)++;
        }
    }
    json group = json::array();
    int group_pages = 0;
    auto flush = [&] {
        if (group.empty()) return;
        tasks.push_back({{"kind", "exercises"}, {"items", group}, {"focus", "File non assegnati dall'orchestratore."}});
        group = json::array();
        group_pages = 0;
        (*added)++;
    };
    for (const auto& [id, r] : role) {
        if ((r != "esercizi" && r != "esame") || ex_covered.count(id)) continue;
        int pages = std::max(1, pages_of(id));
        if (group.size() >= kMaxExerciseFiles || group_pages + pages > kMaxExercisePages) flush();
        group.push_back({{"file", id}, {"from", 1}, {"to", pages}});
        group_pages += pages;
        for (const auto& [sid, of] : solutions_of)
            if (of == id && !ex_covered.count(sid)) {
                group.push_back({{"file", sid}, {"from", 1}, {"to", std::max(1, pages_of(sid))}});
                group_pages += pages_of(sid);
            }
    }
    flush();
    return tasks;
}

} // namespace

bool Demiurge::program() {
    set_phase(Phase::Program, 1);
    json inventory = *read_json(fs::path(dir_) / "inventory.json");
    json plan = *read_json(fs::path(dir_) / "plan.json");
    std::map<std::string, json> inv;
    for (const auto& f : inventory) inv[str(f, "id")] = f;

    // Libreria inclusa, con ciò che serve all'orchestratore per distribuire il lavoro.
    json lib = {{"theory_order", plan.value("theory_order", json::array())}, {"files", json::array()}};
    for (const auto& p : plan.value("files", json::array())) {
        if (!str(p, "exclude_reason").empty() || !str(p, "duplicate_of").empty()) continue;
        const json& f = inv[str(p, "id")];
        lib["files"].push_back({{"id", str(p, "id")}, {"role", str(p, "role")}, {"title", str(f, "title")},
                                {"kind", str(f, "kind")}, {"pages", num(f, "pages")}, {"path", str(f, "path")},
                                {"solutions_of", str(p, "solutions_of")}, {"notes", str(f, "notes")}});
    }
    fs::path out = fs::path(dir_) / "program.json";
    if (!call("programma", "program", "program", vars({{"PLAN", lib.dump(1)}}), settings_.model_think,
              out.string()))
        return false;
    progress();

    // Verifica della distribuzione: ogni pagina di teoria e ogni file di esercizi deve essere coperto.
    fs::path tasks_path = fs::path(dir_) / "tasks.json";
    if (fs::exists(tasks_path)) return true;
    json prog = *read_json(out);
    std::map<std::string, std::string> role;
    std::map<std::string, std::string> solutions_of;
    for (const auto& f : lib["files"]) {
        role[str(f, "id")] = str(f, "role");
        if (!str(f, "solutions_of").empty()) solutions_of[str(f, "id")] = str(f, "solutions_of");
    }
    std::vector<std::string> theory;
    for (const auto& j : lib["theory_order"]) {
        std::string id = j.is_string() ? j.get<std::string>() : "";
        // L'indice di un libro di carta non è teoria da leggere pagina per pagina: lo coprono i task "paper"
        if (role.count(id) && role[id] != "teoria_cartacea" && std::find(theory.begin(), theory.end(), id) == theory.end())
            theory.push_back(id);
    }
    for (const auto& [id, r] : role)
        if (r == "teoria" && std::find(theory.begin(), theory.end(), id) == theory.end()) theory.push_back(id);

    auto pages_of = [&](const std::string& id) { return num(inv[id], "pages"); };
    int added = 0;
    json tasks = complete_tasks(prog.value("tasks", json::array()), role, solutions_of, theory, pages_of, &added);
    char id[16];
    for (size_t i = 0; i < tasks.size(); ++i) {
        std::snprintf(id, sizeof id, "k%03zu", i + 1);
        tasks[i]["id"] = id;
    }
    write_json(tasks_path, tasks);
    log("Programma: " + std::to_string(prog.value("topics", json::array()).size()) + " argomenti, " +
        std::to_string(prog.value("capabilities", json::array()).size()) + " capacità, " +
        std::to_string(tasks.size()) + " lavori per i sub-agenti" +
        (added ? " (" + std::to_string(added) + " aggiunti per coprire tutto)" : ""));
    return true;
}

bool Demiurge::index() {
    json tasks = *read_json(fs::path(dir_) / "tasks.json");
    json prog = *read_json(fs::path(dir_) / "program.json");
    json inventory = *read_json(fs::path(dir_) / "inventory.json");
    std::map<std::string, std::string> path_of;
    for (const auto& f : inventory) path_of[str(f, "id")] = str(f, "path");

    std::string topics, caps;
    for (const auto& t : prog.value("topics", json::array())) topics += "- `" + str(t, "id") + "`: " + str(t, "title") + "\n";
    for (const auto& c : prog.value("capabilities", json::array()))
        caps += "- `" + str(c, "id") + "` (" + str(c, "topic") + "): " + str(c, "text") + "\n";

    set_phase(Phase::Index, int(tasks.size()));
    std::vector<std::function<bool()>> jobs;
    for (const auto& t : tasks) {
        jobs.push_back([this, t, topics, caps, path_of]() mutable {
            std::string items;
            for (const auto& it : t["items"])
                items += "- file `" + str(it, "file") + "` (`" + path_of[str(it, "file")] + "`): pagine " +
                         std::to_string(num(it, "from")) + "-" + std::to_string(num(it, "to")) + "\n";
            bool paper = str(t, "kind") == "paper";
            bool pages = str(t, "kind") == "pages" || paper;
            if (paper) { // le pagine sono quelle stampate sul libro
                items.clear();
                for (const auto& it : t["items"])
                    items += "- indice nel file `" + str(it, "file") + "` (`" + path_of[str(it, "file")] + "`): pagine stampate " +
                             std::to_string(num(it, "from")) + "-" + std::to_string(num(it, "to")) + " del libro\n";
            }
            std::string tag = (paper ? "libro_" : pages ? "pagine_" : "esercizi_") + str(t, "id");
            return call(tag, paper ? "paper_pages" : pages ? "pages" : "exercises", pages ? "pages" : "exercises",
                        vars({{"ITEMS", items}, {"FOCUS", str(t, "focus")}, {"TOPICS", topics}, {"CAPABILITIES", caps}}),
                        settings_.model_bulk, (fs::path(dir_) / "index" / (str(t, "id") + ".json")).string());
        });
    }
    return parallel(jobs);
}

bool Demiurge::collect() {
    fs::path out = fs::path(dir_) / "items.json";
    json items = read_json(out).value_or(json::array());
    std::map<std::tuple<std::string, int, std::string>, size_t> known; // già raccolti -> posizione
    int last = 0;
    for (size_t i = 0; i < items.size(); ++i) {
        known[{str(items[i], "file"), num(items[i], "page"), str(items[i], "label")}] = i;
        last = std::max(last, std::atoi(str(items[i], "id").c_str() + 1));
    }
    json fresh = json::array();
    int dropped = 0, solved = 0;
    std::set<std::tuple<std::string, int, std::string>> seen;
    for (const auto& e : fs::directory_iterator(fs::path(dir_) / "index")) {
        auto j = read_json(e.path());
        if (!j) continue;
        for (const auto& x : j->value("items", json::array())) {
            if (!x.value("in_scope", true)) {
                dropped++;
                continue;
            }
            std::tuple<std::string, int, std::string> key{str(x, "file"), num(x, "page"), str(x, "label")};
            if (auto k = known.find(key); k != known.end()) {
                // Soluzione arrivata con il materiale aggiunto: l'esercizio la prende, con lo stesso id
                json& old = items[k->second];
                if (str(old, "solution_file").empty() && !str(x, "solution_file").empty() && num(x, "solution_page") > 0) {
                    for (const char* f : {"solution_file", "solution_page", "solution_end_page"})
                        if (x.contains(f)) old[f] = x[f];
                    solved++;
                }
                continue;
            }
            if (!seen.insert(key).second) continue;
            fresh.push_back(x);
        }
    }
    if (fresh.empty() && solved == 0 && fs::exists(out)) return true;
    std::sort(fresh.begin(), fresh.end(), [](const json& a, const json& b) {
        return std::make_tuple(str(a, "file"), num(a, "page"), str(a, "label")) < std::make_tuple(str(b, "file"), num(b, "page"), str(b, "label"));
    });
    char id[16];
    for (auto& x : fresh) {
        std::snprintf(id, sizeof id, "e%04d", ++last);
        x["id"] = id;
        items.push_back(x);
    }
    write_json(out, items);
    log("Cernita: " + std::to_string(fresh.size()) + " esercizi e quesiti in scope" + (known.empty() ? "" : " nuovi") + ", " +
        std::to_string(dropped) + " esclusi" + (solved ? ", " + std::to_string(solved) + " soluzioni trovate per esercizi già raccolti" : ""));
    return true;
}

bool Demiurge::transcribe(const std::set<std::string>* only, const std::string& prefix) {
    json all = *read_json(fs::path(dir_) / "items.json"), items = json::array();
    for (const auto& x : all)
        if (!only || only->count(str(x, "id"))) items.push_back(x);
    json inventory = *read_json(fs::path(dir_) / "inventory.json");
    std::map<std::string, std::string> path_of;
    for (const auto& f : inventory) path_of[str(f, "id")] = str(f, "path");
    constexpr size_t kBatch = 6;
    size_t batches = (items.size() + kBatch - 1) / kBatch;
    set_phase(Phase::Transcribe, int(batches));
    std::vector<std::function<bool()>> jobs;
    for (size_t b = 0; b < batches; ++b) {
        std::vector<std::pair<std::string, std::string>> lines; // id, riga dell'elenco
        for (size_t i = b * kBatch; i < std::min(items.size(), (b + 1) * kBatch); ++i) {
            const json& x = items[i];
            std::string line = "- `" + str(x, "id") + "` (" + str(x, "label") + "): testo in `" + path_of[str(x, "file")] +
                               "`, pagine " + std::to_string(num(x, "page")) + "-" +
                               std::to_string(std::max(num(x, "page"), num(x, "end_page")));
            if (!str(x, "solution_file").empty() && num(x, "solution_page") > 0)
                line += "; soluzione in `" + path_of[str(x, "solution_file")] + "` da pagina " + std::to_string(num(x, "solution_page")) +
                        (num(x, "solution_end_page") > 0 ? " a " + std::to_string(num(x, "solution_end_page")) : "");
            else
                line += "; nessuna soluzione nel materiale";
            lines.emplace_back(str(x, "id"), line + ". Sintesi: " + str(x, "statement") + "\n");
        }
        char tag[32];
        std::snprintf(tag, sizeof tag, "trascrizione_%03zu", b + 1);
        jobs.push_back([this, lines, tag = prefix + tag] {
            fs::path dir = fs::path(dir_) / "transcribe";
            auto ask = [&](const std::string& t, const std::vector<std::pair<std::string, std::string>>& which) {
                std::string list;
                for (const auto& [id, line] : which) list += line;
                return call(t, "transcribe", "transcribe", vars({{"ITEMS", list}}), settings_.model_bulk, (dir / (t + ".json")).string());
            };
            // Quelli che il sub-agente non ha restituito (o ha restituito senza parti), contando anche una seconda passata
            auto missing = [&] {
                std::set<std::string> done;
                for (const char* suffix : {"", "_mancanti"})
                    if (auto j = read_json(dir / (tag + suffix + ".json")))
                        for (const auto& t : j->value("items", json::array()))
                            if (!t.value("parts", json::array()).empty()) done.insert(str(t, "id"));
                std::vector<std::pair<std::string, std::string>> out;
                for (const auto& l : lines)
                    if (!done.count(l.first)) out.push_back(l);
                return out;
            };
            if (!ask(tag, lines)) return false;
            // Un lotto può tornare incompleto senza errori: i mancanti si chiedono di nuovo, da soli, una volta
            auto miss = missing();
            if (miss.empty()) return true;
            std::string ids;
            for (const auto& m : miss) ids += (ids.empty() ? "" : ", ") + m.first;
            log(tag + ": mancano " + ids + ", li richiedo");
            if (!ask(tag + "_mancanti", miss)) return false;
            miss = missing();
            if (miss.empty()) return true;
            ids.clear();
            for (const auto& m : miss) ids += (ids.empty() ? "" : ", ") + m.first;
            log("ATTENZIONE: " + tag + ": " + ids + " non trascritti, si faranno sul PDF originale");
            return true;
        });
    }
    return parallel(jobs);
}

bool Demiurge::shape(const std::string& prefix) {
    if (!meta_.quick) return true;
    // La plasmatura è per la sola teoria: se il materiale ha esercizi in scope si usano quelli
    if (!read_json(fs::path(dir_) / "items.json").value_or(json::array()).empty()) return true;
    fs::path sdir = fs::path(dir_) / "shape", units_path = sdir / "units.json";
    std::vector<json> all = theory_pages(dir_);
    // Blocchi nuovi solo per le pagine non ancora plasmate (la teoria aggiunta dopo): gli altri restano
    json units = read_json(units_path).value_or(json::array());
    std::set<std::pair<std::string, int>> shaped;
    for (const auto& u : units)
        for (const auto& p : u.value("pages", json::array())) shaped.insert({str(p, "file"), num(p, "page")});
    std::vector<json> fresh;
    for (const auto& p : all)
        if (!shaped.count({str(p, "file"), num(p, "page")})) fresh.push_back(p);
    if (!fresh.empty()) {
        char id[48];
        // Ogni file a sé: i libri di carta in blocchi più grandi, una sezione dopo l'altra
        for (size_t a = 0; a < fresh.size();) {
            size_t b = a;
            while (b < fresh.size() && str(fresh[b], "file") == str(fresh[a], "file")) ++b;
            std::vector<std::pair<std::string, std::string>> keys;
            for (size_t i = a; i < b; ++i) keys.emplace_back(str(fresh[i], "file"), str(fresh[i], "topic"));
            for (const auto& group : shape_units(keys, fresh[a].value("paper", false) ? kShapePaperPages : kShapePages)) {
                json pages = json::array();
                for (int i : group) pages.push_back(fresh[a + size_t(i)]);
                std::snprintf(id, sizeof id, "%su%03zu", prefix.c_str(), units.size() + 1);
                units.push_back({{"id", id}, {"pages", pages}});
            }
            a = b;
        }
        write_json(units_path, units);
    }
    if (units.empty()) return true;

    json inventory = *read_json(fs::path(dir_) / "inventory.json");
    json prog = *read_json(fs::path(dir_) / "program.json");
    std::map<std::string, std::string> path_of, title_of;
    for (const auto& f : inventory) path_of[str(f, "id")] = str(f, "path");
    std::string topics, caps;
    for (const auto& t : prog.value("topics", json::array())) {
        topics += "- `" + str(t, "id") + "`: " + str(t, "title") + "\n";
        title_of[str(t, "id")] = str(t, "title");
    }
    for (const auto& c : prog.value("capabilities", json::array()))
        caps += "- `" + str(c, "id") + "` (" + str(c, "topic") + "): " + str(c, "text") + "\n";
    // Posizione di ogni pagina nella lettura: cosa lo studente ha già letto quando arrivano gli esercizi di un blocco
    std::map<std::pair<std::string, int>, size_t> pos;
    for (size_t i = 0; i < all.size(); ++i) pos[{str(all[i], "file"), num(all[i], "page")}] = i;

    set_phase(Phase::Shape, int(units.size()));
    log(agent_name(true) + " plasma esercizi e domande su " + std::to_string(all.size()) + " pagine di teoria, in " +
        std::to_string(units.size()) + " blocchi");
    // I dati che il prompt vuole per un gruppo di pagine del blocco; note: in coda alle pagine (la seconda passata)
    auto unit_vars = [&](const json& pages, const std::string& note) {
        std::string file = str(pages[0], "file");
        int lo = 1 << 20, hi = 0;
        double minutes = 0;
        size_t first = all.size();
        std::string pages_txt;
        for (const auto& p : pages) {
            int n = num(p, "page");
            lo = std::min(lo, n), hi = std::max(hi, n);
            minutes += p.value("est_minutes", 5.0);
            if (auto it = pos.find({file, n}); it != pos.end()) first = std::min(first, it->second);
            std::string pc;
            for (const auto& c : p.value("capabilities", json::array())) pc += (pc.empty() ? "" : ", ") + c.get<std::string>();
            pages_txt += "- pagina " + std::to_string(n) + ": argomento `" + str(p, "topic") + "` (" + title_of[str(p, "topic")] +
                         "); capacità " + (pc.empty() ? "nessuna" : pc) + "; " + str(p, "summary") + "\n";
        }
        pages_txt += note;
        std::string before;
        std::set<std::string> listed;
        for (size_t i = 0; i < std::min(first, all.size()); ++i)
            if (listed.insert(str(all[i], "topic")).second)
                before += "- `" + str(all[i], "topic") + "` " + title_of[str(all[i], "topic")] + "\n";
        if (before.empty()) before = "Niente: questo è l'inizio della teoria.\n";
        int npages = int(pages.size());
        int parts = std::clamp(int(std::lround(minutes / 3.0)), 2 * npages, 4 * npages);
        int exercises = std::max(note.empty() ? 2 : 1, int(std::lround(parts / 3.0)));
        bool paper = pages[0].value("paper", false);
        std::string items = paper ? "- libro di carta, file `" + file + "` (foto del suo indice: `" + path_of[file] + "`): pagine stampate " +
                                        std::to_string(lo) + "-" + std::to_string(hi) + "\n"
                                  : "- file `" + file + "` (`" + path_of[file] + "`): pagine " + std::to_string(lo) + "-" +
                                        std::to_string(hi) + "\n";
        std::string read =
            paper ? "Queste pagine sono di un **libro di carta**: lo studente le legge sul libro, tu non le hai. Hai le foto del suo "
                    "indice (leggile con Read, parametro `pages`) e, qui sotto, la sezione di ogni pagina stampata. Scrivi gli esercizi "
                    "sul contenuto di quelle sezioni come lo tratta un corso di questa materia: definizioni, enunciati, ipotesi, "
                    "passaggi ed esempi classici della sezione. Se nel materiale ci sono schede, prove o formulari, prendine notazione "
                    "e stile. Le spiegazioni rimandano a sezione e pagine stampate (\"§2.2, pp. 34-36\"): non citare equazioni, figure "
                    "o esempi del libro, che non conosci, e non dare per certo un passaggio che il libro potrebbe fare diversamente."
                  : "Leggile tutte con Read (parametro `pages`): testo, formule, figure, esempi svolti, note a margine. Se ti serve la "
                    "notazione introdotta prima, puoi leggere qualche pagina precedente dello stesso file. Non leggere altro.";
        return vars({{"ITEMS", items}, {"READ", read}, {"PAGES", pages_txt}, {"BEFORE", before}, {"TOPICS", topics},
                     {"CAPABILITIES", caps}, {"N_PARTS", std::to_string(parts)}, {"N_EXERCISES", std::to_string(exercises)}});
    };
    // Stesura e revisione di name (il blocco o la sua seconda passata); paper: pagine di un libro di carta
    auto plasma = [&](const std::string& name, std::vector<std::pair<std::string, std::string>> v, bool paper) {
        fs::path written = sdir / (name + ".json"), reviewed = sdir / (name + "_rev.json");
        if (!call("plasma_" + name, "shape", "shape", v, settings_.model_think, written.string())) return false;
        // Il revisore risolve tutto da capo: un vero/falso con la risposta sbagliata costerebbe cuori allo studente
        json x = *read_json(written);
        v.push_back({"EXERCISES", json{{"exercises", x.value("exercises", json::array())}}.dump(1)});
        // Il revisore di un libro di carta non ha le pagine nemmeno lui: controlla sul contenuto delle sezioni
        for (auto& [k, val] : v)
            if (k == "READ" && paper)
                val = "Queste pagine sono di un **libro di carta**: non le hai, hai solo le foto del suo indice (leggile con Read) "
                      "e la sezione di ogni pagina stampata qui sotto. Controlla ogni domanda sul contenuto di quelle sezioni come lo "
                      "tratta un corso di questa materia, e togli ogni riferimento a equazioni, figure o esempi del libro: le "
                      "spiegazioni rimandano solo a sezione e pagine stampate.";
            else if (k == "READ")
                val = "Leggile con Read (parametro `pages`). Se ti serve la notazione introdotta prima, puoi leggere qualche "
                      "pagina precedente dello stesso file. Non leggere altro.";
        if (!call("revisione_" + name, "shape_review", "shape", v, settings_.model_bulk, reviewed.string())) return false;
        std::string notes = str(*read_json(reviewed), "notes");
        if (!notes.empty()) log("Revisione " + name + ": " + clip(notes, 160));
        return true;
    };
    // Le pagine del blocco senza un esercizio che le copra e le capacità delle sue pagine che nessun esercizio allena
    auto uncovered = [&](const json& u, std::set<std::string>* caps_left) {
        std::string uid = str(u, "id"), file = str(u["pages"][0], "file");
        std::vector<std::pair<int, int>> spans;
        std::set<std::string> trained;
        for (const std::string& name : {uid, uid + "_mancanti"}) {
            auto j = read_json(sdir / (name + "_rev.json"));
            if (!j) j = read_json(sdir / (name + ".json"));
            if (!j) continue;
            for (const auto& x : j->value("exercises", json::array())) {
                if (x.value("parts", json::array()).empty()) continue;
                // Un esercizio su un altro file vale per tutto il blocco (come in load_crafted)
                if (str(x, "file") != file) spans.push_back({0, 1 << 20});
                else spans.push_back({num(x, "from"), std::max(num(x, "from"), num(x, "to"))});
                for (const auto& c : x.value("capabilities", json::array()))
                    if (c.is_string()) trained.insert(c.get<std::string>());
            }
        }
        json pages = json::array();
        caps_left->clear();
        for (const auto& p : u["pages"]) {
            int n = num(p, "page");
            bool covered = std::any_of(spans.begin(), spans.end(), [&](const auto& s) { return s.first <= n && n <= s.second; });
            bool caps_ok = true;
            for (const auto& c : p.value("capabilities", json::array()))
                if (c.is_string() && !trained.count(c.get<std::string>())) caps_left->insert(c.get<std::string>()), caps_ok = false;
            if (!covered || !caps_ok) pages.push_back(p);
        }
        return pages;
    };
    std::vector<std::function<bool()>> jobs;
    for (const auto& u : units) {
        jobs.push_back([&, u] {
            std::string uid = str(u, "id");
            bool paper = u["pages"][0].value("paper", false);
            if (!plasma(uid, unit_vars(u["pages"], ""), paper)) return false;
            // Una stesura può lasciare pagine o capacità scoperte senza errori: si plasma di nuovo solo quello, una volta
            std::set<std::string> caps_left;
            json left = uncovered(u, &caps_left);
            if (left.empty()) return true;
            std::string what;
            for (const auto& p : left) what += (what.empty() ? "pagine " : ", ") + std::to_string(num(p, "page"));
            for (const auto& c : caps_left) what += (what.empty() ? "" : ", ") + c;
            log("plasma_" + uid + ": scoperte " + what + ", le rifaccio");
            std::string note = "\nNella prima stesura queste pagine sono rimaste scoperte" +
                               std::string(caps_left.empty() ? "" : " (capacità non allenate: ");
            for (auto it = caps_left.begin(); it != caps_left.end(); ++it) note += (it == caps_left.begin() ? "" : ", ") + *it;
            note += std::string(caps_left.empty() ? "" : ")") + ": scrivi esercizi solo su queste, senza ripetere quelli già fatti.\n";
            if (!plasma(uid + "_mancanti", unit_vars(left, note), paper)) return false;
            left = uncovered(u, &caps_left);
            if (left.empty()) return true;
            what.clear();
            for (const auto& p : left) what += (what.empty() ? "pagine " : ", ") + std::to_string(num(p, "page"));
            for (const auto& c : caps_left) what += (what.empty() ? "" : ", ") + c;
            log("ATTENZIONE: plasma_" + uid + ": restano scoperte " + what);
            return true;
        });
    }
    if (!parallel(jobs)) return false;
    json crafted = load_crafted(dir_);
    size_t nparts = 0;
    for (const auto& x : crafted) nparts += x.value("parts", json::array()).size();
    log("Plasmatura: " + std::to_string(crafted.size()) + " esercizi, " + std::to_string(nparts) + " domande");
    return true;
}

bool Demiurge::verify() {
    set_phase(Phase::Verify, 1);
    json prog = *read_json(fs::path(dir_) / "program.json");
    json items = *read_json(fs::path(dir_) / "items.json");
    std::map<std::string, std::pair<int, int>> cov; // capacità -> (pagine, esercizi)
    std::map<std::string, int> topic_pages;
    int pages = 0, unknown_topics = 0;
    std::set<std::string> topic_ids;
    for (const auto& t : prog.value("topics", json::array())) topic_ids.insert(str(t, "id"));
    for (const auto& c : prog.value("capabilities", json::array())) cov[str(c, "id")];
    for (const auto& e : fs::directory_iterator(fs::path(dir_) / "index")) {
        auto j = read_json(e.path());
        if (!j) continue;
        for (const auto& p : j->value("pages", json::array())) {
            if (str(p, "kind") != "contenuto") continue;
            pages++;
            topic_pages[str(p, "topic")]++;
            if (!topic_ids.count(str(p, "topic"))) unknown_topics++;
            for (const auto& c : p.value("capabilities", json::array())) cov[c.get<std::string>()].first++;
        }
    }
    std::string list;
    for (const auto& x : items) {
        std::string caps;
        for (const auto& c : x.value("capabilities", json::array())) caps += (caps.empty() ? "" : ",") + c.get<std::string>();
        list += "- `" + str(x, "id") + "` " + (str(x, "kind") == "quesito_esame" ? "esame" : "esercizio") + " [" + caps + "] d" +
                std::to_string(num(x, "difficulty")) + " " + std::to_string(num(x, "est_minutes")) + "' " + str(x, "statement") + "\n";
        for (const auto& c : x.value("capabilities", json::array())) cov[c.get<std::string>()].second++;
    }
    json crafted = load_crafted(dir_);
    for (const auto& x : crafted) {
        std::string caps;
        for (const auto& c : x.value("capabilities", json::array())) caps += (caps.empty() ? "" : ",") + c.get<std::string>();
        list += "- `" + str(x, "id") + "` esercizio plasmato (" + str(x, "kind") + ", " +
                std::to_string(x.value("parts", json::array()).size()) + " domande) [" + caps + "] d" + std::to_string(num(x, "difficulty")) +
                " " + std::to_string(num(x, "est_minutes")) + "' " + str(x, "label") + "\n";
        for (const auto& c : x.value("capabilities", json::array())) cov[c.get<std::string>()].second++;
    }
    json summary = {{"pagine_di_teoria", pages}, {"esercizi_e_quesiti_in_scope", items.size() + crafted.size()},
                    {"pagine_con_argomento_sconosciuto", unknown_topics}, {"capacita", json::array()},
                    {"pagine_per_argomento", topic_pages}};
    for (const auto& c : prog.value("capabilities", json::array())) {
        auto [p, x] = cov[str(c, "id")];
        summary["capacita"].push_back({{"id", str(c, "id")}, {"testo", str(c, "text")}, {"pagine", p}, {"esercizi", x}});
    }
    // L'esame (tipo, data, voto obiettivo) decide cosa conta e quanto ampio fare il set essenziale
    std::string exam;
    if (!meta_.exam_type.empty()) exam += "- tipo: " + meta_.exam_type + "\n";
    if (!meta_.exam_date.empty()) {
        exam += "- data: " + meta_.exam_date;
        int y, m, d;
        if (std::sscanf(meta_.exam_date.c_str(), "%d-%d-%d", &y, &m, &d) == 3) {
            std::tm tm{};
            tm.tm_year = y - 1900, tm.tm_mon = m - 1, tm.tm_mday = d, tm.tm_hour = 12;
            int days = int(std::ceil(std::difftime(std::mktime(&tm), std::time(nullptr)) / 86400.0));
            if (days >= 0) exam += " (tra " + std::to_string(days) + " giorni)";
        }
        exam += "\n";
    }
    if (meta_.cfu > 0) exam += "- CFU: " + std::to_string(meta_.cfu) + "\n";
    if (meta_.target_grade > 0) exam += "- voto obiettivo: " + std::to_string(meta_.target_grade) + "\n";
    if (exam.empty()) exam = "Non indicato (niente tipo, data o voto obiettivo).\n";
    std::string goal = "Valuta il world come se dovessi preparare tu l'esame:";
    std::string gap_rules =
        "Conta anche lo **stile**: se per una capacità che esce all'esame ci sono solo esercizi da libro, molto diversi da come "
        "la chiede il professore, è una lacuna (proposta: esercizi in stile esame che fondono quelli del libro con le prove). Lo "
        "scopo è superare l'esame del professore, non saper fare gli esercizi del libro.";
    exam = "## L'esame\n\n" + exam +
           "Tienine conto in tutte e tre le decisioni. Il tipo d'esame dice cosa conta: allo scritto gli esercizi in stile prova, "
           "all'orale definizioni, enunciati e dimostrazioni. I giorni che restano e il voto obiettivo dicono quanto ampio fare il "
           "set essenziale e cosa consigliare nel report: con poco tempo un set più snello e mirato a ciò che esce di più, con un "
           "voto alto più copertura degli argomenti meno frequenti.\n";
    if (meta_.quick) {
        goal = "Valuta la partita rapida come se dovessi padroneggiare tu, a fondo, proprio questo materiale (non il corso da cui viene):";
        gap_rules = "Le lacune sono solo ciò che questo materiale tratta e non allena abbastanza: ciò che non tratta è fuori dalla "
                    "partita, non una lacuna.";
        exam = "## Niente esame\n\nÈ una partita rapida: non c'è un esame, e non mancano dati. Nel report non parlare di esami, "
               "date, voti o tipo di prova, e non dire che non li conosci. Descrivi il materiale per quello che è (un pezzo di "
               "studio, non un corso intero), dove è più forte, cosa manca al suo interno e come affrontare questa partita "
               "rapida. Il set essenziale è ciò che serve per padroneggiare questo materiale. Se tra i file ci sono prove "
               "d'esame, usale solo come indizio di come si usa questa teoria.\n";
        if (!crafted.empty())
            exam += "\nGli esercizi segnati come *plasmati* li hai scritti tu, su misura per le pagine di teoria, perché il "
                    "materiale era solo teoria: nel report dillo con le tue parole, da Enigmista.\n";
    }
    if (!call("verifica", "verify", "verify",
              vars({{"SUMMARY", summary.dump(1)}, {"ITEMS", list}, {"EXAM", exam}, {"VERIFY_GOAL", goal}, {"GAP_RULES", gap_rules}}),
              settings_.model_think,
              (fs::path(dir_) / "verify.json").string()))
        return false;
    progress();
    return true;
}

namespace {

} // namespace

bool write_latex_blocks(const fs::path& dir, const std::string& name, const std::vector<std::string>& blocks) {
    std::string tex = "\\documentclass[multi=blk,varwidth=15cm,border=12pt]{standalone}\n"
                      "\\usepackage[utf8]{inputenc}\n\\usepackage[T1]{fontenc}\n"
                      "\\usepackage{amsmath,amssymb,enumitem}\n\\newenvironment{blk}{}{}\n\\begin{document}\n";
    for (const auto& b : blocks) tex += "\\begin{blk}\n" + b + "\n\\end{blk}\n";
    tex += "\\end{document}\n";
    std::ofstream out(dir / (name + ".tex"), std::ios::binary);
    out << tex;
    return bool(out);
}


void Demiurge::write_items(json& exercises, const std::map<std::string, json>& tr) {
    fs::path dir = fs::path(world_dir_) / "items";
    std::error_code ec;
    fs::create_directories(dir, ec);
    std::vector<std::string> qblocks, sblocks;
    std::string author = meta_.quick ? "dall'Enigmista" : "dal Demiurgo";
    for (auto& ex : exercises) {
        auto it = tr.find(str(ex, "id"));
        if (it == tr.end()) continue;
        const json& t = it->second;
        json parts = t.value("parts", json::array());
        if (parts.empty()) continue;
        json ui = {{"intro", -1}, {"parts", json::array()}};
        std::string intro = str(t, "intro_tex");
        if (!intro.empty()) {
            ui["intro"] = int(qblocks.size());
            qblocks.push_back(intro);
        }
        for (const auto& p : parts) {
            bool vf = str(p, "type") == "vf";
            bool answer = p.value("answer", false);
            json part = {{"type", vf ? "vf" : "open"}, {"answer", answer}, {"q", int(qblocks.size())}, {"s", int(sblocks.size())},
                         {"generated", p.value("solution_generated", false)}};
            qblocks.push_back(str(p, "text_tex"));
            std::string sol;
            if (p.value("solution_generated", false))
                sol += "\\textit{Soluzione scritta " + author + " (AGGIUNTO): non era nel materiale.}\\par\\medskip\n";
            // La soluzione (1:1 se è del materiale), gli errori del testo segnalati a parte, poi l'idea chiave
            if (vf) sol += std::string("\\textbf{Risposta: ") + (answer ? "vero" : "falso") + ".}\\par\\smallskip\n";
            sol += str(p, "solution_tex");
            if (!str(p, "errata_tex").empty()) sol += "\n\\errata{" + str(p, "errata_tex") + "}";
            sol += "\n\\par\\medskip\\textit{In breve:} " + str(p, "explanation_tex");
            sblocks.push_back(sol);
            ui["parts"].push_back(part);
        }
        const json& fig = t.value("figure", json::object());
        if (fig.value("has", false) && fig.value("page", 0) > 0)
            ui["figure"] = {{"page", fig.value("page", 0)}, {"bbox", fig.value("bbox", json::array())},
                            {"description", str(fig, "description")}};
        ui["faithful"] = true; // soluzioni trascritte 1:1 (con gli errori segnalati a parte)
        ex["ui"] = ui;
    }
    if (qblocks.empty()) return;
    if (!write_latex_blocks(dir, "testi", qblocks) || !write_latex_blocks(dir, "soluzioni", sblocks)) {
        // Senza le trascrizioni gli esercizi restano giocabili sul PDF originale
        for (auto& ex : exercises) ex.erase("ui");
        log("Le trascrizioni non si scrivono: gli esercizi si faranno sul PDF originale");
    }
}

bool Demiurge::assemble() {
    set_phase(Phase::Assemble, 1);
    json inventory = *read_json(fs::path(dir_) / "inventory.json");
    json plan = *read_json(fs::path(dir_) / "plan.json");
    json prog = *read_json(fs::path(dir_) / "program.json");
    json verify = read_json(fs::path(dir_) / "verify.json").value_or(json::object());
    json items = read_json(fs::path(dir_) / "items.json").value_or(json::array());
    std::map<std::string, json> inv;
    for (const auto& f : inventory) inv[str(f, "id")] = f;
    // Trascrizioni dei sub-agenti, per id
    std::map<std::string, json> transcriptions;
    if (fs::exists(fs::path(dir_) / "transcribe"))
        for (const auto& e : fs::directory_iterator(fs::path(dir_) / "transcribe"))
            if (auto j = read_json(e.path()))
                for (const auto& t : j->value("items", json::array())) transcriptions[str(t, "id")] = t;
    std::set<std::string> core;
    for (const auto& c : verify.value("core", json::array()))
        if (c.is_string()) core.insert(c.get<std::string>());
    // File che contengono almeno un esercizio o una soluzione in scope
    std::set<std::string> referenced;
    for (const auto& x : items) {
        referenced.insert(str(x, "file"));
        if (!str(x, "solution_file").empty()) referenced.insert(str(x, "solution_file"));
    }

    // Libreria: copia ordinata, gli originali restano dove sono.
    fs::path lib_root = fs::path(world_dir_) / "library";
    std::map<std::string, std::string> lib_path; // id -> "library/..."
    std::set<std::string> used;
    json library = json::array();
    int copied = 0, excluded = 0;
    for (const auto& p : plan.value("files", json::array())) {
        std::string id = str(p, "id");
        if (!inv.count(id)) continue;
        fs::path original = str(inv[id], "path");
        std::string reason = str(p, "exclude_reason");
        if (reason.empty() && !str(p, "duplicate_of").empty()) reason = "duplicato di " + str(p, "duplicate_of");
        std::string role = str(p, "role");
        if (reason.empty() && (role == "esercizi" || role == "esame" || role == "soluzioni") && !referenced.count(id))
            reason = "fuori scope: nessun esercizio o quesito sugli argomenti " + std::string(meta_.quick ? "caricati" : "del corso");
        json entry = {{"id", id},
                      {"original", original.string().rfind(dir_, 0) == 0 ? "aggiunto/" + original.filename().string()
                                                                         : fs::relative(original, meta_.material_dir).generic_string()},
                      {"title", str(inv[id], "title")},
                      {"label", str(inv[id], "label")},
                      {"kind", str(inv[id], "kind")},
                      {"role", str(p, "role")}};
        if (!reason.empty()) {
            entry["excluded"] = true;
            entry["reason"] = reason;
            library.push_back(entry);
            excluded++;
            continue;
        }
        std::string rel = sanitize_rel(str(p, "library_path"));
        std::string ext = lower(original.extension().string());
        if (rel.empty()) rel = "altro/" + sanitize_rel(original.filename().string());
        if (lower(fs::path(rel).extension().string()) != ext) rel += ext;
        std::string unique = rel;
        for (int n = 2; used.count(unique); ++n)
            unique = (fs::path(rel).parent_path() / (fs::path(rel).stem().string() + "_" + std::to_string(n) + ext)).generic_string();
        used.insert(unique);
        fs::path dest = lib_root / unique;
        fs::create_directories(dest.parent_path());
        fs::copy_file(original, dest, fs::copy_options::overwrite_existing);
        copied++;
        lib_path[id] = "library/" + unique;
        entry["path"] = lib_path[id];
        library.push_back(entry);
    }

    std::set<std::string> topic_ids;
    for (const auto& t : prog.value("topics", json::array())) topic_ids.insert(str(t, "id"));
    std::map<std::string, int> order;
    int k = 0;
    for (const auto& id : plan.value("theory_order", json::array()))
        if (id.is_string()) order.emplace(id.get<std::string>(), k++);

    // Libri di carta: le loro pagine non si aprono nell'app, si leggono sul libro ("cartaceo:<titolo>")
    std::map<std::string, std::string> paper_title; // id del file dell'indice -> titolo del libro
    {
        std::map<std::string, std::string> source_of_pdf;
        if (auto groups = read_json(fs::path(dir_) / "photos" / "groups.json"))
            for (const auto& g : *groups) source_of_pdf[str(g, "pdf")] = str(g, "source");
        for (const auto& p : plan.value("files", json::array()))
            if (str(p, "role") == "teoria_cartacea") {
                std::string id = str(p, "id"), path = inv.count(id) ? str(inv[id], "path") : "";
                paper_title[id] = source_of_pdf.count(path) ? source_of_pdf[path] : str(inv[id], "title");
            }
    }

    // Pagine di teoria, nell'ordine di studio
    std::vector<json> pages;
    std::vector<json> exercises;
    std::set<std::pair<std::string, int>> seen;
    for (const auto& e : fs::directory_iterator(fs::path(dir_) / "index")) {
        auto j = read_json(e.path());
        if (!j) continue;
        for (const auto& p : j->value("pages", json::array())) {
            std::string file = str(p, "file");
            if (!lib_path.count(file) || str(p, "kind") != "contenuto" || p.value("est_minutes", 0.0) <= 0) continue;
            if (!seen.insert({file, num(p, "page")}).second) continue;
            pages.push_back({{"file", file},
                             {"source", paper_title.count(file) ? "cartaceo:" + paper_title[file] : lib_path[file]},
                             {"page", num(p, "page")},
                             {"topic", topic_ids.count(str(p, "topic")) ? str(p, "topic") : ""},
                             {"difficulty", std::clamp(num(p, "difficulty"), 1, 5)},
                             {"est_minutes", std::clamp(p.value("est_minutes", 5.0), 0.5, 30.0)},
                             {"capabilities", p.value("capabilities", json::array())},
                             {"summary", str(p, "summary")}});
        }
    }
    for (const auto& x : items) {
        {
            std::string file = str(x, "file");
            if (!lib_path.count(file)) continue;
            json ex = {{"id", str(x, "id")},
                       {"source", lib_path[file]},
                       {"page", num(x, "page")},
                       {"end_page", std::max(num(x, "page"), num(x, "end_page"))},
                       {"label", str(x, "label")},
                       {"kind", str(x, "kind")},
                       {"statement", str(x, "statement")},
                       {"requires", x.value("topics", json::array())},
                       {"capabilities", x.value("capabilities", json::array())},
                       {"difficulty", std::clamp(num(x, "difficulty"), 1, 5)},
                       {"est_minutes", std::clamp(x.value("est_minutes", 10.0), 1.0, 120.0)}};
            std::string sol = str(x, "solution_file");
            if (lib_path.count(sol) && num(x, "solution_page") > 0)
                ex["solution"] = {{"source", lib_path[sol]}, {"page", num(x, "solution_page")}, {"end_page", num(x, "solution_end_page")}};
            ex["core"] = core.count(str(x, "id")) > 0;
            exercises.push_back(ex);
        }
    }
    // Esercizi plasmati dall'Enigmista sulle pagine di teoria: contano come gli altri, e si fanno solo nell'app
    std::set<std::string> crafted_ids;
    for (const auto& x : load_crafted(dir_)) {
        std::string file = str(x, "file"), id = str(x, "id");
        if (!lib_path.count(file)) continue;
        json req = json::array();
        for (const auto& t : x.value("topics", json::array()))
            if (t.is_string() && topic_ids.count(t.get<std::string>())) req.push_back(t);
        // Senza argomenti validi uscirebbe prima della lettura: prende quelli delle sue pagine
        if (req.empty())
            for (const auto& p : pages)
                if (str(p, "file") == file && num(p, "page") >= num(x, "from") && num(p, "page") <= num(x, "to") &&
                    !str(p, "topic").empty() && std::find(req.begin(), req.end(), p["topic"]) == req.end())
                    req.push_back(p["topic"]);
        exercises.push_back({{"id", id},
                             {"source", lib_path[file]},
                             {"page", num(x, "from")},
                             {"end_page", num(x, "to")},
                             {"label", str(x, "label")},
                             {"kind", "esercizio"},
                             {"statement", str(x, "label")},
                             {"requires", req},
                             {"capabilities", x.value("capabilities", json::array())},
                             {"difficulty", std::clamp(num(x, "difficulty"), 1, 5)},
                             {"est_minutes", std::clamp(x.value("est_minutes", 10.0), 1.0, 120.0)},
                             {"crafted", true},
                             {"core", core.count(id) > 0}});
        json parts = json::array();
        for (auto p : x.value("parts", json::array())) {
            p["solution_generated"] = false; // l'esercizio intero è dell'Enigmista: lo dice l'etichetta
            parts.push_back(p);
        }
        transcriptions[id] = {{"intro_tex", str(x, "intro_tex")}, {"parts", parts}, {"figure", {{"has", false}}}};
        crafted_ids.insert(id);
    }
    auto rank = [&](const json& p) {
        auto it = order.find(str(p, "file"));
        return it == order.end() ? 1 << 20 : it->second;
    };
    std::sort(pages.begin(), pages.end(), [&](const json& a, const json& b) {
        return std::make_pair(rank(a), num(a, "page")) < std::make_pair(rank(b), num(b, "page"));
    });
    for (auto& p : pages) p.erase("file");

    // Un world vuoto non si gioca: di solito i sub-agenti non sono riusciti a leggere i file.
    // Si scartano i risultati intermedi, così RIPROVA rifà tutto invece di riusarli.
    if (pages.empty() && exercises.empty()) {
        std::error_code ec;
        for (const char* f : {"survey", "inventory.json", "plan.json", "program.json", "tasks.json", "index", "items.json",
                              "transcribe", "verify.json", "calls"})
            fs::remove_all(fs::path(dir_) / f, ec);
        fs::remove_all(lib_root, ec);
        fail("Nessuna pagina di teoria e nessun esercizio indicizzati: i sub-agenti non sono riusciti a leggere il materiale "
             "(file illeggibili o creduti protetti da password). I risultati intermedi sono stati scartati: RIPROVA rifà tutto.");
        return false;
    }

    // Testi e soluzioni trascritti, per l'interfaccia
    log("Scrivo le trascrizioni");
    json ex_json = exercises;
    write_items(ex_json, transcriptions);
    // Un esercizio plasmato senza trascrizione non ha un originale su cui farlo
    ex_json.erase(std::remove_if(ex_json.begin(), ex_json.end(),
                                 [&](const json& e) { return crafted_ids.count(str(e, "id")) && !e.contains("ui"); }),
                  ex_json.end());
    int transcribed = 0;
    for (const auto& e : ex_json) transcribed += e.contains("ui");
    // Gli esercizi AGGIUNTI per le lacune non vengono dagli indici: si tengono dal world di prima
    if (auto previous = read_json(fs::path(world_dir_) / "world.json"))
        for (const auto& e : previous->value("exercises", json::array()))
            if (e.value("generated", false)) ex_json.push_back(e);
    log(std::to_string(transcribed) + " esercizi su " + std::to_string(ex_json.size()) + " giocabili nell'app");

    json world = {{"name", meta_.name},
                  {"built_by", "demiurge"},
                  {"built_at", now_s()},
                  {"exam", {{"date", meta_.exam_date}, {"cfu", meta_.cfu}, {"target_grade", meta_.target_grade}, {"type", meta_.exam_type}}},
                  {"topics", prog.value("topics", json::array())},
                  {"capabilities", prog.value("capabilities", json::array())},
                  {"pages", pages},
                  {"exercises", ex_json},
                  {"items_tex", "items/testi.tex"},
                  {"solutions_tex", "items/soluzioni.tex"},
                  {"quick", meta_.quick},
                  {"library", library},
                  {"gaps", verify.value("gaps", json::array())},
                  {"report", verify.value("report", std::string())},
                  {"notes", plan.value("notes", std::string())}};

    // Riepilogo leggibile
    std::ofstream md(fs::path(world_dir_) / "README.md");
    md << "# " << meta_.name << "\n\n" << (meta_.quick ? "Partita rapida preparata dall'Enigmista." : "World costruito dal Demiurgo.") << "\n\n" << verify.value("report", std::string()) << "\n\n";
    md << "## Libreria\n\n| File | Originale | Ruolo |\n|---|---|---|\n";
    for (const auto& e : library)
        if (!e.value("excluded", false)) md << "| `" << str(e, "path") << "` | " << str(e, "original") << " | " << str(e, "role") << " |\n";
    md << "\n## Esclusi\n\n";
    for (const auto& e : library)
        if (e.value("excluded", false)) md << "- " << str(e, "original") << ": " << str(e, "reason") << "\n";
    md << "\n## Capacità\n\n";
    for (const auto& c : prog.value("capabilities", json::array())) md << "- `" << str(c, "id") << "` " << str(c, "text") << "\n";
    md << "\n## Lacune\n\n";
    for (const auto& g : verify.value("gaps", json::array()))
        md << "- `" << str(g, "capability") << "`: " << str(g, "problem") << " Proposta: " << str(g, "proposal") << "\n";

    write_json(fs::path(world_dir_) / "world.json", world); // per ultimo: segna il world come pronto
    log("Libreria: " + std::to_string(copied) + " file copiati, " + std::to_string(excluded) + " esclusi; " +
        std::to_string(pages.size()) + " pagine di teoria, " + std::to_string(exercises.size()) + " esercizi e quesiti");
    progress();
    return true;
}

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
