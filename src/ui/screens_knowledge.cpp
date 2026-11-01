// Il modello delle conoscenze nell'interfaccia (DESIGN.md §3.6): gli argomenti nel dettaglio del world e il pannello di
// un argomento, con le sessioni di studio, Completa ora e il Test del Padrone.
#include <algorithm>
#include <ctime>
#include <cmath>
#include <filesystem>

#include "ui/app_state.hpp"
#include "ui/math.hpp"

namespace sapp {

namespace {

std::string topic_title(const std::string& id) {
    const Topic* t = app->world.topic(id);
    return t ? t->title : id;
}

} // namespace

// Il Padrone: una corona
void draw_crown(Vector2 c, float r, Color color) {
    Vector2 bl{c.x - r, c.y + r * 0.6f}, br{c.x + r, c.y + r * 0.6f};
    ui::triangle(bl, {c.x - r, c.y - r * 0.6f}, {c.x - r * 0.4f, c.y + r * 0.1f}, color);
    ui::triangle({c.x + r * 0.4f, c.y + r * 0.1f}, {c.x + r, c.y - r * 0.6f}, br, color);
    ui::triangle({c.x - r * 0.45f, c.y + r * 0.1f}, {c.x, c.y - r * 0.9f}, {c.x + r * 0.45f, c.y + r * 0.1f}, color);
    DrawRectangleRec({bl.x, c.y + r * 0.1f, 2 * r, r * 0.5f}, color);
}

static void draw_star(Vector2 c, float r) {
    Vector2 pts[10];
    for (int k = 0; k < 10; ++k) {
        float a = -PI / 2 + float(k) * PI / 5, rr = k % 2 ? r * 0.45f : r;
        pts[k] = {c.x + rr * std::cos(a), c.y + rr * std::sin(a)};
    }
    for (int k = 0; k < 10; ++k) ui::triangle(c, pts[k], pts[(k + 1) % 10], col::gold);
}

// Icona di un argomento: da 1 a 3 stelline piccole, a triangolo, o il diamante
void draw_topic_badge(Vector2 c, float r, int badge) {
    if (badge >= 1 && badge <= 3) {
        float s = r * 0.55f;
        Vector2 at[3][3] = {{{c.x, c.y}}, {{c.x - s, c.y}, {c.x + s, c.y}}, {{c.x, c.y - s * 0.9f}, {c.x - s, c.y + s * 0.8f}, {c.x + s, c.y + s * 0.8f}}};
        for (int k = 0; k < badge; ++k) draw_star(at[badge - 1][k], s);
    } else if (badge == kBadgeDiamond) {
        Color light{150, 230, 250, 255}, mid{70, 180, 230, 255}, dark{40, 120, 190, 255};
        Vector2 top{c.x, c.y - r}, bottom{c.x, c.y + r}, left{c.x - r * 0.8f, c.y - r * 0.15f}, right{c.x + r * 0.8f, c.y - r * 0.15f};
        ui::triangle(left, top, {c.x, c.y - r * 0.15f}, light);
        ui::triangle({c.x, c.y - r * 0.15f}, top, right, mid);
        ui::triangle(left, {c.x, c.y - r * 0.15f}, bottom, mid);
        ui::triangle({c.x, c.y - r * 0.15f}, right, bottom, dark);
    }
}

// Riga di un argomento nel dettaglio del world: icona, titolo, stato e la barra scelta (tutto, teoria o esercizi); clic = pannello
void draw_topic_row(Rectangle row, const TopicProgress& tp, const TopicBars& bars, int mode) {
    float bw = std::min(180.f, row.width * 0.28f), bx = row.x + row.width - bw;
    bool hover = ui::input_enabled() && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), row);
    if (hover) {
        DrawRectangleRounded({row.x - 6, row.y - 3, row.width + 12, row.height}, 0.3f, 6, col::panel_hi);
        ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) app->topic_panel = tp.id, PlaySound(app->snd.click);
    }
    float t = mode == kTopicBarTheory ? bars.theory() : mode == kTopicBarExercises ? bars.exercises() : bars.all();
    bool none = mode == kTopicBarTheory ? bars.pages_total == 0 : mode == kTopicBarExercises ? bars.core_total == 0 : bars.pages_total + bars.core_total == 0;
    Color tc = !none && t >= 1 ? col::green : col::text;
    if (tp.badge != kBadgeNone) draw_topic_badge({row.x + 8, row.y + 10}, 8, tp.badge);
    float tx = row.x + 22 + (bars.crown && tp.badge != kBadgeNone ? 20 : 0);
    std::string right = none ? "-" : std::to_string(int(t * 100)) + "%";
    float room_w = bx - tx - 80;
    bool fits = (ui::has_latex(tp.title) ? ui::rich_width(tp.title, 18) : ui::measure(tp.title, 18).x) <= room_w;
    if (ui::has_latex(tp.title)) ui::rich_text(tp.title, tx, row.y, room_w, 18, tc, 1);
    else ui::text(ui::ellipsize(tp.title, room_w, 18), tx, row.y, 18, tc);
    if (hover && !fits) ui::tooltip(tp.title, row.x, row.y + row.height, tc);
    if (tp.review) { // da ripassare: una R subito a destra del titolo
        float title_w = ui::has_latex(tp.title) ? ui::rich_width(tp.title, 18) : ui::measure(tp.title, 18).x;
        Rectangle mark{tx + std::min(title_w, room_w) + 8, row.y, 16, 20};
        ui::text("R", mark.x + 2, row.y, 18, col::gold, true);
        if (hover && CheckCollisionPointRec(GetMousePosition(), mark)) ui::tooltip("Da ripassare", mark.x, mark.y + mark.height, col::gold);
    }
    ui::progress_bar({bx, row.y + 5, bw, 10}, none ? 0 : t, !none && t >= 1 ? col::green : col::purple);
    ui::text_right(right, bx - 10, row.y, 16, col::dim);
    if (bars.crown) draw_crown({row.x + (tp.badge != kBadgeNone ? 26 : 8), row.y + 10}, 7, col::gold);
}

