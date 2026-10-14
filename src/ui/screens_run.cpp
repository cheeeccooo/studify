// Schermate della run: HUD, stanze, break, emergenza, fine run, overlay.
#include <algorithm>
#include <cmath>
#include <filesystem>

#include "ai/process.hpp"
#include "ui/app_state.hpp"

namespace sapp {

// ---------------------------------------------------------------- run

void draw_node_strip(float y) {
    const Run& r = app->game.run;
    if (r.floor >= int(r.floors.size())) return;
    const auto& nodes = r.floors[r.floor];
    float W = float(GetScreenWidth());
    float gap = std::min(90.f, (W - 200) / std::max<size_t>(1, nodes.size()));
    float x0 = W / 2 - gap * (nodes.size() - 1) / 2;
    ui::text("Piano " + std::to_string(r.floor + 1), 40, y - 12, 22, col::dim, true);
    for (size_t i = 0; i + 1 < nodes.size(); ++i)
        DrawLineEx({x0 + i * gap, y}, {x0 + (i + 1) * gap, y}, 4, col::line);
    float pulse = 0.5f + 0.5f * std::sin(float(GetTime()) * 5);
    for (size_t i = 0; i < nodes.size(); ++i) {
        const Node& n = nodes[i];
        bool done = int(i) < r.node, current = int(i) == r.node;
        float rad = n.type == NodeType::Enemy && n.size == RoomSize::Big ? 22 : 17;
        Color c = n.type == NodeType::Break ? col::blue : col::red;
        if (done) c = ColorBrightness(c, -0.6f);
        Vector2 p{x0 + i * gap, y};
        if (current) DrawCircleV(p, rad + 6 + pulse * 3, Fade(col::gold, 0.5f));
        DrawCircleV(p, rad, c);
        std::string icon = n.type == NodeType::Break ? "Z" : (n.size == RoomSize::Big ? "!!" : "?");
        ui::text_center(icon, p.x, p.y - 11, 22, done ? col::dim : col::text, true);
    }
}

void draw_hud(double now) {
    const Run& r = app->game.run;
    float W = float(GetScreenWidth());
    ui::panel({16, 12, W - 32, 92});
    float shake = now < app->hurt_until ? std::sin(float(now) * 80) * 4 : 0;
    ui::hearts_row(36 + shake, 28, 34, r.hearts, r.max_hearts);
    if (r.deaths) ui::text("Morti: " + std::to_string(r.deaths), 38, 70, 18, col::dim);

    float x = 230;
    ui::text("SCORE RUN", x, 22, 16, col::dim, true);
    ui::text(ui::fmt_num(r.score(), 1), x, 40, 34, col::gold, true);
    if (r.score_locked > 0) ui::text("bloccati " + ui::fmt_num(r.score_locked, 1), x, 78, 15, col::dim);
    x += 170;
    ui::text("TOKEN", x, 22, 16, col::dim, true);
    ui::text(std::to_string(available_tokens(app->game)), x, 40, 34, col::blue, true);
    if (run_active() && r.phase != Phase::Checkpoint)
        ui::text("di cui run " + std::to_string(r.tokens_earned), x, 78, 15, col::dim);
    x += 140;
    ui::text("MEGATOKEN", x, 22, 16, col::dim, true);
    ui::text(std::to_string(available_megatokens(app->game)), x, 40, 34, col::purple, true);

    double total = app->profile.total_study_seconds + (r.in_room ? room_elapsed(r, now) : 0);
    ui::text_right("TOTALE", W - 40, 22, 16, col::dim, true);
    ui::text_right(ui::fmt_time(total), W - 40, 40, 34, col::text, true);
    std::string meta = "seed " + std::to_string(r.seed);
    if (r.quick) meta = "partita rapida  ·  incassati " + ui::fmt_num(r.cashed, 0) + "  ·  " + meta;
    if (r.lap) meta += "  ·  victory lap " + std::to_string(r.lap);
    ui::text_right(meta, W - 40, 78, 15, col::dim);
}

void draw_secondary_actions(double now, float y, bool allow_megatoken) {
    Run& r = app->game.run;
    float W = float(GetScreenWidth());
    std::string em = "USCITA DI EMERGENZA (" + std::to_string(r.emergency_streak) + "/3)";
    if (btn({W / 2 - 330, y, 320, 48}, em, true, col::orange, 19)) {
        emergency(app->game, now);
        if (r.phase == Phase::Lost) PlaySound(app->snd.death);
        save_all();
    }
    int mt = available_megatokens(app->game);
    if (btn({W / 2 + 10, y, 320, 48}, "MEGATOKEN: BREAK 30 MIN (" + std::to_string(mt) + ")", allow_megatoken && mt > 0,
            col::purple, 19)) {
        use_megatoken(app->game, now);
        save_all();
    }
}

void draw_intermezzo(double now, float top) {
    Run& r = app->game.run;
    float W = float(GetScreenWidth()), cx = W / 2;
    double t = between_elapsed(r, now);
    double m = penalty_multiplier(t, kChooseGrace);
    Color c = t < kChooseGrace ? col::green : (t < kQuarterAt ? col::orange : col::red);
    ui::text_center("SCEGLI LA PROSSIMA TAPPA", cx, top, 26, col::dim, true);
    ui::text_center(ui::fmt_time(t), cx, top + 36, 84, c, true);
    std::string info;
    if (t < kChooseGrace) info = "Reward pieni ancora per " + ui::fmt_time(kChooseGrace - t);
    else if (t < kQuarterAt) info = "Reward al " + std::to_string(int(m * 100)) + "%  ·  un quarto tra " + ui::fmt_time(kQuarterAt - t);
    else info = "Reward a un quarto  ·  run persa tra " + ui::fmt_time(kLostAt - t);
    ui::text_center(info, cx, top + 130, 22, c);

    const Node* n = r.next_node();
    float y = top + 190;
    if (n && n->type == NodeType::Enemy) {
        ui::text_center(n->size == RoomSize::Big ? "STANZA GRANDE  ·  2 token" : "STANZA NEMICO  ·  1 token", cx, y, 26,
                        n->size == RoomSize::Big ? col::orange : col::text, true);
        if (btn({cx - 170, y + 50, 340, 80}, "ENTER ROOM", can_enter_room(app->game), col::red, 34) || enter_pressed()) {
            if (enter_room(app->game, now)) save_all();
        }
    } else if (n && n->type == NodeType::Break) {
        ui::text_center("BREAK ROOM", cx, y, 30, col::blue, true);
        int tk = available_tokens(app->game);
        if (btn({cx - 330, y + 50, 320, 80}, "SPENDI 1 TOKEN · 10 MIN", tk > 0, col::blue, 24) || (tk > 0 && enter_pressed())) {
            take_break(app->game, now);
            save_all();
        }
        if (btn({cx + 10, y + 50, 320, 80}, "PROSEGUI", true, col::panel_hi, 26)) {
            skip_break_room(app->game, now);
            save_all();
        }
        if (tk == 0) ui::text_center("Nessun token disponibile", cx, y + 142, 18, col::dim);
    }
    draw_secondary_actions(now, y + 180, true);
}

void draw_room(double now, float top) {
    Run& r = app->game.run;
    const Room& room = r.room;
    float W = float(GetScreenWidth()), cx = W / 2;
    std::string kind = room.size == RoomSize::Big ? "STANZA GRANDE" : "STANZA";
    if (room.calibration) kind += "  ·  calibrazione";
    ui::text_center(kind, cx, top, 22, col::dim, true);
    const Page& last = page_at(room.to_page - 1);
    const Page& first = page_at(room.from_page);
    ui::text_center("Arriva a pagina " + std::to_string(last.page), cx, top + 30, 50, col::gold, true);
    std::string sub = "da pagina " + std::to_string(first.page) + "  ·  " + std::to_string(room.to_page - room.from_page) +
                      " pagine  ·  " + std::filesystem::path(first.source).filename().string();
    ui::text_center(sub, cx, top + 88, 20, col::dim);
    std::string pdf = app->world.resolve(first.source);
    if (!pdf.empty() && btn({W - 210, top + 26, 180, 46}, "APRI PDF", true, col::blue, 20)) proc::open_with_system(pdf);
    if (const Topic* tp = app->world.topic(last.topic)) ui::text_center(tp->title, cx, top + 114, 20, col::text);

    double el = room_elapsed(r, now);
    bool revealed = time_revealed(r);
    ui::text_center(ui::fmt_time(el), cx, top + 148, 104, revealed ? col::red : col::text, true);
    if (revealed) {
        double next = room.hidden_seconds * (room.halves_lost + 1) - el;
        ui::text_center("Tempo da battere: " + ui::fmt_time(room.hidden_seconds) + "   ·   prossimo mezzo cuore tra " +
                            ui::fmt_time(next),
                        cx, top + 262, 22, col::red);
    } else {
        ui::text_center("Tempo da battere: ???", cx, top + 262, 22, col::dim);
    }

    bool ok = can_clear(app->game, now);
    std::string label = ok ? "CLEARED ROOM" : "CLEARED ROOM (tra " + ui::fmt_time(kMinRoomSeconds - el) + ")";
    if (btn({cx - 200, top + 306, 400, 84}, label, ok, col::green, 30) || (ok && enter_pressed())) {
        app->last_clear = clear_room(app->game, now);
        app->overlay = Overlay::Clear;
        app->overlay_t0 = now;
        PlaySound(app->snd.fanfare);
        if (app->last_clear.megatoken) PlaySound(app->snd.coin);
        spawn_confetti(app->last_clear.beaten ? 180 : 70);
        save_all();
    }
    draw_secondary_actions(now, top + 410, true);
}

void draw_break(double now, float top) {
    Run& r = app->game.run;
    float W = float(GetScreenWidth()), cx = W / 2;
    double rem = break_remaining(r, now);
    std::string kind = r.break_kind == BreakKind::Megatoken ? "MEGATOKEN" : "TOKEN";
    if (rem > 0) {
        ui::text_center("BREAK  ·  " + kind, cx, top + 10, 30, col::blue, true);
        ui::text_center(ui::fmt_time(rem), cx, top + 56, 120, col::blue, true);
        ui::text_center("Il tempo della run è fermo. Allo scadere suona la sveglia.", cx, top + 190, 20, col::dim);
    } else {
        double over = overrun_elapsed(r, now);
        double m = penalty_multiplier(over, kOverrunGrace);
        bool blink = std::fmod(GetTime(), 1.0) < 0.5;
        ui::text_center("BREAK FINITO!", cx, top + 10, 40, blink ? col::red : col::orange, true);
        ui::text_center("+" + ui::fmt_time(over), cx, top + 64, 104, over < kOverrunGrace ? col::orange : col::red, true);
        std::string info = over < kOverrunGrace ? "Reward pieni ancora per " + ui::fmt_time(kOverrunGrace - over)
                         : over < kQuarterAt   ? "Reward al " + std::to_string(int(m * 100)) + "%  ·  un quarto tra " + ui::fmt_time(kQuarterAt - over)
                                               : "Reward a un quarto  ·  run persa tra " + ui::fmt_time(kLostAt - over);
        ui::text_center(info, cx, top + 190, 22, col::orange);
    }
    if (btn({cx - 200, top + 250, 400, 80}, "TORNA ALLO STUDIO", true, col::green, 28) || enter_pressed()) {
        end_break(app->game, now);
        StopSound(app->snd.alarm);
        save_all();
    }
}

void draw_emergency(double now, float top) {
    Run& r = app->game.run;
    float W = float(GetScreenWidth()), cx = W / 2;
    double left = kEmergencyMax - (now - r.emergency_start);
    ui::text_center("USCITA DI EMERGENZA", cx, top + 10, 34, col::orange, true);
    ui::text_center(ui::fmt_time(left), cx, top + 56, 120, col::orange, true);
    ui::text_center("Tutto è in pausa. Se non torni entro il tempo, la run è persa.", cx, top + 190, 20, col::dim);
    ui::text_center("Uscite di fila: " + std::to_string(r.emergency_streak) + "/3  ·  alla terza la run è persa", cx,
                    top + 218, 20, col::dim);
    if (btn({cx - 200, top + 262, 400, 80}, "RIPRENDI", true, col::green, 30) || enter_pressed()) {
        resume_from_emergency(app->game, now);
        save_all();
    }
}

void draw_run_end(float top) {
    Run& r = app->game.run;
    float W = float(GetScreenWidth()), cx = W / 2;
    if (r.phase == Phase::Completed) {
        ui::text_center("RUN COMPLETATA!", cx, top + 10, 64, col::gold, true);
        ui::text_center("Score incassato: " + ui::fmt_num(r.score(), 1), cx, top + 100, 30, col::text, true);
        ui::text_center("Token: +" + std::to_string(r.tokens_earned) + "   ·   Megatoken: +" +
                            std::to_string(r.megatokens_earned) + "   ·   Stanze: " + std::to_string(r.rooms_cleared) +
                            "   ·   Morti: " + std::to_string(r.deaths),
                        cx, top + 146, 22, col::dim);
        bool more = app->progress.next_page < int(app->world.pages.size());
        if (btn({cx - 330, top + 210, 320, 80}, "VICTORY LAP", more, col::gold, 30) || (more && enter_pressed())) {
            start_new_run(r.lap + 1);
            return;
        }
        if (btn({cx + 10, top + 210, 320, 80}, "TORNA AL MENU", true, col::panel_hi, 26)) close_run();
        ui::text_center("Il victory lap riparte subito, più difficile, e tiene gli oggetti.", cx, top + 312, 18, col::dim);
    } else {
        ui::text_center("RUN PERSA", cx, top + 10, 64, col::red, true);
        ui::text_center(r.end_reason, cx, top + 100, 26, col::text, true);
        ui::text_center("Score perso: " + ui::fmt_num(r.score(), 1) + "   ·   Token persi: " +
                            std::to_string(r.tokens_earned),
                        cx, top + 146, 22, col::dim);
        if (btn({cx - 160, top + 210, 320, 80}, "TORNA AL MENU", true, col::panel_hi, 26) || enter_pressed()) close_run();
    }
}

void draw_checkpoint(float top) {
    Run& r = app->game.run;
    float W = float(GetScreenWidth()), cx = W / 2;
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
        ui::text_center("Totale incassato in questa partita: " + ui::fmt_num(r.cashed, 1) + "   ·   pagine fatte: " +
                            std::to_string(app->progress.next_page) + " / " + std::to_string(app->world.pages.size()),
                        cx, top + 138, 20, col::dim);
    }
    if (btn({cx - 330, top + 200, 320, 80}, lost ? "RIPROVA IL PIANO" : "CONTINUA", true, col::green, 28) || enter_pressed()) {
        resume_checkpoint(app->game, now_s());
        save_all();
    }
    if (btn({cx + 10, top + 200, 320, 80}, "SALVA ED ESCI", true, col::panel_hi, 26)) park_run();
    ui::text_center("Finché sei al checkpoint i tempi sono fermi.", cx, top + 300, 18, col::dim);
}

