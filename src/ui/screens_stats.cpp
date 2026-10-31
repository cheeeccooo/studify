// Le statistiche di un world: platino e Dead God con le loro voci, quanto manca e cosa serve per arrivarci, le velocità.
#include <cmath>
#include <ctime>
#include <filesystem>
#include <tuple>

#include "ui/app_state.hpp"

namespace sapp {

namespace {

// "2,3"
std::string fmt_floors(double f) { return f < 9.95 ? ui::fmt_num(std::round(f * 10) / 10, 1) : std::to_string(int(std::lround(f))); }

// Il traguardo: nome, percentuale, barra e una riga per voce
float draw_goal(const char* name, double progress, bool done, Color c, std::initializer_list<std::tuple<const char*, int, int>> lines, float x, float y, float w) {
    ui::text(name, x, y + 2, 20, c, true);
    ui::text_right(done ? "ottenuto" : ui::fmt_num(progress * 100, 1) + "%", x + w, y, 22, done ? col::green : c, true);
    y += 32;
    ui::progress_bar({x, y, w, 13}, float(progress), done ? col::green : c);
    y += 24;
    for (const auto& [label, d, t] : lines) {
        if (t == 0) continue;
        float f = float(d) / float(t);
        ui::text(label, x + 4, y, 16, col::dim);
        ui::progress_bar({x + 190, y + 5, w - 310, 8}, f, f >= 1 ? col::green : c);
        ui::text_right(std::to_string(d) + " / " + std::to_string(t), x + w, y, 16, col::dim);
        y += 24;
    }
    return y + 14;
}

// Quando ci si arriva al ritmo di adesso e quanto studiare per arrivarci prima dell'esame
float draw_eta_details(const World& w, double now, float x, float y, float cw) {
    StudyRate rate = world_study_rate(app->log_path, w.dir, now);
    PlatinumEta eta = platinum_eta(w, app->progress, rate);
    ui::text("QUANTO MANCA", x, y, 20, col::purple, true);
    if (eta.minutes <= 0) {
        ui::text_right("niente", x + cw, y, 20, col::green, true);
        return y + 40;
    }
    ui::text_right("~" + ui::fmt_duration(eta.minutes), x + cw, y - 2, 24, col::purple, true);
    y += 34;
    ui::text("teoria " + ui::fmt_duration(eta.theory) + "  ·  esercizi " + ui::fmt_duration(eta.exercises) + "  ·  autocorrezione " +
                 ui::fmt_duration(eta.correction) + "  ·  prova " + ui::fmt_duration(eta.boss),
             x, y, 16, col::dim);
    y += 28;
    int left = days_until_date(w.exam.date, now);
    std::string when = "Studia qualche giorno e si vedrà quando ci arrivi al tuo ritmo.";
    Color wc = col::dim;
    if (eta.days >= 0) {
        int days = int(std::ceil(eta.days));
        std::time_t t = std::time_t(now + days * 86400.0);
        char date[16];
        std::strftime(date, sizeof date, "%d/%m", std::localtime(&t));
        when = "Al tuo ritmo (" + ui::fmt_duration(eta.rate.per_day) + " al giorno) " +
               (days <= 1 ? std::string("ci arrivi entro domani") : "ci arrivi in ~" + std::to_string(days) + " giorni, il " + date);
        wc = col::text;
        if (left > 0) {
            when += days <= left ? ", prima dell'esame" : ", " + std::to_string(days - left) + " giorni dopo l'esame";
            wc = days <= left ? col::green : col::red;
        }
        when += ".";
    }
    y += ui::text_wrapped(when, x, y, cw, 17, wc) + 8;
    std::string floors = eta.floors >= 0.5 ? "Mancano circa " + fmt_floors(eta.floors) + (eta.floors < 1.5 ? " piano" : " piani") + " (un piano è ~" +
                                                 ui::fmt_duration(eta.floor_minutes) + " con l'autocorrezione)"
                                           : "Manca meno di un piano";
    std::string advice = ".";
    if (left > 0) {
        double per_day = eta.minutes / left, floors_day = eta.floor_minutes > 0 ? per_day / eta.floor_minutes : 0;
        advice = ". Per arrivarci prima dell'esame: ~" + ui::fmt_duration(per_day) + " al giorno, circa " + fmt_floors(floors_day) + (floors_day < 1.05 ? " piano" : " piani") + " al giorno.";
    } else if (eta.days >= 0 && eta.floor_minutes > 0) {
        double floors_day = eta.rate.per_day / eta.floor_minutes;
        advice = ". Al tuo ritmo fai circa " + fmt_floors(floors_day) + (floors_day < 1.05 ? " piano" : " piani") + " al giorno.";
    }
    y += ui::text_wrapped(floors + advice, x, y, cw, 17, col::text) + 8;
    if (!eta.calibrated) y += ui::text_wrapped("Stima ancora grezza: la tua velocità si misura nelle prime stanze.", x, y, cw, 15, col::orange) + 4;
    return y + 16;
}

} // namespace

void draw_stats(double now) {
    float W = app_width(), H = float(GetScreenHeight());
    if (!app->has_world) {
        go(Screen::Worlds);
        return;
    }
    const World& w = app->world;
    draw_title("STATS", w.name);
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", true, col::panel_hi) || back_pressed()) {
        app->detail_dir = w.dir;
        go(Screen::WorldDetail);
        return;
    }
    float top = 124, ph = H - top - 30;
    Rectangle left{40, top, W * 0.5f - 52, ph};
    ui::panel(left);
    static float content_h = 0;
    Rectangle area{left.x + 12, left.y + 10, left.width - 24, left.height - 20};
    ui::scroll_begin(area, app->detail_scroll[1], content_h);
    float x = left.x + 24, y = left.y + 20 - app->detail_scroll[1], y0 = y, cw = left.width - 56;
    Platinum pl = platinum(w, app->progress);
    y = draw_goal("PLATINO", pl.platinum_progress(), pl.platinum, col::purple,
                  {{"Lezioni", pl.plat_pages_done, pl.plat_pages_total},
                   {pl.core_total ? "Set essenziale" : "Capacità allenate", pl.core_total ? pl.core_done : pl.caps_trained, pl.core_total ? pl.core_total : pl.caps_total},
                   {"Diamanti", pl.diamonds, pl.topics_total}},
                  x, y, cw);
    y = draw_goal("DEAD GOD", pl.total(), pl.dead_god, col::gold,
                  {{"Lezioni", pl.pages_done, pl.pages_total}, {"Esercizi", pl.exercises_done, pl.exercises_total}, {"Prove d'esame", pl.exams_done, pl.exams_total}},
                  x, y, cw);
    y = draw_eta_details(w, now, x, y, cw);
    int next = next_theory_page(w, app->progress), total = int(w.pages.size());
    if (next < total) {
        const Page& pg = w.pages[size_t(next)];
        std::string where = pg.source.rfind("cartaceo:", 0) == 0 ? "«" + pg.source.substr(9) + "» (sul libro)" : std::filesystem::path(pg.source).stem().string();
        ui::text(ui::ellipsize("Prossima pagina: p. " + std::to_string(pg.page) + " di " + where, cw, 16), x, y, 16, col::dim);
        y += 26;
    }
    content_h = y - y0 + 26;
    ui::scroll_end(area, app->detail_scroll[1], content_h);
    draw_rates_panel({W * 0.5f + 12, top, W * 0.5f - 52, ph}, w, now, false);
}

} // namespace sapp
