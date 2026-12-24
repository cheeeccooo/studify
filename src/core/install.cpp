#include "core/install.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/paths.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace st::install {

namespace {

#ifdef __APPLE__
constexpr bool kMac = true;
#else
constexpr bool kMac = false;
#endif

std::string env(const char* name) {
    const char* v = std::getenv(name);
    return v ? v : "";
}
fs::path home() { return env(
#ifdef _WIN32
    "USERPROFILE"
#else
    "HOME"
#endif
    ); }

std::string read_all(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
bool contains(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }

fs::path record_path() { return fs::path(user_data_dir()) / "installazione.json"; }

// La scrivania: su Linux ha un nome nella lingua del sistema, scritto in user-dirs.dirs (XDG_DESKTOP_DIR="$HOME/Scrivania")
fs::path desktop_dir() {
    if (!kMac) {
        std::string config = env("XDG_CONFIG_HOME");
        std::ifstream in((config.empty() ? home() / ".config" : fs::path(config)) / "user-dirs.dirs");
        std::string line;
        const std::string key = "XDG_DESKTOP_DIR=\"";
        while (std::getline(in, line)) {
            if (line.compare(0, key.size(), key) != 0) continue;
            std::string dir = line.substr(key.size(), line.rfind('"') - key.size());
            if (dir.compare(0, 5, "$HOME") == 0) dir = home().string() + dir.substr(5);
            if (!dir.empty()) return dir;
        }
    }
    return home() / "Desktop";
}
fs::path desktop_icon() { return desktop_dir() / (kMac ? "Studify" : "studify.desktop"); }
fs::path menu_entry() { return fs::path(user_data_dir()).parent_path() / "applications" / "studify.desktop"; }

// La voce di un menu di Linux. Nei valori di Exec le virgolette e i caratteri speciali vanno protetti.
std::string desktop_entry(const std::string& folder) {
    std::string exec = "\"";
    for (char c : program(folder)) {
        if (c == '\\') exec += "\\\\\\\\";
        else if (c == '"' || c == '`' || c == '$') exec += std::string("\\\\") + c;
        else if (c == '%') exec += "%%";
        else exec += c;
    }
    exec += '"';
    return "[Desktop Entry]\nType=Application\nName=Studify\nComment=Studiare come in un roguelike\nExec=" + exec + "\nIcon=" + folder +
           "/studify.png\nTerminal=false\nCategories=Education;Game;\nStartupWMClass=Studify\nActions=disinstalla;\n\n"
           "[Desktop Action disinstalla]\nName=Disinstalla Studify\nExec=" + exec + " --setup\n";
}

void remove_icon(const fs::path& path, const std::string& folder) {
    std::error_code ec; // solo la nostra: un file con lo stesso nome non è detto che lo sia
    bool ours = kMac ? fs::is_symlink(path, ec) && fs::read_symlink(path, ec) == fs::path(folder)
                     : fs::is_regular_file(path, ec) && contains(read_all(path), "Icon=" + folder + "/");
    if (ours) fs::remove(path, ec);
}

void place_icon(const fs::path& path, const std::string& folder, bool wanted) {
    std::error_code ec;
    if (!wanted) return remove_icon(path, folder);
    fs::create_directories(path.parent_path(), ec);
    if (kMac) {
        remove_icon(path, folder);
        fs::create_directory_symlink(folder, path, ec); // se c'è già altro con quel nome non riesce, e resta com'era
        return;
    }
    std::ofstream(path, std::ios::binary | std::ios::trunc) << desktop_entry(folder);
    fs::permissions(path, fs::perms::owner_exec, fs::perm_options::add, ec); // senza, la scrivania non la apre
}

// Copia un albero con i suoi link e i permessi. I byte si riscrivono: così si sa a che punto si è, e gli attributi di
// ciò che è stato scaricato restano sul Setup.
std::string copy_tree(const fs::path& source, const fs::path& target, const Progress& progress) {
    try {
        std::vector<fs::path> entries;
        double total = 0, done = 0;
        for (const auto& e : fs::recursive_directory_iterator(source)) {
            entries.push_back(e.path());
            if (!e.is_symlink() && e.is_regular_file()) total += double(e.file_size());
        }
        fs::create_directories(target);
        std::vector<char> buffer(1 << 20);
        for (const auto& path : entries) {
            fs::path to = target / fs::relative(path, source);
            if (fs::is_symlink(path)) {
                fs::copy_symlink(path, to);
            } else if (fs::is_directory(path)) {
                fs::create_directories(to);
            } else {
                std::ifstream in(path, std::ios::binary);
                std::ofstream out(to, std::ios::binary | std::ios::trunc);
                while (in && out) {
                    in.read(buffer.data(), std::streamsize(buffer.size()));
                    out.write(buffer.data(), in.gcount());
                    done += double(in.gcount());
                    if (progress && total > 0) progress(done / total);
                }
                out.close();
                if (!in.eof() || !out) return "Non riesco a copiare «" + path.filename().string() + "»: forse il disco è pieno.";
                fs::permissions(to, fs::status(path).permissions() | fs::perms::owner_write);
            }
        }
    } catch (const fs::filesystem_error& e) {
        return std::string("Non riesco a copiare: ") + e.what();
    }
    return "";
}

bool writable(const fs::path& dir) {
#ifdef _WIN32
    (void)dir;
    return true;
#else
    return access(dir.c_str(), W_OK) == 0;
#endif
}

bool same(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    return !a.empty() && !b.empty() && (a.lexically_normal() == b.lexically_normal() || fs::equivalent(a, b, ec));
}

#ifndef _WIN32
fs::path lock_path() { return fs::path(user_data_dir()) / "aperto.lock"; }
#endif

} // namespace

std::string payload(const std::string& exe_dir) {
    fs::path dir = fs::weakly_canonical(exe_dir);
    if (dir.filename().empty()) dir = dir.parent_path();
    return (kMac ? dir.parent_path().parent_path() : dir).string(); // Studify.app/Contents/MacOS
}

std::string program(const std::string& folder) {
#if defined(__APPLE__)
    return folder + "/Contents/MacOS/Studify";
#elif defined(_WIN32)
    return folder + "/Studify.exe";
#else
    return folder + "/studify";
#endif
}

bool is_studify(const std::string& folder) {
    if (folder.empty()) return false; // non si guarda il programma: se manca, è da riparare
    if (kMac) return contains(read_all(fs::path(folder) / "Contents" / "Info.plist"), "app.studify.Studify");
    std::error_code ec;
    return fs::exists(fs::path(folder) / "data" / "meta_shop.json", ec) && fs::is_directory(fs::path(folder) / "microtex", ec) &&
           !fs::exists(fs::path(folder) / "CMakeLists.txt", ec); // non i sorgenti
}

Record installed() {
    json j = json::parse(read_all(record_path()), nullptr, false);
    if (!j.is_object()) return {};
    try {
        Record r{j.value("cartella", ""), j.value("versione", ""), j.value("scrivania", true), j.value("menu", true)};
        return is_studify(r.folder) ? r : Record{};
    } catch (const json::exception&) { // un file toccato a mano
        return {};
    }
}

std::string default_folder() {
    if (!kMac) return (home() / ".local" / "opt" / "Studify").string();
    return writable("/Applications") ? "/Applications/Studify.app" : (home() / "Applications" / "Studify.app").string();
}

std::string folder_for(const std::string& chosen) {
    const char* name = kMac ? "Studify.app" : "Studify";
    fs::path clean = fs::path(chosen).lexically_normal();
    if (clean.filename().empty()) clean = clean.parent_path(); // finiva con /
    return (clean.filename() == name ? clean : clean / name).string();
}

std::string objection(const std::string& folder) {
    fs::path p(folder);
    std::error_code ec;
    if (!p.is_absolute()) return "Scegli una cartella.";
    if (fs::exists(fs::symlink_status(p, ec)) && !is_studify(folder) && !(fs::is_directory(p, ec) && fs::is_empty(p, ec)))
        return "Lì c'è già un altro «" + p.filename().string() + "», che non è questo Studify: scegli un'altra cartella.";
    fs::path parent = p.parent_path();
    while (!fs::exists(parent, ec) && parent.parent_path() != parent) parent = parent.parent_path();
    if (!fs::is_directory(parent, ec) || !writable(parent)) return "In questa cartella non posso scrivere: scegline un'altra.";
    return "";
}

std::string install(const std::string& source, const Record& record, const Progress& progress) {
    if (std::string no = objection(record.folder); !no.empty()) return no;
    if (same(source, record.folder)) return "Questo è lo Studify già installato: per ripararlo o aggiornarlo apri il Setup scaricato.";
    const Record before = installed();
    const fs::path folder = record.folder, fresh = record.folder + ".nuovo", old = record.folder + ".vecchio";
    std::error_code ec;
    fs::remove_all(fresh, ec);
    if (std::string error = copy_tree(source, fresh, progress); !error.empty()) {
        fs::remove_all(fresh, ec);
        return error;
    }
    fs::remove_all(old, ec);
    const bool replacing = fs::exists(folder, ec);
    if (replacing) fs::rename(folder, old, ec);
    if (!ec) fs::rename(fresh, folder, ec);
    if (ec) {
        std::error_code ignored;
        if (replacing && !fs::exists(folder, ignored)) fs::rename(old, folder, ignored);
        fs::remove_all(fresh, ignored);
        return "Non riesco a mettere Studify in «" + record.folder + "».";
    }
    fs::remove_all(old, ec);

    if (!before.folder.empty() && !same(before.folder, folder)) {
        remove_icon(desktop_icon(), before.folder);
        fs::remove_all(before.folder, ec);
    }
    place_icon(desktop_icon(), record.folder, record.desktop);
    if (!kMac) place_icon(menu_entry(), record.folder, record.menu); // sul Mac un'app in Applicazioni è già dove si cercano le app
    fs::create_directories(user_data_dir(), ec);
    json j{{"cartella", record.folder}, {"versione", record.version}, {"scrivania", record.desktop}, {"menu", record.menu}};
    std::ofstream(record_path(), std::ios::binary | std::ios::trunc) << j.dump(2) << "\n";
    return "";
}

std::string uninstall(bool with_data) {
    const Record r = installed();
    if (r.folder.empty()) return "Studify non è installato.";
    std::error_code ec;
    fs::remove_all(r.folder, ec);
    if (ec) return "Non riesco a togliere «" + r.folder + "».";
    remove_icon(desktop_icon(), r.folder);
    if (!kMac) remove_icon(menu_entry(), r.folder);
    fs::remove(record_path(), ec);
#ifndef _WIN32
    fs::remove(lock_path(), ec);
#endif
    if (with_data) {
        fs::remove_all(user_data_dir(), ec);
        if (ec) return "Studify è tolto, ma non riesco a cancellare i dati in «" + user_data_dir() + "».";
    }
    return "";
}

int compare_versions(const std::string& a, const std::string& b) {
    int x[3] = {}, y[3] = {};
    std::sscanf(a.c_str(), "%d.%d.%d", &x[0], &x[1], &x[2]);
    std::sscanf(b.c_str(), "%d.%d.%d", &y[0], &y[1], &y[2]);
    for (int i = 0; i < 3; ++i)
        if (x[i] != y[i]) return x[i] < y[i] ? -1 : 1;
    return 0;
}

std::string in_words(int seconds) {
    if (seconds < 5) return "mancano pochi secondi";
    if (seconds < 60) return "mancano circa " + std::to_string((seconds + 4) / 5 * 5) + " secondi";
    if (seconds < 90) return "manca circa 1 minuto";
    return "mancano circa " + std::to_string((seconds + 30) / 60) + " minuti";
}

#ifdef _WIN32
void hold_open() { CreateMutexW(nullptr, FALSE, L"Studify-aperto"); } // lo chiude il sistema con l'app
bool app_open() {
    HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, L"Studify-aperto");
    if (h) CloseHandle(h);
    return h != nullptr;
}
#else
void hold_open() {
    int fd = open(lock_path().c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd >= 0) flock(fd, LOCK_SH | LOCK_NB); // resta aperto apposta: il lucchetto se ne va con l'app
}
bool app_open() {
    int fd = open(lock_path().c_str(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return false;
    bool held = flock(fd, LOCK_EX | LOCK_NB) != 0;
    close(fd);
    return held;
}
#endif

} // namespace st::install
