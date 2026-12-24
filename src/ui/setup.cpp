#include "ui/setup.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <mutex>
#include <random>
#include <thread>

#include <raylib.h>

#include "ai/process.hpp"
#include "core/install.hpp"
#include "core/paths.hpp"
#include "ui/ui.hpp"
#ifdef __APPLE__
#include "ui/macos.hpp"
#endif

namespace fs = std::filesystem;
namespace col = ui::col;
using namespace st;

namespace sapp {

namespace {

#ifdef __APPLE__
constexpr bool kHasMenu = false; // un'app in Applicazioni è già dove si cercano le app
#else
constexpr bool kHasMenu = true;
#endif

struct Program {
    std::string key, name;
    bool present = false, wanted = false;
};

// Ciò che si fa, in un thread suo; la finestra legge a che punto è
class Setup {
public:
    explicit Setup(const std::string& root)
        : script_(root + "/programmi.sh"), payload_(install::payload(GetApplicationDirectory())), before(install::installed()) {
        choice = before;
        if (choice.folder.empty()) choice.folder = install::default_folder();
        choice.version = STUDIFY_NUMBER;
        if (before.folder.empty()) return;
        std::error_code ec;
        if (fs::equivalent(payload_, before.folder, ec)) return; // aperto da dov'è installato: non ha da dove copiarsi
        int order = install::compare_versions(before.version, choice.version);
        proposal = order == 0  ? "Ripara: rimette i file di Studify com'erano"
                   : order < 0 ? "Aggiorna alla versione " + choice.version
                               : "Torna alla versione " + choice.version + ", più vecchia di quella installata";
    }

