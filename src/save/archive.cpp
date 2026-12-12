#include "save/archive.hpp"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <vector>

#include <miniz.h>
#include <nlohmann/json.hpp>

#include "core/paths.hpp"
#include "world/history.hpp"

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace st {

namespace {

constexpr const char* kManifest = "studify.json";
constexpr int kFormat = 1;

double now_seconds() { return double(std::time(nullptr)); }

// I file si aprono qui, e non dentro miniz: su Windows i percorsi con lettere accentate vogliono _wfopen
FILE* open_file(const fs::path& p, const char* mode) {
#ifdef _WIN32
    std::wstring m(mode, mode + std::char_traits<char>::length(mode));
    return _wfopen(p.c_str(), m.c_str());
#else
    return std::fopen(p.c_str(), mode);
#endif
}

// Il nome nello zip: sempre con le barre normali e in UTF-8
std::string entry_name(const fs::path& rel) {
    auto u = rel.generic_u8string();
    return std::string(u.begin(), u.end());
}

fs::path from_entry(const std::string& name) { return fs::path(std::u8string(name.begin(), name.end())); }

// File che non si esportano: quelli del sistema e il lucchetto del Demiurgo al lavoro
bool skip(const fs::path& p) {
    std::string f = p.filename().string();
    return f == ".DS_Store" || f == "Thumbs.db" || f == "desktop.ini" || (f == "lock" && p.parent_path().filename() == "demiurge");
}

// PDF e immagini sono già compressi: si mettono nello zip così come sono, che è molto più veloce
mz_uint level_for(const fs::path& p) {
    std::string e = p.extension().string();
    for (auto& c : e) c = char(std::tolower((unsigned char)c));
    for (const char* x : {".pdf", ".png", ".jpg", ".jpeg", ".heic", ".webp", ".gif", ".zip"})
        if (e == x) return MZ_NO_COMPRESSION;
    return MZ_BEST_SPEED;
}

struct Writer {
    mz_zip_archive zip{};
    FILE* f = nullptr;
    bool ok = false;
    fs::path path, tmp;

    // Si scrive in un file accanto, rinominato solo alla fine: uno zip a metà non resta in giro col nome buono
    bool open(const fs::path& p) {
        path = p;
        tmp = p;
        tmp += ".part";
        f = open_file(tmp, "wb");
        if (!f) return false;
        ok = mz_zip_writer_init_cfile(&zip, f, 0);
        return ok;
    }
    bool add_bytes(const std::string& name, const std::string& data) {
        return mz_zip_writer_add_mem(&zip, name.c_str(), data.data(), data.size(), MZ_BEST_SPEED);
    }
    bool add_file(const std::string& name, const fs::path& src) {
        FILE* in = open_file(src, "rb");
        if (!in) return false;
        std::error_code ec;
        auto size = fs::file_size(src, ec);
        bool r = !ec && mz_zip_writer_add_cfile(&zip, name.c_str(), in, size, nullptr, nullptr, 0, level_for(src), nullptr, 0, nullptr, 0);
        std::fclose(in);
        return r;
    }
    bool close() {
        bool r = ok && mz_zip_writer_finalize_archive(&zip);
        mz_zip_writer_end(&zip);
        if (f) std::fclose(f), f = nullptr;
        std::error_code ec;
        if (r) {
            fs::remove(path, ec);
            fs::rename(tmp, path, ec);
            r = !ec;
        }
        if (!r) fs::remove(tmp, ec);
        return r;
    }
    ~Writer() {
        if (f) {
            mz_zip_writer_end(&zip);
            std::fclose(f);
            std::error_code ec;
            fs::remove(tmp, ec);
        }
    }
};

struct Reader {
    mz_zip_archive zip{};
    FILE* f = nullptr;
    bool ok = false;
    bool open(const fs::path& p) {
        f = open_file(p, "rb");
        if (!f) return false;
        ok = mz_zip_reader_init_cfile(&zip, f, 0, 0);
        return ok;
    }
    int count() { return ok ? int(mz_zip_reader_get_num_files(&zip)) : 0; }
    std::string name(int i) {
        char buf[1024];
        mz_zip_reader_get_filename(&zip, mz_uint(i), buf, sizeof buf);
        return buf;
    }
    bool is_dir(int i) { return mz_zip_reader_is_file_a_directory(&zip, mz_uint(i)); }
    bool read(const std::string& name, std::string* out) {
        int i = mz_zip_reader_locate_file(&zip, name.c_str(), nullptr, 0);
        if (i < 0) return false;
        size_t size = 0;
        void* p = mz_zip_reader_extract_to_heap(&zip, mz_uint(i), &size, 0);
        if (!p) return false;
        out->assign(static_cast<char*>(p), size);
        mz_free(p);
        return true;
    }
    bool extract(int i, const fs::path& dst) {
        std::error_code ec;
        fs::create_directories(dst.parent_path(), ec);
        FILE* out = open_file(dst, "wb");
        if (!out) return false;
        bool r = mz_zip_reader_extract_to_cfile(&zip, mz_uint(i), out, 0);
        std::fclose(out);
        return r;
    }
    ~Reader() {
        if (ok) mz_zip_reader_end(&zip);
        if (f) std::fclose(f);
    }
};

// Un nome dello zip che resta dentro la cartella in cui si estrae (niente "..", niente percorsi assoluti)
bool safe_entry(const std::string& name) {
    if (name.empty() || name[0] == '/' || name[0] == '\\' || name.find(':') != std::string::npos) return false;
    for (const auto& part : from_entry(name))
        if (part == "..") return false;
    return true;
}

ArchiveKind kind_of(const std::string& s) {
    if (s == "slot") return ArchiveKind::Slot;
    if (s == "world") return ArchiveKind::World;
    if (s == "quick") return ArchiveKind::Quick;
    return ArchiveKind::Unknown;
}

std::vector<fs::path> files_under(const fs::path& dir) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        if (it->is_regular_file(ec) && !skip(it->path())) out.push_back(it->path());
    return out;
}

std::string read_text(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// Le righe del log di un world: le sue, e quelle delle sue run (lo stesso criterio di quando lo si elimina)
std::vector<std::string> world_log_rows(const std::string& log_path, const std::string& world_dir) {
    std::set<uint64_t> runs;
    for (const auto& r : load_run_records(log_path, world_dir)) runs.insert(r.seed);
    std::vector<std::string> out;
    std::ifstream in(log_path);
    std::string line;
    while (std::getline(in, line)) {
        json row = json::parse(line, nullptr, false);
        if (!row.is_object()) continue;
        json d = row.value("data", json::object());
        if (!d.is_object()) continue;
        if (d.value("world", std::string()) == world_dir || d.value("dir", std::string()) == world_dir ||
            runs.count(d.value("run", uint64_t(0))))
            out.push_back(line);
    }
    return out;
}

void set_name(const fs::path& file, const std::string& name) {
    json j = json::parse(read_text(file), nullptr, false);
    if (!j.is_object() || !j.contains("name")) return;
    j["name"] = name;
    std::ofstream(file, std::ios::binary | std::ios::trunc) << j.dump(2) << "\n";
}

} // namespace

ArchiveInfo read_archive(const std::string& zip_path, std::string* error) {
    ArchiveInfo info;
    Reader r;
    std::string text;
    if (!r.open(zip_path)) {
        if (error) *error = "Non riesco ad aprire il file: non è uno zip, o è rovinato";
        return info;
    }
    if (!r.read(kManifest, &text)) {
        if (error) *error = "Non è un file esportato da Studify";
        return info;
    }
    json m = json::parse(text, nullptr, false);
    if (!m.is_object() || m.value("format", 0) > kFormat) {
        if (error) *error = "È stato esportato da una versione più recente di Studify: aggiorna l'app";
        return info;
    }
    info.kind = kind_of(m.value("kind", ""));
    info.name = m.value("name", "");
    info.folder = m.value("folder", "");
    info.root = m.value("root", "");
    info.app = m.value("app", "");
    info.exported = m.value("exported", 0.0);
    if (info.kind == ArchiveKind::Unknown && error) *error = "Non è un file esportato da Studify";
    return info;
}

bool export_slot(const std::string& slot_dir, const std::string& zip_path, const std::string& app_version, ArchiveProgress* progress,
                 std::string* error) {
    fs::path root(slot_dir);
    std::vector<fs::path> files;
    for (const char* sub : {"save", "worlds", "quick"}) {
        auto f = files_under(root / sub);
        files.insert(files.end(), f.begin(), f.end());
    }
    if (progress) progress->total = int(files.size()), progress->done = 0;
    Writer w;
    if (!w.open(zip_path)) {
        if (error) *error = "Non riesco a scrivere " + zip_path;
        return false;
    }
    json m = {{"format", kFormat}, {"kind", "slot"}, {"root", fs::absolute(root).string()}, {"app", app_version}, {"exported", now_seconds()}};
    if (!w.add_bytes(kManifest, m.dump(2))) {
        if (error) *error = "Non riesco a scrivere " + zip_path;
        return false;
    }
    for (const auto& f : files) {
        if (!w.add_file(entry_name(fs::relative(f, root)), f)) {
            if (error) *error = "Non riesco a mettere nello zip " + f.string();
            return false;
        }
        if (progress) progress->done++;
    }
    if (!w.close()) {
        if (error) *error = "Non riesco a finire " + zip_path + " (spazio su disco?)";
        return false;
    }
    return true;
}

bool import_slot(const std::string& zip_path, const std::string& slot_dir, ArchiveProgress* progress, std::string* error) {
    ArchiveInfo info = read_archive(zip_path, error);
    if (info.kind == ArchiveKind::Unknown) return false;
    if (info.kind != ArchiveKind::Slot) {
        if (error) *error = "È un world esportato, non un file di salvataggio: importalo dall'elenco dei world";
        return false;
    }
    Reader r;
    r.open(zip_path);
    fs::path dst(slot_dir), tmp = dst;
    tmp += ".import";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    int n = r.count();
    if (progress) progress->total = n, progress->done = 0;
    for (int i = 0; i < n; ++i) {
        std::string name = r.name(i);
        if (progress) progress->done++;
        if (name == kManifest || r.is_dir(i)) continue;
        if (!safe_entry(name) || !r.extract(i, tmp / from_entry(name))) {
            fs::remove_all(tmp, ec);
            if (error) *error = "Non riesco a estrarre " + name;
            return false;
        }
    }
    rewrite_paths(tmp.string(), info.root, fs::absolute(dst).string());
    // Lo scambio: il vecchio contenuto va via solo adesso
    fs::path old = dst;
    old += ".old";
    fs::remove_all(old, ec);
    if (fs::exists(dst)) fs::rename(dst, old, ec);
    if (ec) {
        fs::remove_all(tmp, ec);
        if (error) *error = "Non riesco a sostituire il file (è in uso?)";
        return false;
    }
    fs::rename(tmp, dst, ec);
    if (ec) {
        std::error_code ec2;
        fs::rename(old, dst, ec2);
        fs::remove_all(tmp, ec2);
        if (error) *error = "Non riesco a sostituire il file: " + ec.message();
        return false;
    }
    fs::remove_all(old, ec);
    return true;
}

bool export_world(const std::string& world_dir, const std::string& log_path, const std::string& app_version, const std::string& zip_path,
                  ArchiveProgress* progress, std::string* error) {
    fs::path dir(world_dir);
    bool quick = dir.parent_path().filename() == "quick";
    json wj = json::parse(read_text(dir / "world.json"), nullptr, false);
    std::string name = wj.is_object() ? wj.value("name", dir.filename().string()) : dir.filename().string();
    auto files = files_under(dir);
    if (progress) progress->total = int(files.size()) + 1, progress->done = 0;
    Writer w;
    if (!w.open(zip_path)) {
        if (error) *error = "Non riesco a scrivere " + zip_path;
        return false;
    }
    json m = {{"format", kFormat},
              {"kind", quick ? "quick" : "world"},
              {"name", name},
              {"folder", dir.filename().string()},
              {"root", fs::absolute(dir.parent_path().parent_path()).string()},
              {"app", app_version},
              {"exported", now_seconds()}};
    std::string rows;
    for (const auto& line : world_log_rows(log_path, world_dir)) rows += line + "\n";
    bool ok = w.add_bytes(kManifest, m.dump(2)) && w.add_bytes("log.jsonl", rows);
    if (progress) progress->done++;
    for (size_t i = 0; ok && i < files.size(); ++i) {
        ok = w.add_file(entry_name(fs::path("world") / fs::relative(files[i], dir)), files[i]);
        if (!ok && error) *error = "Non riesco a mettere nello zip " + files[i].string();
        if (progress) progress->done++;
    }
    if (!ok) {
        if (error && error->empty()) *error = "Non riesco a scrivere " + zip_path;
        return false;
    }
    if (!w.close()) {
        if (error) *error = "Non riesco a finire " + zip_path + " (spazio su disco?)";
        return false;
    }
    return true;
}

std::string import_world(const std::string& zip_path, const std::string& slot_dir, const std::string& log_path, bool as_copy,
                         ArchiveProgress* progress, std::string* error) {
    ArchiveInfo info = read_archive(zip_path, error);
    if (info.kind == ArchiveKind::Unknown) return "";
    if (info.kind == ArchiveKind::Slot) {
        if (error) *error = "È un file di salvataggio intero: importalo dalla scelta dei file, all'avvio";
        return "";
    }
    std::string folder = fs::path(info.folder).filename().string();
    if (folder.empty() || folder == "." || folder == "..") {
        if (error) *error = "Il file non dice in che cartella va il world";
        return "";
    }
    fs::path parent = fs::path(slot_dir) / (info.kind == ArchiveKind::Quick ? "quick" : "worlds");
    fs::path dst = parent / folder;
    std::error_code ec;
    if (fs::exists(dst, ec)) {
        if (!as_copy) {
            if (error) *error = "exists";
            return "";
        }
        for (int k = 2; fs::exists(dst, ec); ++k) dst = parent / (folder + "-" + std::to_string(k));
    }
    fs::path tmp = dst;
    tmp += ".import";
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    Reader r;
    r.open(zip_path);
    int n = r.count();
    if (progress) progress->total = n, progress->done = 0;
    std::string rows;
    for (int i = 0; i < n; ++i) {
        std::string name = r.name(i);
        if (progress) progress->done++;
        if (name == "log.jsonl") {
            r.read(name, &rows);
            continue;
        }
        if (r.is_dir(i) || name.rfind("world/", 0) != 0) continue;
        std::string rel = name.substr(6);
        if (rel.empty()) continue;
        if (!safe_entry(rel) || !r.extract(i, tmp / from_entry(rel))) {
            fs::remove_all(tmp, ec);
            if (error) *error = "Non riesco a estrarre " + name;
            return "";
        }
    }
    std::string here = fs::absolute(fs::path(slot_dir)).string();
    rewrite_paths(tmp.string(), info.root, here);
    bool copied = dst.filename() != folder; // as_copy e la cartella c'era già
    if (copied) {
        std::string copy_name = info.name + " (copia)";
        set_name(tmp / "world.json", copy_name);
        set_name(tmp / "demiurge" / "meta.json", copy_name);
    }
    fs::create_directories(parent, ec);
    fs::rename(tmp, dst, ec);
    if (ec) {
        std::error_code ec2;
        fs::remove_all(tmp, ec2);
        if (error) *error = "Non riesco a mettere il world in " + dst.string() + ": " + ec.message();
        return "";
    }
    // Le righe del log, con i percorsi di questo computer: tornano ritmo, inflazione e Gestisci run
    if (!copied && !rows.empty()) {
        std::ofstream out(log_path, std::ios::app | std::ios::binary);
        std::istringstream lines(rows);
        std::string line;
        while (std::getline(lines, line)) {
            json row = json::parse(line, nullptr, false);
            if (!row.is_object()) continue;
            rewrite_paths(row, info.root, here);
            out << row.dump() << "\n";
        }
    }
    return dst.string();
}

std::string safe_file_name(const std::string& name) {
    std::string out;
    for (char c : name) out += std::string("/\\:*?\"<>|").find(c) != std::string::npos || (unsigned char)c < 32 ? ' ' : c;
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    return out.empty() ? "Studify" : out;
}

std::string downloads_dir() {
#ifdef _WIN32
    const char* home = std::getenv("USERPROFILE");
#else
    const char* home = std::getenv("HOME");
#endif
    fs::path h = home ? home : ".";
    std::error_code ec;
    return fs::is_directory(h / "Downloads", ec) ? (h / "Downloads").string() : h.string();
}

std::string unused_path(const std::string& dir, const std::string& name, const std::string& ext) {
    fs::path p = fs::path(dir) / (name + ext);
    std::error_code ec;
    for (int k = 2; fs::exists(p, ec); ++k) p = fs::path(dir) / (name + " (" + std::to_string(k) + ")" + ext);
    return p.string();
}

} // namespace st
