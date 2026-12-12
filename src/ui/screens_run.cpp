// La schermata della run: la barra in alto (cuori, score, token, cronometri), le fasi che non sono stanze (break,
// emergenza, checkpoint, fine run), i tasti comuni (uscite, abbandono, debug) e ciò che sta sopra tutto: il riepilogo
// di fine stanza, la morte, il bordo rosso, gli avvisi. Le stanze sono in screens_room.cpp, la mappa in screens_map.cpp.
#include <algorithm>
#include <cmath>
#include <vector>

#include "ui/app_state.hpp"

namespace sapp {

// ---------------------------------------------------------------- la barra in alto e i tasti comuni

bool rate_switch(float x, float y, double& weight, bool always) {
    static const char* labels[3] = {"CONTA", "POCO", "NO"};
    static const double values[3] = {kRateFull, kRateLow, kRateNone};
    static const Color colors[3] = {col::green, col::orange, col::red};
    const float sw = kRateSwitchW / 3, sh = 28;
    bool live = (always || ui::input_enabled()) && ui::mouse_in_clip();
    Rectangle all{x, y, kRateSwitchW, sh};
    DrawRectangleRounded(all, 0.5f, 8, col::panel);
    bool changed = false;
    for (int i = 0; i < 3; ++i) {
        Rectangle b{x + float(i) * sw, y, sw, sh};
        bool on = std::fabs(weight - values[i]) < 1e-6;
        bool hover = live && CheckCollisionPointRec(GetMousePosition(), b);
        if (on) DrawRectangleRounded(b, 0.5f, 8, colors[i]);
        else if (hover) DrawRectangleRounded(b, 0.5f, 8, col::panel_hi);
        ui::text_center(labels[i], b.x + sw / 2, b.y + 7, 14, on ? Color{24, 18, 20, 255} : col::dim, true);
        if (hover) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !on) weight = values[i], changed = true;
        }
    }
    DrawRectangleRoundedLinesEx(all, 0.5f, 8, 1.5f, col::line);
    if (live && CheckCollisionPointRec(GetMousePosition(), all))
        ui::tooltip("Quanto conta questa stanza per le tue velocità (pagine, esercizi, correzione): CONTA per intero, POCO al 15%, "
                    "NO per niente. Il tempo studiato conta sempre.",
                    x, y + sh + 8, col::text, 15);
    return changed;
}

// Lo switch durante la stanza, con la sua etichetta sopra; lo cambia nella stanza in corso
void room_rate_switch(float x, float y) {
    Room& room = app->game.run.room;
    ui::text("CONTA PER LE VELOCITÀ", x, y - 2, 13, col::dim, true);
    if (rate_switch(x, y + 16, room.rate_weight)) save_all();
}