// Pannello di un argomento: le tre barre, le velocità, le sessioni di studio; già studiato e valuta conoscenze
// Le tre barre e quanto ci si mette, con la velocità di adesso. Ritorna l'altezza
static float draw_topic_bars(const std::string& id, const TopicBars& b, float x, float y, float w) {
    const World& world = app->world;
    const WorldProgress& p = app->progress;
    float y0 = y;
    auto bar = [&](const char* name, float f, int done, int total, bool percent) {
        ui::text(name, x, y, 17, col::text, true);
        if (total == 0) ui::text_right("-", x + w, y, 16, col::dim);
        else {
            ui::progress_bar({x + 110, y + 5, w - 250, 10}, f, f >= 1 ? col::green : col::purple);
            // Teoria ed esercizi: quanti su quanti; Tutto: solo la percentuale
            std::string right = percent ? std::to_string(int(f * 100)) + "%" : std::to_string(done) + " / " + std::to_string(total);
            ui::text_right(right, x + w, y, 16, percent ? col::text : col::dim, percent);
        }
        y += 28;
    };
    bar("Teoria", b.theory(), b.pages_read, b.pages_total, false);
    bar("Esercizi", b.exercises(), b.core_done, b.core_total, false);
    bar("Tutto", b.all(), b.pages_read + b.core_done, b.pages_total + b.core_total, true);
    // Quanto manca e quanto si impiega, alla velocità di adesso
    double theory_left = 0, core_left = 0, pages = 0, page_min = 0, exercises = 0, ex_min = 0;
    for (int i = 0; i < int(world.pages.size()); ++i) {
        const Page& pg = world.pages[size_t(i)];
        if (pg.topic != id) continue;
        pages++, page_min += pg.est_minutes;
        if (!page_read(world, p, i)) theory_left += pg.est_minutes;
    }
    double speed = theory_speed(p, id);
    for (const auto& e : world.exercises) {
        if (!e.core || e.generated || exercise_topic(world, e) != id) continue;
        exercises++, ex_min += e.est_minutes;
        if (!exercise_solved(p, e.id)) core_left += e.est_minutes;
    }
    // La tabella dei tempi: effettivi e, se ci si distrae, mantenendo la distrazione media
    auto mins = [](double m) { return std::to_string(std::max(1, int(std::lround(m)))) + " min"; };
    double left = theory_left * speed + core_left * p.ex_speed, dilation = distraction_dilation(p, now_s());
    bool diluted = dilation > 1.001;
    if (pages > 0 || exercises > 0 || left > 0) {
        float c0 = x + w * 0.46f, c1 = x + w * 0.72f, c2 = x + w;
        y += 6;
        ui::text_right("A pagina", c0, y, 14, col::dim);
        ui::text_right("A esercizio", c1, y, 14, col::dim);
        ui::text_right("Mancano", c2, y, 14, col::dim);
        y += 22;
        auto line = [&](const char* name, double factor, bool strong) {
            Color c = strong ? col::text : col::dim;
            ui::text(name, x, y, 16, c, strong);
            ui::text_right(pages > 0 ? mins(page_min / pages * speed * factor) : "-", c0, y, 16, c, strong);
            ui::text_right(exercises > 0 ? mins(ex_min / exercises * p.ex_speed * factor) : "-", c1, y, 16, c, strong);
            ui::text_right(left > 0 ? "~" + ui::fmt_duration(left * factor) : "-", c2, y, 16, c, strong);
            y += 24;
        };
        line("Effettivo", 1, true);
        if (diluted) line("Con distrazione", dilation, false);
    }
    return y - y0 + 6;
}

