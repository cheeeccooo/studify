// Test del Demiurgo che non richiedono Claude: lettura dell'ora di reset del limite di utilizzo.
#include <cmath>
#include <cstdio>
#include <ctime>

#include "ai/agent.hpp"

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
}
