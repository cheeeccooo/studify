// Sala giochi (§11): slot machine con i rulli, il pollo che attraversa la strada, l'aereo che vola via, i mendicanti.
// Gli esiti li decide il core (dal seed della run); qui ci sono solo le animazioni.
#include <algorithm>
#include <cmath>
#include <deque>

#include "ui/app_state.hpp"

namespace sapp {

namespace {

enum class View { Lobby, Slot, Chicken, Aviator, Roulette, Wheel };

struct SlotAnim {
    double t0 = -1;             // inizio del giro (-1: fermo)
    float rest[3] = {0, 4, 8};  // posizione dei rulli, in simboli
    float from[3] = {0, 4, 8};
    float to[3] = {0, 4, 8};
    int outcome = 0;
    std::string text, loot;
    std::vector<Offer> loot_items; // il bottino, da disegnare in icone
    double loot_t0 = 0;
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

struct RouletteAnim {
    double spin_t0 = -1;  // il tamburo che gira all'inizio
    float spin_from = 0, spin_to = 0;
    double pull_t0 = -1;  // il grilletto
    float angle = 0;      // rotazione del tamburo (gradi)
    bool bang = false;
    std::string msg;
    Color msg_col = col::text;
};

struct WheelAnim {
    std::vector<WheelBet> bets; // fiches sul tavolo: restano lì, giro dopo giro, finché non si tolgono
    double t0 = -1;             // inizio del giro
    float wheel0 = 0, wheel1 = 0; // rotazione della ruota (radianti)
    float ball1 = 0;              // angolo finale della pallina
    int number = -1;              // uscito (si mostra a fine giro)
    int won = 0, staked = 0;
    bool shown = true;
    std::deque<int> history;
};

struct Casino {
    View view = View::Lobby;
    int bet = 3;
    SlotAnim slot;
    ChickenAnim chick;
    PlaneAnim plane;
    RouletteAnim roul;
    WheelAnim wheel;
    std::string text, loot; // esito dei mendicanti
    std::vector<Offer> loot_items;
    double loot_t0 = 0;
};

Casino& cas() {
    static Casino c;
    return c;
}

constexpr Color kCasino{230, 130, 70, 255};
constexpr Color kInk{28, 20, 22, 255};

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

// La frase sotto il gioco, con il suo colore, e un suono
template <class Anim>
void say(Anim& a, const std::string& msg, Color c, const Sound& snd) {
    a.msg = msg, a.msg_col = c;
    PlaySound(snd);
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
        ui::triangle({p.x - z * 0.3f, p.y - z * 0.12f}, {p.x + z * 0.3f, p.y - z * 0.12f}, {p.x + z * 0.45f, p.y + z * 0.32f}, g);
        ui::triangle({p.x - z * 0.3f, p.y - z * 0.12f}, {p.x - z * 0.45f, p.y + z * 0.32f}, {p.x + z * 0.45f, p.y + z * 0.32f}, g);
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
    cas().slot.loot_t0 = 0;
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
        ui::clip_begin(int(w.x), int(w.y), int(w.width), int(w.height));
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
        ui::clip_end();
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
        s.loot_items = loot;
        handle_events(events);
        PlaySound(app->snd.click);
        start_spin(outcome, now);
        save_all();
    }
    y += 70;
    if (!spinning && s.announced && !s.text.empty()) {
        ui::text_center(s.text, a.x + a.width / 2, y, 24, s.outcome ? col::gold : col::dim, true);
        if (!s.loot.empty()) { // il bottino in icone, dal momento dell'annuncio
            if (s.loot_t0 <= 0) s.loot_t0 = GetTime(), loot_burst(s.loot_items, {a.x + a.width / 2, y + 60});
            float w = float(s.loot_items.size()) * 56;
            draw_loot_row(s.loot_items, a.x + a.width / 2 - w / 2, y + 34, 44, s.loot_t0);
        }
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
    ui::triangle({p.x + z * 0.82f, p.y - z * 0.72f}, {p.x + z * 0.82f, p.y - z * 0.52f}, {p.x + z * 1.12f, p.y - z * 0.62f}, orange);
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

// La strada del pollo: il marciapiede, le corsie con le strisce, il prato con il traguardo a scacchi
struct ChickenScene {
    Rectangle road;
    float side, lw, cy; // il marciapiede e il prato, la larghezza di una corsia, la linea del pollo
    float lane_x(int k) const { return k == 0 ? road.x + side / 2 : road.x + side + (float(k) - 0.5f) * lw; }
};

void draw_chicken_road(const ChickenScene& sc) {
    DrawRectangleRec(sc.road, Color{58, 58, 64, 255});
    DrawRectangleRec({sc.road.x, sc.road.y, sc.side, sc.road.height}, Color{120, 115, 110, 255});                        // marciapiede
    DrawRectangleRec({sc.road.x + sc.road.width - sc.side, sc.road.y, sc.side, sc.road.height}, Color{80, 150, 70, 255}); // prato
    for (int i = 0; i < 6; ++i) // scacchi del traguardo
        for (int k = 0; k < 2; ++k)
            if ((i + k) % 2)
                DrawRectangleRec({sc.road.x + sc.road.width - sc.side + float(k) * 14, sc.road.y + float(i) * 14, 14, 14}, WHITE);
    for (int i = 1; i < kChickenLanes; ++i) { // strisce
        float x = sc.road.x + sc.side + float(i) * sc.lw;
        for (float y = sc.road.y + 8; y < sc.road.y + sc.road.height; y += 34) DrawRectangleRec({x - 2, y, 4, 18}, Color{230, 230, 230, 200});
    }
    DrawRectangleLinesEx(sc.road, 2, kInk);
}

// I moltiplicatori in testa alle corsie: le superate in verde, la prossima in oro
void draw_lane_multipliers(const ChickenScene& sc, bool playing, int lane) {
    for (int i = 0; i < kChickenLanes; ++i) {
        float x = sc.road.x + sc.side + float(i) * sc.lw;
        bool next = playing && i == lane;
        bool passed = playing && i < lane;
        Rectangle chip{x + 4, sc.road.y - 38, sc.lw - 8, 30};
        DrawRectangleRounded(chip, 0.4f, 6, passed ? Color{60, 120, 70, 255} : next ? col::gold : col::panel_hi);
        ui::text_center(fmt_x(chicken_multiplier(i + 1)), x + sc.lw / 2, chip.y + 6, 16, next ? kInk : col::text, true);
    }
}

// Le macchine: due per corsia, metà scendono e metà salgono; dove sta il pollo (at) c'è la sbarra e si fermano; nella
// corsia dell'investimento arriva quella a tutta velocità
void draw_cars(const ChickenScene& sc, const ChickenAnim& ch, bool playing, int at, double now) {
    float cw = std::min(sc.lw * 0.62f, 46.f), chh = cw * 1.7f, span = sc.road.height + chh;
    ui::clip_begin(int(sc.road.x + sc.side), int(sc.road.y), int(sc.road.width - 2 * sc.side), int(sc.road.height));
    for (int i = 0; i < kChickenLanes; ++i) {
        bool down = i % 2 == 0;
        float x = sc.road.x + sc.side + (float(i) + 0.5f) * sc.lw;
        float v = 150 + 40 * float((i * 37) % 5);
        bool here = (playing || ch.t0 >= 0) && i + 1 == at && !ch.hit;
        bool killer_lane = ch.hit && i + 1 == ch.to;
        for (int j = 0; j < 2; ++j) {
            float off = std::fmod(float(now) * v + float(i) * 97 + float(j) * span / 2, span);
            float y = down ? sc.road.y - chh / 2 + off : sc.road.y + sc.road.height + chh / 2 - off;
            if (killer_lane) continue;
            if (here) { // fermi alla sbarra
                float stop = down ? sc.cy - 70 - chh / 2 : sc.cy + 70 + chh / 2;
                if (j > 0) continue;
                y = stop;
            }
            draw_car({x, y}, cw, chh, kCars[(i + j) % 5], down);
        }
        if (here) {
            float by = down ? sc.cy - 52 : sc.cy + 46;
            for (int s = 0; s < 4; ++s)
                DrawRectangleRec({x - sc.lw / 2 + 6 + float(s) * (sc.lw - 12) / 4, by, (sc.lw - 12) / 4, 7}, s % 2 ? kInk : Color{250, 200, 40, 255});
        }
        if (killer_lane) {
            float t = float(now - ch.t0);
            float k = std::clamp((t - 0.25f) / 0.35f, 0.f, 2.f);
            float y = down ? sc.road.y - chh + k * (sc.cy - sc.road.y + chh) : sc.road.y + sc.road.height + chh - k * (sc.road.y + sc.road.height - sc.cy + chh);
            draw_car({x, y}, cw, chh, Color{230, 50, 50, 255}, down);
        }
    }
    ui::clip_end();
}

// Il pollo dove sta (o a metà salto), schiacciato dopo l'investimento
void draw_chicken_at(const ChickenScene& sc, const ChickenAnim& ch, int at, double now) {
    float px = sc.lane_x(at), py = sc.cy;
    if (ch.t0 >= 0) {
        float t = std::clamp(float(now - ch.t0) / 0.3f, 0.f, 1.f);
        px = sc.lane_x(ch.from) + (sc.lane_x(ch.to) - sc.lane_x(ch.from)) * t;
        py = sc.cy - std::sin(t * PI) * 34;
    }
    bool squashed = ch.hit && (ch.t0 < 0 || now - ch.t0 > 0.55); // resta a terra finché non si riparte
    draw_chicken({px, py}, std::min(22.f, sc.lw * 0.32f), squashed);
    if (squashed) ui::text_center("SPLAT!", px, sc.cy - 80, 30, col::red, true);
}

// Il salto in una corsia: la mossa nel core, l'animazione e la frase
void chicken_jump(ChickenAnim& ch, int from, int bet, double now) {
    int res = chicken_step(app->game);
    ch.t0 = now, ch.from = from, ch.to = from + 1, ch.hit = res == 0;
    if (ch.hit) say(ch, (from == 0 ? "Investito alla prima corsia: persi " : "Investito! Persi ") + std::to_string(bet) + " coins.", col::red, app->snd.hurt);
    else if (from == 0) say(ch, "Prima corsia superata!", col::green, app->snd.click);
    else say(ch, "Corsia " + std::to_string(from + 1) + " superata: " + fmt_x(chicken_multiplier(from + 1)), col::green, app->snd.click);
    save_all();
}

void draw_chicken_game(Rectangle a, double now) {
    Casino& c = cas();
    ChickenAnim& ch = c.chick;
    Run& r = app->game.run;
    bool animating = ch.t0 >= 0 && now - ch.t0 < (ch.hit ? 1.4 : 0.32);
    if (ch.t0 >= 0 && !animating && !ch.hit) ch.t0 = -1;
    bool playing = r.mini == MiniGame::Chicken;

    ui::text("IL POLLO", a.x + 24, a.y + 18, 34, kCasino, true);
    ui::text("Una corsia alla volta: più avanzi, più vinci.", a.x + 190, a.y + 30, 16, col::dim);
    back_to_lobby(a.x + a.width - 224, a.y + 16, !playing && !animating);

    ChickenScene sc;
    sc.road = {a.x + 24, a.y + 110, a.width - 48, a.height - 110 - 150};
    sc.side = 64, sc.lw = (sc.road.width - 2 * sc.side) / kChickenLanes, sc.cy = sc.road.y + sc.road.height / 2;
    int at = playing ? r.mini_lane : 0; // la corsia raggiunta (o quella del salto)
    if (ch.t0 >= 0 || ch.hit) at = ch.to;
    draw_chicken_road(sc);
    draw_lane_multipliers(sc, playing, r.mini_lane);
    draw_cars(sc, ch, playing, at, now);
    draw_chicken_at(sc, ch, at, now);

    // Comandi
    float y = sc.road.y + sc.road.height + 22;
    draw_bet_chips(a.x + 24, y, !playing && !animating);
    float bx = a.x + 24 + 80 + 54 * 4 + 16;
    if (!playing) {
        bool can = !animating && r.coins >= c.bet;
        if ((btn({bx, y - 4, 260, 50}, "PARTI  ·  punta " + std::to_string(c.bet), can, col::green, 19) || (can && IsKeyPressed(KEY_SPACE))) &&
            chicken_start(app->game, c.bet)) {
            ch = ChickenAnim{};
            chicken_jump(ch, 0, c.bet, now);
        }
    } else {
        bool more = r.mini_lane < kChickenLanes;
        if (btn({bx, y - 4, 190, 50}, more ? "AVANTI  ·  " + fmt_x(chicken_multiplier(r.mini_lane + 1)) : "TRAGUARDO", more && !animating,
                col::orange, 19) ||
            (more && !animating && IsKeyPressed(KEY_SPACE)))
            chicken_jump(ch, r.mini_lane, r.mini_bet, now);
        int value = int(std::floor(r.mini_bet * chicken_multiplier(r.mini_lane)));
        if (btn({bx + 200, y - 4, 230, 50}, "INCASSA  " + std::to_string(value) + " coins", !animating, col::green, 19) ||
            (!animating && enter_pressed())) {
            std::vector<Offer> loot;
            int won = chicken_cashout(app->game, &loot);
            ch = ChickenAnim{};
            say(ch, "Incassati " + std::to_string(won) + " coins!", col::gold, app->snd.coin);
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
    ui::triangle(P(-0.2f, 0), P(-0.55f, -0.75f), P(0.05f, 0), dark);     // ala dietro
    ui::triangle(P(-1.0f, -0.1f), P(-1.15f, -0.5f), P(-0.8f, -0.1f), dark); // coda
    ui::triangle(P(-1.0f, -0.12f), P(0.9f, -0.12f), P(0.9f, 0.18f), red);   // fusoliera
    ui::triangle(P(-1.0f, -0.12f), P(0.9f, 0.18f), P(-0.9f, 0.12f), red);
    ui::triangle(P(0.9f, -0.12f), P(1.1f, 0.02f), P(0.9f, 0.18f), red);
    ui::triangle(P(-0.15f, 0.05f), P(-0.5f, 0.75f), P(0.15f, 0.05f), red); // ala davanti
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
        if (r.mini == MiniGame::Aviator) aviator_settle(app->game, now), save_all();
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
            ui::triangle(prev, q, {q.x, base}, Fade(curve, 0.22f));
            ui::triangle(prev, {q.x, base}, {prev.x, base}, Fade(curve, 0.22f));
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
        ui::clip_begin(int(g.x), int(g.y), int(g.width), int(g.height));
        draw_plane(tip, ang, 30);
        ui::clip_end();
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
            if (won > 0 || r.mini == MiniGame::None) {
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
// La roulette russa

// Il tamburo visto di fronte: sei camere, quella in alto è sotto il cane
void draw_cylinder(Vector2 c, float R, float angle_deg, bool bullet_up, float flash) {
    Color steel{150, 150, 160, 255}, dark{70, 70, 80, 255};
    DrawCircleV({c.x + 4, c.y + 6}, R, Fade(BLACK, 0.4f));
    DrawCircleV(c, R, steel);
    DrawRing(c, R - 6, R, 0, 360, 48, dark);
    for (int i = 0; i < kRouletteChambers; ++i) { // scanalature tra le camere
        float a = (angle_deg + 30 + 60.f * float(i)) * DEG2RAD - PI / 2;
        DrawCircleV({c.x + std::cos(a) * R * 0.98f, c.y + std::sin(a) * R * 0.98f}, R * 0.13f, col::panel);
    }
    for (int i = 0; i < kRouletteChambers; ++i) {
        float a = (angle_deg + 60.f * float(i)) * DEG2RAD - PI / 2;
        Vector2 h{c.x + std::cos(a) * R * 0.56f, c.y + std::sin(a) * R * 0.56f};
        DrawCircleV(h, R * 0.22f, Color{25, 22, 26, 255});
        DrawRing(h, R * 0.2f, R * 0.24f, 0, 360, 24, Color{110, 110, 120, 255});
        bool up = std::fabs(std::fmod(angle_deg + 60.f * float(i) + 3600.f, 360.f)) < 1.f;
        if (up && bullet_up) { // il fondello del proiettile
            DrawCircleV(h, R * 0.17f, Color{210, 160, 60, 255});
            DrawCircleV(h, R * 0.06f, Color{150, 100, 40, 255});
        }
    }
    DrawCircleV(c, R * 0.16f, dark);
    DrawCircleV(c, R * 0.07f, steel);
    // Il segno della camera che sparerà
    ui::triangle({c.x, c.y - R - 6}, {c.x - 12, c.y - R - 26}, {c.x + 12, c.y - R - 26}, col::red);
    if (flash > 0) DrawCircleV({c.x, c.y - R * 0.56f}, R * 0.6f * flash, Fade(Color{255, 220, 120, 255}, flash));
}

// La rivoltella di lato: il cane si alza e cade, dalla canna esce la fiammata
void draw_revolver(Vector2 p, float z, float hammer, float flash) {
    Color steel{160, 160, 170, 255}, dark{60, 60, 70, 255}, wood{120, 70, 40, 255};
    DrawRectangleRounded({p.x - z * 0.2f, p.y - z * 0.18f, z * 1.5f, z * 0.2f}, 0.4f, 6, steel); // canna
    DrawRectangleRec({p.x + z * 1.15f, p.y - z * 0.26f, z * 0.08f, z * 0.08f}, dark);            // mirino
    DrawRectangleRounded({p.x - z * 0.55f, p.y - z * 0.28f, z * 0.6f, z * 0.42f}, 0.25f, 6, steel); // tamburo
    for (int i = 0; i < 3; ++i)
        DrawLineEx({p.x - z * 0.5f, p.y - z * 0.16f + float(i) * z * 0.12f}, {p.x, p.y - z * 0.16f + float(i) * z * 0.12f}, 2, dark);
    DrawRectangleRounded({p.x - z * 0.8f, p.y - z * 0.26f, z * 0.3f, z * 0.36f}, 0.3f, 6, steel); // telaio
    // impugnatura
    ui::triangle({p.x - z * 0.82f, p.y + z * 0.05f}, {p.x - z * 0.5f, p.y + z * 0.08f}, {p.x - z * 0.98f, p.y + z * 0.75f}, wood);
    ui::triangle({p.x - z * 0.5f, p.y + z * 0.08f}, {p.x - z * 0.7f, p.y + z * 0.78f}, {p.x - z * 0.98f, p.y + z * 0.75f}, wood);
    DrawRing({p.x - z * 0.38f, p.y + z * 0.2f}, z * 0.1f, z * 0.14f, 0, 360, 20, dark); // ponticello
    DrawLineEx({p.x - z * 0.38f, p.y + z * 0.1f}, {p.x - z * 0.42f, p.y + z * 0.24f}, 3, dark); // grilletto
    // il cane: alzato (hammer = 1) o abbattuto (0)
    float ang = (-20.f - 55.f * hammer) * DEG2RAD;
    Vector2 piv{p.x - z * 0.72f, p.y - z * 0.22f};
    Vector2 tip{piv.x + std::cos(ang + PI) * z * 0.28f, piv.y + std::sin(ang + PI) * z * 0.28f};
    DrawLineEx(piv, tip, z * 0.07f, dark);
    if (flash > 0) {
        Vector2 m{p.x + z * 1.32f, p.y - z * 0.08f};
        for (int i = 0; i < 8; ++i) {
            float a = float(i) * PI / 4 + 0.3f;
            ui::triangle(m, {m.x + std::cos(a - 0.2f) * z * 0.15f, m.y + std::sin(a - 0.2f) * z * 0.15f},
                {m.x + std::cos(a) * z * 0.5f * flash, m.y + std::sin(a) * z * 0.5f * flash}, Color{255, 200, 80, 255});
        }
        DrawCircleV(m, z * 0.16f * flash, Color{255, 245, 200, 255});
    }
}

void draw_roulette(Rectangle a, double now) {
    Casino& c = cas();
    RouletteAnim& ro = c.roul;
    Run& r = app->game.run;
    bool spinning = ro.spin_t0 >= 0 && now - ro.spin_t0 < 1.6;
    bool pulling = ro.pull_t0 >= 0 && now - ro.pull_t0 < (ro.bang ? 1.2 : 0.45);
    bool busy = spinning || pulling;
    bool playing = r.mini == MiniGame::Roulette;

    ui::text("ROULETTE RUSSA", a.x + 24, a.y + 18, 34, kCasino, true);
    ui::text("Un colpo in sei camere. Più tiri, più vinci.", a.x + 300, a.y + 30, 16, col::dim);
    back_to_lobby(a.x + a.width - 224, a.y + 16, !playing && !busy);

    // Moltiplicatori
    float cx0 = a.x + 24;
    for (int k = 1; k < kRouletteChambers; ++k) {
        bool next = playing && k == r.mini_lane + 1, passed = playing && k <= r.mini_lane;
        Rectangle chip{cx0 + float(k - 1) * 96, a.y + 70, 88, 30};
        DrawRectangleRounded(chip, 0.4f, 6, passed ? Color{60, 120, 70, 255} : next ? col::gold : col::panel_hi);
        ui::text_center(fmt_x(roulette_multiplier(k)), chip.x + chip.width / 2, chip.y + 6, 16, next ? kInk : col::text, true);
    }

    // Rotazione del tamburo: giro iniziale, poi 60 gradi a ogni colpo a vuoto
    float angle = ro.angle;
    if (spinning) {
        float t = float(now - ro.spin_t0) / 1.6f;
        float e = 1 - (1 - t) * (1 - t) * (1 - t);
        angle = ro.spin_from + (ro.spin_to - ro.spin_from) * e;
    } else if (ro.spin_t0 >= 0) {
        ro.angle = angle = ro.spin_to;
        ro.spin_t0 = -1;
    }
    float hammer = playing && !pulling ? 1.f : 0.f, flash = 0;
    bool bullet_up = false;
    if (ro.pull_t0 >= 0) {
        float t = float(now - ro.pull_t0);
        hammer = t < 0.12f ? 1 - t / 0.12f : 0;
        if (ro.bang) {
            flash = t > 0.12f && t < 0.6f ? 1 - (t - 0.12f) / 0.48f : 0;
            bullet_up = true;
        } else if (t > 0.15f && t < 0.45f) {
            angle = ro.angle - 60.f * (1 - (t - 0.15f) / 0.3f);
        } else if (t >= 0.45f) {
            hammer = playing ? 1.f : 0.f;
        }
        if (!pulling && !ro.bang) ro.pull_t0 = -1;
    }
    float shake = flash > 0 ? std::sin(float(now) * 90) * 8 * flash : 0;
    Rectangle stage{a.x + 24, a.y + 112, a.width - 48, a.height - 112 - 150};
    DrawRectangleRounded(stage, 0.04f, 6, Color{30, 18, 20, 255});
    float R = std::min(stage.height * 0.36f, 120.f);
    draw_cylinder({stage.x + stage.width * 0.27f + shake, stage.y + stage.height / 2 + 10}, R, angle, bullet_up, flash);
    draw_revolver({stage.x + stage.width * 0.6f + shake, stage.y + stage.height * 0.38f},
                  std::min({stage.width * 0.26f, stage.height * 0.6f, 200.f}), hammer, flash);
    if (ro.bang && ro.pull_t0 >= 0) {
        if (flash > 0) DrawRectangleRec(stage, Fade(col::red, 0.35f * flash));
        ui::text_center("BANG!", stage.x + stage.width / 2, stage.y + 14, 48, col::red, true);
    } else if (ro.pull_t0 >= 0 && !ro.bang && now - ro.pull_t0 < 0.6) {
        ui::text_center("click", stage.x + stage.width * 0.62f, stage.y + 18, 26, col::dim, true);
    }

    // Comandi
    float y = stage.y + stage.height + 22;
    draw_bet_chips(a.x + 24, y, !playing && !busy);
    float bx = a.x + 24 + 80 + 54 * 4 + 16;
    if (!playing) {
        bool can = !busy && r.coins >= c.bet;
        if (btn({bx, y - 4, 300, 50}, "GIRA IL TAMBURO  ·  punta " + std::to_string(c.bet), can, col::green, 18) ||
            (can && IsKeyPressed(KEY_SPACE))) {
            if (roulette_start(app->game, c.bet)) {
                float base = std::fmod(ro.angle, 360.f);
                ro = RouletteAnim{};
                ro.spin_t0 = now, ro.spin_from = base, ro.spin_to = 360.f * 4 + 60.f * float(GetRandomValue(0, 5));
                say(ro, "Il tamburo gira... nessuno sa dov'è il colpo.", col::dim, app->snd.click);
                save_all();
            }
        }
    } else {
        bool more = r.mini_lane < kRouletteChambers - 1;
        if (btn({bx, y - 4, 200, 50}, more ? "TIRA  ·  " + fmt_x(roulette_multiplier(r.mini_lane + 1)) : "BASTA COSÌ", more && !busy,
                col::red, 18) ||
            (more && !busy && IsKeyPressed(KEY_SPACE))) {
            std::vector<Event> events;
            int bet = r.mini_bet;
            int res = roulette_pull(app->game, &events);
            ro.pull_t0 = now, ro.bang = res == 0;
            if (res == 0) {
                ro.msg = "BANG! Persi " + std::to_string(bet) + " coins e un cuore.", ro.msg_col = col::red;
                bool died = false;
                for (const auto& e : events) died = died || e.type == EventType::Death;
                if (died) ro.msg = "BANG! Era l'ultimo cuore.";
            } else {
                ro.angle += 60;
                say(ro, "Click. Salvo: " + fmt_x(roulette_multiplier(r.mini_lane)), col::green, app->snd.click);
            }
            handle_events(events);
            save_all();
        }
        int value = int(std::floor(r.mini_bet * roulette_multiplier(r.mini_lane)));
        if (btn({bx + 210, y - 4, 230, 50}, "INCASSA  " + std::to_string(value) + " coins", r.mini_lane > 0 && !busy, col::green, 18) ||
            (r.mini_lane > 0 && !busy && enter_pressed())) {
            int won = roulette_cashout(app->game, nullptr);
            say(ro, "Incassati " + std::to_string(won) + " coins. Meglio fermarsi.", col::gold, app->snd.coin);
            ro.bang = false, ro.pull_t0 = -1;
            save_all();
        }
    }
    if (!busy && ro.bang) ro.pull_t0 = -1;
    if (!ro.msg.empty()) ui::text(ro.msg, a.x + 24, y + 56, 19, ro.msg_col, true);
    ui::text_right("Con il BANG perdi anche un cuore intero: con l'ultimo si muore", a.x + a.width - 24, y + 60, 15, col::red);
}

// ---------------------------------------------------------------------------------------------------------------
// La roulette

constexpr float kWheelSpin = 4.5f;
constexpr Color kFelt{20, 95, 55, 255};
constexpr Color kRed{200, 30, 40, 255};
constexpr Color kBlack{25, 22, 26, 255};

Color pocket_color(int n) { return n == 0 ? Color{30, 150, 70, 255} : wheel_red(n) ? kRed : kBlack; }

float ease_cubic(float t) { return 1 - (1 - t) * (1 - t) * (1 - t); }

void draw_wheel(Vector2 c, float R, float rot, float ball_ang, float ball_r, bool ball) {
    float step = 2 * PI / 37;
    DrawCircleV({c.x + 5, c.y + 7}, R + 14, Fade(BLACK, 0.4f));
    DrawCircleV(c, R + 14, Color{110, 65, 35, 255}); // bordo di legno
    DrawRing(c, R + 10, R + 14, 0, 360, 72, Color{80, 45, 25, 255});
    for (int i = 0; i < 37; ++i) {
        float a0 = rot + float(i) * step - step / 2, a1 = a0 + step;
        DrawRing(c, R * 0.62f, R, a0 * RAD2DEG, a1 * RAD2DEG, 4, pocket_color(kWheelOrder[i]));
        float am = (a0 + a1) / 2;
        Vector2 tp{c.x + std::cos(am) * R * 0.86f, c.y + std::sin(am) * R * 0.86f};
        std::string s = std::to_string(kWheelOrder[i]);
        Vector2 m = ui::measure(s, 12, true);
        ui::text(s, tp.x - m.x / 2, tp.y - m.y / 2, 12, WHITE, true);
        DrawLineEx({c.x + std::cos(a0) * R * 0.62f, c.y + std::sin(a0) * R * 0.62f}, {c.x + std::cos(a0) * R, c.y + std::sin(a0) * R}, 1,
                   Color{200, 170, 90, 255});
    }
    DrawCircleV(c, R * 0.62f, Color{120, 75, 40, 255});
    DrawCircleV(c, R * 0.42f, Color{90, 55, 30, 255});
    for (int k = 0; k < 4; ++k) { // la croce al centro
        float a = rot + float(k) * PI / 2;
        DrawLineEx(c, {c.x + std::cos(a) * R * 0.38f, c.y + std::sin(a) * R * 0.38f}, 5, Color{210, 180, 90, 255});
    }
    DrawCircleV(c, R * 0.1f, Color{230, 200, 110, 255});
    if (ball) {
        Vector2 b{c.x + std::cos(ball_ang) * ball_r, c.y + std::sin(ball_ang) * ball_r};
        DrawCircleV({b.x + 2, b.y + 2}, 7, Fade(BLACK, 0.4f));
        DrawCircleV(b, 7, Color{245, 245, 245, 255});
        DrawCircleV({b.x - 2, b.y - 2}, 2.5f, WHITE);
    }
}

// Il tavolo: celle cliccabili. Ritorna la puntata della cella cliccata (amount 0 se nessuna)
struct Cell {
    Rectangle r;
    WheelBet bet;
    std::string label;
    Color c;
};

std::vector<Cell> table_cells(Rectangle t) {
    std::vector<Cell> cells;
    float cw = t.width / 13, ch = 34;
    cells.push_back({{t.x, t.y, cw, ch * 3}, {WheelBetKind::Number, 0, 0}, "0", pocket_color(0)});
    for (int n = 1; n <= 36; ++n) {
        int col = (n - 1) / 3, row = 2 - (n - 1) % 3; // come sul tappeto vero: 3 in alto
        cells.push_back({{t.x + cw * float(col + 1), t.y + ch * float(row), cw, ch}, {WheelBetKind::Number, n, 0}, std::to_string(n),
                         pocket_color(n)});
    }
    float y = t.y + ch * 3, w4 = cw * 4;
    const char* dz[] = {"1ª 12", "2ª 12", "3ª 12"};
    WheelBetKind dk[] = {WheelBetKind::Dozen1, WheelBetKind::Dozen2, WheelBetKind::Dozen3};
    for (int i = 0; i < 3; ++i) cells.push_back({{t.x + cw + w4 * float(i), y, w4, ch}, {dk[i], 0, 0}, dz[i], kFelt});
    y += ch;
    float w2 = cw * 2;
    struct O { WheelBetKind k; const char* l; Color c; };
    O outs[] = {{WheelBetKind::Low, "1-18", kFelt},  {WheelBetKind::Even, "PARI", kFelt},   {WheelBetKind::Red, "ROSSO", kRed},
                {WheelBetKind::Black, "NERO", kBlack}, {WheelBetKind::Odd, "DISPARI", kFelt}, {WheelBetKind::High, "19-36", kFelt}};
    for (int i = 0; i < 6; ++i) cells.push_back({{t.x + cw + w2 * float(i), y, w2, ch}, {outs[i].k, 0, 0}, outs[i].l, outs[i].c});
    return cells;
}

bool same_spot(const WheelBet& a, const WheelBet& b) {
    return a.kind == b.kind && (a.kind != WheelBetKind::Number || a.number == b.number);
}

int staked(const std::vector<WheelBet>& bets) {
    int s = 0;
    for (const auto& b : bets) s += b.amount;
    return s;
}

void draw_chip(Vector2 p, int amount) {
    Color c = amount >= 10 ? col::purple : amount >= 5 ? col::blue : amount >= 3 ? col::orange : col::text;
    DrawCircleV({p.x + 1, p.y + 2}, 11, Fade(BLACK, 0.5f));
    DrawCircleV(p, 11, c);
    DrawRing(p, 7, 9, 0, 360, 20, WHITE);
    std::string s = std::to_string(amount);
    Vector2 m = ui::measure(s, 11, true);
    ui::text(s, p.x - m.x / 2, p.y - m.y / 2, 11, kInk, true);
}

void wheel_go(double now) {
    WheelAnim& wh = cas().wheel;
    int n = 0, total = staked(wh.bets);
    std::vector<Offer> loot;
    int won = wheel_spin(app->game, wh.bets, &n, &loot);
    if (won < 0) return;
    wh.number = n, wh.won = won, wh.staked = total, wh.shown = false;
    wh.t0 = now;
    wh.wheel0 = std::fmod(wh.wheel1, 2 * PI);
    wh.wheel1 = wh.wheel0 + 2 * PI * 2.5f + float(GetRandomValue(0, 360)) * DEG2RAD;
    int idx = int(std::find(std::begin(kWheelOrder), std::end(kWheelOrder), n) - std::begin(kWheelOrder));
    wh.ball1 = wh.wheel1 + float(idx) * 2 * PI / 37; // la pallina finisce nella casella del numero
    PlaySound(app->snd.click);
    save_all();
}

void draw_wheel_game(Rectangle a, double now) {
    Casino& c = cas();
    WheelAnim& wh = c.wheel;
    Run& r = app->game.run;
    bool spinning = wh.t0 >= 0 && now - wh.t0 < kWheelSpin;
    if (wh.t0 >= 0 && !spinning && !wh.shown) {
        wh.shown = true;
        wh.history.push_front(wh.number);
        if (wh.history.size() > 12) wh.history.pop_back();
        PlaySound(wh.won > 0 ? app->snd.coin : app->snd.click);
        if (wh.won >= 30) spawn_confetti(100);
    }

    ui::text("ROULETTE", a.x + 24, a.y + 18, 34, kCasino, true);
    ui::text("Metti le fiches e gira: lo 0 batte le chance semplici.", a.x + 200, a.y + 30, 15, col::dim);
    back_to_lobby(a.x + a.width - 224, a.y + 16, !spinning);

    // Ultimi numeri usciti
    float hx = a.x + 24;
    for (int n : wh.history) {
        DrawRectangleRounded({hx, a.y + 66, 30, 24}, 0.3f, 4, pocket_color(n));
        ui::text_center(std::to_string(n), hx + 15, a.y + 70, 14, WHITE, true);
        hx += 34;
    }

    // La ruota
    float R = std::min(150.f, (a.height - 260) / 2);
    Vector2 wc{a.x + 24 + R + 16, a.y + 104 + R + 16};
    float rot = wh.wheel1, ball_ang = wh.ball1, ball_r = R * 0.72f;
    bool ball = wh.t0 >= 0;
    if (spinning) {
        float t = float(now - wh.t0) / kWheelSpin, e = ease_cubic(t);
        rot = wh.wheel0 + (wh.wheel1 - wh.wheel0) * e;
        // La pallina gira al contrario sul bordo e scende nella casella solo alla fine, con qualche rimbalzo
        ball_ang = wh.ball1 + (1 - ease_cubic(std::min(1.f, t * 1.08f))) * 2 * PI * 6;
        float drop = std::clamp((t - 0.62f) / 0.3f, 0.f, 1.f);
        ball_r = R * (0.95f - 0.23f * drop) + std::sin(t * 60) * 5 * drop * (1 - drop) * 4;
    }
    draw_wheel(wc, R, rot, ball_ang, ball_r, ball);

    // Il tavolo
    float tx = wc.x + R + 34;
    Rectangle t{tx, a.y + 110, a.x + a.width - 24 - tx, 0};
    auto cells = table_cells(t);
    for (const Cell& cell : cells) {
        DrawRectangleRec(cell.r, cell.c);
        DrawRectangleLinesEx(cell.r, 1, Color{230, 220, 190, 160});
        bool hover = ui::input_enabled() && !spinning && CheckCollisionPointRec(GetMousePosition(), cell.r);
        if (hover) DrawRectangleRec(cell.r, Fade(WHITE, 0.18f));
        bool hit = wh.shown && wh.number >= 0 && wheel_payout({cell.bet.kind, cell.bet.number, 1}, wh.number) > 0;
        if (hit && !spinning) DrawRectangleLinesEx(cell.r, 3, col::gold);
        Vector2 m = ui::measure(cell.label, 14, true);
        ui::text(cell.label, cell.r.x + (cell.r.width - m.x) / 2, cell.r.y + (cell.r.height - m.y) / 2, 14, WHITE, true);
        if (hover) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            bool add = IsMouseButtonReleased(MOUSE_BUTTON_LEFT), remove = IsMouseButtonReleased(MOUSE_BUTTON_RIGHT);
            if (add && r.coins - staked(wh.bets) >= c.bet) {
                auto it = std::find_if(wh.bets.begin(), wh.bets.end(), [&](const WheelBet& b) { return same_spot(b, cell.bet); });
                if (it != wh.bets.end()) it->amount += c.bet;
                else wh.bets.push_back({cell.bet.kind, cell.bet.number, c.bet});
                PlaySound(app->snd.click);
            }
            if (remove)
                wh.bets.erase(std::remove_if(wh.bets.begin(), wh.bets.end(), [&](const WheelBet& b) { return same_spot(b, cell.bet); }),
                              wh.bets.end());
        }
    }
    for (const auto& b : wh.bets)
        for (const Cell& cell : cells)
            if (same_spot(b, cell.bet)) draw_chip({cell.r.x + cell.r.width - 12, cell.r.y + cell.r.height / 2}, b.amount);
    float ty = t.y + 34 * 5 + 12;
    ui::text("Clic: metti una fiche  ·  clic destro: toglila  ·  numero 35 a 1, dozzina 2 a 1, il resto 1 a 1", t.x, ty, 13, col::dim);

    // Risultato
    if (wh.shown && wh.number >= 0 && !spinning) {
        std::string s = "Uscito " + std::to_string(wh.number) + (wh.number == 0 ? " VERDE" : wheel_red(wh.number) ? " ROSSO" : " NERO");
        s += wh.won > 0 ? "  ·  vinci " + std::to_string(wh.won) + " coins" : "  ·  persi " + std::to_string(wh.staked) + " coins";
        ui::text(s, t.x, ty + 26, 20, wh.won > 0 ? col::gold : col::dim, true);
    } else if (spinning) {
        ui::text("Rien ne va plus...", t.x, ty + 26, 20, col::dim, true);
    }

    // Comandi
    float y = a.y + a.height - 70;
    draw_bet_chips(a.x + 24, y, !spinning);
    float bx = a.x + 24 + 80 + 54 * 4 + 16;
    int total = staked(wh.bets);
    bool can = !spinning && total > 0 && r.coins >= total;
    if (btn({bx, y - 4, 200, 50}, total ? "GIRA  ·  " + std::to_string(total) + " coins" : "GIRA", can, col::green, 18) ||
        (can && IsKeyPressed(KEY_SPACE)))
        wheel_go(now);
    if (btn({bx + 210, y - 4, 120, 50}, "TOGLI", !spinning && !wh.bets.empty(), col::panel_hi, 16)) wh.bets.clear();
    if (!wh.bets.empty() && r.coins < total && !spinning)
        ui::text("Non bastano le coins per rigiocare queste fiches", bx, y + 52, 14, col::orange);
}

// ---------------------------------------------------------------------------------------------------------------
// Ingresso

void draw_lobby(Rectangle a) {
    Casino& c = cas();
    Run& r = app->game.run;
    ui::text("SALA GIOCHI", a.x + 24, a.y + 18, 36, kCasino, true);
    struct Game { const char* name; const char* desc; };
    Game games[] = {
        {"Slot machine", "Tre simboli uguali vincono. 777 è una cassa."},
        {"Il pollo", "Più corsie attraversi, più vinci."},
        {"L'aereo", "Incassa prima che voli via."},
        {"Roulette", "Rosso o nero, pari o dispari, numeri."},
        {"Roulette russa", "Un colpo su sei: il BANG costa un cuore."},
    };
    float gap = 12, cw = (a.width - 48 - gap * 4) / 5, chh = 200;
    for (int i = 0; i < 5; ++i) {
        Rectangle card{a.x + 24 + float(i) * (cw + gap), a.y + 96, cw, chh};
        float t = float(GetTime());
        draw_offer_card(card, games[i].name, games[i].desc, kCasino, [&](Vector2 p, float z) { // ogni gioco con la sua figura
            if (i == 0) draw_symbol(5, p, z * 0.8f);
            else if (i == 1) draw_chicken({p.x, p.y + z * 0.1f + std::fabs(std::sin(t * 4)) * -6}, z * 0.42f, false);
            else if (i == 2) draw_plane({p.x, p.y + std::sin(t * 2) * 4}, -0.3f, z * 0.5f);
            else if (i == 3) draw_wheel(p, z * 0.48f, t * 40, 0, 0, false);
            else draw_revolver({p.x - z * 0.1f, p.y}, z * 0.45f, 0, 0);
        }, true);
        static const Target game_target[] = {Target::Slot, Target::Chicken, Target::Aviator, Target::Roulette, Target::Russian};
        bool broken = is_exploded(r, game_target[i]);
        if (broken) { // il relitto: la carta opaca, il fumo e il cartello
            DrawRectangleRounded(card, 0.08f, 8, Fade(BLACK, 0.62f));
            draw_smoke({card.x + card.width / 2, card.y + 90}, 70, t + float(i));
            DrawLineEx({card.x + card.width * 0.3f, card.y + 30}, {card.x + card.width * 0.55f, card.y + 110}, 3, Color{20, 16, 16, 255});
            Rectangle sign{card.x + 10, card.y + card.height / 2 - 20, card.width - 20, 34};
            DrawRectanglePro({sign.x + sign.width / 2, sign.y + sign.height / 2, sign.width, sign.height}, {sign.width / 2, sign.height / 2}, -6,
                             Color{230, 200, 60, 255});
            ui::text_center("OUT OF SERVICE", sign.x + sign.width / 2, sign.y + 8, 16, kInk, true);
        }
        bomb_target(game_target[i], card);
        std::string label = "GIOCA";
        if (btn({card.x + 14, card.y + card.height - 54, card.width - 28, 42}, label, !broken, col::green, 18)) {
            View views[] = {View::Slot, View::Chicken, View::Aviator, View::Wheel, View::Roulette};
            c.view = views[i];
            c.chick = ChickenAnim{};
            PlaySound(app->snd.click);
        }
    }
    // I mendicanti
    struct Beggar { const char* name; const char* desc; std::string price; bool ok; Color accent; };
    bool here[4] = {beggar_here(r, 1), beggar_here(r, 2), beggar_here(r, 3), beggar_here(r, 4)};
    Beggar beggars[] = {
        {"Mendicante", "Dagli qualche moneta: prima o poi ti regala un item e se ne va.",
         here[0] ? std::to_string(kBeggarPrice) + " coins" : "se n'è andato", here[0] && r.coins >= kBeggarPrice, col::orange},
        {"Del sangue", "Il mendicante del sangue: mezzo cuore alla volta, anche l'ultimo: ti può uccidere. Coins o contenitori, poi un item.",
         !here[1] ? "se n'è andato" : r.hearts <= 1 ? "mezzo cuore: L'ULTIMO" : "mezzo cuore", here[1], col::red},
        {"Delle chiavi", "Il mendicante delle chiavi: una chiave alla volta: sacchetti e casse, poi un item.",
         here[2] ? "1 chiave" : "se n'è andato", here[2] && r.keys > 0, Color{90, 120, 200, 255}},
        {"Delle bombe", "Il mendicante delle bombe: una bomba alla volta: monete, chiavi e sacchetti, poi un item.",
         here[3] ? "1 bomba" : "se n'è andato", here[3] && r.bombs > 0, Color{130, 150, 70, 255}},
    };
    float bw = (a.width - 48 - gap * 3) / 4, bh = 172, by = a.y + 96 + chh + 16;
    for (int i = 0; i < 4; ++i) {
        Rectangle card{a.x + 24 + float(i) * (bw + gap), by, bw, bh};
        bool is_here = here[i];
        static const Target beggar_target[] = {Target::Beggar, Target::BloodBeggar, Target::KeyBeggar, Target::BombBeggar};
        bool crater = is_exploded(r, beggar_target[i]); // al suo posto un cratere fumante
        draw_offer_card(card, beggars[i].name, beggars[i].desc, beggars[i].accent, [&](Vector2 p, float z) {
            if (crater) draw_crater(p, z, float(GetTime()) + float(i));
            else draw_beggar_icon(p, z, float(GetTime()), i, !is_here);
        }, true);
        if (crater) beggars[i].price = "un cratere";
        bomb_target(beggar_target[i], card);
        if (!is_here) DrawRectangleRounded(card, 0.08f, 8, Fade(BLACK, 0.5f));
        if (btn({card.x + 14, card.y + card.height - 54, card.width - 28, 42}, beggars[i].price, beggars[i].ok, col::green, 18)) {
            std::vector<Offer> loot;
            std::vector<Event> events;
            c.text = gamble(app->game, i + 1, &loot, &events);
            c.loot = loot_text(loot);
            c.loot_items = loot;
            c.loot_t0 = GetTime();
            loot_burst(loot, {card.x + card.width / 2, card.y + 40});
            handle_events(events);
            PlaySound(loot.empty() ? app->snd.click : app->snd.coin);
            save_all();
        }
    }
    float y = by + bh + 16;
    if (!c.text.empty()) {
        ui::text(c.text, a.x + 24, y, 20, col::gold, true);
        if (!c.loot.empty()) draw_loot_row(c.loot_items, a.x + 24, y + 30, 44, c.loot_t0);
    }
    draw_room_statue({a.x + a.width - 244 - 92, a.y + 2, 80, 76});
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
            app->game.run.mini = MiniGame::None;
        }
    } else if (what == "wheel" || what == "wheelspin" || what == "wheelmid") {
        c.view = View::Wheel;
        c.wheel.bets = {{WheelBetKind::Red, 0, 5}, {WheelBetKind::Number, 17, 3}, {WheelBetKind::Dozen2, 0, 1}};
        c.wheel.history = {17, 0, 32, 5};
        if (what == "wheelspin") wheel_go(now - 6); // giro già finito: si vede il risultato
        if (what == "wheelmid") wheel_go(now - 1.5);
    } else if (what == "roulette" || what == "roulettebang") {
        c.view = View::Roulette;
        c.bet = 5;
        roulette_start(app->game, 5);
        app->game.run.mini_lane = 2;
        c.roul.angle = 120;
        if (what == "roulettebang") c.roul.bang = true, c.roul.pull_t0 = now + 0.2, app->game.run.mini = MiniGame::None,
                                    c.roul.msg = "BANG! Persi 5 coins e un cuore.", c.roul.msg_col = col::red;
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
    if (r.mini == MiniGame::Chicken && c.view != View::Chicken) c.view = View::Chicken;
    if (r.mini == MiniGame::Roulette && c.view != View::Roulette) c.view = View::Roulette;
    if (r.mini == MiniGame::Aviator && !c.plane.flying) {
        c.view = View::Aviator;
        c.plane.flying = true, c.plane.start = r.mini_start, c.plane.crash = r.mini_crash, c.plane.bet = r.mini_bet;
    }
    ui::panel(a, col::panel);
    switch (c.view) {
    case View::Lobby: draw_lobby(a); break;
    case View::Slot: draw_slot(a, now); break;
    case View::Chicken: draw_chicken_game(a, now); break;
    case View::Aviator: draw_aviator(a, now); break;
    case View::Roulette: draw_roulette(a, now); break;
    case View::Wheel: draw_wheel_game(a, now); break;
    }
}

} // namespace sapp