// La barra in alto: cuori, score, token, megatoken, coins, i cronometri totale e della run
static void draw_hud(double now) {
    const Run& r = app->game.run;
    float W = app_width();
    ui::panel({16, 12, W - 32, 92});
    if (r.session) { // fuori dalle run: solo il cronometro totale
        double studying = std::floor(r.in_room ? room_elapsed(r, now) : 0) + std::floor(correction_study_elapsed(r, now));
        ui::text(r.master ? "TEST DEL PADRONE" : r.session_review ? "RIPASSO" : "SESSIONE DI STUDIO", 40, 36, 24, col::gold, true);
        ui::text_right("TOTALE", W - 40, 22, 16, col::dim, true);
        ui::clock_right(ui::fmt_time(std::floor(app->profile.total_study_seconds) + studying), W - 40, 40, 34, col::text);
        return;
    }
    // La sfida al Demiurgo non è una run: niente cuori, coins, chiavi e bombe; solo score, token e megatoken
    bool exam = r.final_boss || r.session;
    float shake = now < app->hurt_until ? std::sin(float(now) * 80) * 4 : 0;
    if (!exam) {
        // Holy mantle carico: uno scudo di luce intorno ai cuori
        if (r.has("holy_mantle") && r.mantle_used != r.nodes_entered) {
            float pulse = 0.18f + 0.08f * std::sin(float(now) * 3);
            DrawRectangleRounded({26 + shake, 20, float((r.max_hearts + 1) / 2) * 39 + 12, 50}, 0.5f, 8, Fade(Color{255, 240, 170, 255}, pulse));
            DrawRectangleRoundedLinesEx({26 + shake, 20, float((r.max_hearts + 1) / 2) * 39 + 12, 50}, 0.5f, 8, 2, Fade(Color{255, 240, 170, 255}, 0.7f));
        }
        ui::hearts_row(36 + shake, 28, 34, r.hearts, r.max_hearts);
        // King crimson: i cuori in prestito, in fondo alla fila, con un bordo rosso scuro
        if (r.borrowed > 0) {
            float bx = 32 + shake + float((r.max_hearts - r.borrowed) / 2) * 39;
            DrawRectangleRoundedLinesEx({bx, 24, float(r.borrowed / 2) * 39, 42}, 0.4f, 8, 3, Color{120, 10, 20, 255});
        }
    }
    if (r.deaths && !exam) ui::text("Morti: " + std::to_string(r.deaths), 38, 70, 18, col::dim);
    // Le maledizioni del piano, sotto i cuori (quelle del prossimo piano più scure)
    if (!exam && (r.curses || r.curses_next)) {
        float cx = draw_curses(r.curses, r.deaths ? 120.f : 38.f, 70, 24, false);
        draw_curses(r.curses_next, cx + 4, 70, 24, true);
    }
    hud_target(Goods::Heart, {36 + float((r.max_hearts + 1) / 2) * 19, 45});

    // Ogni risorsa è la sua icona con il numero accanto; cos'è lo dice passando con il mouse
    float t = float(GetTime());
    float x = exam ? 40.f : std::max(230.f, 36 + float((r.max_hearts + 1) / 2) * 39 + 24);
    auto stat = [&](Goods g, const std::string& value, Color c, const std::string& tip, float icon = 40) {
        Vector2 at{x + icon / 2, 58};
        draw_goods_icon(Offer{g, "", 1, 0, false}, at, icon, t);
        hud_target(g, at);
        ui::text(value, x + icon + 8, 40, 34, c, true);
        float w = icon + 8 + ui::measure(value, 34, true).x;
        if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), {x, 30, w, 56})) ui::tooltip(tip, x, 96);
        x += std::max(96.f, w + 26);
    };
    stat(Goods::Score, ui::fmt_num(r.score(), 1), col::gold,
         std::string(exam ? "Score" : "Score della run") + (r.score_locked > 0 ? ", di cui " + ui::fmt_num(r.score_locked, 1) + " bloccati" : ""));
    if (r.score_locked > 0) ui::text("bloccati " + ui::fmt_num(r.score_locked, 1), x - 96, 80, 13, col::dim);
    stat(Goods::Token, std::to_string(available_tokens(app->game)), col::blue,
         "Token: 10 minuti di break" + (run_active() && r.phase != Phase::Checkpoint ? ", " + std::to_string(r.tokens_earned) + " di questa run" : std::string()));
    stat(Goods::Megatoken, std::to_string(available_megatokens(app->game)), col::purple, "Megatoken: 30 minuti di break, ovunque");
    if (!exam) {
        stat(Goods::Coins, std::to_string(r.coins), col::gold, "Coins: per shop, eventi e sala giochi");
        x -= 8;
        stat(Goods::Key, std::to_string(r.keys), r.keys ? col::text : col::dim, "Chiavi: aprono tesori e lucchetti", 30);
        x -= 20;
        float bomb_x = x;
        stat(Goods::Bomb, std::to_string(r.bombs), r.bombs ? col::text : col::dim, "Bombe: fanno saltare muri e botole", 30);
        // Nessun testo lo spiega: la bomba si prende e si lascia su qualcosa
        if (ui::input_enabled() && r.bombs > 0 && r.phase == Phase::Intermezzo && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) &&
            CheckCollisionPointRec(GetMousePosition(), {bomb_x, 30, 40, 56}))
            app->bomb_drag = true;
        // Blood thirst: il timer del sangue, in nero su una goccia rossa
        if (r.has("blood_thirst")) {
            double left = blood_left(r, now);
            Vector2 at{x + 18, 56};
            DrawCircleV({at.x, at.y + 4}, 16, Color{150, 12, 24, 255});
            ui::triangle({at.x, at.y - 22}, {at.x - 13, at.y - 4}, {at.x + 13, at.y - 4}, Color{150, 12, 24, 255});
            // la piccola figura del vampiro, dentro la goccia: mantello nero, volto pallido, occhi rossi
            ui::triangle({at.x, at.y - 6}, {at.x - 10, at.y + 16}, {at.x + 10, at.y + 16}, BLACK);
            DrawCircleV({at.x, at.y - 2}, 5, Color{236, 226, 220, 255});
            DrawCircleV({at.x - 2, at.y - 3}, 1.2f, col::red), DrawCircleV({at.x + 2, at.y - 3}, 1.2f, col::red);
            ui::triangle({at.x - 8, at.y - 6}, {at.x - 3, at.y - 10}, {at.x - 4, at.y - 4}, BLACK);
            ui::triangle({at.x + 8, at.y - 6}, {at.x + 4, at.y - 4}, {at.x + 3, at.y - 10}, BLACK);
            std::string tl = ui::fmt_left(left);
            DrawRectangleRounded({x + 40, 38, ui::measure_clock(tl, 30) + 16, 40}, 0.3f, 6, left > 0 ? Color{150, 12, 24, 255} : col::panel_hi);
            ui::clock(tl, x + 48, 42, 30, left > 0 ? BLACK : col::dim);
            if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), {x, 30, 120, 56}))
                ui::tooltip("Tempo del sangue: mentre scende tutti gli altri tempi sono fermi; in stanza conta come studio", x, 96);
            x += ui::measure_clock(tl, 30) + 80;
        }
    }
    // Finestra stretta: lo switch delle velocità non sta accanto al cartellino della stanza, sta qui
    if (app->rate_switch_in_hud && x + kRateSwitchW < W - 300) {
        room_rate_switch(x, 24);
        x += kRateSwitchW + 20;
    }
    app->rate_switch_in_hud = false;
    // L'attivo si usa dentro le stanze: lì il tasto sta qui in alto
    // Con lo Zaino due tasti, più stretti
    if (r.phase == Phase::Room || r.phase == Phase::Correction || r.phase == Phase::Break) {
        bool two = !r.active2.empty();
        float bw = two ? 120 : 180;
        for (int s = 0; s < 2; ++s)
            if (!r.slot_item(s).empty() && x + bw < W - 200) draw_active_button({x, 26, bw, 60}, now, s), x += bw + 10;
    }

    // Totale e run scattano insieme al cronometro della stanza: i secondi già salvati (con le loro frazioni) e quelli
    // della stanza aperta si contano interi, ciascuno per conto suo
    // In autocorrezione si conta anche il tempo per correggere, fino alla stima
    double open = std::floor(r.in_room ? room_elapsed(r, now) : 0) + std::floor(correction_study_elapsed(r, now));
    double total = std::floor(app->profile.total_study_seconds) + open;
    ui::text_right("TOTALE", W - 40, 22, 16, col::dim, true);
    ui::clock_right(ui::fmt_time(total), W - 40, 40, 34, col::text);
    // Accanto, il cronometro della run (victory lap compresi; nella partita rapida, di tutta la partita)
    float tw = std::max(ui::measure_clock(ui::fmt_time(total), 34), ui::measure("TOTALE", 16, true).x);
    ui::text_right("RUN", W - 40 - tw - 36, 22, 16, col::dim, true);
    ui::clock_right(ui::fmt_time(std::floor(r.study_seconds) + open), W - 40 - tw - 36, 40, 34, col::gold);
    std::string meta = "seed " + std::to_string(r.seed);
    if (r.quick) meta = std::string(r.run_topic.empty() ? "partita rapida" : "run su argomento") + "  ·  incassati " + ui::fmt_num(r.cashed, 0) + "  ·  " + meta;
    if (r.rapid) meta = "run rapida  ·  " + meta;
    if (r.lap) meta += "  ·  victory lap " + std::to_string(r.lap);
    ui::text_right(meta, W - 40, 78, 15, col::dim);
}