void draw_run(double now) {
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    draw_hud(now);
    Run& r = app->game.run;
    if (r.phase != Phase::Completed && r.phase != Phase::Lost) draw_node_strip(140);
    float top = 190;
    switch (r.phase) {
    case Phase::Intermezzo: draw_intermezzo(now, top); break;
    case Phase::Room: draw_room(now, top); break;
    case Phase::Break: draw_break(now, top); break;
    case Phase::Emergency: draw_emergency(now, top); break;
    case Phase::Completed:
    case Phase::Lost: draw_run_end(top); break;
    case Phase::Checkpoint: draw_checkpoint(top); break;
    }

    if (run_active() && r.phase != Phase::Checkpoint) {
        bool confirming = now < app->confirm_until;
        std::string sure = r.quick ? "SICURO? PERDI IL PIANO" : "SICURO? PERDI TUTTO";
        if (btn({24, H - 64, confirming ? 300.f : 200.f, 44}, confirming ? sure : (r.quick ? "Abbandona piano" : "Abbandona run"), true,
                confirming ? col::red : col::panel_hi, 18)) {
            if (confirming) {
                abandon(app->game, now);
                PlaySound(app->snd.death);
                save_all();
            } else {
                app->confirm_until = now + 3;
            }
        }
    }
    // Il menu non mette in pausa: i tempi della run continuano a scorrere.
    if (btn({W - 184, H - 64, 160, 44}, "Menu", true, col::panel_hi, 18)) go(Screen::Start);
}