// Da ripassare. Ritorna l'altezza
static float draw_topic_state(const std::string& id, float x, float y, float w) {
    float y0 = y;
    if (app->progress.review.count(id)) y += ui::text_wrapped("Da ripassare: gli esercizi vanno male. Rileggi la teoria con Ripassa teoria.", x, y, w, 16, col::orange, 2) + 4;
    return y - y0 + (y > y0 ? 6 : 0);
}

// I tasti delle sessioni: STUDIA ARGOMENTO finché ci sono pagine da leggere, RIPASSA TEORIA sempre (le pagine già
// lette), ESERCITATI o, a set essenziale finito, RIPASSA ESERCIZI
static float draw_session_buttons(const std::string& id, const TopicBars& b, float x, float y, float w, double now) {
    bool free = !run_active() && !app->profile.active_session;
    bool study = b.pages_read < b.pages_total;
    int n = study ? 3 : 2;
    float bw = (w - 12 * float(n - 1)) / float(n), bx = x;
    if (study) {
        if (btn({bx, y, bw, 56}, "STUDIA ARGOMENTO", free, col::blue, 17)) {
            start_topic_session(id, false, false);
            return 68;
        }
        bx += bw + 12;
    }
    if (btn({bx, y, bw, 56}, "RIPASSA TEORIA", free && b.pages_read > 0, col::blue, 17)) {
        start_topic_session(id, false, true);
        return 68;
    }
    bx += bw + 12;
    // Il set essenziale finito (o assente): si ripassa con il resto, e quando è finito il Demiurgo ne scrive altri
    bool review = b.core_total == 0 || b.core_done == b.core_total;
    bool forging = app->forge && app->forge->status().running;
    if (btn({bx, y, bw, 56}, review ? "RIPASSA ESERCIZI" : "ESERCITATI", free, col::blue, 17)) {
        if (!next_session_exercise(app->world, app->progress, id, review, now).empty()) {
            start_topic_session(id, true, review);
            return 68;
        }
        std::vector<std::string> caps;
        for (const auto& c : app->world.capabilities)
            if (c.topic == id && caps.size() < 6) caps.push_back(c.id);
        if (forging || caps.empty() || app->claude_version.empty()) {
            show_toast(forging ? "Il Demiurgo sta già scrivendo: riprova tra poco" : "Niente esercizi su questo argomento");
        } else {
            std::vector<std::string> allowed;
            for (const auto& t : app->world.topics) allowed.push_back(t.id);
            app->forge = std::make_unique<ai::BossForge>(app->root, app->world.dir, app->settings, ai::ForgeMode::Gaps);
            app->forge->set_focus(caps, true, allowed);
            app->forge->start();
            show_toast("Esercizi finiti: il Demiurgo ne scrive di nuovi su questo argomento", 6);
        }
    }
    return 68;
}

