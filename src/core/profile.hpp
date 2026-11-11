#pragma once
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace st {

constexpr double kTokenMinutes = 10.0;
constexpr double kMegatokenMinutes = 30.0;
constexpr double kMealMinutes = 50.0; // uscita pasto: gratis, al più kMealsPerDay al giorno
constexpr int kMealsPerDay = 2;

// Premio del meta shop. "token" aggiunge un token; "session" apre una sessione di svago senza durata fissa.
struct RewardDef {
    std::string id;
    std::string name;
    std::string kind; // "token" | "session"
    double default_minutes = 20;
    bool fixed = false;     // durata fissa (un video): il prezzo non segue il tempo reale
    double min_minutes = 0; // durata minima contata (una run di Isaac persa subito si ricomincia)
};

struct LeisureSession {
    std::string reward_id;
    double start = 0;
    double price = 0;
};

// Tutto ciò che sopravvive alle run.
struct Profile {
    double score = 0; // minuti di studio incassati, da spendere nel meta shop
    int tokens = 0;
    int megatokens = 0;
    // Stelline e diamanti degli argomenti già venduti al supermarket: 3 stelline un token, 3 diamanti un megatoken
    int stars_sold = 0, diamonds_sold = 0;
    std::string meals_day; // AAAA-MM-GG dell'ultima uscita pasto
    int meals_used = 0;    // uscite pasto usate quel giorno
    double total_study_seconds = 0; // cronometro totale: solo tempo dentro le stanze
    int rooms_cleared = 0;
    int runs_completed = 0;
    int runs_lost = 0;
    double exchange_rate = 1.0; // minuti di studio per minuto di svago (l'inflazione lo cambierà)
    std::string selected_world;
    std::map<std::string, std::vector<double>> leisure_history; // minuti reali per premio
    std::optional<LeisureSession> active_session;
    int streak_seen = 0; // la serie di giorni di fila già festeggiata nel riepilogo: quando la serie la supera, si festeggia
};

std::vector<RewardDef> load_meta_shop(const std::string& path);

// Durata media degli ultimi utilizzi reali, o quella di default se non ce ne sono.
double average_minutes(const Profile& p, const RewardDef& r);
double price(const Profile& p, const RewardDef& r);

bool buy(Profile& p, const RewardDef& r, double now);
// Chiude la sessione di svago aperta e ne registra la durata. Ritorna i minuti.
double end_session(Profile& p, double now);

} // namespace st
