// Il Demiurgo da terminale, senza interfaccia: utile per costruire o riprendere un world e per il debug.
//
//   studify_demiurge new <cartella_materiale> "<Nome materia>" [AAAA-MM-GG]
//   studify_demiurge quick <cartella_materiale> "<Nome>"   partita rapida, preparata dall'Enigmista
//     (nell'ultimo file di salvataggio aperto nell'app; STUDIFY_SLOT=2 per sceglierne un altro)
//   studify_demiurge run <cartella_world>
//   studify_demiurge boss <cartella_world> [lacune]   prova della sfida al Demiurgo, o esercizi per le lacune
//   studify_demiurge grade <cartella_world> <foto o pdf>...   corregge un elaborato della prova del boss finale
//   studify_demiurge test <cartella_world> <argomento>   prepara il test d'ingresso di un argomento
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <string>
#include <thread>

#include "ai/demiurge.hpp"
#include "ai/forge.hpp"
#include "ai/master.hpp"
#include "ai/types.hpp"
#include "core/paths.hpp"
#include "save/save.hpp"

namespace fs = std::filesystem;
using namespace st;

static int run(const std::string& world_dir) {
    Settings settings;
    ai::Demiurge d(STUDIFY_ROOT, world_dir, settings);
    d.start(true); // da terminale si riparte subito: chi lo lancia sa se il limite è passato
    while (true) {
        std::this_thread::sleep_for(std::chrono::seconds(2));
        ai::Status s = d.status();
        // Le righe di log nuove (il buffer tiene le ultime 12)
        static std::vector<std::string> last;
        for (const auto& line : s.log)
            if (std::find(last.begin(), last.end(), line) == last.end()) std::printf("  %s\n", line.c_str());
        last = s.log;
        char line[160];
        if (s.waiting_until > 0) {
            std::time_t t = std::time_t(s.waiting_until);
            char when[32];
            std::strftime(when, sizeof when, "%d/%m %H:%M", std::localtime(&t));
            std::snprintf(line, sizeof line, "[limite di Claude] in attesa fino a %s", when);
        } else {
            std::snprintf(line, sizeof line, "[%s] %d/%d, sub-agenti attivi %d, costo indicativo $%.2f",
                          ai::phase_name(s.phase), s.done, s.total, s.active, s.cost_usd);
        }
        static std::string previous;
        if (previous != line) std::printf("%s\n", line), previous = line;
        std::fflush(stdout);
        if (!s.running) return s.finished ? 0 : 1;
    }
}

int main(int argc, char** argv) {
    if (argc >= 4 && (std::string(argv[1]) == "new" || std::string(argv[1]) == "quick")) {
        bool quick = std::string(argv[1]) == "quick";
        ai::WorldMeta meta;
        meta.material_dir = fs::absolute(argv[2]).string();
        meta.name = argv[3];
        meta.quick = quick;
        if (argc >= 5) meta.exam_date = argv[4];
        std::string error;
        // Nei dati dell'app (core/paths.hpp): l'ultimo file aperto, o quello di STUDIFY_SLOT
        std::string data = user_data_dir();
        int slot = std::getenv("STUDIFY_SLOT") ? std::clamp(std::atoi(std::getenv("STUDIFY_SLOT")), 1, kSaveSlots) : last_slot(data);
        std::string dir = ai::create_world(slot_dir(data, slot) + (quick ? "/quick" : "/worlds"), meta, &error);
        if (dir.empty()) {
            std::fprintf(stderr, "%s\n", error.c_str());
            return 1;
        }
        std::printf("%s in %s\n", quick ? "Partita rapida creata" : "World creato", dir.c_str());
        return run(dir);
    }
    if (argc >= 3 && std::string(argv[1]) == "run") return run(fs::absolute(argv[2]).string());
    if (argc >= 3 && std::string(argv[1]) == "boss") {
        ai::ForgeMode mode = argc >= 4 && std::string(argv[3]) == "lacune" ? ai::ForgeMode::Gaps : ai::ForgeMode::Demiurge;
        ai::BossForge forge(STUDIFY_ROOT, fs::absolute(argv[2]).string(), Settings{}, mode);
        forge.start();
        std::string last;
        while (true) {
            std::this_thread::sleep_for(std::chrono::seconds(2));
            ai::ForgeStatus s = forge.status();
            if (s.step != last) std::printf("%s\n", s.step.c_str()), last = s.step, std::fflush(stdout);
            if (!s.running) {
                if (s.ready) std::printf("Fatto: %s\n", s.step.c_str());
                else std::printf("ERRORE: %s\n", s.error.c_str());
                return s.ready ? 0 : 1;
            }
        }
    }
    if (argc >= 3 && std::string(argv[1]) == "types") {
        auto r = ai::assign_exercise_types(STUDIFY_ROOT, fs::absolute(argv[2]).string(), Settings{}, [](const std::string& s) { std::printf("%s\n", s.c_str()); });
        if (!r.ok) {
            std::fprintf(stderr, "ERRORE: %s\n", r.error.c_str());
            return 1;
        }
        return 0;
    }
    if (argc >= 4 && std::string(argv[1]) == "master") {
        std::string dir = fs::absolute(argv[2]).string();
        auto r = ai::prepare_master(STUDIFY_ROOT, dir, load_progress(dir), Settings{}, argv[3], true);
        if (!r.ok) {
            std::fprintf(stderr, "ERRORE: %s\n", r.error.c_str());
            return 1;
        }
        return 0;
    }
    if (argc >= 4 && std::string(argv[1]) == "grade") {
        std::string world = fs::absolute(argv[2]).string();
        auto fb = ai::load_final_boss(world);
        if (!fb) {
            std::fprintf(stderr, "questo world non ha ancora la prova del boss finale\n");
            return 1;
        }
        std::vector<std::string> files;
        for (int i = 3; i < argc; ++i) files.push_back(fs::absolute(argv[i]).string());
        auto g = ai::grade_exam(STUDIFY_ROOT, world, Settings{}, (fs::path(fb->dir) / "prova.pdf").string(),
                                (fs::path(fb->dir) / "soluzioni.pdf").string(), fb->labels, fb->points, files);
        if (!g.ok) {
            std::fprintf(stderr, "ERRORE: %s\n", g.error.c_str());
            return 1;
        }
        for (const auto& e : g.exercises)
            std::printf("%-14s %4.1f / %2.0f  %s\n", e.value("label", std::string()).c_str(), e.value("points", 0.0),
                        e.value("max", 0.0), e.value("comment", std::string()).c_str());
        std::printf("\nVOTO %.1f/30\n%s\n", g.grade, g.feedback.c_str());
        return 0;
    }
    std::fprintf(stderr,
                 "uso:\n  %s new <cartella_materiale> \"<Nome materia>\" [AAAA-MM-GG]\n  %s quick <cartella_materiale> \"<Nome>\"\n"
                 "  %s run <cartella_world>\n  %s boss <cartella_world> [lacune]\n  %s grade <cartella_world> <foto o pdf>...\n"
                 "  %s test <cartella_world> <argomento>\n",
                 argv[0], argv[0], argv[0], argv[0], argv[0], argv[0]);
    return 2;
}