// Uscita di emergenza e megatoken: due tasti affiancati, o uno sotto l'altro larghi w se x >= 0.
void draw_secondary_actions(double now, float y, bool allow_megatoken, float x, float w) {
    Run& r = app->game.run;
    if (r.session) return; // fuori dalle run niente uscite né megatoken
    float W = app_width();
    bool stacked = x >= 0;
    Rectangle a = stacked ? Rectangle{x, y, w, 44} : Rectangle{W / 2 - 330, y, 320, 48};
    Rectangle b = stacked ? Rectangle{x, y + 54, w, 44} : Rectangle{W / 2 + 10, y, 320, 48};
    // Finite le uscite di fila il tasto si spegne
    bool left = r.emergency_streak < kEmergencyStreakLimit;
    // Come l'uscita pasto: quante ne restano (3/3 all'inizio, 0/3 quando sono finite)
    std::string em = "USCITA DI EMERGENZA (" + std::to_string(kEmergencyStreakLimit - r.emergency_streak) + "/" +
                     std::to_string(kEmergencyStreakLimit) + ")";
    if (btn(a, em, left, col::orange, stacked ? 17 : 19)) {
        emergency(app->game, now);
        if (r.phase == Phase::Lost) PlaySound(app->snd.death);
        save_all();
    }
    int mt = available_megatokens(app->game);
    if (btn(b, "MEGATOKEN: BREAK " + std::to_string(int(megatoken_minutes(r))) + " MIN (" + std::to_string(mt) + ")", allow_megatoken && mt > 0, col::purple,
            stacked ? 17 : 19)) {
        use_megatoken(app->game, now);
        save_all();
    }
    // Pranzo e cena: dentro la finestra il tasto dice il pasto, fuori dice quando si apre il prossimo. Si conferma con un
    // secondo clic
    Rectangle c = stacked ? Rectangle{x, y + 108, w, 44} : Rectangle{W / 2 - 160, y + 58, 320, 48};
    MealStatus meal = meal_status(app->game, now);
    bool confirming = app->confirm_dir == "meal" && now < app->confirm_until && meal.now != Meal::None;
    std::string mins = std::to_string(int(meal_minutes(r))) + " MIN";
    std::string label;
    if (confirming) label = "SICURO? PAUSA DI " + mins;
    else if (meal.famine) label = "NIENTE PASTI: CURSE OF FAMINE";
    else if (meal.now != Meal::None) label = std::string(meal.now == Meal::Lunch ? "PRANZO" : "CENA") + ": " + mins;
    else {
        char at[8];
        std::snprintf(at, sizeof at, "%02d:%02d", meal.next_from / 60, meal.next_from % 60);
        label = std::string(meal.next == Meal::Lunch ? "PRANZO" : "CENA") + (meal.tomorrow ? " DOMANI" : "") + " DALLE " + at;
    }
    if (btn(c, label, allow_megatoken && meal.now != Meal::None, confirming ? col::red : col::blue, stacked ? 17 : 19)) {
        if (confirming) {
            app->confirm_dir.clear();
            use_meal(app->game, now);
            save_all();
        } else {
            app->confirm_dir = "meal";
            app->confirm_until = now + 4;
        }
    }
}

// Modalità debug: far passare il tempo della fase in corso e regalarsi coins (a sinistra del tasto Menu)
static void draw_debug_buttons(float bx, float by) {
    Run& r = app->game.run;
    DrawRectangleRounded({bx - 10, by - 6, 412, 42}, 0.3f, 6, Fade(col::orange, 0.25f));
    ui::text("DEBUG", bx, by + 6, 15, col::orange, true);
    if (btn({bx + 60, by, 100, 30}, "+1 min", true, col::panel_hi, 15)) debug_skip(app->game, 60), save_all();
    if (btn({bx + 168, by, 100, 30}, "+5 min", true, col::panel_hi, 15)) debug_skip(app->game, 300), save_all();
    if (btn({bx + 276, by, 120, 30}, "+30 min", true, col::panel_hi, 15)) debug_skip(app->game, 1800), save_all();
    // Soldi della run
    DrawRectangleRounded({bx - 10, by - 48, 412, 42}, 0.3f, 6, Fade(col::orange, 0.25f));
    ui::text("SOLDI", bx, by - 36, 15, col::orange, true);
    for (int i = 0; i < 3; ++i) {
        int amount = i == 0 ? 10 : i == 1 ? 50 : 200;
        if (btn({bx + 60 + float(i) * 112, by - 42, 104, 30}, "+" + std::to_string(amount) + " coins", true, col::gold, 15)) {
            r.coins += amount;
            PlaySound(app->snd.coin);
            save_all();
        }
    }
}

// ---------------------------------------------------------------- suoni e fine stanza

// Il suono della fine di una stanza; la sfida al Demiurgo e l'Enigmista ne hanno due, uno per la vittoria (o la
// promozione) e uno per la sconfitta, e i coriandoli solo se si vince
void play_clear_sound() {
    const RoomResult& res = app->last_clear;
    if (res.exam) { // l'Enigmista: promossi il suono felice e i coriandoli, bocciati quello triste
        bool pass = res.grade >= kPassGrade - 1e-9;
        PlaySound(pass ? app->snd.win : app->snd.lose);
        if (pass) spawn_confetti(160);
        return;
    }
    if (!app->game.run.final_boss) {
        PlaySound(app->snd.fanfare);
        spawn_confetti(res.correct * 40 + 40);
        return;
    }
    PlaySound(res.final_won ? app->snd.win : app->snd.lose);
    if (res.final_won) spawn_confetti(240);
}

