// Sala giochi (§11): slot machine con i rulli, il pollo che attraversa la strada, l'aereo che vola via, i mendicanti.
// Gli esiti li decide il core (dal seed della run); qui ci sono solo le animazioni.
#include <algorithm>
#include <cmath>
#include <deque>

#include "ui/app_state.hpp"

namespace sapp {

namespace {

enum class View { Lobby, Slot, Chicken, Aviator };

struct SlotAnim {
    double t0 = -1;             // inizio del giro (-1: fermo)
    float rest[3] = {0, 4, 8};  // posizione dei rulli, in simboli
    float from[3] = {0, 4, 8};
    float to[3] = {0, 4, 8};
    int outcome = 0;
    std::string text, loot;
    bool announced = true;
};

struct ChickenAnim {
    double t0 = -1;   // inizio del salto (-1: fermo)
    int from = 0, to = 0; // 0 marciapiede, k: corsia k
    bool hit = false; // il salto finisce sotto una macchina
    std::string msg;
    Color msg_col = col::text;
};

struct PlaneAnim {
    bool flying = false;
    double start = 0, crash = 1;
    int bet = 0;
    bool cashed = false;
    double cashed_x = 0;
    int won = 0;
    double ended = -1; // quando è volato via (-1: non ancora)
    std::deque<double> history;
};

struct Casino {
    View view = View::Lobby;
    int bet = 3;
    SlotAnim slot;
    ChickenAnim chick;
    PlaneAnim plane;
    std::string text, loot; // esito dei mendicanti
};

Casino& cas() {
    static Casino c;
    return c;
}

constexpr Color kCasino{230, 130, 70, 255};
constexpr Color kInk{28, 20, 22, 255};

void tri(Vector2 a, Vector2 b, Vector2 c, Color col) {
    DrawTriangle(a, b, c, col);
    DrawTriangle(a, c, b, col);
}

Vector2 rot(Vector2 v, float a) { return {v.x * std::cos(a) - v.y * std::sin(a), v.x * std::sin(a) + v.y * std::cos(a)}; }
Vector2 add(Vector2 a, Vector2 b) { return {a.x + b.x, a.y + b.y}; }

std::string fmt_x(double x) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.2fx", x);
    return buf;
}

// Puntata: gettoni da 1, 3, 5, 10 coins
void draw_bet_chips(float x, float y, bool enabled) {
    Casino& c = cas();
    ui::text("Puntata", x, y + 10, 17, col::dim);
    float bx = x + 80;
    for (int v : {1, 3, 5, 10}) {
        bool sel = c.bet == v;
        if (btn({bx, y, 48, 40}, std::to_string(v), enabled && app->game.run.coins >= v, sel ? col::gold : col::panel_hi, 18))
            c.bet = v;
        bx += 54;
    }
}

void back_to_lobby(float x, float y, bool enabled) {
    if (btn({x, y, 200, 42}, "< SALA GIOCHI", enabled, col::panel_hi, 17) || (enabled && back_pressed())) cas().view = View::Lobby;
}

// ---------------------------------------------------------------------------------------------------------------
// Slot machine

constexpr int kStrip[] = {0, 1, 2, 0, 3, 1, 4, 0, 2, 5, 1, 3};
constexpr int kStripLen = int(sizeof kStrip / sizeof kStrip[0]);

int strip_at(float k) {
    int i = int(std::floor(k)) % kStripLen;
    return kStrip[(i + kStripLen) % kStripLen];
}

// 0 ciliegia, 1 limone, 2 campana, 3 chiave, 4 bomba, 5 sette
void draw_symbol(int s, Vector2 p, float z) {
    switch (s) {
    case 0: // ciliegie
        DrawLineEx({p.x - z * 0.25f, p.y + z * 0.1f}, {p.x + z * 0.1f, p.y - z * 0.45f}, 3, Color{60, 140, 50, 255});
        DrawLineEx({p.x + z * 0.3f, p.y + z * 0.15f}, {p.x + z * 0.1f, p.y - z * 0.45f}, 3, Color{60, 140, 50, 255});
        DrawEllipse(int(p.x + z * 0.28f), int(p.y - z * 0.45f), z * 0.22f, z * 0.1f, Color{80, 170, 60, 255});
        DrawCircleV({p.x - z * 0.25f, p.y + z * 0.25f}, z * 0.24f, Color{210, 30, 40, 255});
        DrawCircleV({p.x + z * 0.3f, p.y + z * 0.3f}, z * 0.24f, Color{190, 20, 35, 255});
        DrawCircleV({p.x - z * 0.32f, p.y + z * 0.17f}, z * 0.06f, Fade(WHITE, 0.7f));
        break;
    case 1: // limone
        DrawEllipse(int(p.x), int(p.y), z * 0.45f, z * 0.32f, Color{245, 215, 50, 255});
        DrawCircleV({p.x - z * 0.45f, p.y}, z * 0.08f, Color{245, 215, 50, 255});
        DrawCircleV({p.x + z * 0.45f, p.y}, z * 0.08f, Color{245, 215, 50, 255});
        DrawEllipse(int(p.x - z * 0.12f), int(p.y - z * 0.12f), z * 0.14f, z * 0.06f, Fade(WHITE, 0.6f));
        break;
    case 2: { // campana
        Color g{240, 185, 40, 255};
        DrawCircleV({p.x, p.y - z * 0.12f}, z * 0.3f, g);
        tri({p.x - z * 0.3f, p.y - z * 0.12f}, {p.x + z * 0.3f, p.y - z * 0.12f}, {p.x + z * 0.45f, p.y + z * 0.32f}, g);
        tri({p.x - z * 0.3f, p.y - z * 0.12f}, {p.x - z * 0.45f, p.y + z * 0.32f}, {p.x + z * 0.45f, p.y + z * 0.32f}, g);
        DrawRectangleRounded({p.x - z * 0.5f, p.y + z * 0.28f, z, z * 0.1f}, 1, 4, Color{200, 140, 20, 255});
        DrawCircleV({p.x, p.y + z * 0.44f}, z * 0.09f, Color{200, 140, 20, 255});
        DrawCircleV({p.x, p.y - z * 0.46f}, z * 0.07f, g);
        break;
    }
    case 3: { // chiave
        Color g{235, 190, 70, 255};
        DrawRing({p.x - z * 0.25f, p.y}, z * 0.12f, z * 0.24f, 0, 360, 24, g);
        DrawRectangleRec({p.x - z * 0.03f, p.y - z * 0.06f, z * 0.5f, z * 0.12f}, g);
        DrawRectangleRec({p.x + z * 0.3f, p.y + z * 0.04f, z * 0.08f, z * 0.16f}, g);
        DrawRectangleRec({p.x + z * 0.15f, p.y + z * 0.04f, z * 0.08f, z * 0.12f}, g);
        break;
    }
    case 4: // bomba
        DrawCircleV({p.x - z * 0.05f, p.y + z * 0.08f}, z * 0.36f, Color{40, 40, 50, 255});
        DrawRectangleRec({p.x + z * 0.1f, p.y - z * 0.36f, z * 0.14f, z * 0.14f}, Color{90, 90, 100, 255});
        DrawLineEx({p.x + z * 0.17f, p.y - z * 0.36f}, {p.x + z * 0.32f, p.y - z * 0.5f}, 2, Color{170, 130, 80, 255});
        DrawCircleV({p.x + z * 0.34f, p.y - z * 0.52f}, z * 0.07f, Color{255, 170, 40, 255});
        DrawCircleV({p.x - z * 0.17f, p.y - z * 0.05f}, z * 0.08f, Fade(WHITE, 0.4f));
        break;
    default: { // sette
        Vector2 m = ui::measure("7", z * 1.1f, true);
        ui::text("7", p.x - m.x / 2 + 2, p.y - m.y / 2 + 2, z * 1.1f, Color{120, 10, 20, 255}, true);
        ui::text("7", p.x - m.x / 2, p.y - m.y / 2, z * 1.1f, Color{230, 40, 50, 255}, true);
    }
    }
}

float ease_out_back(float x) {
    float c1 = 1.3f, c3 = c1 + 1, u = x - 1;
    return 1 + c3 * u * u * u + c1 * u * u;
}

float reel_time(int i) { return 1.1f + 0.5f * float(i); }

void start_spin(int outcome, double now) {
    SlotAnim& s = cas().slot;
    int target[3];
    if (outcome >= 1) {
        int sym = outcome == 1 ? 0 : outcome == 2 ? 2 : outcome == 3 ? 3 : outcome == 4 ? 4 : 5;
        target[0] = target[1] = target[2] = sym;
    } else {
        do { // niente: tre simboli non tutti uguali
            for (int& t : target) t = GetRandomValue(0, 5);
        } while (target[0] == target[1] && target[1] == target[2]);
    }
    for (int i = 0; i < 3; ++i) {
        s.from[i] = s.rest[i];
        int k = int(std::floor(s.rest[i])) + 16 + 5 * i;
        while (strip_at(float(k)) != target[i]) ++k;
        s.to[i] = float(k);
    }
    s.t0 = now;
    s.outcome = outcome;
    s.announced = false;
}

float reel_pos(int i, double now) {
    const SlotAnim& s = cas().slot;
    if (s.t0 < 0) return s.rest[i];
    float x = std::clamp(float(now - s.t0) / reel_time(i), 0.f, 1.f);
    return s.from[i] + (s.to[i] - s.from[i]) * ease_out_back(x);
}

void draw_slot(Rectangle a, double now) {
    Casino& c = cas();
    SlotAnim& s = c.slot;
    Run& r = app->game.run;
    bool spinning = s.t0 >= 0 && now - s.t0 < reel_time(2) + 0.05;
    if (s.t0 >= 0 && !spinning && !s.announced) {
        s.announced = true;
        for (int i = 0; i < 3; ++i) s.rest[i] = std::fmod(s.to[i], float(kStripLen));
        s.t0 = -1;
        PlaySound(s.outcome ? app->snd.coin : app->snd.click);
        if (s.outcome == 5) spawn_confetti(120);
    }
    ui::text("SLOT MACHINE", a.x + 24, a.y + 18, 34, kCasino, true);
    back_to_lobby(a.x + a.width - 224, a.y + 16, !spinning);

    // Il mobile della slot
    float mw = std::min(560.f, a.width - 200), mh = 300;
    Rectangle m{a.x + (a.width - mw) / 2 - 30, a.y + 76, mw, mh};
    DrawRectangleRounded(m, 0.12f, 8, Color{150, 30, 40, 255});
    DrawRectangleRoundedLinesEx(m, 0.12f, 8, 4, col::gold);
    // Luci intorno che lampeggiano
    for (int i = 0; i < 14; ++i) {
        float lx = m.x + 24 + float(i) * (m.width - 48) / 13;
        bool on = (int(now * (spinning ? 10 : 3)) + i) % 2 == 0;
        DrawCircleV({lx, m.y + 16}, 5, on ? col::gold : Color{120, 80, 30, 255});
        DrawCircleV({lx, m.y + m.height - 16}, 5, !on ? col::gold : Color{120, 80, 30, 255});
    }
    float cell = 92, rw = (m.width - 80) / 3, wh = 190;
    float wy = m.y + 44;
    for (int i = 0; i < 3; ++i) {
        Rectangle w{m.x + 24 + float(i) * (rw + 16), wy, rw, wh};
        DrawRectangleRec(w, Color{250, 246, 236, 255});
        float pos = reel_pos(i, now);
        float cy = w.y + wh / 2;
        BeginScissorMode(int(w.x), int(w.y), int(w.width), int(w.height));
        int k0 = int(std::floor(pos));
        bool blur = s.t0 >= 0 && now - s.t0 < reel_time(i) * 0.75;
        for (int k = k0 - 2; k <= k0 + 2; ++k) {
            float y = cy + (pos - float(k)) * cell;
            draw_symbol(strip_at(float(k)), {w.x + rw / 2, y}, 70);
            if (blur) draw_symbol(strip_at(float(k)), {w.x + rw / 2, y - 18}, 70);
        }
        // Ombre in alto e in basso: il rullo è un cilindro
        DrawRectangleGradientV(int(w.x), int(w.y), int(w.width), 40, Fade(BLACK, 0.45f), Fade(BLACK, 0));
        DrawRectangleGradientV(int(w.x), int(w.y + wh - 40), int(w.width), 40, Fade(BLACK, 0), Fade(BLACK, 0.45f));
        EndScissorMode();
        DrawRectangleLinesEx(w, 3, kInk);
    }
    // Linea di vincita
    bool win = !spinning && s.announced && s.outcome > 0;
    Color lc = win && int(now * 6) % 2 ? col::gold : Fade(col::red, 0.8f);
    DrawLineEx({m.x + 14, wy + wh / 2}, {m.x + m.width - 14, wy + wh / 2}, win ? 4.f : 2.f, lc);

    // La leva: si abbassa quando si gira
    float pull = s.t0 >= 0 ? std::max(0.f, 1 - float(now - s.t0) * 3) : 0;
    Vector2 base{m.x + m.width + 18, m.y + mh / 2 + 20};
    Vector2 knob{base.x + 14, base.y - 110 + pull * 160};
    DrawRectangleRounded({base.x - 10, base.y - 16, 22, 52}, 0.5f, 6, Color{110, 110, 120, 255});
    DrawLineEx(base, knob, 8, Color{190, 190, 200, 255});
    DrawCircleV(knob, 17, col::red);
    DrawCircleV({knob.x - 5, knob.y - 5}, 5, Fade(WHITE, 0.5f));

    float y = m.y + mh + 20;
    std::string label = "GIRA  ·  " + std::to_string(kSlotPrice) + " coins";
    bool can = !spinning && r.coins >= kSlotPrice;
    bool clicked = btn({a.x + (a.width - 300) / 2, y, 300, 56}, label, can, col::green, 21) ||
                   (can && IsKeyPressed(KEY_SPACE)) ||
                   (can && ui::input_enabled() && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) &&
                    CheckCollisionPointCircle(GetMousePosition(), knob, 22));
    if (clicked) {
        std::vector<Offer> loot;
        std::vector<Event> events;
        int outcome = 0;
        s.text = gamble(app->game, 0, &loot, &events, &outcome);
        s.loot = loot_text(loot);
        handle_events(events);
        PlaySound(app->snd.click);
        start_spin(outcome, now);
        save_all();
    }
    y += 70;
    if (!spinning && s.announced && !s.text.empty()) {
        ui::text_center(s.text, a.x + a.width / 2, y, 24, s.outcome ? col::gold : col::dim, true);
        if (!s.loot.empty()) ui::text_center("Ottieni: " + s.loot, a.x + a.width / 2, y + 32, 18, col::green);
    } else if (!spinning) {
        ui::text_center("Tre simboli uguali: ciliegie 9 coins, campane un sacchetto, chiavi o bombe, 777 una cassa.",
                        a.x + a.width / 2, y, 16, col::dim);
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Il pollo

void draw_chicken(Vector2 p, float z, bool flat) {
    if (flat) { // investito
        DrawEllipse(int(p.x), int(p.y + z * 0.3f), z * 1.3f, z * 0.35f, Color{240, 240, 240, 255});
        DrawCircleV({p.x + z * 1.1f, p.y + z * 0.25f}, z * 0.25f, Color{220, 40, 40, 255});
        for (int i = 0; i < 7; ++i) { // piume
            float ang = float(i) * 0.9f + float(GetTime()) * 0.6f;
            Vector2 f{p.x + std::cos(ang) * z * (1.4f + 0.2f * float(i % 3)), p.y - z * 0.4f + std::sin(ang) * z * 0.9f};
            DrawEllipse(int(f.x), int(f.y), z * 0.22f, z * 0.08f, Fade(WHITE, 0.85f));
        }
        return;
    }
    Color orange{245, 150, 40, 255};
    DrawLineEx({p.x - z * 0.2f, p.y + z * 0.6f}, {p.x - z * 0.25f, p.y + z * 1.05f}, 3, orange);
    DrawLineEx({p.x + z * 0.2f, p.y + z * 0.6f}, {p.x + z * 0.25f, p.y + z * 1.05f}, 3, orange);
    DrawCircleV(p, z * 0.75f, Color{250, 250, 250, 255});                          // corpo
    DrawEllipse(int(p.x - z * 0.15f), int(p.y + z * 0.05f), z * 0.4f, z * 0.25f, Color{225, 225, 225, 255}); // ala
    DrawCircleV({p.x + z * 0.45f, p.y - z * 0.65f}, z * 0.42f, Color{250, 250, 250, 255}); // testa
    DrawCircleV({p.x + z * 0.35f, p.y - z * 1.08f}, z * 0.13f, Color{225, 40, 45, 255});   // cresta
    DrawCircleV({p.x + z * 0.52f, p.y - z * 1.1f}, z * 0.13f, Color{225, 40, 45, 255});
    DrawCircleV({p.x + z * 0.68f, p.y - z * 1.0f}, z * 0.11f, Color{225, 40, 45, 255});
    tri({p.x + z * 0.82f, p.y - z * 0.72f}, {p.x + z * 0.82f, p.y - z * 0.52f}, {p.x + z * 1.12f, p.y - z * 0.62f}, orange);
    DrawCircleV({p.x + z * 0.78f, p.y - z * 0.4f}, z * 0.09f, Color{225, 40, 45, 255}); // bargigli
    DrawCircleV({p.x + z * 0.55f, p.y - z * 0.72f}, z * 0.07f, kInk);
}

void draw_car(Vector2 c, float w, float h, Color body, bool down) {
    Rectangle b{c.x - w / 2, c.y - h / 2, w, h};
    for (float dy : {0.2f, 0.72f}) { // ruote
        DrawRectangleRec({b.x - 4, b.y + h * dy, 6, h * 0.16f}, kInk);
        DrawRectangleRec({b.x + w - 2, b.y + h * dy, 6, h * 0.16f}, kInk);
    }
    DrawRectangleRounded(b, 0.35f, 6, body);
    float front = down ? b.y + h * 0.62f : b.y + h * 0.12f;
    DrawRectangleRounded({b.x + w * 0.15f, front, w * 0.7f, h * 0.22f}, 0.3f, 4, Color{60, 80, 110, 255}); // parabrezza
    DrawRectangleRounded({b.x + w * 0.15f, down ? b.y + h * 0.18f : b.y + h * 0.62f, w * 0.7f, h * 0.18f}, 0.3f, 4,
                         Color{50, 65, 90, 255});
    float ly = down ? b.y + h - 5 : b.y + 5;
    DrawCircleV({b.x + w * 0.22f, ly}, 4, Color{255, 240, 160, 255});
    DrawCircleV({b.x + w * 0.78f, ly}, 4, Color{255, 240, 160, 255});
}

const Color kCars[] = {{220, 60, 60, 255}, {60, 140, 220, 255}, {240, 190, 50, 255}, {120, 200, 110, 255}, {200, 110, 220, 255}};

void draw_chicken_game(Rectangle a, double now) {
    Casino& c = cas();
    ChickenAnim& ch = c.chick;
    Run& r = app->game.run;
    bool animating = ch.t0 >= 0 && now - ch.t0 < (ch.hit ? 1.4 : 0.32);
    if (ch.t0 >= 0 && !animating && !ch.hit) ch.t0 = -1;
    bool playing = r.mini == 1;

    ui::text("IL POLLO", a.x + 24, a.y + 18, 34, kCasino, true);
    ui::text("Una corsia alla volta: più avanzi, più vinci.", a.x + 190, a.y + 30, 16, col::dim);
    back_to_lobby(a.x + a.width - 224, a.y + 16, !playing && !animating);

    Rectangle road{a.x + 24, a.y + 110, a.width - 48, a.height - 110 - 150};
    float side = 64, lw = (road.width - 2 * side) / kChickenLanes;
    DrawRectangleRec(road, Color{58, 58, 64, 255});
    DrawRectangleRec({road.x, road.y, side, road.height}, Color{120, 115, 110, 255});                     // marciapiede
    DrawRectangleRec({road.x + road.width - side, road.y, side, road.height}, Color{80, 150, 70, 255}); // prato
    for (int i = 0; i < 6; ++i) // scacchi del traguardo
        for (int k = 0; k < 2; ++k)
            if ((i + k) % 2)
                DrawRectangleRec({road.x + road.width - side + float(k) * 14, road.y + float(i) * 14, 14, 14}, WHITE);
    for (int i = 1; i < kChickenLanes; ++i) { // strisce
        float x = road.x + side + float(i) * lw;
        for (float y = road.y + 8; y < road.y + road.height; y += 34) DrawRectangleRec({x - 2, y, 4, 18}, Color{230, 230, 230, 200});
    }
    DrawRectangleLinesEx(road, 2, kInk);

    // Posizione del pollo: corsia raggiunta (o in salto)
    int at = playing ? r.mini_lane : 0;
    if (ch.t0 >= 0 || ch.hit) at = ch.to;
    auto lane_x = [&](int k) { return k == 0 ? road.x + side / 2 : road.x + side + (float(k) - 0.5f) * lw; };
    float cy = road.y + road.height / 2;

    // Moltiplicatori in testa alle corsie
    for (int i = 0; i < kChickenLanes; ++i) {
        float x = road.x + side + float(i) * lw;
        bool next = playing && i == r.mini_lane;
        bool passed = playing && i < r.mini_lane;
        Rectangle chip{x + 4, road.y - 38, lw - 8, 30};
        DrawRectangleRounded(chip, 0.4f, 6, passed ? Color{60, 120, 70, 255} : next ? col::gold : col::panel_hi);
        ui::text_center(fmt_x(chicken_multiplier(i + 1)), x + lw / 2, chip.y + 6, 16, next ? kInk : col::text, true);
    }

    // Macchine: due per corsia, metà scendono e metà salgono; dove sta il pollo c'è la sbarra e si fermano
    float cw = std::min(lw * 0.62f, 46.f), chh = cw * 1.7f, span = road.height + chh;
    BeginScissorMode(int(road.x + side), int(road.y), int(road.width - 2 * side), int(road.height));
    for (int i = 0; i < kChickenLanes; ++i) {
        bool down = i % 2 == 0;
        float x = road.x + side + (float(i) + 0.5f) * lw;
        float v = 150 + 40 * float((i * 37) % 5);
        bool here = (playing || ch.t0 >= 0) && i + 1 == at && !ch.hit;
        bool killer_lane = ch.hit && i + 1 == ch.to;
        for (int j = 0; j < 2; ++j) {
            float off = std::fmod(float(now) * v + float(i) * 97 + float(j) * span / 2, span);
            float y = down ? road.y - chh / 2 + off : road.y + road.height + chh / 2 - off;
            if (killer_lane) continue;
            if (here) { // fermi alla sbarra
                float stop = down ? cy - 70 - chh / 2 : cy + 70 + chh / 2;
                if (j > 0) continue;
                y = stop;
            }
            draw_car({x, y}, cw, chh, kCars[(i + j) % 5], down);
        }
        if (here) {
            float by = down ? cy - 52 : cy + 46;
            for (int s = 0; s < 4; ++s)
                DrawRectangleRec({x - lw / 2 + 6 + float(s) * (lw - 12) / 4, by, (lw - 12) / 4, 7},
                                 s % 2 ? kInk : Color{250, 200, 40, 255});
        }
        if (killer_lane) { // la macchina che arriva a tutta velocità
            float t = float(now - ch.t0);
            float k = std::clamp((t - 0.25f) / 0.35f, 0.f, 2.f);
            float y = down ? road.y - chh + k * (cy - road.y + chh) : road.y + road.height + chh - k * (road.y + road.height - cy + chh);
            draw_car({x, y}, cw, chh, Color{230, 50, 50, 255}, down);
        }
    }
    EndScissorMode();

    // Il pollo
    float px = lane_x(at), py = cy;
    if (ch.t0 >= 0) {
        float t = std::clamp(float(now - ch.t0) / 0.3f, 0.f, 1.f);
        px = lane_x(ch.from) + (lane_x(ch.to) - lane_x(ch.from)) * t;
        py = cy - std::sin(t * PI) * 34;
    }
    bool squashed = ch.hit && ch.t0 >= 0 && now - ch.t0 > 0.55;
    if (ch.hit && ch.t0 < 0) squashed = true; // resta a terra finché non si riparte
    draw_chicken({px, py}, std::min(22.f, lw * 0.32f), squashed);
    if (squashed) ui::text_center("SPLAT!", px, cy - 80, 30, col::red, true);

    // Comandi
    float y = road.y + road.height + 22;
    draw_bet_chips(a.x + 24, y, !playing && !animating);
    float bx = a.x + 24 + 80 + 54 * 4 + 16;
    if (!playing) {
        bool can = !animating && r.coins >= c.bet;
        if (btn({bx, y - 4, 260, 50}, "PARTI  ·  punta " + std::to_string(c.bet), can, col::green, 19) ||
            (can && IsKeyPressed(KEY_SPACE))) {
            if (chicken_start(app->game, c.bet)) {
                ch = ChickenAnim{};
                int res = chicken_step(app->game);
                ch.t0 = now, ch.from = 0, ch.to = 1, ch.hit = res == 0;
                if (ch.hit) {
                    ch.msg = "Investito alla prima corsia: persi " + std::to_string(c.bet) + " coins.", ch.msg_col = col::red;
                    PlaySound(app->snd.hurt);
                } else {
                    ch.msg = "Prima corsia superata!", ch.msg_col = col::green;
                    PlaySound(app->snd.click);
                }
                save_all();
            }
        }
    } else {
        bool more = r.mini_lane < kChickenLanes;
        if (btn({bx, y - 4, 190, 50}, more ? "AVANTI  ·  " + fmt_x(chicken_multiplier(r.mini_lane + 1)) : "TRAGUARDO", more && !animating,
                col::orange, 19) ||
            (more && !animating && IsKeyPressed(KEY_SPACE))) {
            int from = r.mini_lane, bet = r.mini_bet;
            int res = chicken_step(app->game);
            ch.t0 = now, ch.from = from, ch.to = from + 1, ch.hit = res == 0;
            if (ch.hit) {
                ch.msg = "Investito! Persi " + std::to_string(bet) + " coins.", ch.msg_col = col::red;
                PlaySound(app->snd.hurt);
            } else {
                ch.msg = "Corsia " + std::to_string(from + 1) + " superata: " + fmt_x(chicken_multiplier(from + 1)), ch.msg_col = col::green;
                PlaySound(app->snd.click);
            }
            save_all();
        }
        int value = int(std::floor(r.mini_bet * chicken_multiplier(r.mini_lane)));
        if (btn({bx + 200, y - 4, 230, 50}, "INCASSA  " + std::to_string(value) + " coins", !animating, col::green, 19) ||
            (!animating && enter_pressed())) {
            std::vector<Offer> loot;
            int won = chicken_cashout(app->game, &loot);
            ch = ChickenAnim{};
            ch.msg = "Incassati " + std::to_string(won) + " coins!", ch.msg_col = col::gold;
            PlaySound(app->snd.coin);
            save_all();
        }
    }
    if (ch.hit && !animating) ch.t0 = -1; // fine dell'animazione: il pollo resta a terra
    if (!ch.msg.empty()) ui::text(ch.msg, a.x + 24, y + 56, 19, ch.msg_col, true);
    ui::text("Hai " + std::to_string(r.coins) + " coins", a.x + a.width - 200, y + 58, 17, col::dim);
}

// ---------------------------------------------------------------------------------------------------------------
// L'aereo

void draw_plane(Vector2 p, float ang, float z) {
    Color red{225, 40, 50, 255}, dark{150, 20, 30, 255};
    auto P = [&](float x, float y) { return add(p, rot({x * z, y * z}, ang)); };
    tri(P(-0.2f, 0), P(-0.55f, -0.75f), P(0.05f, 0), dark);     // ala dietro
    tri(P(-1.0f, -0.1f), P(-1.15f, -0.5f), P(-0.8f, -0.1f), dark); // coda
    tri(P(-1.0f, -0.12f), P(0.9f, -0.12f), P(0.9f, 0.18f), red);   // fusoliera
    tri(P(-1.0f, -0.12f), P(0.9f, 0.18f), P(-0.9f, 0.12f), red);
    tri(P(0.9f, -0.12f), P(1.1f, 0.02f), P(0.9f, 0.18f), red);
    tri(P(-0.15f, 0.05f), P(-0.5f, 0.75f), P(0.15f, 0.05f), red); // ala davanti
    float spin = std::sin(float(GetTime()) * 40) * 0.35f;
    DrawLineEx(P(1.12f, -0.35f * spin - 0.05f), P(1.12f, 0.35f * spin + 0.1f), 2, Color{230, 230, 230, 255});
}

void draw_aviator(Rectangle a, double now) {
    Casino& c = cas();
    PlaneAnim& pl = c.plane;
    Run& r = app->game.run;
    // L'aereo vola via: si chiude la giocata (persa, se non si è incassato)
    if (pl.flying && pl.ended < 0 && aviator_multiplier(now - pl.start) >= pl.crash) {
        pl.ended = pl.start + std::log(pl.crash) / 0.09;
        if (r.mini == 2) aviator_settle(app->game, now), save_all();
        pl.history.push_front(pl.crash);
        if (pl.history.size() > 10) pl.history.pop_back();
        PlaySound(pl.cashed ? app->snd.click : app->snd.hurt);
    }
    if (pl.flying && pl.ended >= 0 && now - pl.ended > 2.5) pl.flying = false;
    bool live = pl.flying && pl.ended < 0;

    ui::text("L'AEREO", a.x + 24, a.y + 18, 34, kCasino, true);
    ui::text("Più resta in volo, più vale la puntata. Incassa prima che voli via.", a.x + 180, a.y + 30, 16, col::dim);
    back_to_lobby(a.x + a.width - 224, a.y + 16, !live);

    // Ultimi voli
    float hx = a.x + 24;
    for (double h : pl.history) {
        Color hc = h < 2 ? col::blue : h < 10 ? col::purple : Color{230, 70, 160, 255};
        std::string s = fmt_x(h);
        float w = ui::measure(s, 15, true).x + 18;
        DrawRectangleRounded({hx, a.y + 70, w, 26}, 0.5f, 6, Fade(hc, 0.25f));
        ui::text(s, hx + 9, a.y + 74, 15, hc, true);
        hx += w + 6;
    }

    Rectangle g{a.x + 24, a.y + 106, a.width - 48, a.height - 106 - 140};
    DrawRectangleRounded(g, 0.04f, 6, Color{18, 14, 22, 255});
    double t_end = pl.ended >= 0 ? pl.ended - pl.start : now - pl.start;
    double t = pl.flying ? t_end : 0;
    double mnow = pl.flying ? aviator_multiplier(t) : 1;
    float xs = float(std::max(8.0, t * 1.15)), ys = float(std::max(2.0, mnow * 1.15));
    auto map = [&](double tt, double mm) {
        return Vector2{g.x + 30 + float(tt) / xs * (g.width - 90), g.y + g.height - 30 - float(mm - 1) / (ys - 1) * (g.height - 80)};
    };
    // Griglia
    for (int i = 1; i <= 4; ++i) {
        float gy = g.y + g.height - 30 - float(i) / 4 * (g.height - 80);
        DrawLineEx({g.x + 30, gy}, {g.x + g.width - 20, gy}, 1, Color{45, 38, 52, 255});
        ui::text(fmt_x(1 + (ys - 1) * float(i) / 4), g.x + 34, gy - 18, 13, col::dim);
    }
    if (pl.flying) {
        Color curve = pl.ended >= 0 ? Color{120, 40, 50, 255} : col::red;
        Vector2 prev = map(0, 1);
        int n = 80;
        for (int i = 1; i <= n; ++i) {
            double tt = t * double(i) / n;
            Vector2 q = map(tt, aviator_multiplier(tt));
            float base = g.y + g.height - 30;
            tri(prev, q, {q.x, base}, Fade(curve, 0.22f));
            tri(prev, {q.x, base}, {prev.x, base}, Fade(curve, 0.22f));
            DrawLineEx(prev, q, 4, curve);
            prev = q;
        }
        Vector2 tip = map(t, mnow);
        Vector2 back = map(t * 0.97, aviator_multiplier(t * 0.97));
        float ang = std::atan2(tip.y - back.y, tip.x - back.x);
        if (pl.ended >= 0) { // vola via verso l'alto a destra
            float k = float(now - pl.ended);
            tip = add(tip, {k * k * 500, -k * k * 380});
            ang = -0.65f;
        }
        BeginScissorMode(int(g.x), int(g.y), int(g.width), int(g.height));
        draw_plane(tip, ang, 30);
        EndScissorMode();
    }
    // Il moltiplicatore grande al centro
    Color mc = !pl.flying ? col::dim : pl.ended >= 0 ? col::red : pl.cashed ? col::green : col::text;
    ui::text_center(fmt_x(mnow), g.x + g.width / 2, g.y + g.height / 2 - 50, 72, mc, true);
    if (pl.flying && pl.ended >= 0) ui::text_center("VOLATO VIA!", g.x + g.width / 2, g.y + g.height / 2 + 30, 28, col::red, true);
    if (pl.cashed)
        ui::text_center("Incassato a " + fmt_x(pl.cashed_x) + ": +" + std::to_string(pl.won) + " coins", g.x + g.width / 2,
                        g.y + g.height / 2 + 66, 22, col::green, true);
    if (!pl.flying) ui::text_center("Scegli la puntata e fai decollare l'aereo", g.x + g.width / 2, g.y + g.height / 2 + 30, 20, col::dim);

    // Comandi
    float y = g.y + g.height + 22;
    draw_bet_chips(a.x + 24, y, !live);
    float bx = a.x + 24 + 80 + 54 * 4 + 16;
    if (!live) {
        bool can = r.coins >= c.bet && !(pl.flying && pl.ended >= 0 && now - pl.ended < 1.0);
        if (btn({bx, y - 4, 280, 50}, "DECOLLA  ·  punta " + std::to_string(c.bet), can, col::green, 19) || (can && IsKeyPressed(KEY_SPACE))) {
            if (aviator_start(app->game, c.bet, now)) {
                auto hist = pl.history;
                pl = PlaneAnim{};
                pl.history = hist;
                pl.flying = true, pl.start = r.mini_start, pl.crash = r.mini_crash, pl.bet = c.bet;
                PlaySound(app->snd.click);
                save_all();
            }
        }
    } else if (!pl.cashed) {
        int value = int(std::floor(pl.bet * mnow));
        if (btn({bx, y - 4, 300, 50}, "INCASSA  " + std::to_string(value) + " coins", true, col::green, 20) || IsKeyPressed(KEY_SPACE)) {
            std::vector<Offer> loot;
            double x = aviator_now(r, now);
            int won = aviator_cashout(app->game, now, &loot);
            if (won > 0 || r.mini == 0) {
                pl.cashed = true, pl.cashed_x = x, pl.won = won;
                PlaySound(app->snd.coin);
                save_all();
            }
        }
    } else {
        btn({bx, y - 4, 300, 50}, "INCASSATO  +" + std::to_string(pl.won), false, col::green, 20);
    }
    ui::text("Hai " + std::to_string(r.coins) + " coins  ·  spazio per decollare e incassare", a.x + 24, y + 56, 16, col::dim);
}

// ---------------------------------------------------------------------------------------------------------------
// Ingresso

void draw_lobby(Rectangle a) {
    Casino& c = cas();
    Run& r = app->game.run;
    ui::text("SALA GIOCHI", a.x + 24, a.y + 18, 36, kCasino, true);
    ui::text("Hai " + std::to_string(r.coins) + " coins. Si gioca solo con coins e cuori, mai con lo score.", a.x + 24, a.y + 64, 17,
             col::dim);
    struct Game { const char* name; const char* desc; };
    Game games[] = {
        {"Slot machine", "Tira la leva: tre simboli uguali e vinci coins, un sacchetto, una chiave o una bomba. 777 è una cassa."},
        {"Il pollo", "Attraversa la strada corsia per corsia: il moltiplicatore sale finché non incassi... o passa una macchina."},
        {"L'aereo", "Decolla e il moltiplicatore cresce. Incassa prima che l'aereo voli via, o perdi la puntata."},
    };
    float gap = 16, cw = (a.width - 48 - gap * 2) / 3, chh = 190;
    for (int i = 0; i < 3; ++i) {
        Rectangle card{a.x + 24 + float(i) * (cw + gap), a.y + 96, cw, chh};
        draw_offer_card(card, games[i].name, games[i].desc, kCasino);
        std::string label = i == 0 ? "GIOCA  ·  " + std::to_string(kSlotPrice) + " a giro" : "GIOCA";
        if (btn({card.x + 14, card.y + card.height - 54, card.width - 28, 42}, label, true, col::green, 18)) {
            c.view = i == 0 ? View::Slot : i == 1 ? View::Chicken : View::Aviator;
            c.chick = ChickenAnim{};
            PlaySound(app->snd.click);
        }
    }
    // I mendicanti
    struct Beggar { const char* name; const char* desc; std::string price; bool ok; Color accent; };
    Beggar beggars[] = {
        {"Mendicante", "Dagli qualche moneta: ogni tanto ricambia con un item.", "dona " + std::to_string(kBeggarPrice) + " coins",
         r.coins >= kBeggarPrice, col::orange},
        {"Mendicante del sangue", "Vuole mezzo cuore. In cambio coins, un sacchetto o una cassa.", "mezzo cuore", r.hearts > 1, col::red},
    };
    float bw = (a.width - 48 - gap) / 2, bh = 150, by = a.y + 96 + chh + 16;
    for (int i = 0; i < 2; ++i) {
        Rectangle card{a.x + 24 + float(i) * (bw + gap), by, bw, bh};
        draw_offer_card(card, beggars[i].name, beggars[i].desc, beggars[i].accent);
        if (btn({card.x + 14, card.y + card.height - 54, card.width - 28, 42}, beggars[i].price, beggars[i].ok, col::green, 18)) {
            std::vector<Offer> loot;
            std::vector<Event> events;
            c.text = gamble(app->game, i + 1, &loot, &events);
            c.loot = loot_text(loot);
            handle_events(events);
            PlaySound(loot.empty() ? app->snd.click : app->snd.coin);
            save_all();
        }
    }
    float y = by + bh + 16;
    if (!c.text.empty()) {
        ui::text(c.text, a.x + 24, y, 20, col::gold, true);
        if (!c.loot.empty()) ui::text("Ottieni: " + c.loot, a.x + 24, y + 30, 17, col::green);
    }
    if (btn({a.x + a.width - 244, a.y + 14, 220, 46}, "ESCI", true, col::panel_hi, 18) || back_pressed()) {
        c = Casino{};
        leave_node(app->game);
        save_all();
    }
}

} // namespace

void casino_demo(const std::string& what, double now) {
    Casino& c = cas();
    app->game.run.coins = 60;
    if (what == "slot" || what == "slotwin") {
        c.view = View::Slot;
        c.slot.text = "JACKPOT! Una cassa!";
        start_spin(5, what == "slotwin" ? now - 10 : now);
    } else if (what == "chicken" || what == "chickenhit") {
        c.view = View::Chicken;
        c.bet = 5;
        chicken_start(app->game, 5);
        app->game.run.mini_lane = 3;
        if (what == "chickenhit") {
            c.chick.hit = true, c.chick.from = 3, c.chick.to = 4, c.chick.t0 = now;
            app->game.run.mini = 0;
        }
    } else if (what == "aviator" || what == "aviatorcrash") {
        c.view = View::Aviator;
        c.plane.history = {1.32, 4.1, 1.05, 2.7, 17.2};
        aviator_start(app->game, 5, now - 9);
        app->game.run.mini_crash = what == "aviator" ? 50 : 2.3;
    }
}

void draw_gamble_panel(Rectangle a, double now) {
    Casino& c = cas();
    Run& r = app->game.run;
    // Una giocata ripresa da un salvataggio
    if (r.mini == 1 && c.view != View::Chicken) c.view = View::Chicken;
    if (r.mini == 2 && !c.plane.flying) {
        c.view = View::Aviator;
        c.plane.flying = true, c.plane.start = r.mini_start, c.plane.crash = r.mini_crash, c.plane.bet = r.mini_bet;
    }
    ui::panel(a, col::panel);
    switch (c.view) {
    case View::Lobby: draw_lobby(a); break;
    case View::Slot: draw_slot(a, now); break;
    case View::Chicken: draw_chicken_game(a, now); break;
    case View::Aviator: draw_aviator(a, now); break;
    }
}

} // namespace sapp
