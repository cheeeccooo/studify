#include "core/paths.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace st {

namespace {

std::string env(const char* name) {
    const char* v = std::getenv(name);
    return v ? v : "";
}

const char* const kDataDirs[] = {"save", "worlds", "quick"};

bool has_content(const fs::path& dir) {
    std::error_code ec;
    return fs::is_directory(dir, ec) && !fs::is_empty(dir, ec);
}

std::string slashes(std::string s) {
    std::replace(s.begin(), s.end(), '\\', '/');
    while (s.size() > 1 && s.back() == '/') s.pop_back();
    return s;
}

// Un percorso che comincia con from/<sub> diventa to/<sub>/..., con le barre del sistema su cui si è
bool rewrite_string(std::string& s, const std::string& from, const std::string& to) {
    if (s.size() <= from.size() + 1) return false;
    std::string n = slashes(s);
    if (n.compare(0, from.size(), from) != 0 || n[from.size()] != '/') return false;
    std::string rest = n.substr(from.size() + 1); // save/..., worlds/..., quick/...
    bool ours = false;
    for (const char* sub : kDataDirs) {
        std::string d = sub;
        if (rest == d || rest.compare(0, d.size() + 1, d + "/") == 0) ours = true;
    }
    if (!ours) return false; // per esempio il materiale originale, fuori dai dati
    s = (fs::path(to) / fs::path(rest).make_preferred()).string();
    return true;
}

bool rewrite_value(json& j, const std::string& from, const std::string& to) {
    bool changed = false;
    if (j.is_string()) {
        std::string s = j.get<std::string>();
        if (rewrite_string(s, from, to)) j = s, changed = true;
    } else if (j.is_structured()) {
        for (auto& v : j) changed = rewrite_value(v, from, to) || changed;
    }
    return changed;
}

std::string read_all(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool write_all(const fs::path& p, const std::string& text) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << text;
    return bool(out);
}

// Sposta (o copia) save, worlds e quick da from in una cartella nuova to, passando da una cartella accanto rinominata
// solo alla fine: un'interruzione non lascia dati a metà
bool transfer(const fs::path& from, const fs::path& to, bool copy, std::string* error) {
    std::error_code ec;
    fs::path tmp = to;
    tmp += ".migrating";
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    auto fail = [&](const std::string& why) {
        if (error) *error = why;
        std::error_code ec2;
        if (!copy) // si rimette a posto ciò che era già stato spostato
            for (const char* sub : kDataDirs)
                if (fs::exists(tmp / sub, ec2) && !fs::exists(from / sub, ec2)) fs::rename(tmp / sub, from / sub, ec2);
        fs::remove_all(tmp, ec2);
        return false;
    };
    if (ec) return fail("non riesco a creare " + tmp.string() + ": " + ec.message());
    for (const char* sub : kDataDirs) {
        if (!fs::is_directory(from / sub, ec)) continue;
        if (copy) fs::copy(from / sub, tmp / sub, fs::copy_options::recursive, ec);
        else fs::rename(from / sub, tmp / sub, ec);
        if (ec) return fail("non riesco a " + std::string(copy ? "copiare " : "spostare ") + (from / sub).string() + ": " + ec.message());
    }
    // I percorsi dentro i JSON puntano ancora alla vecchia cartella
    rewrite_paths(tmp.string(), fs::absolute(from, ec).string(), fs::absolute(to, ec).string());
    if (fs::exists(to, ec)) fs::remove_all(to, ec); // c'era, ma vuota
    fs::create_directories(to.parent_path(), ec);
    fs::rename(tmp, to, ec);
    if (ec) return fail("non riesco a spostare i dati in " + to.string() + ": " + ec.message());
    return true;
}

} // namespace

std::string user_data_dir() {
    if (std::string d = env("STUDIFY_DATA_DIR"); !d.empty()) return d;
#if defined(_WIN32)
    std::string base = env("APPDATA");
    if (base.empty()) base = env("USERPROFILE");
    return (fs::path(base) / "Studify").string();
#elif defined(__APPLE__)
    return (fs::path(env("HOME")) / "Library" / "Application Support" / "Studify").string();
#else
    std::string base = env("XDG_DATA_HOME");
    if (base.empty()) base = (fs::path(env("HOME")) / ".local" / "share").string();
    return (fs::path(base) / "studify").string();
#endif
}