void timer_sounds(double now) {
    // Ogni timer, scaduto adesso: false -> true suona (una volta). Il tempo da battere e la fine della prova suonano
    // dai loro eventi (TimeRevealed, ExamOver); tra le stanze, break ed emergenza hanno l'allarme
    static bool first = true, prev[2] = {false, false};
    const Run& r = app->game.run;
    bool on[2] = {false, false};
    if (app->has_run && run_active()) {
        if (r.phase == Phase::Correction && r.room.correction_study > 0) // autocorrezione: finita la stima (cronometri fermi)
            on[0] = correction_study_elapsed(r, now) >= r.room.correction_study - 0.5;
        if (r.phase == Phase::Correction && r.room.correction_seconds > 0 && r.room.correction_paused <= 0) // e il tempo per correggere
            on[1] = now >= r.room.correction_start + r.room.correction_seconds;
    }
    bool ring = false;
    for (int i = 0; i < 2; ++i) ring = ring || (!first && on[i] && !prev[i]), prev[i] = on[i];
    first = false;
    if (ring) PlaySound(app->snd.timeup);
}

void finish_correction(double now, const std::vector<bool>& ok, const std::vector<double>* credit, const nlohmann::json& extra) {
    std::vector<double> points = credit ? *credit : std::vector<double>{};
    bool with_points = credit != nullptr;
    ask_distraction(now, [ok, points, with_points, extra](double at) {
        // «Non ho studiato davvero»: delle risposte non resta traccia
        if (!app->game.run.room.not_studied) record_room_history(at, ok, extra);
        std::vector<Event> events;
        app->last_clear = submit_correction(app->game, at, ok, &events, with_points ? &points : nullptr);
        announce_review(app->last_clear);
        app->room_view.path.clear();
        if (app->game.run.session) { // niente riepilogo
            save_all();
            return;
        }
        handle_events(events);
        if (app->overlay != Overlay::Death) {
            app->overlay = Overlay::Clear;
            app->overlay_t0 = at;
        }
        if (!app->last_clear.not_studied) play_clear_sound();
        save_all();
    });
}

void ask_distraction(double now, std::function<void(double)> close) {
    Run& r = app->game.run;
    if (r.final_boss) {
        close(now);
        return;
    }
    Room& room = r.room;
    room.closed_at = now;
    auto& a = app->distraction_ask;
    a = {};
    a.close = std::move(close);
    a.can_skip = !room.exam && !r.master;
    a.seconds = room.clock.elapsed(now) + (r.phase == Phase::Correction && room.correction_seconds > 0 ? std::clamp(now - room.correction_start, 0.0, 3 * room.correction_seconds) : 0);
    a.est_seconds = room.est_minutes * 60 + room.correction_study;
    a.predicted = predicted_distraction(app->progress, a.seconds, a.est_seconds, now);
    app->overlay = Overlay::Distraction;
    app->overlay_t0 = now;
}

void answer_distraction(double now, int halves, bool not_studied) {
    auto& a = app->distraction_ask;
    Room& room = app->game.run.room;
    room.distraction = halves;
    room.not_studied = not_studied;
    auto done = std::move(a.close);
    a.close = nullptr;
    app->overlay = Overlay::None;
    done(now);
}

// Cinque pallini: la metà sinistra di ognuno vale mezzo. Quelli sbiaditi sono la previsione: non vale finché non si
// conferma con un clic (Invio non basta)
static void draw_distraction_ask(double now) {
    auto& a = app->distraction_ask;
    float W = app_width(), H = float(GetScreenHeight()), cx = W / 2;
    ui::set_input_enabled(now - app->overlay_t0 > 0.15); // il clic che ha chiuso la stanza non conta
    Rectangle box{cx - 340, H / 2 - 270, 680, 540};
    ui::panel(box);
    float y = box.y + 30;
    ui::text_center("QUANTO TI SEI DISTRATTO?", cx, y, 34, col::gold, true);
    y += 54;
    ui::text_center("Tempo " + ui::fmt_time(a.seconds) + "   ·   stima effettiva " + ui::fmt_duration(a.est_seconds / 60), cx, y, 20, col::dim);
    y += 50;
    constexpr float kR = 30, kGap = 84;
    float x0 = cx - 2 * kGap;
    Vector2 mouse = GetMousePosition();
    int hovered = -1;
    for (int i = 0; i < 5; ++i) {
        Vector2 o{x0 + float(i) * kGap, y + kR};
        if (ui::input_enabled() && CheckCollisionPointCircle(mouse, o, kR + 4)) hovered = 2 * i + (mouse.x < o.x ? 1 : 2);
    }
    bool predicted = hovered < 0 && a.chosen < 0;
    int shown = hovered >= 0 ? hovered : a.chosen >= 0 ? a.chosen : a.predicted;
    for (int i = 0; i < 5; ++i) {
        Vector2 o{x0 + float(i) * kGap, y + kR};
        DrawCircleV(o, kR, col::panel_hi);
        int fill = std::clamp(shown - 2 * i, 0, 2);
        Color dot = shown >= 7 ? col::red : shown >= 4 ? col::orange : col::gold;
        if (predicted) dot = Fade(dot, 0.35f);
        if (fill == 2) DrawCircleV(o, kR, dot);
        else if (fill == 1) DrawCircleSector(o, kR, 90, 270, 32, dot);
        DrawCircleLinesV(o, kR, col::line);
    }
    if (hovered >= 0) {
        ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) a.chosen = hovered, PlaySound(app->snd.click);
    }
    y += 2 * kR + 12;
    if (predicted) ui::text_center("Sbiaditi: la previsione. Clicca per cambiarla, o conferma.", cx, y, 16, col::dim);
    else ui::text_center(ui::fmt_num(shown / 2.0, 1) + " su 5: circa il " + ui::fmt_num(distraction_share(shown) * 100, 0) + "% del tempo", cx, y, 16, col::dim);
    y += 32;
    if (btn({cx - 110, y, 220, 40}, "NIENTE DISTRAZIONI", a.chosen != 0, col::panel_hi, 15)) a.chosen = 0;
    y += 54;
    double fb = app->game.run.session ? focus_bonus(shown) : room_focus_bonus(app->game.run, shown);
    if (fb > 0) ui::text_center("Bonus concentrazione: +" + ui::fmt_num(fb * 100, 0) + "% di score", cx, y, 22, col::gold, true);
    y += 40;
    if (btn({cx - 170, y, 340, 60}, "CONFERMA", true, col::green, 26)) {
        answer_distraction(now, a.chosen >= 0 ? a.chosen : a.predicted, false);
    } else if (a.can_skip && shown >= kDistractionHalves && btn({cx - 170, y + 70, 340, 44}, "NON HO STUDIATO DAVVERO", true, col::red, 18)) {
        answer_distraction(now, kDistractionHalves, true);
    }
}