// Completa ora e la run su argomento (oscurata a Tutto 100%); sotto Sfida il Padrone, con tre stelline; da Padrone lo switch
// delle run. Ritorna l'altezza
static float draw_master_buttons(const std::string& id, const TopicBars& b, float x, float y, float w) {
    WorldProgress& p = app->progress;
    float y0 = y, bw = (w - 12) / 2;
    bool free = !run_active() && !app->profile.active_session;
    // Superato il Test del Padrone con il sunto pronto: si rileggono sunto ed esercizi
    bool consult = p.mastered.count(id) && ai::has_master_summary(app->world.dir, id);
    if (btn({x, y, bw, 56}, consult ? "CONSULTA SUNTO" : "COMPLETA ORA", consult || (free && !app->claude_version.empty()), col::purple, 18)) {
        open_master(id, ai::master_step(app->world.dir, id), false, consult);
        return 68;
    }
    // Una sola partita salvata per world: si riprende quella
    bool parked = std::filesystem::exists(parked_run_path(app->world.dir));
    if (btn({x + bw + 12, y, bw, 56}, parked ? "RIPRENDI RUN SU ARGOMENTO" : "RUN SU ARGOMENTO", free && (parked || (!b.full() && topic_has_material(app->world, p, id))), col::red, 18)) {
        if (parked) app->topic_panel.clear(), resume_parked(app->world.dir);
        else start_quick_topic_run(id);
        return 68;
    }
    y += 68;
    Rectangle challenge{x, y, w, 52};
    bool can = b.stars() == 3 && !b.diamond;
    if (btn(challenge, "SFIDA IL PADRONE", free && can && !app->claude_version.empty(), col::gold, 18)) {
        open_master(id, 2, true);
        return 68;
    }
    draw_crown({challenge.x + 30, challenge.y + 26}, 12, can ? col::bg : col::dim);
    y += 60;
    if (!can) {
        // I ripassi valgono solo 24 ore dopo la seconda stellina: fino ad allora si dice da quando
        double from = b.second_star_at + kStarReviewDelay;
        char at[32] = "";
        std::time_t ft = std::time_t(from);
        std::strftime(at, sizeof at, "%d/%m alle %H:%M", std::localtime(&ft));
        std::string why = b.diamond ? "Superato: hai il diamante"
                        : b.stars() < 2 ? "Si sblocca con la terza stellina: prima il 100% su teoria ed esercizi"
                        : double(std::time(nullptr)) < from ? std::string("Terza stellina: i ripassi contano dal ") + at + ", 24 ore dopo la seconda"
                        : b.pages_reviewed < b.pages_total ? "Terza stellina: ripassa tutta la teoria (" + std::to_string(b.pages_reviewed) + "/" + std::to_string(b.pages_total) + " pagine)"
                                                           : "Terza stellina: supera un ripasso di esercizi";
        ui::text(why, x, y, 15, b.diamond ? col::green : col::dim);
        y += 28;
    }
    if (auto it = p.mastered.find(id); it != p.mastered.end()) {
        draw_crown({x + 12, y + 14}, 12, col::gold);
        ui::text("Sei padrone di questo argomento", x + 32, y + 3, 18, col::gold, true);
        y += 34;
        ui::text("Esce nelle run", x, y + 6, 17, col::text);
        bool in_runs = it->second;
        if (ui::toggle({x + 160, y, 56, 30}, in_runs)) {
            it->second = in_runs;
            refresh_inflation();
            save_all();
        }
        y += 40;
    }
    return y - y0;
}

void draw_topic_panel(double now) {
    std::string id = app->topic_panel;
    if (id.empty()) return;
    pump_master();
    WorldProgress& p = app->progress;
    float W = app_width(), H = float(GetScreenHeight());
    DrawRectangle(0, 0, int(W), int(H), Fade(BLACK, 0.6f));
    float ah = std::min(H - 40, 600.f);
    Rectangle a{W / 2 - 340, H / 2 - ah / 2, 680, ah};
    ui::panel(a, col::panel);
    DrawRectangleRoundedLinesEx(a, 0.06f, 8, 2, col::purple);
    float x = a.x + 28, w = a.width - 56, y = a.y + 22;
    TopicBars bars = topic_bars(app->world, p, id);
    int badge = bars.badge();
    if (badge != kBadgeNone) draw_topic_badge({a.x + a.width - 44, a.y + 38}, 16, badge);
    if (bars.crown) draw_crown({a.x + a.width - 84, a.y + 38}, 13, col::gold);
    float icons = (badge ? 40 : 0) + (bars.crown ? 40 : 0);
    if (ui::has_latex(topic_title(id))) y += ui::rich_text(topic_title(id), x, y, w - icons, 24, col::text, 2) + 12;
    else y += ui::text_wrapped(topic_title(id), x, y, w - icons, 24, col::text, 2) + 12;
    y += draw_topic_bars(id, bars, x, y, w);
    y += draw_topic_state(id, x, y, w);
    y += draw_session_buttons(id, bars, x, y, w, now);
    if (app->topic_panel.empty()) return; // è partita una sessione
    y += draw_master_buttons(id, bars, x, y, w);
    if (app->topic_panel.empty()) return;
    if (btn({a.x + a.width - 28 - 180, a.y + a.height - 64, 180, 44}, "CHIUDI", true, col::panel_hi, 17) || back_pressed()) app->topic_panel.clear();
}

} // namespace sapp
