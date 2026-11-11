#pragma once
#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

// Il riepilogo dello studio (DESIGN.md §15.4): cosa si è fatto in una giornata, una settimana, un mese, un anno o da
// sempre, su tutti i world. Viene dalle schede delle stanze (history/ di ogni world: tempo, correzione, distrazione,
// argomenti, esiti) e dal registro (run finite, svago). Niente grafica: la pagina è in ui/screens_summary.cpp.
namespace st {

enum class StudyKind { Theory, Exercises, Reading, Exam, NotStudied };

// Una stanza (o sessione, o prova) finita
struct StudyItem {
    double t = 0;
    std::string world;   // la cartella del world
    StudyKind kind = StudyKind::Theory;
    double seconds = 0;     // nella stanza
    double correction = 0;  // l'autocorrezione che conta come studio
    double distracted = 0;  // la parte della stanza andata in distrazioni
    double score = 0;
    int pages = 0;          // pagine lette
    int questions = 0, correct = 0;
    std::map<std::string, double> topics; // teoria: argomento -> quota della stanza
    std::vector<std::string> exercises;   // gli esercizi fatti o letti (chi ha il world aperto ne ricava gli argomenti)
};
// La scheda di una stanza (history/stanze o history/esami) come voce del riepilogo
StudyItem study_item(const std::string& world_dir, const nlohmann::json& card);

// Dal registro: run finite e svago
struct StudyEvents {
    std::vector<double> runs_completed, runs_lost;
    std::vector<std::pair<double, double>> leisure; // quando, minuti
    std::vector<std::pair<double, double>> interrupted; // stanze chiuse da una run persa: quando, secondi
};
StudyEvents load_study_events(const std::string& log_path);

struct Summary {
    double study = 0;      // stanze e autocorrezione
    double distracted = 0;
    double theory = 0, exercises = 0, reading = 0, exams = 0, correction = 0, interrupted = 0, wasted = 0; // wasted: «non ho studiato davvero»
    int rooms = 0, pages = 0, questions = 0, correct = 0;
    double score = 0;
    int runs_completed = 0, runs_lost = 0;
    double leisure_minutes = 0;
    std::map<std::string, double> worlds; // cartella del world -> secondi
    double focused() const { return study - distracted; }
};
// Ciò che cade in [from, to)
Summary summarize(const std::vector<StudyItem>& items, const StudyEvents& events, double from, double to);

enum class Period { Day, Week, Month, Year, All };
struct Span {
    double from = 0, to = 0;
    std::string label; // "oggi", "ieri", "lunedì 9 novembre", "9 - 15 novembre", "novembre 2026", "2026", "da sempre"
    std::string tick;  // corta, sotto una barra: "14", "lun", "9", "nov", "2026"
};
// Il periodo che contiene `now`, o `back` periodi prima (ora locale; la settimana comincia di lunedì). first: la voce più
// vecchia, per "da sempre"
Span period_span(Period p, double now, int back, double first = 0);
// I pezzi in cui si divide per il grafico: le ore di un giorno, i giorni di una settimana o di un mese, i mesi di un
// anno; da sempre, i mesi (gli anni se sono più di tre)
std::vector<Span> period_buckets(Period p, const Span& span);

// La serie: i giorni di fila in cui si è studiato almeno kStreakMinSeconds. Se oggi non si è ancora studiato la serie
// resta quella fino a ieri (a rischio); un giorno saltato la azzera.
inline constexpr double kStreakMinSeconds = 10 * 60;
struct Streak {
    int current = 0, best = 0;
    bool today = false; // oggi è già fatto
    double today_seconds = 0;
};
Streak study_streak(const std::vector<StudyItem>& items, const StudyEvents& events, double now);
// I traguardi della serie: da quanti giorni, e come si chiama. Ognuno ha il suo emblema (ui/screens_summary.cpp)
struct StreakTier {
    int days;
    const char* name;
};
inline constexpr StreakTier kStreakTiers[] = {{0, "Brace"},   {1, "Scintilla"}, {3, "Fiammella"}, {7, "Fuoco"},     {14, "Falò"},
                                              {30, "Incendio"}, {60, "Cometa"},   {100, "Sole"},     {365, "Supernova"}};
inline constexpr int kStreakTierCount = int(sizeof kStreakTiers / sizeof kStreakTiers[0]);
int streak_tier(int days); // l'indice del traguardo raggiunto

} // namespace st