// ---------------------------------------------------------------- le fasi che non sono stanze

static void draw_break(double now, float top) {
    Run& r = app->game.run;
    float W = app_width(), cx = W / 2;
    double rem = break_remaining(r, now);
    std::string kind = r.break_kind == BreakKind::Megatoken ? "MEGATOKEN" : r.break_kind == BreakKind::Lunch ? "PRANZO"
                       : r.break_kind == BreakKind::Dinner ? "CENA" : r.break_kind == BreakKind::Nap ? "SONNO" : "TOKEN";
    if (rem > 0) {
        ui::text_center("BREAK  ·  " + kind, cx, top + 10, 30, col::blue, true);
        ui::clock_center(ui::fmt_left(rem), cx, top + 56, 120, col::blue);
    } else {
        bool blink = std::fmod(GetTime(), 1.0) < 0.5;
        ui::text_center("BREAK FINITO!", cx, top + 10, 40, blink ? col::red : col::orange, true);
        ui::text_center("+" + ui::fmt_time(overrun_elapsed(r, now)), cx, top + 64, 104, col::red, true);
    }
    if (btn({cx - 200, top + 250, 400, 80}, "TORNA ALLO STUDIO", true, col::green, 28) || enter_pressed()) {
        end_break(app->game, now);
        save_all();
    }
}

static void draw_emergency(double now, float top) {
    Run& r = app->game.run;
    float W = app_width(), cx = W / 2;
    double left = kEmergencyMax - (now - r.emergency_start);
    ui::text_center("USCITA DI EMERGENZA", cx, top + 10, 34, col::orange, true);
    if (left > 0) {
        ui::clock_center(ui::fmt_left(left), cx, top + 56, 120, col::orange);
    } else {
        ui::text_center("+" + ui::fmt_time(-left), cx, top + 64, 104, col::red, true);
    }
    ui::text_center("Uscite rimaste " + std::to_string(kEmergencyStreakLimit - r.emergency_streak) + "/" + std::to_string(kEmergencyStreakLimit) +
                        "  ·  fuori dall'app " + ui::fmt_time(absence_left(r)),
                    cx, top + 208, 18, col::dim);
    if (btn({cx - 200, top + 262, 400, 80}, "RIPRENDI", true, col::green, 30) || enter_pressed()) {
        resume_from_emergency(app->game, now);
        save_all();
    }
}

static void draw_run_end(float top) {
    Run& r = app->game.run;
    float W = app_width(), cx = W / 2;
    if (r.phase == Phase::Completed && r.final_boss) { // la sfida non è una run: hai vinto o hai perso
        bool won = app->last_clear.final_won;
        std::string who = "Il Demiurgo";
        ui::text_center(won ? "HAI VINTO!" : "HAI PERSO!", cx, top + 10, 64, won ? col::gold : col::orange, true);
        ui::text_center("Voto: " + ui::fmt_num(app->last_clear.grade, 0) + "/30", cx, top + 100, 30, col::text, true);
        ui::text_center("Score: +" + ui::fmt_num(r.score(), 1) + "   ·   Token: +" + std::to_string(r.tokens_earned) +
                            "   ·   Megatoken: +" + std::to_string(r.megatokens_earned),
                        cx, top + 146, 22, col::dim);
        ui::text_center(won ? who + " è caduto: PLATINO" : who + " ha vinto, per ora: puoi riaffrontarlo", cx, top + 190, 26,
                        won ? col::gold : col::orange, true);
        if (btn({cx - 160, top + 250, 320, 80}, "TORNA AL MENU", true, col::panel_hi, 26) || enter_pressed()) close_run();
        return;
    }
    if (r.phase == Phase::Completed) {
        ui::text_center(r.rapid ? "RUN RAPIDA COMPLETATA!" : r.run_topic.empty() ? "RUN COMPLETATA!" : "RUN SU ARGOMENTO COMPLETATA!", cx, top + 10, 64, col::gold, true);
        ui::text_center("Score incassato: " + ui::fmt_num(r.score(), 1), cx, top + 100, 30, col::text, true);
        ui::text_center("Token: +" + std::to_string(r.tokens_earned) + "   ·   Megatoken: +" +
                            std::to_string(r.megatokens_earned) + "   ·   Stanze: " + std::to_string(r.rooms_cleared) +
                            "   ·   Morti: " + std::to_string(r.deaths),
                        cx, top + 146, 22, col::dim);
        if (!r.run_topic.empty()) {
            TopicBars bars = topic_bars(app->world, app->progress, r.run_topic);
            bool full = bars.pages_read + bars.core_done == bars.pages_total + bars.core_total;
            ui::text_center(full ? "Argomento al 100%: ora puoi sfidare il Padrone." : "Quello che hai sbagliato torna nella prossima run su argomento.", cx, top + 190, 22, full ? col::gold : col::dim);
            if (btn({cx - 160, top + 250, 320, 80}, "TORNA ALL'ARGOMENTO", true, col::panel_hi, 22) || enter_pressed()) close_run();
            return;
        }
        if (r.rapid) { // niente victory lap: una run rapida finisce qui
            if (btn({cx - 160, top + 210, 320, 80}, "TORNA AL MENU", true, col::panel_hi, 26) || enter_pressed()) close_run();
            return;
        }
        bool more = !world_exhausted(app->world, app->progress);
        if (btn({cx - 330, top + 210, 320, 80}, "VICTORY LAP", more, col::gold, 30) || (more && enter_pressed())) {
            Run old = r;
            start_new_run(r.lap + 1, false, &old, int(old.floors.size()));
            return;
        }
        if (btn({cx + 10, top + 210, 320, 80}, "TORNA AL MENU", true, col::panel_hi, 26)) close_run();
        ui::text_center("Il victory lap riparte subito, più difficile, e tiene oggetti e coins.", cx, top + 312, 18, col::dim);
    } else {
        ui::text_center("RUN PERSA", cx, top + 10, 64, col::red, true);
        ui::text_center(r.end_reason, cx, top + 100, 26, col::text, true);
        ui::text_center("Score perso: " + ui::fmt_num(r.score(), 1) + "   ·   Token persi: " +
                            std::to_string(r.tokens_earned),
                        cx, top + 146, 22, col::dim);
        if (btn({cx - 160, top + 210, 320, 80}, "TORNA AL MENU", true, col::panel_hi, 26) || enter_pressed()) close_run();
    }
}