std::string slot_dir(const std::string& data_dir, int slot) { return (fs::path(data_dir) / ("slot" + std::to_string(slot))).string(); }

bool slot_is_empty(const std::string& dir) {
    std::error_code ec;
    for (const char* sub : {"worlds", "quick"}) {
        for (const auto& e : fs::directory_iterator(fs::path(dir) / sub, ec))
            if (e.is_directory(ec)) return false;
    }
    return !fs::exists(fs::path(dir) / "save" / "profile.json", ec);
}

int last_slot(const std::string& data_dir) {
    json j = json::parse(read_all(fs::path(data_dir) / "slots.json"), nullptr, false);
    int s = j.is_object() ? j.value("last", 1) : 1;
    return std::clamp(s, 1, kSaveSlots);
}

void set_last_slot(const std::string& data_dir, int slot) {
    std::error_code ec;
    fs::create_directories(data_dir, ec);
    write_all(fs::path(data_dir) / "slots.json", json({{"last", slot}}).dump(2) + "\n");
}

bool rewrite_paths(json& j, const std::string& from_root, const std::string& to_root) {
    std::string from = slashes(from_root);
    if (from.empty() || from == slashes(to_root)) return false;
    return rewrite_value(j, from, to_root);
}

int rewrite_paths(const std::string& dir, const std::string& from_root, const std::string& to_root) {
    std::string from = slashes(from_root);
    if (from.empty() || from == slashes(to_root)) return 0;
    int changed = 0;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::string ext = it->path().extension().string();
        if (!it->is_regular_file(ec) || (ext != ".json" && ext != ".jsonl")) continue;
        std::string text = read_all(it->path());
        // Prima un controllo veloce: la maggior parte dei file non contiene percorsi
        std::string tail = from.substr(from.find_last_of('/') + 1);
        if (text.find(tail) == std::string::npos) continue;
        std::string out;
        bool any = false;
        if (ext == ".jsonl") {
            std::istringstream lines(text);
            std::string line;
            while (std::getline(lines, line)) {
                json row = json::parse(line, nullptr, false);
                if (!row.is_discarded() && rewrite_value(row, from, to_root)) line = row.dump(), any = true;
                out += line + "\n";
            }
        } else {
            json j = json::parse(text, nullptr, false);
            if (j.is_discarded() || !rewrite_value(j, from, to_root)) continue;
            bool pretty = text.find("\n ") != std::string::npos; // com'era scritto
            out = pretty ? j.dump(2) + "\n" : j.dump();
            any = true;
        }
        if (any && write_all(it->path(), out)) changed++;
    }
    return changed;
}

std::string migrate_data_layout(const std::string& old_root, const std::string& data_dir, std::string* error) {
    std::error_code ec;
    fs::path data(data_dir), slot1 = slot_dir(data_dir, 1);
    if (has_content(slot1)) return "";
    // Dati direttamente in data_dir: si spostano nel file 1
    bool flat = false;
    for (const char* sub : kDataDirs) flat = flat || has_content(data / sub);
    if (flat) return transfer(data, slot1, false, error) ? "dati spostati nel file 1" : "";
    // Dati nella cartella del progetto: si copiano nel file 1, se nessun file è ancora stato usato
    for (int s = 2; s <= kSaveSlots; ++s)
        if (has_content(slot_dir(data_dir, s))) return "";
    if (old_root.empty() || fs::equivalent(fs::path(old_root), data, ec)) return "";
    bool legacy = false;
    for (const char* sub : kDataDirs) legacy = legacy || has_content(fs::path(old_root) / sub);
    if (!legacy) return "";
    return transfer(old_root, slot1, true, error) ? "dati copiati da " + old_root + " nel file 1" : "";
}

} // namespace st
