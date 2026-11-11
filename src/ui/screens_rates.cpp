// I rates di un world (Debug > Rates): tutti calcolati dalle stanze fatte, si vedono soltanto. A destra, in schede, tutto
// ciò che li fa: stanze di teoria, stanze di esercizi, studio degli ultimi giorni. Si sceglie solo quanto conta ogni stanza. Ritmo, pressione e tasso di cambio si vedono soltanto: sono calcolati. Si scrive sui progressi veri.
#include <algorithm>
#include <ctime>
#include <fstream>
#include <map>
#include <set>

#include "ui/app_state.hpp"
#include "ui/math.hpp"

namespace sapp {

// I world costruiti, un tasto per ciascuno. Con una run in corso resta aperto il suo. Ritorna la y sotto i tasti
float draw_world_picker(float x, float y, float W, int quick) {
    float bw = 250, bh = 40, gap = 10, bx = x;
    for (const auto& e : app->worlds) {
        if (!e.built || !e.error.empty() || (quick >= 0 && e.quick != bool(quick))) continue;
        if (bx + bw > W - 40) bx = x, y += bh + gap;
        bool open = app->has_world && app->world.dir == e.dir;
        if (btn({bx, y, bw, bh}, ui::ellipsize(e.name, bw - 20, 16, true), !run_active() || open, open ? col::blue : col::panel_hi, 16) && !open) {
            open_world(e.dir);
            app->detail_scroll[0] = app->detail_scroll[1] = 0;
            refresh_inflation();
            save_all();
        }
        bx += bw + gap;
    }
    return y + bh + 14;
}

namespace {

// Il tasso di cambio dipende da quanto manca al platino: dopo ogni modifica si ricalcola, e si salva subito
void rates_changed() {
    refresh_inflation();
    save_all();
}

} // namespace

void draw_rates_panel(Rectangle r, const World& w, double now, bool with_eta) {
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
    PlatinumEta eta = platinum_eta(w, p, rate, now);

    if (with_eta) {
        ui::text("QUANTO MANCA", x, y + 2, 18, col::purple, true);
        ui::text_right(p.demiurge_defeated ? "ottenuto" : ui::fmt_duration(eta.minutes), x + bw, y - 2, 24, col::purple, true);
        if (!p.demiurge_defeated) ui::text_right(with_distraction(eta.diluted, now), x + bw - ui::measure(ui::fmt_duration(eta.minutes), 24, true).x - 12, y + 4, 15, col::dim);
        y += 30;
        if (!p.demiurge_defeated) {
            ui::text(ui::ellipsize("teoria " + ui::fmt_duration(eta.theory) + "  ·  esercizi " + ui::fmt_duration(eta.exercises) + "  ·  correzione " +
                                       ui::fmt_duration(eta.correction) + "  ·  prova " + ui::fmt_duration(eta.boss),
                                   bw, 15),
                     x, y, 15, col::dim);
            y += 24;
        }
        y += 12;
    }

    ui::text("VELOCITÀ", x, y, 18, col::gold, true);
    ui::text("minuti di studio effettivo per minuto stimato", x + 112, y + 3, 15, col::dim);
    y += 34;
    ui::text("Lettura", x, y + 2, 19, col::text, true);
    ui::text("studio effettivo / stimato nelle stanze di teoria", x, y + 26, 14, col::dim);
    ui::text_right(ui::fmt_num(theory_speed(p), 2), x + bw - 44, y + 7, 24, col::text, true);
    double dilation = distraction_dilation(p, now);
    auto real_speed = [&](double value) { // con la distrazione media: il tempo vero
        if (dilation > 1.001) ui::text_right("con distrazione " + ui::fmt_num(value * dilation, 2), x + bw - 44, y + 34, 14, col::dim);
    };
    real_speed(theory_speed(p));
    y += 58;
    auto speed = [&](const char* label, const char* hint, double value) {
        ui::text(label, x, y + 2, 19, col::text, true);
        ui::text(hint, x, y + 26, 14, col::dim);
        ui::text_right(ui::fmt_num(value, 2), x + bw - 44, y + 7, 24, col::text, true);
        real_speed(value);
        y += 58;
    };
    speed("Esercizi", "studio effettivo / stimato nelle stanze di esercizi", p.ex_speed);
    speed("Autocorrezione", "tempo effettivo / tempo concesso", p.correction_speed);
    speed("Lettura esercizi", "studio effettivo / stimato nelle stanze in sola lettura", p.read_speed);
    y += 8;

    ui::text("RITMO E INFLAZIONE", x, y, 18, col::gold, true);
    y += 34;
    auto computed = [&](const std::string& label, const std::string& hint, const std::string& value) {
        ui::text(label, x, y + 2, 19, col::text, true);
        ui::text(hint, x, y + 26, 14, col::dim);
        ui::text_right(value, x + bw, y + 8, 20, col::text, true);
        y += 54;
    };
    computed("Tempo nel world", "stanze, sessioni e autocorrezione, in tutto", ui::fmt_time(world_studied_seconds(app->log_path, w.dir)));
    computed("Tempo a distrarsi", "dai pallini dichiarati, stanza per stanza", ui::fmt_time(world_distracted_seconds(p)));
    computed("Distrazione media", "sul tempo delle stanze, ultimi 5 giorni", distraction_dots(distraction_average(p, now)));
    computed("Studio al giorno", "su questo world, ultimi 5 giorni",
             (rate.per_day < 60 ? ui::fmt_num(rate.per_day, 0) + " min" : ui::fmt_duration(rate.per_day)) + " al giorno");
    int days = days_until_date(w.exam.date, now);
    computed("Ritmo necessario", "quello che manca a questo world / giorni all'esame", days < 0 ? "nessuna data d'esame" : ui::fmt_duration(eta.diluted / days) + " al giorno");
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
    ui::text("rispetto alla velocità di lettura", x, y, 15, col::dim);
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

namespace {

std::string when(double t) {
    std::time_t s = std::time_t(t);
    char buf[32];
    std::strftime(buf, sizeof buf, "%d/%m %H:%M", std::localtime(&s));
    return buf;
}

// Che stanza era, come nello storico
std::string room_label(const nlohmann::json& d) {
    std::string id = d.value("id", std::string());
    if (d.value("kind", std::string()) == kCardReading) {
        int n = int(d.value("read", nlohmann::json::array()).size());
        return "Lettura esercizi, piano " + std::to_string(d.value("floor", 1)) + ", " + std::to_string(n) + (n == 1 ? " esercizio" : " esercizi");
    }
    bool session = id.rfind("sessione_", 0) == 0;
    if (d.value("kind", std::string()) == kCardTheory) {
        std::string what = session ? (d.value("review", false) ? "Ripassa teoria" : "Studia argomento") : "Teoria";
        return what + ", pagine " + std::to_string(d.value("from_page", 0) + 1) + "-" + std::to_string(d.value("to_page", 0));
    }
    int n = int(d.value("exercises", nlohmann::json::array()).size());
    std::string where = d.value("master", false) ? "Test del Padrone"
                      : session ? (d.value("review", false) ? "Ripassa esercizi" : "Esercitati")
                      : d.value("boss", false) ? "Boss del piano " + std::to_string(d.value("floor", 1))
                                               : std::string(d.value("kind", std::string()) == kCardLives ? "Esercizi a vite" : "Esercizi a tempo") + ", piano " + std::to_string(d.value("floor", 1));
    return where + ", " + std::to_string(n) + (n == 1 ? " esercizio" : " esercizi");
}

// Le schede si rileggono al più ogni 5 secondi, o subito dopo una modifica
bool contributions_stale = false;

// Quanto conta, da qui: le velocità si rifanno, e l'elenco si rilegge subito
bool weight_switch(float x, float y, const nlohmann::json& d) {
    double weight = d.value("weight", 1.0);
    if (!rate_switch(x, y, weight)) return false;
    set_card_weight(app->world, app->progress, d.value("id", std::string()), weight);
    rates_changed();
    contributions_stale = true;
    return true;
}

// Quanto ci si è distratti, da qui: - e + di mezzo pallino; le velocità si rifanno. Le stanze di prima valgono 0
constexpr float kDistractionControlW = 124;
bool distraction_control(float x, float y, const nlohmann::json& d) {
    int h = std::max(0, d.value("distraction", 0));
    ui::text_center(ui::fmt_num(h / 2.0, 1) + "/5", x + kDistractionControlW / 2, y + 6, 15, col::text, true);
    int next = h;
    if (btn({x, y, 30, 28}, "-", h > 0, col::panel_hi, 16)) next = h - 1;
    if (btn({x + kDistractionControlW - 30, y, 30, 28}, "+", h < kDistractionHalves, col::panel_hi, 16)) next = h + 1;
    if (next == h) return false;
    set_card_distraction(app->world, app->progress, d.value("id", std::string()), next);
    rates_changed();
    contributions_stale = true;
    return true;
}

struct Contributions {
    std::string dir;
    double at = 0;
    std::vector<HistoryEntry> theory, exercises, reading;
    struct Study {
        double t, minutes;
        std::string what;
    };
    std::vector<Study> study;
};

// Tutto ciò che fa le velocità e lo studio al giorno: le schede delle stanze e le righe del registro degli ultimi giorni
Contributions& contributions(double now, bool force) {
    static Contributions c;
    if (!force && !contributions_stale && c.dir == app->world.dir && now - c.at < 5) return c;
    contributions_stale = false;
    c = Contributions{};
    c.dir = app->world.dir;
    c.at = now;
    for (const char* kind : {kHistoryRooms, kHistoryExams})
        for (auto& e : load_history(app->world.dir, kind)) {
            std::string k = e.data.value("kind", std::string());
            if (k == kCardTheory) c.theory.push_back(e);
            else if (k == kCardExercises || k == kCardLives) c.exercises.push_back(e);
            else if (k == kCardReading) c.reading.push_back(e);
        }
    auto newest = [](const HistoryEntry& a, const HistoryEntry& b) { return a.t > b.t; };
    std::sort(c.theory.begin(), c.theory.end(), newest);
    std::sort(c.exercises.begin(), c.exercises.end(), newest);
    std::sort(c.reading.begin(), c.reading.end(), newest);
    std::ifstream in(app->log_path);
    std::string line;
    while (std::getline(in, line)) {
        try {
            auto j = nlohmann::json::parse(line);
            std::string type = j.value("type", std::string());
            const auto& d = j["data"];
            if (d.value("world", std::string()) != app->world.dir || d.value("deleted", false)) continue;
            double t = j.value("t", 0.0);
            if ((now - t) / 86400.0 >= kPaceDays) continue;
            double seconds = d.value("seconds", 0.0);
            std::string what;
            if (type == "room_cleared" || type == "study_session") {
                seconds = d.value("actual_seconds", 0.0) + (d.contains("correction_study_seconds") ? d.value("correction_study_seconds", 0.0) : d.value("correction_seconds", 0.0));
                what = d.value("not_studied", false) ? "Non studiata: tutta distrazione" : type == "study_session" ? (d.value("master", false) ? "Test del Padrone" : "Sessione di studio") : d.value("kind", 0) == 0 ? "Stanza di teoria" : d.value("kind", 0) == 3 ? "Lettura esercizi" : "Stanza di esercizi";
            } else if (type == "room_interrupted") {
                what = "Stanza interrotta da una morte";
            } else {
                continue;
            }
            c.study.push_back({t, seconds / 60, what});
        } catch (const nlohmann::json::exception&) {
        }
    }
    std::reverse(c.study.begin(), c.study.end());
    return c;
}

// A destra, in tre schede, tutto ciò che contribuisce ai rates
void draw_contributions(Rectangle r, double now) {
    static int tab = 0;
    float tx = r.x;
    const char* names[4] = {"LETTURA", "ESERCIZI", "LETTURA ESERCIZI", "STUDIO AL GIORNO"};
    for (int i = 0; i < 4; ++i) {
        float tw = ui::measure(names[i], 15, true).x + 36;
        if (btn({tx, r.y, tw, 40}, names[i], true, tab == i ? col::purple : col::panel_hi, 15) && tab != i) tab = i, app->detail_scroll[1] = 0;
        tx += tw + 10;
    }
    Rectangle body{r.x, r.y + 52, r.width, r.height - 52};
    ui::panel(body);
    static float content_h = 0;
    Rectangle area{body.x + 12, body.y + 10, body.width - 24, body.height - 20};
    ui::scroll_begin(area, app->detail_scroll[1], content_h);
    float x = body.x + 24, y = body.y + 18 - app->detail_scroll[1], y0 = y, bw = body.width - 48;
    Contributions& c = contributions(now, false);
    auto note = [&](const std::string& s) { y += ui::text_wrapped(s, x, y, bw, 15, col::dim) + 12; };
    auto ratio_color = [](double q) { return q > 1.05 ? col::orange : q < 0.95 ? col::green : col::dim; };
    // Per giornata, dalla più recente: cambiando world o scheda è aperta solo la prima
    static std::set<std::string> open_days[4];
    static std::string days_for[4];
    std::vector<double> times;
    if (tab == 0) for (const auto& e : c.theory) times.push_back(e.t);
    if (tab == 1) for (const auto& e : c.exercises) times.push_back(e.t);
    if (tab == 2) for (const auto& e : c.reading) times.push_back(e.t);
    if (tab == 3) for (const auto& st : c.study) times.push_back(st.t);
    std::map<std::string, int> per_day;
    for (double t : times) per_day[day_label(t)]++;
    if (days_for[tab] != app->world.dir) {
        days_for[tab] = app->world.dir;
        open_days[tab].clear();
        if (!times.empty()) open_days[tab].insert(day_label(times.front()));
    }
    bool over = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), area);
    std::string day;
    bool day_open = true;
    auto in_day = [&](double t) { // la testata quando cambia giornata; false se è chiusa
        if (day_label(t) != day) {
            day = day_label(t);
            day_open = fold_header(open_days[tab], day, std::to_string(per_day[day]), col::dim, {x - 8, y - 4, bw + 16, 36}, over);
            y += 46;
        }
        return day_open;
    };
    // In cima a ogni scheda il suo grafico: il rapporto reale / stima stanza per stanza, dalla più vecchia, con la stima
    // (1) e la velocità di adesso tratteggiate; sbiadite le stanze che contano poco o niente
    auto ratio_fmt = [](double v) { return "x " + ui::fmt_num(v, 1); };
    auto chart_title = [&](const std::string& s) { ui::text(s, x, y, 15, col::text, true), y += 24; };
    auto ratios_chart = [&](const std::vector<HistoryEntry>& rooms, double speed, bool correction) {
        std::vector<ChartPoint> pts;
        for (auto it = rooms.rbegin(); it != rooms.rend(); ++it) {
            const auto& d = it->data;
            double q = 0;
            std::string what;
            if (correction) {
                double used = d.value("correction_seconds", 0.0), allowed = d.value("correction_allowed", 0.0);
                if (allowed <= 0) continue;
                q = used / allowed;
                what = "correzione " + ui::fmt_time(used) + " su " + ui::fmt_duration(allowed / 60);
            } else {
                double real = d.value("seconds", 0.0) / 60, raw = d.value("est_raw", 0.0);
                if (raw <= 0) continue;
                q = real * (1 - distraction_share(d.value("distraction", 0))) / raw;
                what = "reale " + ui::fmt_time(real * 60) + ", stima " + ui::fmt_duration(raw);
            }
            pts.push_back({q, day_label(it->t), when(it->t) + "  ·  x " + ui::fmt_num(q, 2) + "  ·  " + what, d.value("weight", 1.0) < 0.5});
        }
        draw_points_chart({x, y, bw, 170}, pts, {{1, "stima", col::dim}, {speed, "adesso x " + ui::fmt_num(speed, 2), col::gold}}, col::blue, ratio_fmt);
        y += 170 + 16;
    };
    if (tab == 0) {
        chart_title("Reale / stima, stanza per stanza");
        ratios_chart(c.theory, theory_speed(app->progress), false);
        note("Velocità di lettura: le stanze di teoria e le sessioni, dalla più recente, con il tempo reale rispetto alla stima del Demiurgo. Il tempo che conta è al netto della distrazione, che qui si può correggere. Su NO una stanza non conta.");
        for (const auto& e : c.theory) {
            if (!in_day(e.t)) continue;
            const auto& d = e.data;
            double real = d.value("seconds", 0.0) / 60, raw = d.value("est_raw", 0.0), q = raw > 0 ? real * (1 - distraction_share(d.value("distraction", 0))) / raw : 0;
            ui::text(room_label(d), x, y, 17, col::text, true);
            if (raw > 0) ui::text_right("x " + ui::fmt_num(q, 2), x + bw, y, 17, ratio_color(q), true);
            y += 26;
            ui::text(ui::ellipsize(when(e.t) + "  ·  reale " + ui::fmt_time(real * 60) + "  ·  stima " + ui::fmt_duration(raw), bw - kRateSwitchW - kDistractionControlW - 28, 15), x, y + 6, 15, col::dim);
            if (distraction_control(x + bw - kRateSwitchW - kDistractionControlW - 12, y, d) || weight_switch(x + bw - kRateSwitchW, y, d)) break;
            y += 44;
        }
        for (const auto& s : app->progress.base.theory_samples) {
            ui::text("Stanze di prima del registro", x, y, 17, col::text, true);
            ui::text_right("x " + ui::fmt_num(s.ratio, 2), x + bw, y, 17, ratio_color(s.ratio), true);
            y += 26;
            ui::text("reale " + ui::fmt_time(s.minutes * 60), x, y, 15, col::dim);
            y += 32;
        }
        if (c.theory.empty() && app->progress.base.theory_samples.empty()) ui::text("Nessuna stanza: la velocità è quella iniziale.", x, y, 17, col::dim);
    } else if (tab == 1) {
        chart_title("Esercizi: reale / stima, stanza per stanza");
        ratios_chart(c.exercises, app->progress.ex_speed, false);
        chart_title("Autocorrezione: tempo usato / concesso");
        ratios_chart(c.exercises, app->progress.correction_speed, true);
        note("Velocità sugli esercizi e di autocorrezione: le stanze di esercizi, dalla più recente. Ognuna sposta le velocità verso il suo rapporto, del 60% nelle prime 3 e poi del 30%, per quanto conta.");
        for (const auto& e : c.exercises) {
            if (!in_day(e.t)) continue;
            const auto& d = e.data;
            double real = d.value("seconds", 0.0) / 60, raw = d.value("est_raw", 0.0), q = raw > 0 ? real * (1 - distraction_share(d.value("distraction", 0))) / raw : 0;
            double used = d.value("correction_seconds", 0.0) / 60, allowed = d.value("correction_allowed", 0.0) / 60;
            ui::text(room_label(d), x, y, 17, col::text, true);
            if (raw > 0) ui::text_right("x " + ui::fmt_num(q, 2), x + bw, y, 17, ratio_color(q), true);
            y += 26;
            std::string line = when(e.t) + "  ·  reale " + ui::fmt_time(real * 60) + "  ·  stima " + ui::fmt_duration(raw);
            if (allowed > 0) line += "  ·  correzione " + ui::fmt_time(used * 60) + " su " + ui::fmt_duration(allowed);
            ui::text(ui::ellipsize(line, bw - kRateSwitchW - kDistractionControlW - 28, 15), x, y + 6, 15, col::dim);
            if (distraction_control(x + bw - kRateSwitchW - kDistractionControlW - 12, y, d) || weight_switch(x + bw - kRateSwitchW, y, d)) break;
            y += 44;
        }
        if (app->progress.base.ex_rooms > 0) {
            ui::text("Stanze di prima del registro: " + std::to_string(app->progress.base.ex_rooms), x, y, 17, col::text, true);
            y += 30;
        }
        if (c.exercises.empty() && app->progress.base.ex_rooms == 0) ui::text("Nessuna stanza di esercizi: le velocità sono quelle iniziali.", x, y, 17, col::dim);
    } else if (tab == 2) {
        chart_title("Reale / stima, stanza per stanza");
        ratios_chart(c.reading, app->progress.read_speed, false);
        note("Velocità di lettura degli esercizi: le stanze in sola lettura, dalla più recente. La stima è un quarto dei minuti per fare l'esercizio; non tocca le altre velocità.");
        for (const auto& e : c.reading) {
            if (!in_day(e.t)) continue;
            const auto& d = e.data;
            double real = d.value("seconds", 0.0) / 60, raw = d.value("est_raw", 0.0), q = raw > 0 ? real * (1 - distraction_share(d.value("distraction", 0))) / raw : 0;
            ui::text(room_label(d), x, y, 17, col::text, true);
            if (raw > 0) ui::text_right("x " + ui::fmt_num(q, 2), x + bw, y, 17, ratio_color(q), true);
            y += 26;
            ui::text(ui::ellipsize(when(e.t) + "  ·  reale " + ui::fmt_time(real * 60) + "  ·  stima " + ui::fmt_duration(raw), bw - kRateSwitchW - kDistractionControlW - 28, 15), x, y + 6, 15, col::dim);
            if (distraction_control(x + bw - kRateSwitchW - kDistractionControlW - 12, y, d) || weight_switch(x + bw - kRateSwitchW, y, d)) break;
            y += 44;
        }
        if (c.reading.empty()) ui::text("Nessuna stanza in sola lettura: la velocità è quella iniziale.", x, y, 17, col::dim);
    } else {
        // I minuti di ogni giornata, dalla più vecchia
        chart_title("Minuti di studio, giorno per giorno");
        std::vector<ChartBar> bars;
        for (int back = int(kPaceDays) - 1; back >= 0; --back) {
            std::string label = day_label(now - back * 86400.0);
            double minutes = 0;
            for (const auto& s : c.study)
                if (day_label(s.t) == label) minutes += s.minutes;
            bars.push_back({label, label + "  ·  " + ui::fmt_duration(minutes), {{minutes, col::blue}}});
        }
        draw_bars_chart({x, y, bw, 170}, bars, [](double v) { return ui::fmt_num(v, 0) + "'"; });
        y += 170 + 16;
        note("Studio al giorno: lo studio degli ultimi 5 giorni. Ognuno pesa da 5 (adesso) a 0 (5 giorni fa); la somma pesata si divide 12,5, o meno se si è iniziato da poco.");
        for (const auto& s : c.study) {
            if (!in_day(s.t)) continue;
            double weight = std::max(0.0, kPaceDays - (now - s.t) / 86400.0);
            ui::text(s.what, x, y, 17, col::text, true);
            ui::text_right(ui::fmt_duration(s.minutes) + "  ·  peso " + ui::fmt_num(weight, 1), x + bw, y, 16, col::text, true);
            y += 24;
            ui::text(when(s.t), x, y, 15, col::dim);
            y += 30;
        }
        if (c.study.empty()) ui::text("Niente studio negli ultimi 5 giorni.", x, y, 17, col::dim);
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
    float ph = H - top - 30;
    draw_rates_panel({40, top, W * 0.5f - 52, ph}, app->world, now, true);
    draw_contributions({W * 0.5f + 12, top, W * 0.5f - 52, ph}, now);
}

} // namespace sapp