// ---------------------------------------------------------------- overlay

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

bool overlay_dismissed(double now) {
    if (now - app->overlay_t0 < 0.8) return false;
    bool click = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
    bool key = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE);
    if (key) app->enter_consumed = true;
    return click || key;
}

void draw_checkers(Rectangle r, float cell) {
    for (int i = 0; i * cell < r.width; ++i)
        for (int j = 0; j * cell < r.height; ++j)
            DrawRectangleRec({r.x + i * cell, r.y + j * cell, std::min(cell, r.width - i * cell), std::min(cell, r.height - j * cell)},
                             (i + j) % 2 ? col::text : Color{20, 20, 20, 255});
}

void draw_overlay(double now) {
    float W = float(GetScreenWidth()), H = float(GetScreenHeight()), cx = W / 2;
    if (app->overlay == Overlay::None) return;
    float t = float(now - app->overlay_t0);
    DrawRectangle(0, 0, int(W), int(H), Fade(BLACK, std::min(0.75f, t * 3)));
    float extra = app->overlay == Overlay::Clear ? 38.f * (app->last_clear.megatoken + app->last_clear.checkpoint) : 0.f;
    Rectangle box{cx - 330, H / 2 - 210 - extra / 2, 660, 420 + extra};

    if (app->overlay == Overlay::Clear) {
        const RoomResult& res = app->last_clear;
        ui::panel(box);
        draw_checkers({box.x + 20, box.y + 18, box.width - 40, 24}, 12);
        float s = std::min(1.f, t * 4);
        float pop = s < 1 ? s * 1.15f : 1.f + 0.03f * std::sin(t * 6);
        ui::text_center("ROOM CLEARED!", cx, box.y + 58, 54 * pop, col::gold, true);
        float y = box.y + 140;
        auto line = [&](const std::string& k, const std::string& v, Color c) {
            ui::text(k, box.x + 70, y, 24, col::dim);
            ui::text_right(v, box.x + box.width - 70, y, 26, c, true);
            y += 38;
        };
        line("Il tuo tempo", ui::fmt_time(res.actual_seconds), col::text);
        line("Tempo da battere", ui::fmt_time(res.hidden_seconds), col::text);
        line("Risultato", res.beaten ? "BATTUTO!" : "FUORI TEMPO", res.beaten ? col::green : col::orange);
        float count = std::min(1.f, std::max(0.f, (t - 0.4f) / 1.0f));
        line("Score", "+" + ui::fmt_num(res.score_gain * count, 1), col::gold);
        line("Token", "+" + std::to_string(res.tokens), col::blue);
        if (res.megatoken) line("MEGATOKEN!", "+1", col::purple);
        if (res.checkpoint) line("CHECKPOINT: incassati", ui::fmt_num(res.cashed, 1), col::green);
        if (t > 0.8f)
            ui::text_center(res.run_completed ? "Clicca per vedere il riepilogo della run" : "Clicca o premi Invio per continuare",
                            cx, box.y + box.height - 36, 18, col::dim);
        if (overlay_dismissed(now)) {
            app->overlay = Overlay::None;
            if (res.run_completed) {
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
    int W = GetScreenWidth(), H = GetScreenHeight();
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
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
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
        return rem > 0 ? "Studify · break " + ui::fmt_time(rem) : "Studify · BREAK FINITO +" + ui::fmt_time(overrun_elapsed(r, now));
    }
    case Phase::Emergency: return "Studify · emergenza " + ui::fmt_time(kEmergencyMax - (now - r.emergency_start));
    case Phase::Checkpoint: return "Studify · checkpoint";
    default: return "Studify";
    }
}


} // namespace sapp
