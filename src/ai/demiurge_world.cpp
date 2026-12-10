// I file di un world lato Demiurgo: demiurge/meta.json (nome, esame, materiale, modifiche chieste), status.json e il
// lock, più le funzioni che leggono i risultati delle fasi senza un Demiurgo in esecuzione (per l'interfaccia) e i
// pezzi comuni alle fasi (pagine di teoria, esercizi plasmati, blocchi LaTeX).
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
#include "world/world.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace st::ai {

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
    if (std::string d = normalize_date(m.exam_date); !d.empty()) m.exam_date = d; // scritta a mano: AAAA-MM-GG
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

constexpr double kLockFresh = 20; // secondi: un lock più vecchio è di un processo morto
fs::path lock_path(const std::string& world_dir) { return fs::path(world_dir) / "demiurge" / "lock"; }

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
    return prompt_text(root, quick ? "identity_enigmista" : "identity_demiurge", {{"SUBJECT", subject}});
}

bool is_material_path(const std::string& path) { return is_material(path); }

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
    case Phase::Types: return "Tipi degli esercizi";
    case Phase::Done: return "Completato";
    }
    return "";
}

double build_progress(const Status& s) {
    if (s.finished) return 1;
    // Indicizzazione e trascrizione sono il grosso del lavoro
    const std::pair<Phase, double> weights[] = {{Phase::Survey, 5},     {Phase::Plan, 3},   {Phase::Program, 4}, {Phase::Index, 35},
                                                {Phase::Transcribe, 43}, {Phase::Shape, 30}, {Phase::Verify, 3},
                                                {Phase::Assemble, 7}, {Phase::Types, 4}};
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


} // namespace st::ai