    void list() {
        start([this] {
            { std::lock_guard lock(mutex_); programs_.clear(); }
            run_script({"--elenca"});
        });
    }
    void install() {
        start([this] {
            tell(0, "Copio Studify", "");
            auto began = std::chrono::steady_clock::now();
            std::string error = install::install(payload_, choice, [&](double part) {
                double spent = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
                bool known = spent > 1 && part > 0.05 && part < 1; // prima di un secondo la stima non dice niente
                tell(int(100 * part), "Copio Studify", known ? install::in_words(int(spent * (1 - part) / part)) : "");
            });
            if (!error.empty()) return fail(error);
            std::string keys;
            for (const Program& p : programs())
                if (p.wanted) keys += (keys.empty() ? "" : " ") + p.key;
            if (keys.empty()) return;
            tell(0, "Programmi che Studify usa", "");
            run_script({"--installa", keys});
        });
    }
    void uninstall(bool with_data) {
        start([this, with_data] {
            tell(0, "Tolgo Studify", "");
            if (std::string error = install::uninstall(with_data); !error.empty()) return fail(error);
            tell(100, "Tolgo Studify", "");
        });
    }
    // Vero una volta sola, quando il lavoro finisce
    bool finished() {
        if (!work_.valid() || work_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
        work_.get();
        return true;
    }
    bool busy() const { return work_.valid(); }
    void wait() { if (work_.valid()) work_.get(); }

    std::vector<Program> programs() { std::lock_guard lock(mutex_); return programs_; }
    void want(size_t i, bool wanted) { std::lock_guard lock(mutex_); programs_[i].wanted = wanted; }
    void want_only(const std::string& key) { std::lock_guard lock(mutex_); programs_.push_back({key, key, false, true}); }
    std::string problem() { std::lock_guard lock(mutex_); return problem_; }
    std::vector<std::string> failed() { std::lock_guard lock(mutex_); return failed_; }
    struct State { int percent = 0; std::string what, left; };
    State state() { std::lock_guard lock(mutex_); return state_; }

private:
    std::string script_, payload_;

public:
    install::Record before, choice;
    std::string proposal; // «Aggiorna alla versione…», «Ripara…»; vuota se si può solo disinstallare (o installare)

private:
    template <class F> void start(F work) {
        { std::lock_guard lock(mutex_); problem_.clear(), failed_.clear(), state_ = {}; }
        work_ = std::async(std::launch::async, work);
    }
    void tell(int percent, const std::string& what, const std::string& left) {
        std::lock_guard lock(mutex_);
        state_ = {percent, what, left};
    }
    void fail(const std::string& error) { std::lock_guard lock(mutex_); problem_ = error; }

    // Le righe di programmi.sh: «@@percentuale|che cosa fa|secondi», «!!non riuscito», «chiave|1 o 0|nome»
    void on_line(const std::string& line) {
        if (line.compare(0, 2, "!!") == 0) {
            std::lock_guard lock(mutex_);
            failed_.push_back(line.substr(2));
        } else if (line.compare(0, 2, "@@") == 0) {
            size_t a = line.find('|'), b = line.find('|', a + 1);
            if (a == std::string::npos || b == std::string::npos) return;
            std::string left = line.substr(b + 1);
            tell(std::atoi(line.c_str() + 2), line.substr(a + 1, b - a - 1),
                 left.empty() ? "" : install::in_words(std::atoi(left.c_str())) + " per questo programma");
        } else if (size_t p = line.find('|'); p != std::string::npos && p + 2 < line.size() && line[p + 2] == '|' &&
                                              (line[p + 1] == '0' || line[p + 1] == '1')) {
            bool present = line[p + 1] == '1';
            std::lock_guard lock(mutex_);
            programs_.push_back({line.substr(0, p), line.substr(p + 3), present, !present});
        }
    }

    // L'uscita va su un file, che si legge mentre cresce
    void run_script(const std::vector<std::string>& args) {
        std::error_code ec;
        fs::path dir = fs::temp_directory_path() / ("studify-setup-" + std::to_string(std::random_device{}()));
        if (!fs::create_directory(dir, ec)) return;
        fs::path out = dir / "uscita.txt";
        std::vector<std::string> argv = {proc::find_executable("bash"), script_};
        argv.insert(argv.end(), args.begin(), args.end());
        auto process = std::async(std::launch::async, [&] { return proc::run(argv, "", "", out.string(), (dir / "errori.txt").string()); });
        std::streamoff read = 0;
        for (bool last = false; !last;) {
            last = process.wait_for(std::chrono::milliseconds(150)) == std::future_status::ready;
            std::ifstream in(out, std::ios::binary);
            in.seekg(read);
            std::string line;
            while (std::getline(in, line) && !in.eof()) { // una riga senza a capo non è finita
                read = in.tellg();
                on_line(line);
            }
        }
        proc::Result r = process.get();
        if (!r.started) std::fprintf(stderr, "programmi.sh: %s\n", r.error.c_str());
        fs::remove_all(dir, ec);
    }

    std::mutex mutex_;
    std::vector<Program> programs_;
    std::string problem_;
    std::vector<std::string> failed_;
    State state_;
    std::future<void> work_;
};

std::string value(const std::vector<std::string>& args, const std::string& name) {
    auto it = std::find(args.begin(), args.end(), name);
    return it == args.end() || it + 1 == args.end() ? "" : *(it + 1);
}
bool has(const std::vector<std::string>& args, const std::string& name) { return std::find(args.begin(), args.end(), name) != args.end(); }

int run_silently(Setup& setup, const std::vector<std::string>& args) {
    if (install::app_open()) {
        std::printf("Studify è aperto: chiudilo e riprova.\n");
        return 1;
    }
    if (std::string folder = value(args, "--cartella"); !folder.empty())
        setup.choice.folder = install::folder_for(fs::absolute(folder).string());
    std::string key;
    for (char c : value(args, "--programmi") + " ") {
        if (c != ' ') key += c;
        else if (!key.empty()) setup.want_only(key), key.clear();
    }
    if (has(args, "--disinstalla")) setup.uninstall(false);
    else setup.install();
    setup.wait();
    for (const auto& name : setup.failed()) std::printf("Non installato: %s\n", name.c_str());
    std::string problem = setup.problem();
    std::printf("%s\n", problem.empty() ? ("Fatto: " + setup.choice.folder).c_str() : problem.c_str());
    return problem.empty() && setup.failed().empty() ? 0 : 1;
}

void open_app(const std::string& folder) {
#ifdef __APPLE__
    proc::open_with_system(folder);
    std::this_thread::sleep_for(std::chrono::seconds(1)); // open parte in un thread suo
#else
    // Staccato da noi, che stiamo per chiuderci: la shell lo lancia e se ne va
    fs::path null = fs::temp_directory_path() / "studify_open.log";
    proc::run({proc::find_executable("sh"), "-c", "nohup \"$1\" >/dev/null 2>&1 &", "sh", install::program(folder)}, "", "", null.string(), null.string());
#endif
}

// ---------------------------------------------------------------- la finestra

enum class Page { Start, Choice, Where, Programs, Remove, Work, Done };
constexpr int kW = 720, kH = 520;
constexpr float kLeft = 40, kWidth = kW - 2 * kLeft;

class Window {
public:
    Window(Setup& setup, Texture2D icon) : s(setup), icon_(icon) {
        page = s.before.folder.empty() ? Page::Start : Page::Choice;
        removing = page == Page::Choice && s.proposal.empty();
        // Per le foto: una pagina precisa, senza fare niente
        std::string at = std::getenv("STUDIFY_SETUP") ? std::getenv("STUDIFY_SETUP") : "";
        if (at == "dove") page = Page::Where;
        if (at == "programmi") listing = only_look = true, s.list();
        if (at == "disinstalla") page = Page::Remove, removing = true;
        if (at == "fine") page = Page::Done;
    }
    bool close = false;
    bool busy() const { return s.busy() || picker_.valid(); }

