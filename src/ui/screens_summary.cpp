// Il riepilogo dello studio (DESIGN.md §15.4): nel menu un riquadro con la giornata di oggi; un clic apre la pagina
// intera, con i numeri, i grafici e di cosa si è studiato, per giorno, settimana, mese, anno o da sempre. I conti sono
// in core/summary.hpp; qui si leggono le schede di tutti i world e si disegna.
#include <algorithm>
#include <cmath>
#include <map>

#include "core/summary.hpp"
#include "ui/app_state.hpp"

namespace sapp {

namespace {

// Le voci del tempo, nell'ordine in cui si impilano nelle barre, con il loro colore
struct Slice {
    const char* name;
    Color color;
};
const Slice kSlices[] = {{"Teoria", col::blue},          {"Esercizi", col::orange},        {"Lettura esercizi", col::purple},
                         {"Prove", col::red},            {"Autocorrezione", col::green},   {"Stanze interrotte", col::dim}};
constexpr int kSliceCount = 6;

struct Data {
    double at = -1e9;
    std::vector<StudyItem> items;
    StudyEvents events;
    double first = 0; // la voce più vecchia
};

// Le schede di tutti i world e il registro: si rileggono ogni tanto (una stanza appena finita deve comparire)
Data& data(double now) {
    static Data d;
    if (now - d.at < 20) return d;
    d = Data{};
    d.at = now;
    for (const auto& w : app->worlds) {
        if (!w.built) continue;
        for (const char* kind : {kHistoryRooms, kHistoryExams})
            for (const auto& e : load_history(w.dir, kind)) d.items.push_back(study_item(w.dir, e.data));
    }
    d.events = load_study_events(app->log_path);
    for (const auto& it : d.items) d.first = d.first > 0 ? std::min(d.first, it.t - it.seconds - it.correction) : it.t - it.seconds - it.correction;
    for (const auto& [t, s] : d.events.interrupted) d.first = d.first > 0 ? std::min(d.first, t - s) : t - s;
    return d;
}

// "45 min", "2 h 05 min": preciso al minuto (fmt_duration arrotonda a 5 e a 10, qui i minuti contano)
std::string hm(double seconds) {
    int m = int(std::lround(seconds / 60));
    if (m < 60) return std::to_string(m) + " min";
    return std::to_string(m / 60) + " h " + (m % 60 < 10 ? "0" : "") + std::to_string(m % 60) + " min";
}

// Quanto di ogni voce cade in [from, to): una stanza a cavallo di due ore (o di due giorni) si divide in proporzione
struct Parts {
    double v[kSliceCount] = {0, 0, 0, 0, 0, 0};
    double distracted = 0;
    double total() const {
        double s = 0;
        for (double x : v) s += x;
        return s;
    }
};
Parts parts_in(const Data& d, double from, double to) {
    Parts p;
    auto share = [&](double end, double length) {
        if (length <= 0) return end >= from && end < to ? 1.0 : 0.0;
        return std::max(0.0, std::min(end, to) - std::max(end - length, from)) / length;
    };
    for (const auto& it : d.items) {
        double f = share(it.t, it.seconds + it.correction);
        if (f <= 0) continue;
        if (it.kind == StudyKind::NotStudied) {
            p.distracted += f * it.distracted; // tutto distrazione: non sta tra le voci dello studio
            continue;
        }
        int slot = it.kind == StudyKind::Theory ? 0 : it.kind == StudyKind::Reading ? 2 : it.kind == StudyKind::Exam ? 3 : 1;
        p.v[slot] += f * it.seconds;
        p.v[4] += f * it.correction;
        p.distracted += f * it.distracted;
    }
    for (const auto& [t, s] : d.events.interrupted) p.v[5] += share(t, s) * s;
    return p;
}

// Lo studio di un pezzo del periodo come barra impilata. hours: in ore (se no in minuti)
ChartBar study_bar(const Data& d, const Span& b, bool hours) {
    Parts p = parts_in(d, b.from, b.to);
    double unit = hours ? 3600 : 60;
    ChartBar bar;
    bar.label = b.tick;
    for (int i = 0; i < kSliceCount; ++i) bar.parts.push_back({p.v[i] / unit, kSlices[i].color});
    if (p.total() > 0) {
        bar.tip = b.tick + "  ·  " + hm(p.total());
        for (int i = 0; i < kSliceCount; ++i)
            if (p.v[i] >= 30) bar.tip += std::string("  ·  ") + kSlices[i].name + " " + hm(p.v[i]);
    }
    return bar;
}

Period g_period = Period::Day;
int g_back = 0; // quanti periodi fa
std::map<std::string, World> g_worlds; // i world letti per i nomi degli argomenti (finché la pagina è aperta)

const World* world_for(const std::string& dir) {
    if (app->has_world && app->world.dir == dir) return &app->world;
    auto it = g_worlds.find(dir);
    if (it == g_worlds.end()) {
        World w;
        try {
            w = load_world(dir);
        } catch (const std::exception&) {
        }
        it = g_worlds.emplace(dir, std::move(w)).first;
    }
    return &it->second;
}

// Il tempo per argomento di un world nel periodo: la teoria per le quote della stanza, gli esercizi divisi tra i loro
struct TopicTime {
    std::string title;
    double seconds = 0;
};
std::vector<TopicTime> topic_times(const Data& d, const std::string& dir, double from, double to) {
    const World* w = world_for(dir);
    std::map<std::string, double> by;
    for (const auto& it : d.items) {
        if (it.world != dir || it.t < from || it.t >= to || it.kind == StudyKind::NotStudied) continue;
        double all = it.seconds + it.correction;
        if (!it.topics.empty()) {
            for (const auto& [topic, q] : it.topics) by[topic] += all * q;
        } else if (!it.exercises.empty()) {
            for (const auto& id : it.exercises) {
                const Exercise* e = w->exercise(id);
                by[e ? exercise_topic(*w, *e) : std::string()] += all / double(it.exercises.size());
            }
        } else {
            by[""] += all;
        }
    }
    std::vector<TopicTime> out;
    for (const auto& [id, seconds] : by) {
        std::string title = id.empty() ? "Altro" : id;
        for (const auto& t : w->topics)
            if (t.id == id) title = t.id + "  " + t.title;
        out.push_back({title, seconds});
    }
    std::sort(out.begin(), out.end(), [](const TopicTime& a, const TopicTime& b) { return a.seconds > b.seconds; });
    return out;
}

} // namespace

// Nel menu: la giornata di oggi in piccolo, con le barre degli ultimi 7 giorni. Un clic apre la pagina
void draw_summary_mini(Rectangle r, double now) {
    Data& d = data(now);
    Span today = period_span(Period::Day, now, 0);
    Summary s = summarize(d.items, d.events, today.from, today.to);
    bool hover = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), r);
    ui::panel(r, hover ? col::panel_hi : col::panel);
    float x = r.x + 22, y = r.y + 14;
    ui::text("OGGI", x, y, 16, col::gold, true);
    ui::text_right("RIEPILOGO >", r.x + r.width - 20, y, 14, hover ? col::text : col::dim, true);
    ui::text(hm(s.study), x, y + 22, 44, col::text, true);
    std::string line = s.study <= 0 ? "Ancora niente oggi"
                     : "effettivo " + hm(s.focused()) + "  ·  distrazione " + hm(s.distracted);
    ui::text(line, x, y + 76, 15, col::dim);
    std::string what;
    auto add = [&](const char* name, double v) {
        if (v >= 30) what += (what.empty() ? "" : "  ·  ") + std::string(name) + " " + hm(v);
    };
    add("teoria", s.theory), add("esercizi", s.exercises + s.reading + s.exams), add("correzione", s.correction);
    if (s.rooms > 0) what += "  ·  " + std::to_string(s.rooms) + (s.rooms == 1 ? " stanza" : " stanze");
    ui::text(ui::ellipsize(what, r.width - 44, 15), x, y + 98, 15, col::dim);
    // Gli ultimi 7 giorni, oggi a destra: quanto si è studiato, in barre senza assi
    float bw = 14, gap = 6, bx = r.x + r.width - 22 - 7 * (bw + gap) + gap, base = y + 70, top = y + 26;
    double most = 1;
    double days[7];
    for (int i = 0; i < 7; ++i) {
        Span day = period_span(Period::Day, now, 6 - i);
        days[i] = parts_in(d, day.from, day.to).total();
        most = std::max(most, days[i]);
    }
    for (int i = 0; i < 7; ++i) {
        float h = std::max(2.f, float(days[i] / most) * (base - top));
        DrawRectangleRounded({bx + float(i) * (bw + gap), base - h, bw, h}, 0.3f, 4, i == 6 ? col::gold : Fade(col::blue, days[i] > 0 ? 0.8f : 0.25f));
    }
    if (hover) {
        ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
            PlaySound(app->snd.click);
            g_period = Period::Day;
            g_back = 0;
            g_worlds.clear();
            go(Screen::Summary);
        }
    }
}

