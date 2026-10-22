#pragma once
#include <string>
#include <vector>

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

// Tasso di cambio (minuti di studio per un minuto di svago) = pressione^0,7: 1 quando si studia quanto serve, sale con
// continuità man mano che si studia meno (con il necessario a 8 ore: ~4,3 con un'ora al giorno, ~9 con 20 minuti),
// scende fino a 0,5 quando si è avanti. Il ritmo reale non scende mai sotto 20 minuti al giorno, quindi il massimo
// (10) di fatto non si tocca: niente zone piatte.
constexpr double kBaseExchangeRate = 1.0, kMinExchangeRate = 0.5, kMaxExchangeRate = 10.0;
constexpr double kMinPressure = 0.25, kMaxPressure = 30.0, kRateExponent = 0.7;

// Il ritmo di studio: minuti al giorno (stanze e autocorrezione, dal log) negli ultimi 5 giorni, pesati con continuità:
// un minuto studiato adesso pesa 5, uno di 5 giorni fa 0, in mezzo in proporzione. Così una giornata buona si sente
// subito e il ritmo (e il tasso) cambia piano, ora dopo ora, invece che a scatti.
constexpr int kPaceDays = 5;
double study_pace(const std::string& log_path, double now);
// Giorni interi da adesso alla data AAAA-MM-GG (almeno 1 se nel futuro, -1 se non valida o passata).
int days_until_date(const std::string& date, double now);
Pressure world_pressure(const World& w, const WorldProgress& p, double actual_per_day, double now);

// Il ritmo di studio su un world, pesato come study_pace (o da quando lo si è iniziato, se è più recente). Le stanze
// registrate prima che il log dicesse il world contano per il ritmo complessivo.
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
    // Piani di run che mancano, circa (prova finale esclusa: è una sfida a parte), e minuti di un piano compresa
    // l'autocorrezione
    double floors = 0, floor_minutes = 0;
};
// Minuti di stanza in un piano, circa: 5,5 stanze da 15-25 minuti (qualcuna grande, 30-45) più il boss (45-60)
constexpr double kFloorRoomMinutes = 170;
PlatinumEta platinum_eta(const World& w, const WorldProgress& p, const StudyRate& rate);

// L'inflazione di tutti i world con una data d'esame (§13.2): il tempo per studiare è uno solo, quindi i minuti al
// giorno che servono a ciascuno si sommano, e la pressione è il totale diviso il ritmo reale.
struct Inflation {
    std::vector<Pressure> worlds; // i world con una data d'esame, dal più urgente
    double needed_per_day = 0;    // somma dei minuti al giorno che servono
    double counted_per_day = 0;   // quella somma con il tetto di kMaxNeededPerDay: è quella che decide i prezzi
    double actual_per_day = 0;
    double pressure = 1;          // 1 senza world con data
};
// Il tasso che ci sarebbe studiando `minutes` al giorno, a parità di tutto il resto
double rate_at_pace(const Inflation& in, double minutes);
Inflation combine_pressures(std::vector<Pressure> worlds, double actual_per_day);
constexpr double kMaxNeededPerDay = 8 * 60; // oltre, il ritardo è un problema di programma, non di impegno

// Tasso di cambio del meta shop data la pressione
double exchange_rate_for(double pressure);
// Moltiplicatore delle coins in run: sotto pressione si guadagna di più
double coin_multiplier_for(double pressure);

} // namespace st
