#include "ai/process.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>

namespace fs = std::filesystem;

namespace st::proc {
namespace {
std::atomic<bool> g_quit{false}; // l'app si chiude: i processi in corso si terminano
std::atomic<int> g_epoch{0};     // cresce quando si chiude un file di salvataggio: i processi di prima si terminano
} // namespace
void request_quit() { g_quit = true; }
void cancel_running() { g_epoch++; }
} // namespace st::proc

#ifdef _WIN32

#include <windows.h>

namespace st::proc {

namespace {

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

// Regole di quoting di CommandLineToArgvW / del runtime C di Microsoft.
void append_quoted(std::wstring& cmd, const std::wstring& arg) {
    if (!cmd.empty()) cmd += L' ';
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
        cmd += arg;
        return;
    }
    cmd += L'"';
    for (auto it = arg.begin();; ++it) {
        size_t backslashes = 0;
        while (it != arg.end() && *it == L'\\') ++it, ++backslashes;
        if (it == arg.end()) {
            cmd.append(backslashes * 2, L'\\');
            break;
        }
        if (*it == L'"') {
            cmd.append(backslashes * 2 + 1, L'\\');
            cmd += L'"';
        } else {
            cmd.append(backslashes, L'\\');
            cmd += *it;
        }
    }
    cmd += L'"';
}

HANDLE open_handle(const std::string& path, bool write) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    std::wstring w = path.empty() ? L"NUL" : widen(path);
    return CreateFileW(w.c_str(), write ? GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                       write ? CREATE_ALWAYS : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
}

} // namespace

std::string find_executable(const std::string& name) {
    fs::path p(name);
    if (p.has_parent_path()) return fs::exists(p) ? name : "";
    std::vector<fs::path> candidates;
    wchar_t buf[MAX_PATH];
    for (const wchar_t* ext : {L".exe", L".cmd"})
        if (SearchPathW(nullptr, widen(name).c_str(), ext, MAX_PATH, buf, nullptr)) candidates.emplace_back(buf);
    if (const char* home = std::getenv("USERPROFILE")) candidates.push_back(fs::path(home) / ".local" / "bin" / (name + ".exe"));
    if (const char* local = std::getenv("LOCALAPPDATA"))
        candidates.push_back(fs::path(local) / "Microsoft" / "WinGet" / "Links" / (name + ".exe"));
    for (const auto& c : candidates)
        if (fs::exists(c)) return c.string();
    return "";
}

Result run(const std::vector<std::string>& argv, const std::string& cwd, const std::string& stdin_path,
           const std::string& stdout_path, const std::string& stderr_path, std::atomic<bool>* cancel,
           double timeout_seconds) {
    Result res;
    if (argv.empty()) return res;
    std::wstring cmd;
    std::vector<std::string> args = argv;
    // Un .cmd (installazione via npm) va lanciato tramite cmd.exe
    if (fs::path(args[0]).extension() == ".cmd") args.insert(args.begin(), {"cmd.exe", "/c"});
    for (const auto& a : args) append_quoted(cmd, widen(a));

    HANDLE in = open_handle(stdin_path, false);
    HANDLE out = open_handle(stdout_path, true);
    HANDLE err = open_handle(stderr_path, true);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in;
    si.hStdOutput = out;
    si.hStdError = err;
    PROCESS_INFORMATION pi{};
    std::wstring wcwd = widen(cwd);
    BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                             wcwd.empty() ? nullptr : wcwd.c_str(), &si, &pi);
    CloseHandle(in);
    CloseHandle(out);
    CloseHandle(err);
    if (!ok) {
        res.error = "impossibile avviare " + argv[0] + " (errore " + std::to_string(GetLastError()) + ")";
        return res;
    }
    res.started = true;
    auto start = std::chrono::steady_clock::now();
    const int epoch = g_epoch;
    while (WaitForSingleObject(pi.hProcess, 200) == WAIT_TIMEOUT) {
        double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if ((cancel && *cancel) || g_quit || g_epoch != epoch || (timeout_seconds > 0 && el > timeout_seconds)) {
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 5000);
            res.cancelled = true;
            if (!(cancel && *cancel) && !g_quit && g_epoch == epoch) res.error = "tempo massimo superato";
            break;
        }
    }
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    res.exit_code = int(code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return res;
}

} // namespace st::proc