// Per le prove (STUDIFY_DEMO=summary[:periodo[:indietro]]): la pagina aperta su un periodo
void summary_demo(int period, int back) {
    g_period = Period(std::clamp(period, 0, 4));
    g_back = std::max(0, back);
    app->screen = Screen::Summary;
}

void draw_summary(double now) {
    float W = app_width(), H = float(GetScreenHeight());
    Data& d = data(now);
    Span span = period_span(g_period, now, g_back, d.first);
    draw_title("RIEPILOGO", span.label);
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", true, col::panel_hi) || back_pressed()) {
        g_worlds.clear();
        go(Screen::Start);
        return;
    }
    // I periodi, e le frecce per andare indietro e tornare avanti
    const char* names[5] = {"GIORNO", "SETTIMANA", "MESE", "ANNO", "TOTALE"};
    float tx = 40, ty = 124;
    for (int i = 0; i < 5; ++i) {
        float tw = ui::measure(names[i], 16, true).x + 40;
        if (btn({tx, ty, tw, 42}, names[i], true, int(g_period) == i ? col::purple : col::panel_hi, 16) && int(g_period) != i) {
            g_period = Period(i);
            g_back = 0;
            app->scroll = 0;
        }
        tx += tw + 10;
    }
    if (g_period != Period::All) {
        bool older = span.from > d.first && d.first > 0;
        if (btn({W - 40 - 110, ty, 50, 42}, "<", older, col::panel_hi, 20) || (older && !ui::typing() && ui::key_prev())) g_back++;
        if (btn({W - 40 - 50, ty, 50, 42}, ">", g_back > 0, col::panel_hi, 20) || (g_back > 0 && !ui::typing() && ui::key_next())) g_back--;
    }
    Summary s = summarize(d.items, d.events, span.from, span.to);

    float top = ty + 58, ph = H - top - 30;
    // A sinistra i numeri
    Rectangle left{40, top, std::max(340.f, W * 0.34f), ph};
    ui::panel(left);
    {
        float x = left.x + 24, y = left.y + 20, bw = left.width - 48;
        ui::clip_begin(int(left.x), int(left.y), int(left.width), int(left.height));
        ui::text("STUDIO", x, y, 16, col::gold, true);
        ui::text(hm(s.study), x, y + 22, 50, col::text, true);
        y += 86;
        auto row = [&](const std::string& k, const std::string& v, Color c = col::text, bool swatch = false, Color sw = {}) {
            float kx = x;
            if (swatch) DrawRectangleRounded({x, y + 5, 12, 12}, 0.3f, 4, sw), kx += 20;
            ui::text(k, kx, y, 18, col::dim);
            ui::text_right(v, x + bw, y, 19, c, true);
            y += 30;
        };
        row("Effettivo", hm(s.focused()), col::green);
        row("Distrazione", hm(s.distracted) + (s.study > 0 ? "  (" + ui::fmt_num(100 * s.distracted / s.study, 0) + "%)" : ""), s.distracted > 0 ? col::orange : col::text);
        if (g_period != Period::Day && s.study > 0) {
            double days = std::max(1.0, std::ceil((std::min(span.to, now) - std::max(span.from, d.first)) / 86400.0));
            row("Media al giorno", hm(s.study / days));
        }
        y += 12;
        ui::text("DOVE È ANDATO IL TEMPO", x, y, 15, col::gold, true);
        y += 28;
        double values[kSliceCount] = {s.theory, s.exercises, s.reading, s.exams, s.correction, s.interrupted};
        for (int i = 0; i < kSliceCount; ++i)
            if (values[i] >= 30 || i < 2) row(kSlices[i].name, hm(values[i]), col::text, true, kSlices[i].color);
        if (s.wasted >= 30) row("Non studiate davvero", hm(s.wasted), col::orange);
        y += 12;
        ui::text("COSA HAI FATTO", x, y, 15, col::gold, true);
        y += 28;
        row("Stanze e sessioni", std::to_string(s.rooms));
        row("Pagine lette", std::to_string(s.pages));
        row("Esercizi giusti", s.questions > 0 ? std::to_string(s.correct) + " su " + std::to_string(s.questions) + "  (" + ui::fmt_num(100.0 * s.correct / s.questions, 0) + "%)" : "nessuno");
        row("Score guadagnato", ui::fmt_num(s.score, 0), col::gold);
        row("Run completate", std::to_string(s.runs_completed), col::green);
        row("Run perse", std::to_string(s.runs_lost), s.runs_lost ? col::red : col::text);
        row("Svago", hm(s.leisure_minutes * 60), col::blue);
        ui::clip_end();
    }

    // A destra i grafici e di cosa si è studiato
    Rectangle right{left.x + left.width + 24, top, W - 40 - (left.x + left.width + 24), ph};
    ui::panel(right);
    static float content_h = 0;
    Rectangle area{right.x + 12, right.y + 10, right.width - 24, right.height - 20};
    ui::scroll_begin(area, app->scroll, content_h);
    float x = right.x + 24, y = right.y + 20 - app->scroll, y0 = y, bw = right.width - 48;
    std::vector<Span> buckets = period_buckets(g_period, span);
    bool hours = g_period != Period::Day; // in una giornata le barre sono le ore: minuti
    const char* per = g_period == Period::Day ? "ora per ora" : g_period == Period::Week || g_period == Period::Month ? "giorno per giorno"
                    : buckets.size() > 0 && buckets[0].to - buckets[0].from > 40 * 86400.0 ? "anno per anno" : "mese per mese";
    auto unit_fmt = [hours](double v) { return hours ? ui::fmt_num(v, v < 10 && std::fmod(v, 1.0) > 0.01 ? 1 : 0) + " h" : ui::fmt_num(v, 0) + "'"; };

    ui::text(std::string("Studio, ") + per, x, y, 16, col::text, true);
    y += 28;
    std::vector<ChartBar> bars;
    for (const auto& b : buckets) bars.push_back(study_bar(d, b, hours));
    draw_bars_chart({x, y, bw, 210}, bars, unit_fmt);
    y += 210 + 8;
    std::vector<std::pair<std::string, Color>> legend;
    double values[kSliceCount] = {s.theory, s.exercises, s.reading, s.exams, s.correction, s.interrupted};
    for (int i = 0; i < kSliceCount; ++i)
        if (values[i] >= 30) legend.push_back({kSlices[i].name, kSlices[i].color});
    y += draw_chart_legend(x, y, bw, legend) + 18;

    ui::text(std::string("Distrazione, ") + per, x, y, 16, col::text, true);
    y += 28;
    bars.clear();
    for (const auto& b : buckets) {
        Parts p = parts_in(d, b.from, b.to);
        double all = p.total() + (p.distracted > p.total() ? p.distracted : 0);
        ChartBar bar;
        bar.label = b.tick;
        bar.parts = {{p.distracted / (hours ? 3600 : 60), col::orange}};
        if (p.distracted > 0) bar.tip = b.tick + "  ·  " + hm(p.distracted) + (all > 0 ? " (" + ui::fmt_num(100 * p.distracted / all, 0) + "% del tempo)" : "");
        bars.push_back(bar);
    }
    if (s.distracted > 0) {
        draw_bars_chart({x, y, bw, 150}, bars, unit_fmt);
        y += 150 + 26;
    } else {
        ui::text("Nessuna distrazione dichiarata in questo periodo.", x, y, 15, col::dim);
        y += 40;
    }

    // Di cosa: ogni world con la sua parte, e sotto i suoi argomenti
    ui::text("Di cosa", x, y, 16, col::text, true);
    y += 30;
    std::vector<std::pair<std::string, double>> worlds(s.worlds.begin(), s.worlds.end());
    std::sort(worlds.begin(), worlds.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    if (worlds.empty()) ui::text("Niente in questo periodo.", x, y, 16, col::dim), y += 28;
    double most = worlds.empty() ? 1 : std::max(1.0, worlds[0].second);
    for (const auto& [dir, seconds] : worlds) {
        ui::text(ui::ellipsize(world_name(dir), bw - 150, 18, true), x, y, 18, col::text, true);
        ui::text_right(hm(seconds), x + bw, y, 18, col::text, true);
        y += 28;
        ui::progress_bar({x, y, bw, 8}, float(seconds / most), col::gold);
        y += 20;
        std::vector<TopicTime> topics = topic_times(d, dir, span.from, span.to);
        double top_topic = topics.empty() ? 1 : std::max(1.0, topics[0].seconds);
        for (const auto& t : topics) {
            if (t.seconds < 30) continue;
            float name_w = bw * 0.5f;
            if (ui::has_latex(t.title)) ui::rich_text(t.title, x + 14, y, name_w - 14, 15, col::dim, 1);
            else ui::text(ui::ellipsize(t.title, name_w - 14, 15), x + 14, y, 15, col::dim);
            ui::progress_bar({x + name_w + 10, y + 5, bw - name_w - 110, 6}, float(t.seconds / top_topic), col::blue);
            ui::text_right(hm(t.seconds), x + bw, y, 15, col::dim);
            y += 24;
        }
        y += 14;
    }
    content_h = y - y0 + 20;
    ui::scroll_end(area, app->scroll, content_h);
}

} // namespace sapp