static void draw_checkpoint(float top) {
    Run& r = app->game.run;
    float W = app_width(), cx = W / 2;
    bool lost = !r.end_reason.empty();
    if (lost) {
        ui::text_center("PIANO PERSO", cx, top + 10, 60, col::red, true);
        ui::text_center(r.end_reason, cx, top + 96, 24, col::text, true);
        ui::text_center("Lo score incassato ai checkpoint precedenti resta tuo. Il piano riparte dall'inizio.", cx,
                        top + 138, 20, col::dim);
    } else {
        ui::text_center("CHECKPOINT", cx, top + 10, 64, col::green, true);
        ui::text_center("Piano " + std::to_string(r.floor) + " completato: lo score è al sicuro.", cx, top + 96, 26,
                        col::text, true);
        TopicBars bars = topic_bars(app->world, app->progress, r.run_topic);
        ui::text_center("Totale incassato in questa partita: " + ui::fmt_num(r.cashed, 1) + "   ·   " +
                            (r.run_topic.empty() ? "pagine fatte: " + std::to_string(app->progress.pages_read.size()) + " / " + std::to_string(app->world.pages.size())
                                                 : "argomento al " + std::to_string(int(bars.all() * 100)) + "%"),
                        cx, top + 138, 20, col::dim);
    }
    if (btn({cx - 330, top + 200, 320, 80}, lost ? "RIPROVA IL PIANO" : "CONTINUA", true, col::green, 28) || enter_pressed()) {
        resume_checkpoint(app->game, now_s());
        save_all();
    }
    if (btn({cx + 10, top + 200, 320, 80}, "SALVA ED ESCI", true, col::panel_hi, 26)) park_run();
}

void draw_run(double now) {
    float W = app_width(), H = float(GetScreenHeight());
    draw_hud(now);
    Run& r = app->game.run;
    bool reader = (r.phase == Phase::Room && (r.room.kind != RoomKind::Theory || room_has_reader(r.room))) ||
                  r.phase == Phase::Correction || r.phase == Phase::Intermezzo;
    const float top = kRunContentTop;
    app->bomb_targets.clear(); // i pannelli li registrano di nuovo
    draw_sandbox_banner(now);
    switch (r.phase) {
    case Phase::Intermezzo: draw_map_screen(now); break;
    case Phase::Room: draw_room(now); break;
    case Phase::Break: draw_break(now, top); break;
    case Phase::Emergency: draw_emergency(now, top); break;
    case Phase::Completed:
    case Phase::Lost: draw_run_end(top); break;
    case Phase::Checkpoint: draw_checkpoint(top); break;
    case Phase::Correction: draw_correction(now); break;
    case Phase::SessionEnd: draw_session_end(now); break;
    }

    // Appena avviata, prima della prima stanza: si esce senza perdere niente, come se non fosse partita
    if (run_active() && can_leave_unstarted(r) && !app->sandbox) {
        Rectangle lb{24, H - 64, 240, 44};
        if (btn(lb, r.quick ? "Esci dalla partita" : "Esci dalla run", true, col::panel_hi, 18)) {
            leave_unstarted(app->game);
            show_toast("Run chiusa prima di cominciare: non conta come persa", 4);
            if (r.debug) discard_run(); // in modalità debug non c'è niente da salvare
            else close_run();
            return;
        }
        if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), lb))
            ui::tooltip("Nessuna stanza ancora: uscire non conta come run persa", lb.x, lb.y - 40, col::text, 15);
    } else if (run_active() && r.session) {
        // Una sessione lasciata a metà non conta niente; dalla distrazione in poi è già studio
        bool confirming = app->confirm_dir == "leave" && now < app->confirm_until; // la conferma è la sua, non quella di un altro tasto
        if (r.phase != Phase::SessionEnd && btn({24, H - 64, confirming ? 300.f : 220.f, 44}, confirming ? "SICURO? NON SALVA NIENTE" : "Esci senza salvare", true,
                                                confirming ? col::red : col::panel_hi, 18)) {
            if (confirming) {
                app->pending_record = nullptr;
                if (r.debug) app->topic_panel = r.session_topic, discard_run(); // niente da salvare
                else end_topic_session();
                return;
            }
            app->confirm_dir = "leave";
            app->confirm_until = now + 3;
        }
    } else if (run_active() && r.phase != Phase::Checkpoint) {
        bool confirming = app->confirm_dir == "leave" && now < app->confirm_until;
        std::string sure = r.quick ? "SICURO? PERDI IL PIANO" : "SICURO? PERDI TUTTO";
        if (btn({24, H - 64, confirming ? 300.f : 200.f, 44}, confirming ? sure : (r.quick ? "Abbandona piano" : "Abbandona run"), true,
                confirming ? col::red : col::panel_hi, 18)) {
            if (confirming) { // in modalità debug, alla fine si sceglie se salvarla
                abandon(app->game, now);
                PlaySound(app->snd.death);
                save_all();
            } else {
                app->confirm_dir = "leave";
                app->confirm_until = now + 3;
            }
        }
    }
    if (app->game.debug && run_active()) draw_debug_buttons(reader ? W - 420 : W - 620, H - 48);
    // Il menu non mette in pausa: i tempi della run continuano a scorrere
    Rectangle menu = reader ? Rectangle{24, H - 116, 160, 44} : Rectangle{W - 184, H - 64, 160, 44};
    if (btn(menu, "Menu", true, col::panel_hi, 18)) go(Screen::Start);
    draw_bomb_drag(now);
}