    void draw() {
        if (s.finished()) {
            if (listing) after_list();
            else page = Page::Done;
        }
        if (picker_.valid() && picker_.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
            if (auto picked = picker_.get(); !picked.empty()) s.choice.folder = install::folder_for(picked[0]), notice.clear();
        DrawTexturePro(icon_, {0, 0, float(icon_.width), float(icon_.height)}, {kLeft, 30, 64, 64}, {0, 0}, 0, WHITE);
        ui::text(title(), kLeft + 84, 46, 30, col::text, true);
        y = 124;
        switch (page) {
        case Page::Start:
            words("Studiare come in un roguelike: ogni sessione è una run fatta di stanze, con cuori, oggetti e boss.\n\n"
                  "Scegli dove metterlo e quali installare dei programmi che mancano. Per aggiornarlo, ripararlo o "
                  "disinstallarlo si riapre questo Setup: i file di salvataggio stanno a parte e restano dove sono.");
            break;
        case Page::Choice:
            words("C'è la versione " + s.before.version + ". Che cosa vuoi fare? I tuoi file di salvataggio restano dove sono.");
            if (!s.proposal.empty() && option(s.proposal, !removing)) removing = false;
            if (option("Disinstalla Studify", removing)) removing = true;
            break;
        case Page::Where: {
            Rectangle box{kLeft, y, kWidth - 130, 42};
            DrawRectangleRounded(box, 0.2f, 8, col::panel_hi);
            ui::text(ui::ellipsize(s.choice.folder, box.width - 24, 18), box.x + 12, box.y + 11, 18, col::text);
            if (ui::button({box.x + box.width + 14, y, 116, 40}, "Cambia...", !busy(), col::panel_hi, 18)) pick_folder();
            y += 66;
            check("Aggiungi un'icona sulla scrivania", s.choice.desktop);
            if (kHasMenu) check("Aggiungi al menu delle applicazioni", s.choice.menu);
            break;
        }
        case Page::Programs: {
            words("Alcuni mancano: quali installo? Senza Claude Code non c'è il Demiurgo, che costruisce i world; Poppler gli "
                  "serve per leggere i PDF, TeX per scrivere le prove. TeX può richiedere parecchi minuti.");
            auto list = s.programs();
            for (size_t i = 0; i < list.size(); ++i) {
                if (list[i].present) {
                    ui::draw_check(kLeft + 23, y + 13, 18, col::green);
                    ui::text(list[i].name + ": c'è già", kLeft + 62, y + 3, 19, col::dim);
                    y += 38;
                } else if (bool wanted = list[i].wanted; check(list[i].name, wanted)) {
                    s.want(i, wanted);
                }
            }
            break;
        }
        case Page::Remove:
            words("Tolgo Studify da " + s.choice.folder + ". I programmi che usa (TeX, Poppler, Git, Claude Code) restano.");
            check("Cancella anche i miei file di salvataggio", with_data);
            if (with_data) words("Tutti e tre, con i world, il materiale, i progressi e lo storico. Non si recuperano.", col::orange);
            break;
        case Page::Work: {
            auto now = s.state();
            words(now.what);
            ui::progress_bar({kLeft, y, kWidth, 16}, now.percent / 100.f, col::gold);
            y += 32;
            words(std::to_string(now.percent) + "%" + (now.left.empty() ? "" : ", " + now.left), col::dim);
            break;
        }
        case Page::Done: {
            if (!s.problem().empty()) { words(s.problem(), col::orange); break; }
            if (removing) { words(with_data ? "Anche i tuoi file di salvataggio sono stati cancellati." : "I tuoi file di salvataggio sono dov'erano."); break; }
            if (auto failed = s.failed(); !failed.empty()) {
                std::string text = "Questi programmi però non si sono installati:";
                for (const auto& name : failed) text += "\n- " + name;
                words(text + "\nRiapri il Setup per riprovare, o installali a mano.", col::orange);
            }
            words("Se non l'hai mai fatto, apri un terminale e lancia «claude» una volta: serve per l'accesso del Demiurgo.");
        }
        }
        if (listing) words("Controllo quali programmi ci sono già...", col::dim);
        if (!notice.empty()) words(notice, col::orange);
        buttons();
    }

private:
    Setup& s;
    Texture2D icon_;
    Page page;
    bool removing = false, with_data = false, listing = false;
    bool only_look = false; // per le foto: la pagina dei programmi si vede e basta, non si prosegue
    std::string notice;
    float y = 0;
    std::future<std::vector<std::string>> picker_;

    std::string title() {
        switch (page) {
        case Page::Start: return std::string("Installa Studify ") + STUDIFY_NUMBER;
        case Page::Choice: return "Studify è già installato";
        case Page::Where: return "Dove lo metto?";
        case Page::Programs: return "Programmi che Studify usa";
        case Page::Remove: return "Disinstalla Studify";
        case Page::Work: return removing ? "Disinstallo Studify" : "Installo Studify";
        case Page::Done: return !s.problem().empty() ? "Non riuscito" : removing ? "Studify è disinstallato" : "Studify è installato";
        }
        return "";
    }
    void words(const std::string& t, Color c = col::text) { y += ui::text_wrapped(t, kLeft, y, kWidth, 19, c) + 16; }
    bool check(const std::string& label, bool& on) { // sì o no
        bool changed = ui::toggle({kLeft, y, 46, 26}, on);
        ui::text(label, kLeft + 62, y + 3, 19, col::text);
        y += 38;
        return changed;
    }
    bool option(const std::string& label, bool on) { // una fra più
        Vector2 c{kLeft + 13, y + 13};
        bool hover = CheckCollisionPointRec(GetMousePosition(), {kLeft, y, kWidth, 28});
        DrawCircleV(c, 11, hover ? col::line : col::panel_hi);
        if (on) DrawCircleV(c, 6, col::gold);
        ui::text(label, kLeft + 38, y + 3, 19, col::text);
        if (hover) ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
        y += 38;
        return hover && IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
    }
    void pick_folder() {
        notice.clear();
#ifdef __APPLE__
        if (auto picked = macos::pick_paths(GetWindowHandle(), true, proc::Pick::Install); !picked.empty())
            s.choice.folder = install::folder_for(picked[0]);
#else
        if (proc::find_executable("zenity").empty() && proc::find_executable("kdialog").empty()) {
            notice = "Per scegliere la cartella serve zenity o kdialog. Da un terminale: sh Studify-Setup.run --senza-finestre --cartella <dove>";
            return;
        }
        picker_ = std::async(std::launch::async, [] { return proc::pick_paths(true, proc::Pick::Install); });
#endif
    }
    void start() {
        if (install::app_open()) {
            notice = "Studify è aperto: chiudilo, poi riprova.";
            return;
        }
        page = Page::Work;
        if (removing) s.uninstall(with_data);
        else s.install();
    }
    void after_list() {
        listing = false;
        auto list = s.programs();
        if (only_look || std::any_of(list.begin(), list.end(), [](const Program& p) { return !p.present; })) page = Page::Programs;
        else start();
    }
    void next() {
        notice.clear();
        switch (page) {
        case Page::Start:
        case Page::Choice: page = removing ? Page::Remove : Page::Where; break;
        case Page::Where:
            notice = install::objection(s.choice.folder);
            if (notice.empty()) listing = true, s.list();
            break;
        case Page::Programs:
        case Page::Remove: start(); break;
        case Page::Done:
            if (!removing && s.problem().empty()) open_app(s.choice.folder);
            close = true;
            break;
        case Page::Work: break;
        }
    }
    void buttons() {
        if (page == Page::Work) return;
        const float by = kH - 66, h = 42;
        DrawRectangle(0, kH - 86, kW, 1, col::line);
        bool opens = page == Page::Done && !removing && s.problem().empty();
        std::string label = page == Page::Programs ? "Installa" : page == Page::Remove ? "Disinstalla" : opens ? "Apri Studify" : page == Page::Done ? "Chiudi" : "Avanti";
        float x = kW - kLeft - 160;
        bool enter = !busy() && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER));
        Page here = page;
        if (ui::button({x, by, 160, h}, label, !busy(), col::red, 19) || enter) next();
        if (page != here) return;
        if (page != Page::Done || opens) {
            x -= 130;
            if (ui::button({x, by, 116, h}, page == Page::Done ? "Chiudi" : "Annulla", !busy(), col::panel_hi, 18)) close = true;
        }
        if (page == Page::Where || page == Page::Programs || page == Page::Remove) {
            x -= 130;
            if (ui::button({x, by, 116, h}, "Indietro", !busy(), col::panel_hi, 18)) {
                notice.clear();
                page = page == Page::Programs ? Page::Where : s.before.folder.empty() ? Page::Start : Page::Choice;
            }
        }
    }
};

} // namespace

bool setup_asked(const std::vector<std::string>& args) {
    if (has(args, "--setup")) return true;
#ifdef __APPLE__
    return fs::path(install::payload(GetApplicationDirectory())).filename().string().compare(0, 8, "Installa") == 0;
#else
    return false;
#endif
}

int setup_main(const std::vector<std::string>& args, const std::string& root) {
    Setup setup(root);
    if (has(args, "--senza-finestre")) return run_silently(setup, args);

#ifdef __APPLE__
    SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_WINDOW_HIGHDPI);
#else
    SetConfigFlags(FLAG_MSAA_4X_HINT);
#endif
    SetTraceLogLevel(LOG_WARNING);
    InitWindow(kW, kH, "Installazione di Studify");
    if (!IsWindowReady()) {
        std::printf("La finestra non si apre: prova con --senza-finestre\n");
        return 1;
    }
    SetExitKey(KEY_NULL);
    SetTargetFPS(30);
    ui::init_fonts(root);
    Texture2D icon = LoadTexture((root + "/studify.png").c_str());
    SetTextureFilter(icon, TEXTURE_FILTER_BILINEAR);
    int code = 0;
    {
        Window window(setup, icon);
        const char* shot = std::getenv("STUDIFY_SHOT"); // come nell'app: la foto e si chiude
        const char* at = std::getenv("STUDIFY_SHOT_AT");
        while (!window.close && (!WindowShouldClose() || setup.busy())) { // un lavoro non si lascia a metà
            ui::begin_frame();
            BeginDrawing();
            ClearBackground(col::bg);
            window.draw();
            ui::end_frame();
            EndDrawing();
            if (shot && GetTime() > (at ? std::atof(at) : 2.0)) {
                TakeScreenshot(shot);
                break;
            }
        }
        proc::request_quit(); // la finestra per scegliere la cartella, se è ancora aperta
        setup.wait();
        code = setup.problem().empty() ? 0 : 1;
    }
    UnloadTexture(icon);
    ui::unload_fonts();
    CloseWindow();
    return code;
}

} // namespace sapp