#else // POSIX

#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace st::proc {

std::string find_executable(const std::string& name) {
    fs::path p(name);
    if (p.has_parent_path()) return access(name.c_str(), X_OK) == 0 ? name : "";
    std::vector<fs::path> dirs;
    if (const char* path = std::getenv("PATH")) {
        std::string s = path;
        size_t start = 0;
        while (start <= s.size()) {
            size_t end = s.find(':', start);
            if (end == std::string::npos) end = s.size();
            if (end > start) dirs.emplace_back(s.substr(start, end - start));
            start = end + 1;
        }
    }
    // Avviata fuori da un terminale l'app può non avere il PATH dell'utente
    if (const char* home = std::getenv("HOME")) dirs.push_back(fs::path(home) / ".local" / "bin");
    for (const char* d : {"/opt/homebrew/bin", "/usr/local/bin", "/usr/bin"}) dirs.emplace_back(d);
    for (const auto& d : dirs) {
        fs::path c = d / name;
        if (access(c.c_str(), X_OK) == 0) return c.string();
    }
    return "";
}

Result run(const std::vector<std::string>& argv, const std::string& cwd, const std::string& stdin_path,
           const std::string& stdout_path, const std::string& stderr_path, std::atomic<bool>* cancel,
           double timeout_seconds) {
    Result res;
    if (argv.empty()) return res;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
#if defined(__APPLE__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
    if (!cwd.empty()) posix_spawn_file_actions_addchdir_np(&fa, cwd.c_str());
#if defined(__APPLE__)
#pragma clang diagnostic pop
#endif
    posix_spawn_file_actions_addopen(&fa, 0, stdin_path.empty() ? "/dev/null" : stdin_path.c_str(), O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 1, stdout_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
    posix_spawn_file_actions_addopen(&fa, 2, stderr_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);

    std::vector<char*> args;
    for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
    args.push_back(nullptr);
    pid_t pid = 0;
    int rc = posix_spawn(&pid, argv[0].c_str(), &fa, nullptr, args.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    if (rc != 0) {
        res.error = "impossibile avviare " + argv[0] + " (errore " + std::to_string(rc) + ")";
        return res;
    }
    res.started = true;
    auto start = std::chrono::steady_clock::now();
    const int epoch = g_epoch;
    int status = 0;
    while (true) {
        pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) break;
        if (w < 0) {
            res.error = "waitpid fallita";
            return res;
        }
        double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if ((cancel && *cancel) || g_quit || g_epoch != epoch || (timeout_seconds > 0 && el > timeout_seconds)) {
            kill(pid, SIGTERM);
            waitpid(pid, &status, 0);
            res.cancelled = true;
            if (!(cancel && *cancel) && !g_quit && g_epoch == epoch) res.error = "tempo massimo superato";
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }
    res.exit_code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    return res;
}

} // namespace st::proc

#endif

namespace st::proc {

std::vector<std::string> pick_paths(bool folder, Pick kind, std::atomic<bool>* cancel) {
    std::vector<std::string> argv;
    bool exam = kind == Pick::Exam, archive = kind == Pick::Archive;
    std::string title = archive ? "Archivio di Studify da importare (.zip)" : exam ? "Foto o PDF dello svolgimento" : "File del materiale";
    std::string folder_title = kind == Pick::Install ? "Dove metto Studify?" : "Cartella del materiale";
#if defined(_WIN32)
    std::string ps =
        "[Console]::OutputEncoding = [Text.Encoding]::UTF8; Add-Type -AssemblyName System.Windows.Forms; ";
    if (folder)
        ps += "$d = New-Object System.Windows.Forms.FolderBrowserDialog; $d.Description = '" + folder_title + "'; "
              "if ($d.ShowDialog() -eq 'OK') { $d.SelectedPath }";
    else
        ps += std::string("$d = New-Object System.Windows.Forms.OpenFileDialog; $d.Multiselect = $") + (archive ? "false" : "true") +
              "; $d.Title = '" + title + "'; $d.Filter = '" +
              (archive ? "Archivio di Studify (.zip)|*.zip"
               : exam  ? "Svolgimento (foto, PDF)|*.pdf;*.jpg;*.jpeg;*.png;*.webp"
                       : "Materiale (PDF, LaTeX, testo, foto)|*.pdf;*.tex;*.md;*.txt;*.jpg;*.jpeg;*.png;*.heic") +
              "|Tutti i file|*.*'; if ($d.ShowDialog() -eq 'OK') { $d.FileNames -join \"`n\" }";
    argv = {find_executable("powershell"), "-NoProfile", "-STA", "-Command", ps};
#elif defined(__APPLE__)
    // activate: la finestra davanti a tutto, anche all'app a schermo intero
    if (folder)
        argv = {"/usr/bin/osascript", "-e", "activate", "-e", "POSIX path of (choose folder with prompt \"" + folder_title + "\")"};
    else if (archive)
        argv = {"/usr/bin/osascript", "-e", "activate", "-e", "POSIX path of (choose file with prompt \"" + title + "\" of type {\"zip\", \"public.zip-archive\"})"};
    else
        argv = {"/usr/bin/osascript", "-e", "activate", "-e", "set fs to choose file with prompt \"" + title + "\" with multiple selections allowed",
                "-e", "set out to \"\"", "-e", "repeat with f in fs", "-e", "set out to out & POSIX path of f & linefeed",
                "-e", "end repeat", "-e", "return out"};
#else
    std::string zenity = find_executable("zenity"), kdialog = find_executable("kdialog");
    if (!zenity.empty())
        argv = folder ? std::vector<std::string>{zenity, "--file-selection", "--directory", "--title=" + folder_title}
                      : archive ? std::vector<std::string>{zenity, "--file-selection", "--file-filter=*.zip", "--title=" + title}
                                : std::vector<std::string>{zenity, "--file-selection", "--multiple", "--separator=\n", "--title=" + title};
    else if (!kdialog.empty())
        argv = folder ? std::vector<std::string>{kdialog, "--getexistingdirectory", "."}
                      : archive ? std::vector<std::string>{kdialog, "--getopenfilename", ".", "*.zip"}
                                : std::vector<std::string>{kdialog, "--getopenfilename", ".", "--multiple", "--separate-output"};
#endif
    std::vector<std::string> out;
    if (argv.empty() || argv[0].empty()) return out;
    fs::path tmp = fs::temp_directory_path() / "studify_pick.txt";
    fs::path err = fs::temp_directory_path() / "studify_pick.err";
    Result r = run(argv, "", "", tmp.string(), err.string(), cancel, 0);
    if (!r.started || r.exit_code != 0) return out;
    std::ifstream in(tmp, std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.size() >= 3 && (unsigned char)line[0] == 0xEF && (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF)
            line = line.substr(3); // BOM di PowerShell
        if (!line.empty()) out.push_back(line);
    }
    // Una cartella scelta su macOS finisce con "/"
    for (auto& p : out)
        if (p.size() > 1 && (p.back() == '/' || p.back() == '\\')) p.pop_back();
    return out;
}

void reveal_in_system(const std::string& path) {
#if defined(_WIN32)
    std::vector<std::string> argv = {find_executable("explorer"), "/select," + fs::path(path).make_preferred().string()};
#elif defined(__APPLE__)
    std::vector<std::string> argv = {"/usr/bin/open", "-R", path};
#else
    std::vector<std::string> argv = {find_executable("xdg-open"), fs::path(path).parent_path().string()};
#endif
    if (argv[0].empty()) return;
    std::thread([argv] {
        fs::path null_out = fs::temp_directory_path() / "studify_open.log";
        run(argv, "", "", null_out.string(), null_out.string(), nullptr, 60);
    }).detach();
}

void open_with_system(const std::string& path) {
#if defined(_WIN32)
    std::vector<std::string> argv = {find_executable("cmd"), "/c", "start", "", path};
#elif defined(__APPLE__)
    std::vector<std::string> argv = {"/usr/bin/open", path};
#else
    std::vector<std::string> argv = {find_executable("xdg-open"), path};
#endif
    if (argv[0].empty()) return;
    std::thread([argv] {
        fs::path null_out = fs::temp_directory_path() / "studify_open.log";
        run(argv, "", "", null_out.string(), null_out.string(), nullptr, 60);
    }).detach();
}

} // namespace st::proc