// ---------------------------------------------------------------- sopra tutto

void update_particles(float dt) {
    float H = float(GetScreenHeight());
    for (auto& p : app->particles) {
        p.v.y += 260 * dt;
        p.p.x += p.v.x * dt;
        p.p.y += p.v.y * dt;
        p.rot += p.vr * dt;
    }
    std::erase_if(app->particles, [H](const Particle& p) { return p.p.y > H + 40; });
    for (const auto& p : app->particles)
        DrawRectanglePro({p.p.x, p.p.y, p.size, p.size * 0.6f}, {p.size / 2, p.size * 0.3f}, p.rot, p.c);
}

static bool overlay_dismissed(double now) {
    if (now - app->overlay_t0 < 0.8) return false;
    bool click = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
    bool key = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE);
    if (key) app->enter_consumed = true;
    return click || key;
}

static void draw_checkers(Rectangle r, float cell) {
    for (int i = 0; i * cell < r.width; ++i)
        for (int j = 0; j * cell < r.height; ++j)
            DrawRectangleRec({r.x + i * cell, r.y + j * cell, std::min(cell, r.width - i * cell), std::min(cell, r.height - j * cell)},
                             (i + j) % 2 ? col::text : Color{20, 20, 20, 255});
}

void draw_overlay(double now) {
    float W = app_width(), H = float(GetScreenHeight()), cx = W / 2;
    if (app->overlay == Overlay::None) return;
    float t = float(now - app->overlay_t0);
    DrawRectangle(0, 0, int(W), int(H), Fade(BLACK, std::min(0.75f, t * 3)));
    if (app->overlay == Overlay::Distraction) {
        draw_distraction_ask(now);
        return;
    }
    const RoomResult& lc = app->last_clear;
    float extra = app->overlay == Overlay::Clear
                      ? 38.f * float(lc.megatoken + lc.checkpoint + (lc.questions > 0) + (lc.bonus > 0) + (lc.focus_bonus > 0) + (lc.coins > 0) +
                                     (lc.kind == RoomKind::Lives ? -1 : 0)) +
                            (lc.loot.empty() ? 0.f : 56.f) +
                            (lc.measured && !lc.room.empty() ? 50.f : 0.f)
                      : 0.f;
    Rectangle box{cx - 330, H / 2 - 210 - extra / 2, 660, 420 + extra};

    if (app->overlay == Overlay::Clear) {
        const RoomResult& res = app->last_clear;
        ui::panel(box);
        draw_checkers({box.x + 20, box.y + 18, box.width - 40, 24}, 12);
        float s = std::min(1.f, t * 4);
        float pop = s < 1 ? s * 1.15f : 1.f + 0.03f * std::sin(t * 6);
        std::string title = res.boss ? "BOSS SCONFITTO!" : res.flawless ? "PERFETTO!" : "ROOM CLEARED!";
        if (res.exam) title = res.grade >= kPassGrade ? (res.grade >= 30 ? "30 E LODE!" : "PROMOSSO!") : "BOCCIATO";
        if (app->game.run.final_boss) title = res.final_won ? "HAI VINTO!" : "HAI PERSO!";
        if (res.not_studied) title = "NON SALVATA";
        ui::text_center(title, cx, box.y + 58, 54 * pop, res.exam && res.grade < kPassGrade ? col::orange : res.boss ? col::purple : col::gold,
                        true);
        float y = box.y + 140;
        auto line = [&](const std::string& k, const std::string& v, Color c) {
            ui::text(k, box.x + 70, y, 24, col::dim);
            ui::text_right(v, box.x + box.width - 70, y, 26, c, true);
            y += 38;
        };
        bool final = app->game.run.final_boss;
        line("Il tuo tempo", ui::fmt_time(res.actual_seconds), col::text);
        if (final) { // la sfida al Demiurgo: il tempo della prova e il voto (niente tempo da battere)
            line("Durata della prova", ui::fmt_time(res.hidden_seconds), col::text);
        } else if (res.exam) { // l'Enigmista: basta il voto
            line("Durata della prova", ui::fmt_time(res.hidden_seconds), col::text);
            line("Voto", ui::fmt_num(res.grade, 0) + "/30" + (res.grade < kPassGrade ? "  ·  niente premi" : ""),
                 res.grade >= kPassGrade ? col::green : col::orange);
        } else if (res.kind != RoomKind::Lives) {
            line("Tempo da battere", ui::fmt_time(res.hidden_seconds), col::text);
            line("Risultato", res.beaten ? "BATTUTO!" : "FUORI TEMPO", res.beaten ? col::green : col::orange);
        }
        if (final)
            line("Voto", ui::fmt_num(res.grade, 0) + "/30  (serviva " + std::to_string(app->game.run.final_target) + ")",
                 res.final_won ? col::green : col::orange);
        else if (res.questions > 0 && !res.exam)
            line("Giusti", std::to_string(res.correct) + " / " + std::to_string(res.questions),
                 res.correct == res.questions ? col::green : col::text);
        float count = std::min(1.f, std::max(0.f, (t - 0.4f) / 1.0f));
        if (res.bonus > 0) line(res.flawless ? "Bonus senza errori" : "Bonus", "+" + ui::fmt_num(res.bonus * count, 1), col::gold);
        if (res.focus_bonus > 0) line("Bonus concentrazione", "+" + ui::fmt_num(res.focus_bonus * count, 1), col::gold);
        line(res.correction_factor < 1 ? "Score (correzione lenta: " + std::to_string(int(std::lround(res.correction_factor * 100))) + "%)"
                                       : "Score",
             "+" + ui::fmt_num(res.score_gain * count, 1), col::gold);
        // I premi con la loro icona accanto al numero
        auto prize = [&](Goods g, const std::string& k, const std::string& v, Color c) {
            draw_goods_icon(Offer{g, "", 1, 0, false}, {box.x + box.width - 70 - ui::measure(v, 26, true).x - 24, y + 14}, 30, t);
            line(k, v, c);
        };
        prize(Goods::Token, "Token", "+" + std::to_string(res.tokens), col::blue);
        if (res.coins) prize(Goods::Coins, "Coins", "+" + std::to_string(res.coins), col::gold);
        if (res.megatoken) prize(Goods::Megatoken, "MEGATOKEN!", "+1", col::purple);
        if (res.checkpoint) line("CHECKPOINT: incassati", ui::fmt_num(res.cashed, 1), col::green);
        if (!res.loot.empty()) { // il bottino, in icone che entrano una dopo l'altra
            y += 4;
            draw_loot_row(res.loot, box.x + 70, y, 44, GetTime() - std::max(0.0, now - app->overlay_t0) + 0.5, box.width - 140);
            y += 52;
        }
        // Quanto conta la stanza per le velocità: si può ancora cambiare (le velocità si ricalcolano)
        Rectangle rate{box.x + box.width - 70 - kRateSwitchW, y + 6, kRateSwitchW, 28};
        if (res.measured && !res.room.empty()) {
            y += 6;
            ui::text("Conta per le velocità", box.x + 70, y + 2, 22, col::dim);
            double w = app->last_clear.rate_weight;
            if (rate_switch(rate.x, y, w, true)) {
                app->last_clear.rate_weight = w;
                if (app->sandbox) set_room_rate_weight(app->progress, res.room, w);
                else set_card_weight(app->world, app->progress, res.room, w);
                save_all();
            }
        }
        if (t > 0.8f)
            ui::text_center(res.run_completed ? "Clicca per vedere il riepilogo della run" : "Clicca o premi Invio per continuare",
                            cx, box.y + box.height - 36, 18, col::dim);
        bool on_switch = res.measured && CheckCollisionPointRec(GetMousePosition(), rate); // non chiude il riepilogo
        if (!on_switch && overlay_dismissed(now)) {
            app->overlay = Overlay::None;
            if (res.run_completed && !app->game.run.final_boss) { // la sfida ha già avuto il suo suono
                PlaySound(app->snd.complete);
                spawn_confetti(250);
            }
        }
    } else if (app->overlay == Overlay::Death) {
        ui::panel(box, Color{60, 18, 20, 255});
        ui::text_center("SEI MORTO", cx, box.y + 50, 64, col::red, true);
        const Run& r = app->game.run;
        ui::text_center("Hai perso " + ui::fmt_num(app->death_lost, 1) + " di score", cx, box.y + 160, 28, col::text, true);
        ui::text_center("Score bloccato: " + ui::fmt_num(r.score_locked, 1) + "  (non verrà più dimezzato)", cx,
                        box.y + 206, 20, col::dim);
        ui::text_center("Cuori ripristinati. La run continua.", cx, box.y + 240, 20, col::dim);
        if (t > 0.8f) ui::text_center("Clicca per continuare", cx, box.y + box.height - 36, 18, col::dim);
        if (overlay_dismissed(now)) app->overlay = Overlay::None;
    }
}

