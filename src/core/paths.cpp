#include "core/paths.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#include <nlohmann/json.hpp>

namespace fs = std::filesystem;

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

void replace_all(std::string& s, const std::string& from, const std::string& to) {
    if (from.empty() || from == to) return;
    for (size_t pos = 0; (pos = s.find(from, pos)) != std::string::npos; pos += to.size()) s.replace(pos, from.size(), to);
}

// Il percorso come compare dentro una stringa JSON (su Windows le barre rovesce raddoppiano)
std::string json_escaped(const std::string& s) {
    std::string d = nlohmann::json(s).dump();
    return d.substr(1, d.size() - 2);
}

// I percorsi assoluti della vecchia cartella, in ogni forma in cui possono essere stati scritti, con quelli nuovi
std::vector<std::pair<std::string, std::string>> path_rewrites(const fs::path& from, const fs::path& to) {
    std::vector<std::pair<std::string, std::string>> out;
    for (const char* sub : kDataDirs) {
        fs::path a = from / sub, b = to / sub;
        for (const auto& [x, y] : {std::pair{a.string(), b.string()}, std::pair{a.generic_string(), b.generic_string()}}) {
            out.emplace_back(json_escaped(x), json_escaped(y));
            if (json_escaped(x) != x) out.emplace_back(x, y);
        }
    }
    return out;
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

bool migrate_legacy_data(const std::string& old_root, const std::string& data_dir, std::string* error) {
    std::error_code ec;
    fs::path from(old_root), to(data_dir);
    if (old_root.empty() || has_content(to)) return false;
    if (fs::equivalent(from, to, ec)) return false;
    bool any = false;
    for (const char* sub : kDataDirs) any = any || has_content(from / sub);
    if (!any) return false;

    // Si copia in una cartella accanto e la si rinomina solo alla fine: un'interruzione non lascia dati a metà
    fs::path tmp = to;
    tmp += ".migrating";
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    auto fail = [&](const std::string& why) {
        if (error) *error = why;
        std::error_code ec2;
        fs::remove_all(tmp, ec2);
        return false;
    };
    if (ec) return fail("non riesco a creare " + tmp.string() + ": " + ec.message());
    for (const char* sub : kDataDirs) {
        if (!fs::is_directory(from / sub, ec)) continue;
        fs::copy(from / sub, tmp / sub, fs::copy_options::recursive, ec);
        if (ec) return fail("non riesco a copiare " + (from / sub).string() + ": " + ec.message());
    }

    // I percorsi dentro i file JSON puntano ancora alla vecchia cartella
    auto rewrites = path_rewrites(fs::absolute(from, ec), fs::absolute(to, ec));
    for (auto it = fs::recursive_directory_iterator(tmp, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::string ext = it->path().extension().string();
        if (!it->is_regular_file(ec) || (ext != ".json" && ext != ".jsonl")) continue;
        std::string text;
        {
            std::ifstream in(it->path(), std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            text = ss.str();
        }
        std::string before = text;
        for (const auto& [a, b] : rewrites) replace_all(text, a, b);
        if (text == before) continue;
        std::ofstream out(it->path(), std::ios::binary | std::ios::trunc);
        out << text;
        if (!out) return fail("non riesco a riscrivere " + it->path().string());
    }
    if (ec) return fail("non riesco a leggere " + tmp.string() + ": " + ec.message());

    if (fs::exists(to, ec)) fs::remove(to, ec); // c'era, ma vuota
    fs::create_directories(to.parent_path(), ec);
    fs::rename(tmp, to, ec);
    if (ec) return fail("non riesco a spostare i dati in " + to.string() + ": " + ec.message());
    return true;
}

} // namespace st
