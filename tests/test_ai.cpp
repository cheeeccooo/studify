// Test del Demiurgo che non richiedono Claude: l'ora di reset del limite di utilizzo, il nome della cartella di un
// world, i blocchi della plasmatura.
#include <cmath>
#include <cstdio>
#include <ctime>

#include "ai/agent.hpp"
#include "ai/demiurge.hpp"

using st::ai::parse_reset_time;

static double local_time(int year, int mon, int day, int hour, int min) {
    std::tm tm{};
    tm.tm_year = year - 1900;
    tm.tm_mon = mon - 1;
    tm.tm_mday = day;
    tm.tm_hour = hour;
    tm.tm_min = min;
    tm.tm_isdst = -1;
    return double(std::mktime(&tm));
}

void test_ai(int& failures) {
    auto check = [&](bool ok, const char* what) {
        if (!ok) std::printf("FAIL test_ai: %s\n", what), failures++;
    };
    double now = local_time(2026, 10, 14, 17, 30);
    check(parse_reset_time("You've hit your session limit · resets 7pm (Europe/Rome)", now) ==
              local_time(2026, 10, 14, 19, 0) + 60, "stesso giorno");
    check(parse_reset_time("You've hit your session limit · resets 3:15am", now) == local_time(2026, 10, 15, 3, 15) + 60,
          "ora già passata: giorno dopo");
    check(parse_reset_time("Weekly limit reached · resets Oct 20, 7pm (Europe/Rome)", now) ==
              local_time(2026, 10, 20, 19, 0) + 60, "con data");
    check(parse_reset_time("Weekly limit reached · resets Oct 20 at 12am", now) == local_time(2026, 10, 20, 0, 0) + 60,
          "mezzanotte");
    check(std::fabs(parse_reset_time("limit reached", now) - (now + 1800)) < 1, "senza orario: mezz'ora");

    // La cartella del world: minuscole, trattini, niente accenti né simboli
    check(st::ai::slugify("Analisi Vettoriale") == "analisi-vettoriale", "slug semplice");
    check(st::ai::slugify("  Fisica II (2024/25)!! ") == "fisica-ii-2024-25", "slug con simboli");
    check(st::ai::slugify("Geometria è bella") == "geometria-bella", "slug senza accenti");
    check(st::ai::slugify("***") == "world", "slug vuoto");

    // Blocchi della plasmatura: argomenti interi finché ci stanno, quelli lunghi spezzati in parti uguali
    using P = std::pair<std::string, std::string>;
    using U = std::vector<std::vector<int>>;
    std::vector<P> pages = {{"f1", "t1"}, {"f1", "t1"}, {"f1", "t2"}, {"f1", "t2"}, {"f1", "t2"}, {"f1", "t3"}};
    check(st::ai::shape_units(pages, 5) == U{{0, 1, 2, 3, 4}, {5}}, "argomenti interi");
    check(st::ai::shape_units(pages, 4) == U{{0, 1}, {2, 3, 4, 5}}, "un argomento non si divide se ci sta");
    std::vector<P> long_topic(8, P{"f1", "t1"});
    check(st::ai::shape_units(long_topic, 5) == U{{0, 1, 2, 3}, {4, 5, 6, 7}}, "argomento lungo in parti uguali");
    check(st::ai::shape_units({{"f1", "t1"}, {"f2", "t1"}}, 5) == U{{0}, {1}}, "il cambio di file chiude il blocco");
    check(st::ai::shape_units({}, 5).empty(), "niente pagine, niente blocchi");
}
