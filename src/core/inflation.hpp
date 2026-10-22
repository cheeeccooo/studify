#pragma once
#include <string>

#include "world/world.hpp"

// Inflazione (DESIGN.md §13): quanto si è in ritardo sull'esame decide quanto costa lo svago.
// pressione = ritmo necessario / ritmo reale. Sopra 1 si è in ritardo.
namespace st {

struct Pressure {
    std::string world;
    int days_left = -1;          // -1: nessuna data d'esame
    double remaining_minutes = 0; // studio che manca al platino (come platinum_eta)
    double needed_per_day = 0;
    double actual_per_day = 0;
    double pressure = 1;
};

constexpr double kBaseExchangeRate = 2.0;

// Minuti studiati negli ultimi `days` giorni, dal log degli eventi (stanze completate, con l'autocorrezione).
double study_minutes_last_days(const std::string& log_path, double now, int days);
// Giorni interi da adesso alla data AAAA-MM-GG (almeno 1 se nel futuro, -1 se non valida o passata).
int days_until_date(const std::string& date, double now);
Pressure world_pressure(const World& w, const WorldProgress& p, double actual_per_day, double now);

// Il ritmo di studio su un world (stanze e autocorrezione): minuti al giorno negli ultimi 7 giorni (o da quando lo si è iniziato, se è più
// recente). Le stanze registrate prima che il log dicesse il world contano per il ritmo complessivo.
struct StudyRate {
    double per_day = 0;
    bool per_world = false; // false: ritmo complessivo, su tutti i world
};
StudyRate world_study_rate(const std::string& log_path, const std::string& world_dir, double now);

// Quanto manca al platino (DESIGN.md §3.7) e a che data ci si arriva continuando al ritmo attuale (days = -1 se il
// ritmo non basta per una stima). Teoria con la velocità misurata per difficoltà; esercizi del set essenziale con la
// velocità sugli esercizi e i tentativi attesi dalla padronanza, più la loro autocorrezione alla velocità di
// correzione; test d'ingresso per gli argomenti già studiati; la durata della prova del boss finale.
struct PlatinumEta {
    double minutes = 0;
    double theory = 0, exercises = 0, correction = 0, boss = 0; // le parti di minutes
    bool calibrated = false; // la velocità personale è già misurata (fatte le stanze di calibrazione)
    double days = -1;
    StudyRate rate;
};
PlatinumEta platinum_eta(const World& w, const WorldProgress& p, const StudyRate& rate);

// Tasso di cambio del meta shop dato la pressione più alta tra i world
double exchange_rate_for(double pressure);
// Moltiplicatore delle coins in run: sotto pressione si guadagna di più
double coin_multiplier_for(double pressure);

} // namespace st
