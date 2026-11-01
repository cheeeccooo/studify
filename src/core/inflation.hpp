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
    double remaining_minutes = 0; // studio che manca al platino, con la distrazione media (come platinum_eta)
    double effective_minutes = 0; // lo stesso, senza distrazioni
    double needed_per_day = 0;
    double actual_per_day = 0;   // lo studio su questo world
    double pressure = 1;         // il suo ritardo
    double weight = 0;           // quanto pesa sull'inflazione: la sua parte di studio necessario al giorno
};

// Tasso di cambio (minuti di studio per un minuto di svago) = base × ritardo, tra 0,5 e 10:
// - base: il tempo libero che il programma lascia. Delle ore da sveglio, quelle che servono a studiare non sono
//   libere: in pari col programma, lo studio di un giorno compra il tempo libero che resta (12 ore di studio su 16 da
//   sveglio comprano 4 ore: base 3; 8 su 16: base 1, la parità);
// - ritardo: per ogni world (studio che gli serve al giorno / studio che gli si dedica)^0,7, sotto 1 se si è in anticipo;
//   quello complessivo è la media dei world, pesata su quanto serve a ciascuno: quanto manca da fare, in quanto tempo.
constexpr double kBaseExchangeRate = 1.0, kMinExchangeRate = 0.5, kMaxExchangeRate = 10.0;
constexpr double kRateExponent = 0.7;

// La distrazione media: la parte di tempo persa, pesata sui minuti delle stanze degli ultimi kPaceDays giorni come il ritmo
// di studio (senza stanze recenti, su tutte). Ogni stima ha due facce: il tempo effettivo, e quello che si impiegherà
// mantenendo questa media (effettivo * dilatazione)
double distraction_average(const WorldProgress& p, double now);
double distraction_dilation(const WorldProgress& p, double now);
// Mezzi pallini che ci si aspetta da una stanza: a metà tra la media e il tempo rispetto alla stima effettiva (quando si
// sono già date almeno 3 risposte; prima solo la media)
int predicted_distraction(const WorldProgress& p, double seconds, double est_seconds, double now);
// Il bonus di score per non essersi distratti: niente penalità per chi si distrae
inline double focus_bonus(int halves) { return halves == 0 ? 0.2 : halves == 1 ? 0.1 : 0; }

// Il ritmo di studio di un world: minuti al giorno (dal log: stanze, anche interrotte, sessioni, autocorrezione) negli
// ultimi 5 giorni, o da quando lo si è iniziato, pesati con continuità: un minuto studiato adesso pesa 5, uno di 5 giorni
// fa 0, in mezzo in proporzione. Così una giornata buona si sente subito e il ritmo (e il tasso) cambia piano, ora dopo
// ora, invece che a scatti.
constexpr int kPaceDays = 5;
struct StudyRate {
    double per_day = 0;
};
StudyRate world_study_rate(const std::string& log_path, const std::string& world_dir, double now);
// Tutto il tempo studiato su un world
double world_studied_seconds(const std::string& log_path, const std::string& world_dir);
// Il tempo perso a distrarsi su un world, in tutto
double world_distracted_seconds(const WorldProgress& p);
// Giorni interi da adesso alla data AAAA-MM-GG (almeno 1 se nel futuro, -1 se non valida o passata).
int days_until_date(const std::string& date, double now);
Pressure world_pressure(const World& w, const WorldProgress& p, double actual_per_day, double now);


// Quanto manca al platino (DESIGN.md §3.7) e a che data ci si arriva continuando al ritmo attuale (days = -1 se il
// ritmo non basta per una stima). Teoria con la velocità misurata per difficoltà; esercizi del set essenziale con la
// velocità sugli esercizi e i tentativi attesi dalla padronanza, più la loro autocorrezione alla velocità di
// correzione; la durata della prova del boss finale.
struct PlatinumEta {
    double minutes = 0;   // il tempo effettivo
    double diluted = 0;   // lo stesso mantenendo la distrazione media (la prova finale resta com'è: è un tempo concesso)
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
PlatinumEta platinum_eta(const World& w, const WorldProgress& p, const StudyRate& rate, double now = 0);

// L'inflazione di tutti i world con una data d'esame (§13.2): il tempo per studiare è uno solo, quindi i minuti al
// giorno che servono a ciascuno si sommano; il ritardo è la media di quelli dei world, pesata su quanto serve a ciascuno.
struct Inflation {
    std::vector<Pressure> worlds; // i world con una data d'esame, dal più urgente
    double needed_per_day = 0;    // somma dei minuti al giorno che servono
    double actual_per_day = 0;    // lo studio sui world con una data, sommato
    double awake_per_day = 16 * 60; // minuti da sveglio
    double base = 1;              // il tempo libero che resta: studio necessario / tempo libero
    double pressure = 1;          // il ritardo: la media pesata di quelli dei world (1 senza world con data)
    double rate = kBaseExchangeRate;
    bool unrealistic = false;     // il necessario supera i tre quarti della giornata
};
// Il tasso che ci sarebbe studiando `minutes` al giorno in tutto, divisi tra i world in base al peso
double rate_at_pace(const Inflation& in, double minutes);
Inflation combine_pressures(std::vector<Pressure> worlds, double awake_hours = 16);


// Moltiplicatore delle coins in run: sotto pressione si guadagna di più
double coin_multiplier_for(double pressure);

} // namespace st
