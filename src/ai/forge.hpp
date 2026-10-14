#pragma once
#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "core/run.hpp"
#include "core/settings.hpp"

// La forgia del boss finale: il Demiurgo (o l'Enigmista) scrive la sua prova d'esame in LaTeX con le
// soluzioni, e l'app la compila con TeX Live. Tutto finisce in <world>/boss/.
namespace st::ai {

struct ForgeStatus {
    bool running = false;
    bool ready = false;   // boss.json, prova.pdf e soluzioni.pdf pronti
    bool failed = false;
    std::string error;
    std::string step;     // cosa sta facendo, per l'interfaccia
    double waiting_until = 0;
};

// La prova già pronta, se c'è.
std::optional<FinalBoss> load_final_boss(const std::string& world_dir);
// Cancella la prova (per farne scrivere una nuova).
void discard_final_boss(const std::string& world_dir);
// Percorso di latexmk o pdflatex, cercando anche nelle cartelle standard di TeX Live.
std::string find_tex(const std::string& name);

class BossForge {
public:
    BossForge(std::string root, std::string world_dir, Settings settings, bool enigmista);
    ~BossForge();
    BossForge(const BossForge&) = delete;
    BossForge& operator=(const BossForge&) = delete;

    void start();
    void stop();
    ForgeStatus status() const;
    const std::string& world_dir() const { return world_dir_; }

private:
    void run();
    void set_step(const std::string& s);
    bool compile(const std::string& name, std::string* log_tail);

    std::string root_, world_dir_, dir_;
    Settings settings_;
    bool enigmista_;
    mutable std::mutex mu_;
    ForgeStatus st_;
    std::atomic<bool> cancel_{false};
    std::thread thread_;
};

} // namespace st::ai