void draw_hurt_flash(double now) {
    if (now >= app->hurt_until) return;
    float a = float((app->hurt_until - now) / 0.7);
    int W = int(app_width()), H = GetScreenHeight();
    Color c = Fade(col::red, 0.45f * a);
    for (int i = 0; i < 4; ++i) {
        int th = 10 + i * 10;
        Color ci = Fade(c, 1.0f - i * 0.22f);
        DrawRectangle(0, 0, W, th, ci);
        DrawRectangle(0, H - th, W, th, ci);
        DrawRectangle(0, 0, th, H, ci);
        DrawRectangle(W - th, 0, th, H, ci);
    }
}

void draw_toast(double now) {
    if (now >= app->toast_until || app->toast.empty()) return;
    float W = app_width(), H = float(GetScreenHeight());
    if (ui::has_latex(app->toast)) { // nomi di argomenti con formule
        float w = ui::rich_width(app->toast, 20), h = ui::rich_text(app->toast, 0, 0, w + 2, 20, col::text, 1, false);
        Rectangle r{W / 2 - w / 2 - 20, H - 120, w + 40, std::max(44.f, h + 22)};
        DrawRectangleRounded(r, 0.4f, 8, Fade(col::panel_hi, 0.95f));
        ui::rich_text(app->toast, W / 2 - w / 2, r.y + (r.height - h) / 2, w + 2, 20, col::text, 1);
        return;
    }
    Vector2 m = ui::measure(app->toast, 20);
    Rectangle r{W / 2 - m.x / 2 - 20, H - 120, m.x + 40, 44};
    DrawRectangleRounded(r, 0.4f, 8, Fade(col::panel_hi, 0.95f));
    ui::text_center(app->toast, W / 2, r.y + 11, 20, col::text);
}

std::string window_title(double now) {
    if (!app->has_run) return "Studify";
    const Run& r = app->game.run;
    switch (r.phase) {
    case Phase::Room: return "Studify · stanza " + ui::fmt_time(room_elapsed(r, now));
    case Phase::Intermezzo: return "Studify · tra le stanze " + ui::fmt_time(between_elapsed(r, now));
    case Phase::Break: {
        double rem = break_remaining(r, now);
        return rem > 0 ? "Studify · break " + ui::fmt_left(rem) : "Studify · BREAK FINITO +" + ui::fmt_time(overrun_elapsed(r, now));
    }
    case Phase::Emergency: {
        double left = kEmergencyMax - (now - r.emergency_start);
        return left > 0 ? "Studify · emergenza " + ui::fmt_left(left) : "Studify · EMERGENZA FINITA +" + ui::fmt_time(-left);
    }
    case Phase::Checkpoint: return "Studify · checkpoint";
    case Phase::Correction: return "Studify · autocorrezione";
    default: return "Studify";
    }
}

} // namespace sapp
