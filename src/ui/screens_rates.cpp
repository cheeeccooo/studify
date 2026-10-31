// I rates di un world (Debug > Rates): le velocità personali si vedono e si correggono a mano, i campioni di lettura si
// cambiano o si tolgono. Ritmo, pressione e tasso di cambio si vedono soltanto: sono calcolati. Si scrive sui progressi veri.
#include <algorithm>

#include "ui/app_state.hpp"
#include "ui/math.hpp"

namespace sapp {

namespace {

constexpr double kSpeedStep = 0.05;

// Il tasso di cambio dipende dal tempo al platino: dopo ogni modifica si ricalcola, e si salva subito
void rates_changed() {
    refresh_inflation();
    save_all();
}

// I world costruiti, un tasto per ciascuno. Con una run in corso resta aperto il suo. Ritorna la y sotto i tasti
float draw_world_picker(float x, float y, float W) {
    float bw = 250, bh = 40, gap = 10, bx = x;
    for (const auto& e : app->worlds) {
        if (!e.built || !e.error.empty()) continue;
        if (bx + bw > W - 40) bx = x, y += bh + gap;
        bool open = app->has_world && app->world.dir == e.dir;
        if (btn({bx, y, bw, bh}, ui::ellipsize(e.name, bw - 20, 16, true), !run_active() || open, open ? col::blue : col::panel_hi, 16) && !open) {
            open_world(e.dir);
            app->detail_scroll[0] = app->detail_scroll[1] = 0;
            rates_changed();
        }
        bx += bw + gap;
    }
    return y + bh + 14;
}

void draw_speeds_panel(Rectangle r, const World& w, double now) {
    WorldProgress& p = app->progress;
    ui::panel(r);
    static float content_h = 0;
    Rectangle area{r.x + 12, r.y + 10, r.width - 24, r.height - 20};
    ui::scroll_begin(area, app->detail_scroll[0], content_h);
    float x = r.x + 24, y = r.y + 20 - app->detail_scroll[0], y0 = y, bw = r.width - 48;

    // Il ritmo legge il log: non a ogni frame
    static std::string rate_dir;
    static double rate_at = 0;
    static StudyRate rate;
    if (rate_dir != w.dir || now - rate_at > 15) rate_dir = w.dir, rate_at = now, rate = world_study_rate(app->log_path, w.dir, now);
    PlatinumEta eta = platinum_eta(w, p, rate);

    ui::text("TEMPO AL PLATINO", x, y + 2, 18, col::purple, true);
    ui::text_right(p.demiurge_defeated ? "ottenuto" : ui::fmt_duration(eta.minutes), x + bw, y - 2, 24, col::purple, true);
    y += 30;
    if (!p.demiurge_defeated) {
        ui::text(ui::ellipsize("teoria " + ui::fmt_duration(eta.theory) + "  ·  esercizi " + ui::fmt_duration(eta.exercises) + "  ·  correzione " +
                                   ui::fmt_duration(eta.correction) + "  ·  prova " + ui::fmt_duration(eta.boss),
                               bw, 15),
                 x, y, 15, col::dim);
        y += 24;
    }
    y += 12;

    ui::text("VELOCITÀ", x, y, 18, col::gold, true);
    ui::text("minuti reali per minuto stimato", x + 112, y + 3, 15, col::dim);
    y += 34;
    ui::text("Lettura", x, y + 2, 19, col::text, true);
    ui::text("dai campioni qui a fianco", x, y + 26, 14, col::dim);
    ui::text_right(ui::fmt_num(theory_speed(p), 2), x + bw - 44, y + 7, 24, col::text, true);
    y += 58;
    auto editable = [&](const char* label, const char* hint, double value, double lo, double hi, void (*set)(WorldProgress&, double)) {
        ui::text(label, x, y + 2, 19, col::text, true);
        ui::text(hint, x, y + 26, 14, col::dim);
        if (btn({x + bw - 160, y, 44, 40}, "-", value > lo + 1e-9, col::panel_hi)) set(p, std::max(lo, value - kSpeedStep)), rates_changed();
        ui::text_center(ui::fmt_num(value, 2), x + bw - 80, y + 7, 24, col::text, true);
        if (btn({x + bw - 44, y, 44, 40}, "+", value < hi - 1e-9, col::panel_hi)) set(p, std::min(hi, value + kSpeedStep)), rates_changed();
        y += 58;
    };
    editable("Esercizi", "reale / stimato nelle stanze di esercizi", p.ex_speed, kExSpeedMin, kExSpeedMax, set_ex_speed);
    editable("Autocorrezione", "tempo usato / tempo concesso", p.correction_speed, kCorrectionSpeedMin, kCorrectionSpeedMax, set_correction_speed);
    y += 8;

    ui::text("CALCOLATI", x, y, 18, col::gold, true);
    ui::text("si vedono soltanto", x + 124, y + 3, 15, col::dim);
    y += 34;
    auto computed = [&](const std::string& label, const std::string& hint, const std::string& value) {
        ui::text(label, x, y + 2, 19, col::text, true);
        ui::text(hint, x, y + 26, 14, col::dim);
        ui::text_right(value, x + bw, y + 8, 20, col::text, true);
        y += 54;
    };
    computed("Studio al giorno", "su questo world: stanze, autocorrezione, valutazioni; ultimi 5 giorni",
             (rate.per_day < 60 ? ui::fmt_num(rate.per_day, 0) + " min" : ui::fmt_duration(rate.per_day)) + " al giorno");
    int days = days_until_date(w.exam.date, now);
    computed("Ritmo necessario", "quello che manca a questo world / giorni all'esame", days < 0 ? "nessuna data d'esame" : ui::fmt_duration(eta.minutes / days) + " al giorno");
    const auto& rows = app->inflation.worlds;
    auto row = std::find_if(rows.begin(), rows.end(), [&](const Pressure& e) { return e.world == w.name; });
    if (row != rows.end()) {
        computed("Ritardo", "di questo world: (necessario / studio)^" + ui::fmt_num(kRateExponent, 1), "x " + ui::fmt_num(row->pressure, 2));
        computed("Peso sull'inflazione", "la sua parte di studio necessario al giorno", ui::fmt_num(row->weight * 100, 0) + "%");
    }
    computed("Ritardo di tutti i world", "media pesata", "x " + ui::fmt_num(app->inflation.pressure, 2));
    computed("Tasso di cambio", app->settings.auto_rate ? "minuti di studio per minuto di svago" : "scelto a mano nei Settings", ui::fmt_num(app->profile.exchange_rate, 2));
    y += 8;

    ui::text("FATTORE DI OGNI ARGOMENTO", x, y, 18, col::gold, true);
    y += 26;
    ui::text("rispetto alla velocità di lettura; si vede soltanto", x, y, 15, col::dim);
    y += 28;
    double general = theory_speed(p);
    for (const auto& t : w.topics) {
        double f = theory_speed(p, t.id) / general;
        std::string title = t.id + "  " + t.title;
        if (ui::has_latex(title)) ui::rich_text(title, x, y, bw - 70, 16, col::text, 1);
        else ui::text(ui::ellipsize(title, bw - 70, 16), x, y, 16, col::text);
        ui::text_right(ui::fmt_num(f, 2), x + bw, y, 16, f > 1.05 ? col::orange : f < 0.95 ? col::green : col::dim, true);
        y += 25;
    }
    content_h = y - y0 + 26;
    ui::scroll_end(area, app->detail_scroll[0], content_h);
}

// I campioni di lettura, dal più recente: quanto ha contato ognuno e il tasto per toglierlo
void draw_samples_panel(Rectangle r, double now) {
    WorldProgress& p = app->progress;
    ui::panel(r);
    static float content_h = 0;
    Rectangle area{r.x + 12, r.y + 10, r.width - 24, r.height - 20};
    ui::scroll_begin(area, app->detail_scroll[1], content_h);
    float x = r.x + 24, y = r.y + 20 - app->detail_scroll[1], y0 = y, bw = r.width - 48;
    ui::text("CAMPIONI DI LETTURA", x, y, 18, col::gold, true);
    ui::text_right(std::to_string(p.theory_samples.size()), x + bw, y, 18, col::gold, true);
    y += 26;
    y += ui::text_wrapped("Le ultime stanze di teoria, dalla più recente. Un campione su NO esce da solo alla prossima stanza.", x, y, bw, 15, col::dim) + 12;
    if (p.theory_samples.empty()) ui::text("Nessun campione: la velocità di lettura è quella iniziale.", x, y, 17, col::dim);
    for (size_t i = p.theory_samples.size(); i-- > 0;) {
        TheorySample& s = p.theory_samples[i];
        std::string topics;
        for (const auto& [t, share] : s.topics) topics += (topics.empty() ? "" : ", ") + t;
        // Il rapporto salvato è limitato tra 0,25 e 4: al limite la stima è solo un bordo
        std::string est = std::string(s.ratio <= 0.25 ? "≥ " : s.ratio >= 4 ? "≤ " : "") + ui::fmt_num(s.minutes / s.ratio, 0) + " min";
        ui::text(ui::ellipsize(topics, bw - 90, 17, true), x, y, 17, col::text, true);
        ui::text_right("x " + ui::fmt_num(s.ratio, 2), x + bw, y, 17, s.ratio > 1.05 ? col::orange : s.ratio < 0.95 ? col::green : col::dim, true);
        y += 26;
        ui::text("reale " + ui::fmt_time(s.minutes * 60) + "  ·  stima " + est, x, y + 6, 15, col::dim);
        if (rate_switch(x + bw - kRateSwitchW - 100, y, s.weight)) rates_changed();
        std::string key = "sample:" + std::to_string(i);
        bool confirming = app->confirm_dir == key && now < app->confirm_until;
        if (btn({x + bw - 90, y, 90, 28}, confirming ? "SICURO?" : "TOGLI", true, confirming ? col::red : col::panel_hi, 14)) {
            if (confirming) {
                app->confirm_dir.clear();
                delete_theory_sample(p, i);
                rates_changed();
                break;
            }
            app->confirm_dir = key;
            app->confirm_until = now + 3;
        }
        y += 42;
    }
    content_h = y - y0 + 26;
    ui::scroll_end(area, app->detail_scroll[1], content_h);
}

} // namespace

void draw_debug_rates(double now) {
    float W = app_width(), H = float(GetScreenHeight());
    draw_title("RATES", app->has_world ? app->world.name : "");
    if (btn({W - 220, 30, 190, 50}, "< DEBUG", true, col::panel_hi, 20) || back_pressed()) {
        go(Screen::Debug);
        return;
    }
    float top = draw_world_picker(40, 124, W);
    if (!app->has_world) {
        ui::text_center("Scegli un world.", W / 2, top + 40, 22, col::orange);
        return;
    }
    // Azzera: doppio clic, come gli altri reset
    bool confirming = app->confirm_dir == "rates:reset" && now < app->confirm_until;
    if (btn({W - 530, 30, 300, 50}, confirming ? "SICURO? SI RIPARTE DA CAPO" : "AZZERA VELOCITÀ", true, confirming ? col::red : col::panel_hi, confirming ? 16 : 18)) {
        if (confirming) {
            app->confirm_dir.clear();
            reset_speeds(app->progress);
            rates_changed();
            show_toast("Velocità ai valori iniziali: si ricalibrano con le prossime stanze", 4);
        } else {
            app->confirm_dir = "rates:reset";
            app->confirm_until = now + 3;
        }
    }
    float ph = H - top - 30;
    draw_speeds_panel({40, top, W * 0.5f - 52, ph}, app->world, now);
    draw_samples_panel({W * 0.5f + 12, top, W * 0.5f - 52, ph}, now);
}

} // namespace sapp
