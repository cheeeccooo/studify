// Le icone della run, disegnate a mano con le forme di raylib (niente file): item, pickup, contenitori, eventi,
// mendicanti. Ognuna sta in un quadrato di lato s centrato in c e si muove un po' da ferma (t: secondi). Qui stanno
// anche la fila del bottino (icone con la quantità, il nome al passaggio del mouse) e il volo di ciò che si prende verso
// il suo posto nella barra in alto.
#include <algorithm>
#include <cmath>
#include <map>

#include "ui/app_state.hpp"

namespace sapp {

namespace {

const Color kInk{30, 24, 26, 255}, kWood{122, 78, 44, 255}, kWoodDark{84, 52, 30, 255}, kPaper{236, 224, 196, 255};
const Color kSteel{150, 156, 166, 255}, kSteelDark{92, 98, 110, 255}, kSkin{232, 190, 150, 255}, kPink{240, 150, 170, 255};

// Coordinate nel quadrato dell'icona: u, v da -0,5 a 0,5
// Con una cattura attiva le forme non si disegnano: si registrano, in coordinate dell'icona (per rifarle in 3D)
std::vector<IconShape>* g_capture = nullptr;

struct Box {
    Vector2 c;
    float s;
    float x(float u) const { return c.x + u * s; }
    float y(float v) const { return c.y + v * s; }
    Vector2 p(float u, float v) const { return {x(u), y(v)}; }
    void circle(float u, float v, float r, Color col) const {
        if (g_capture) return g_capture->push_back({IconShape::Circle, {u, v, r}, col});
        DrawCircleV(p(u, v), r * s, col);
    }
    void rect(float u, float v, float w, float h, Color col, float round = 0) const {
        if (g_capture) return g_capture->push_back({IconShape::Rect, {u, v, w, h, round}, col});
        Rectangle r{x(u), y(v), w * s, h * s};
        if (round > 0) DrawRectangleRounded(r, round, 6, col);
        else DrawRectangleRec(r, col);
    }
    void line(float u1, float v1, float u2, float v2, float w, Color col) const {
        if (g_capture) return g_capture->push_back({IconShape::Line, {u1, v1, u2, v2, w}, col});
        DrawLineEx(p(u1, v1), p(u2, v2), std::max(1.f, w * s), col);
    }
    void tri(float u1, float v1, float u2, float v2, float u3, float v3, Color col) const {
        if (g_capture) return g_capture->push_back({IconShape::Tri, {u1, v1, u2, v2, u3, v3}, col});
        ui::triangle(p(u1, v1), p(u2, v2), p(u3, v3), col);
    }
    void glyph(const std::string& g, float v, float size, Color col) const {
        if (g_capture) return;
        ui::text_center(g, c.x, y(v), size * s, col, true);
    }
    void ring(float u, float v, float r, float w, Color col) const {
        if (g_capture) return g_capture->push_back({IconShape::Ring, {u, v, r, w}, col});
        DrawRing(p(u, v), (r - w / 2) * s, (r + w / 2) * s, 0, 360, 32, col);
    }
};

void heart(const Box& b, Color col) {
    b.circle(-0.17f, -0.12f, 0.2f, col);
    b.circle(0.17f, -0.12f, 0.2f, col);
    b.tri(-0.36f, -0.04f, 0.36f, -0.04f, 0, 0.4f, col);
    b.circle(-0.2f, -0.17f, 0.06f, Fade(WHITE, 0.55f));
}

void coin(const Box& b, float u, float v, float r, float t) {
    b.circle(u, v, r, Color{196, 140, 30, 255});
    b.circle(u, v, r * 0.82f, col::gold);
    b.circle(u, v, r * 0.5f, Color{250, 214, 110, 255});
    float g = std::fmod(t * 0.7f + u, 2.f);
    if (g < 0.3f) b.line(u - r * 0.5f + g * r * 2, v - r * 0.6f, u - r * 0.9f + g * r * 2, v + r * 0.6f, 0.04f, Fade(WHITE, 0.8f));
}

void chest(const Box& b, Color body, Color band, bool open) {
    b.rect(-0.38f, -0.06f, 0.76f, 0.4f, body, 0.15f);
    if (open) b.rect(-0.38f, -0.36f, 0.76f, 0.2f, Fade(body, 0.85f), 0.4f);
    else b.rect(-0.38f, -0.3f, 0.76f, 0.3f, body, 0.5f);
    b.rect(-0.38f, -0.08f, 0.76f, 0.06f, band);
    b.rect(-0.07f, -0.14f, 0.14f, 0.18f, band, 0.3f);
    b.circle(0, -0.04f, 0.03f, kInk);
}

// Le icone degli item della V1.5. false se l'id non è tra questi
bool item_icon_v15(const std::string& id, const Box& b, float t) {
    const Color marble{236, 234, 228, 255}, gold = col::gold, blood{150, 12, 24, 255};
    if (id == "zaino") { // uno zaino con due tasche
        b.rect(-0.3f, -0.3f, 0.6f, 0.7f, Color{70, 110, 70, 255}, 0.3f);
        b.ring(0, -0.32f, 0.12f, 0.05f, Color{50, 80, 50, 255});
        b.rect(-0.22f, 0.06f, 0.2f, 0.22f, Color{56, 90, 56, 255}, 0.2f), b.rect(0.02f, 0.06f, 0.2f, 0.22f, Color{56, 90, 56, 255}, 0.2f);
        b.line(-0.3f, -0.08f, 0.3f, -0.08f, 0.03f, Color{50, 80, 50, 255});
    } else if (id == "piuma") {
        float sw = std::sin(t * 1.5f) * 0.03f;
        b.tri(-0.24f + sw, 0.36f, 0.2f + sw, -0.4f, 0.08f + sw, 0.2f, WHITE);
        b.tri(-0.24f + sw, 0.36f, 0.2f + sw, -0.4f, -0.12f + sw, -0.06f, Color{220, 224, 232, 255});
        b.line(-0.3f + sw, 0.44f, 0.18f + sw, -0.34f, 0.025f, kSteelDark);
    } else if (id == "pace_eterna") { // una colomba bianca con un ramo d'ulivo
        float f = std::sin(t * 2) * 0.05f;
        DrawEllipse(int(b.x(0)), int(b.y(0.06f)), b.s * 0.26f, b.s * 0.14f, WHITE);
        b.circle(0.22f, -0.04f, 0.09f, WHITE);
        b.tri(0.3f, -0.04f, 0.4f, -0.0f, 0.3f, 0.02f, gold);
        b.tri(-0.1f, 0.0f, 0.08f, 0.0f, -0.16f, -0.36f + f, Color{226, 230, 238, 255});
        b.tri(-0.26f, 0.06f, -0.42f, -0.06f, -0.4f, 0.16f, WHITE);
        b.line(0.3f, 0.02f, 0.18f, 0.2f, 0.025f, Color{60, 120, 60, 255});
        b.circle(0.2f, 0.16f, 0.035f, Color{90, 160, 80, 255}), b.circle(0.26f, 0.1f, 0.03f, Color{90, 160, 80, 255});
    } else if (id == "holy_mantle") { // un mantello di luce
        float glow = 0.3f + 0.15f * std::sin(t * 3);
        b.circle(0, 0, 0.44f, Fade(Color{255, 240, 170, 255}, glow));
        b.tri(-0.3f, 0.4f, 0.3f, 0.4f, 0, -0.3f, Color{250, 246, 230, 255});
        b.circle(0, -0.28f, 0.1f, Color{250, 246, 230, 255});
        b.line(-0.12f, -0.18f, -0.26f, 0.38f, 0.03f, gold), b.line(0.12f, -0.18f, 0.26f, 0.38f, 0.03f, gold);
    } else if (id == "eucarestia") { // un'ostia con la croce, raggi dorati
        for (int k = 0; k < 12; ++k) {
            float a = float(k) * 0.5236f + t * 0.3f;
            b.line(std::cos(a) * 0.26f, std::sin(a) * 0.26f, std::cos(a) * 0.44f, std::sin(a) * 0.44f, 0.03f, gold);
        }
        b.circle(0, 0, 0.26f, Color{250, 244, 222, 255});
        b.line(0, -0.15f, 0, 0.15f, 0.04f, Color{210, 190, 140, 255}), b.line(-0.1f, -0.05f, 0.1f, -0.05f, 0.04f, Color{210, 190, 140, 255});
    } else if (id == "golden_requiem") { // una freccia d'oro con una gemma
        b.line(-0.34f, 0.34f, 0.24f, -0.24f, 0.07f, gold);
        b.tri(0.36f, -0.36f, 0.12f, -0.28f, 0.28f, -0.12f, gold);
        b.tri(-0.34f, 0.34f, -0.4f, 0.16f, -0.22f, 0.26f, Color{200, 160, 40, 255});
        b.tri(-0.34f, 0.34f, -0.16f, 0.4f, -0.26f, 0.22f, Color{200, 160, 40, 255});
        b.circle(-0.02f, 0.02f, 0.08f, Color{220, 40, 60, 255});
        b.circle(-0.04f, 0.0f, 0.025f, Fade(WHITE, 0.6f));
    } else if (id == "redenzione") { // una clessidra d'oro che si capovolge, con un'aureola
        float a = std::fmod(t * 0.5f, 1.f) < 0.15f ? std::fmod(t * 0.5f, 1.f) / 0.15f * 3.1416f : 0;
        float c = std::cos(a);
        b.rect(-0.24f, -0.36f * c - 0.03f, 0.48f, 0.06f, gold, 0.5f), b.rect(-0.24f, 0.36f * c - 0.03f, 0.48f, 0.06f, gold, 0.5f);
        b.tri(-0.18f, -0.3f * c, 0.18f, -0.3f * c, 0, 0, Fade(WHITE, 0.6f)), b.tri(-0.18f, 0.3f * c, 0.18f, 0.3f * c, 0, 0, Fade(WHITE, 0.6f));
        b.tri(-0.14f, 0.28f * c, 0.14f, 0.28f * c, 0, 0.1f * c, gold);
        DrawEllipse(int(b.x(0)), int(b.y(-0.46f)), b.s * 0.2f, b.s * 0.05f, Fade(gold, 0.8f));
    } else if (id == "blood_thirst") { // un calice di sangue con due canini
        b.tri(-0.28f, -0.3f, 0.28f, -0.3f, 0, 0.08f, Color{200, 200, 210, 255});
        b.tri(-0.22f, -0.24f, 0.22f, -0.24f, 0, 0.02f, blood);
        b.line(0, 0.06f, 0, 0.32f, 0.05f, Color{200, 200, 210, 255});
        b.rect(-0.16f, 0.32f, 0.32f, 0.06f, Color{200, 200, 210, 255}, 0.5f);
        b.tri(-0.14f, -0.42f, -0.06f, -0.42f, -0.1f, -0.28f, WHITE), b.tri(0.06f, -0.42f, 0.14f, -0.42f, 0.1f, -0.28f, WHITE);
        float d = std::fmod(t * 0.7f, 1.f);
        b.circle(0.1f, -0.26f + d * 0.08f, 0.025f, blood);
    } else if (id == "false_redemption") { // una clessidra nera, la sabbia che risale
        b.rect(-0.26f, -0.4f, 0.52f, 0.07f, Color{40, 20, 30, 255}, 0.5f), b.rect(-0.26f, 0.33f, 0.52f, 0.07f, Color{40, 20, 30, 255}, 0.5f);
        b.tri(-0.2f, -0.33f, 0.2f, -0.33f, 0, 0, Fade(Color{160, 60, 80, 255}, 0.6f));
        b.tri(-0.2f, 0.33f, 0.2f, 0.33f, 0, 0, Fade(Color{160, 60, 80, 255}, 0.6f));
        float f = std::fmod(t * 0.25f, 1.f); // la sabbia sale, al contrario
        b.tri(-0.2f, -0.33f, 0.2f, -0.33f, 0, -0.33f + 0.22f * f, col::red);
        b.line(0, 0.3f, 0, 0.02f, 0.02f, col::red);
    } else if (id == "king_crimson") { // un volto cremisi con una corona
        b.circle(0, 0.06f, 0.3f, Color{170, 20, 50, 255});
        b.tri(-0.26f, -0.18f, -0.14f, -0.42f, -0.04f, -0.18f, gold), b.tri(-0.08f, -0.18f, 0, -0.46f, 0.08f, -0.18f, gold);
        b.tri(0.04f, -0.18f, 0.14f, -0.42f, 0.26f, -0.18f, gold);
        b.rect(-0.26f, -0.2f, 0.52f, 0.06f, gold);
        b.rect(-0.16f, 0.0f, 0.1f, 0.05f, WHITE), b.rect(0.06f, 0.0f, 0.1f, 0.05f, WHITE);
        b.line(-0.12f, 0.2f, 0.12f, 0.2f, 0.03f, kInk);
    } else if (id == "d6") { // un dado rosso a sei facce, inclinato
        b.rect(-0.3f, -0.3f, 0.6f, 0.6f, Color{200, 40, 50, 255}, 0.25f);
        for (int k = 0; k < 6; ++k) b.circle(k < 3 ? -0.13f : 0.13f, -0.15f + 0.15f * float(k % 3), 0.055f, WHITE);
        float r = std::fmod(t, 3.f) < 0.3f ? std::fmod(t, 3.f) / 0.3f : 0;
        if (r > 0) b.ring(0, 0, 0.42f + r * 0.06f, 0.03f, Fade(WHITE, 1 - r));
    } else if (id == "more_options") { // tre carte a ventaglio
        Color cards[] = {col::blue, col::purple, col::green};
        for (int k = 0; k < 3; ++k) {
            float u = -0.18f + 0.18f * float(k);
            b.rect(u - 0.13f, -0.3f + std::fabs(float(k) - 1) * 0.06f, 0.26f, 0.5f, cards[k], 0.15f);
            b.rect(u - 0.09f, -0.24f + std::fabs(float(k) - 1) * 0.06f, 0.18f, 0.08f, Fade(WHITE, 0.6f), 0.3f);
        }
        b.glyph("+", 0.06f, 0.3f, WHITE);
    } else if (id == "void") { // un buco nero con il disco che gira
        for (int k = 0; k < 3; ++k) {
            float a = t * 1.5f + float(k) * 2.094f;
            DrawRing(b.p(0, 0), b.s * (0.2f + 0.07f * float(k)), b.s * (0.24f + 0.07f * float(k)), a * 57.3f, a * 57.3f + 200, 24,
                     Fade(Color{150, 90, 220, 255}, 0.8f - 0.2f * float(k)));
        }
        b.circle(0, 0, 0.18f, BLACK);
        b.ring(0, 0, 0.19f, 0.02f, Color{220, 180, 255, 255});
    } else if (id == "esc_key") { // il tasto ESC
        b.rect(-0.34f, -0.26f, 0.68f, 0.56f, Color{60, 60, 70, 255}, 0.2f);
        b.rect(-0.3f, -0.3f, 0.6f, 0.5f, Color{230, 230, 236, 255}, 0.2f);
        b.glyph("ESC", -0.16f, 0.24f, kInk);
    } else if (id == "bussola") {
        b.circle(0, 0, 0.4f, Color{150, 110, 60, 255});
        b.circle(0, 0, 0.32f, kPaper);
        float a = std::sin(t * 0.9f) * 0.4f; // l'ago oscilla
        b.line(0, 0, std::sin(a) * 0.27f, -std::cos(a) * 0.27f, 0.08f, col::red);
        b.line(0, 0, -std::sin(a) * 0.27f, std::cos(a) * 0.27f, 0.08f, kSteelDark);
        b.circle(0, 0, 0.04f, kInk);
    } else if (id == "gomma") { // una gomma rosa e blu
        b.rect(-0.36f, -0.14f, 0.36f, 0.3f, kPink, 0.15f);
        b.rect(0.0f, -0.14f, 0.36f, 0.3f, col::blue, 0.15f);
        for (int k = 0; k < 3; ++k) b.circle(-0.44f + 0.05f * float(k), 0.24f, 0.02f, Fade(kPink, 0.7f));
    } else if (id == "piede_porco") {
        b.line(-0.3f, 0.36f, 0.2f, -0.3f, 0.08f, col::red);
        b.line(0.2f, -0.3f, 0.34f, -0.26f, 0.08f, col::red);
        b.line(-0.3f, 0.36f, -0.38f, 0.28f, 0.07f, col::red);
        b.line(0.33f, -0.26f, 0.36f, -0.2f, 0.05f, kSteel);
    } else if (id == "campanello") { // il campanello del banco
        b.rect(-0.36f, 0.22f, 0.72f, 0.1f, kWood, 0.3f);
        DrawCircleSector(b.p(0, 0.22f), b.s * 0.3f, 180, 360, 24, gold);
        b.rect(-0.03f, -0.22f, 0.06f, 0.14f, kSteelDark);
        b.circle(0, -0.24f, 0.05f, kSteelDark);
        float r = std::fmod(t, 2.f);
        if (r < 0.4f) b.ring(0, -0.05f, 0.42f + r * 0.1f, 0.02f, Fade(gold, 1 - r / 0.4f));
    } else if (id == "cuffie") {
        DrawRing(b.p(0, 0.06f), b.s * 0.28f, b.s * 0.35f, 180, 360, 24, Color{60, 60, 70, 255});
        b.rect(-0.42f, -0.02f, 0.16f, 0.3f, Color{220, 60, 70, 255}, 0.4f), b.rect(0.26f, -0.02f, 0.16f, 0.3f, Color{220, 60, 70, 255}, 0.4f);
    } else if (id == "camomilla") { // una tazza con un fiore di camomilla
        b.rect(-0.26f, -0.06f, 0.44f, 0.38f, WHITE, 0.3f);
        b.ring(0.24f, 0.1f, 0.09f, 0.04f, WHITE);
        b.rect(-0.22f, -0.02f, 0.36f, 0.08f, Color{230, 200, 90, 255});
        for (int k = 0; k < 8; ++k) {
            float a = float(k) * 0.785f;
            b.circle(-0.04f + std::cos(a) * 0.1f, -0.26f + std::sin(a) * 0.1f, 0.05f, WHITE);
        }
        b.circle(-0.04f, -0.26f, 0.06f, gold);
    } else if (id == "cuscino") {
        b.rect(-0.38f, -0.2f, 0.76f, 0.42f, Color{240, 236, 250, 255}, 0.6f);
        b.line(-0.2f, 0, 0.2f, 0, 0.02f, Color{200, 196, 220, 255});
        float z = std::fmod(t * 0.5f, 1.f);
        b.glyph("z", -0.46f - z * 0.1f, 0.2f, Fade(col::blue, 1 - z));
    } else if (id == "lente") {
        b.ring(-0.08f, -0.08f, 0.24f, 0.07f, kWood);
        b.circle(-0.08f, -0.08f, 0.2f, Fade(Color{190, 225, 240, 255}, 0.5f));
        b.circle(-0.16f, -0.16f, 0.05f, Fade(WHITE, 0.6f));
        b.line(0.1f, 0.1f, 0.36f, 0.36f, 0.09f, kWood);
    } else if (id == "mazzo_chiavi") {
        b.ring(0, -0.24f, 0.12f, 0.04f, kSteel);
        for (int k = 0; k < 3; ++k) {
            float a = -0.5f + float(k) * 0.5f + std::sin(t * 1.5f) * 0.05f;
            float x2 = std::sin(a) * 0.36f, y2 = -0.14f + std::cos(a) * 0.36f;
            b.line(std::sin(a) * 0.1f, -0.14f + std::cos(a) * 0.1f, x2, y2, 0.05f, k == 1 ? col::gold : kSteel);
            b.line(x2, y2, x2 + 0.07f, y2 - 0.02f, 0.045f, k == 1 ? col::gold : kSteel);
        }
    } else if (id == "abaco") {
        b.rect(-0.4f, -0.32f, 0.8f, 0.64f, kWood, 0.1f);
        b.rect(-0.34f, -0.26f, 0.68f, 0.52f, Color{60, 40, 30, 255});
        for (int row = 0; row < 3; ++row) {
            float v = -0.16f + 0.16f * float(row);
            b.line(-0.34f, v, 0.34f, v, 0.015f, kSteel);
            for (int k = 0; k < 4; ++k) b.circle(-0.26f + 0.09f * float(k) + (row == 1 ? 0.2f : 0), v, 0.04f, k % 2 ? col::red : gold);
        }
    } else if (id == "caricabatterie") {
        b.rect(-0.24f, -0.12f, 0.36f, 0.44f, Color{70, 70, 80, 255}, 0.2f);
        b.line(-0.14f, -0.12f, -0.14f, -0.3f, 0.04f, kSteel), b.line(0.02f, -0.12f, 0.02f, -0.3f, 0.04f, kSteel);
        b.line(0.12f, 0.2f, 0.36f, 0.3f, 0.03f, Color{70, 70, 80, 255});
        b.tri(-0.04f, -0.04f, -0.14f, 0.12f, -0.04f, 0.1f, gold), b.tri(-0.04f, 0.1f, 0.04f, 0.1f, -0.06f, 0.26f, gold);
    } else if (id == "rosario") {
        for (int k = 0; k < 14; ++k) {
            float a = float(k) / 14 * 6.2832f;
            b.circle(std::cos(a) * 0.26f, -0.08f + std::sin(a) * 0.22f, 0.04f, Color{150, 100, 60, 255});
        }
        b.line(0, 0.14f, 0, 0.42f, 0.03f, gold), b.line(-0.08f, 0.24f, 0.08f, 0.24f, 0.03f, gold);
    } else if (id == "teschio_oro") {
        b.circle(0, -0.06f, 0.3f, gold);
        b.rect(-0.16f, 0.14f, 0.32f, 0.2f, gold, 0.3f);
        b.circle(-0.11f, -0.06f, 0.08f, kInk), b.circle(0.11f, -0.06f, 0.08f, kInk);
        b.tri(-0.04f, 0.1f, 0.04f, 0.1f, 0, 0.02f, kInk);
        for (int k = 0; k < 3; ++k) b.line(-0.08f + 0.08f * float(k), 0.2f, -0.08f + 0.08f * float(k), 0.32f, 0.02f, Color{170, 130, 30, 255});
        b.circle(-0.18f, -0.18f, 0.04f, Fade(WHITE, 0.5f));
    } else if (id == "anello_patto") {
        b.ring(0, 0.08f, 0.24f, 0.08f, gold);
        b.circle(0, -0.18f, 0.1f, col::red);
        b.circle(-0.03f, -0.21f, 0.03f, Fade(WHITE, 0.6f));
        float g = 0.4f + 0.3f * std::sin(t * 3);
        b.ring(0, -0.18f, 0.14f, 0.02f, Fade(col::red, g));
    } else if (id == "fiamma_eterna") {
        float f = std::sin(t * 7) * 0.03f;
        b.tri(-0.24f, 0.36f, 0.24f, 0.36f, f, -0.42f, Color{90, 60, 200, 255});
        b.tri(-0.16f, 0.36f, 0.16f, 0.36f, -f, -0.2f, Color{150, 110, 255, 255});
        b.tri(-0.08f, 0.36f, 0.08f, 0.36f, f, 0.02f, WHITE);
    } else {
        return false;
    }
    return true;
}

void item_icon(const std::string& id, const Box& b, float t) {
    if (item_icon_v15(id, b, t)) return;
    if (id == "clessidra") {
        b.rect(-0.28f, -0.42f, 0.56f, 0.08f, kWood, 0.5f);
        b.rect(-0.28f, 0.34f, 0.56f, 0.08f, kWood, 0.5f);
        b.tri(-0.22f, -0.34f, 0.22f, -0.34f, 0, 0, Fade(Color{190, 225, 240, 255}, 0.55f));
        b.tri(-0.22f, 0.34f, 0.22f, 0.34f, 0, 0, Fade(Color{190, 225, 240, 255}, 0.55f));
        float f = std::fmod(t * 0.25f, 1.f); // la sabbia scende
        b.tri(-0.16f * (1 - f), -0.26f + 0.2f * f, 0.16f * (1 - f), -0.26f + 0.2f * f, 0, -0.02f, col::gold);
        b.tri(-0.2f, 0.33f, 0.2f, 0.33f, 0, 0.33f - 0.22f * f - 0.04f, col::gold);
        b.line(0, 0, 0, 0.3f, 0.025f, col::gold);
    } else if (id == "dado") {
        b.rect(-0.34f, -0.34f, 0.68f, 0.68f, WHITE, 0.25f);
        int face = 1 + int(std::fmod(t * 0.5f, 6.f)); // cambia faccia
        static const float pips[7][2] = {{0, 0}, {-0.18f, -0.18f}, {0.18f, 0.18f}, {0.18f, -0.18f}, {-0.18f, 0.18f}, {-0.18f, 0}, {0.18f, 0}};
        static const int faces[6][6] = {{0, -1, -1, -1, -1, -1}, {1, 2, -1, -1, -1, -1}, {0, 1, 2, -1, -1, -1}, {1, 2, 3, 4, -1, -1}, {0, 1, 2, 3, 4, -1}, {1, 2, 3, 4, 5, 6}};
        for (int k = 0; k < 6; ++k)
            if (faces[face - 1][k] >= 0) b.circle(pips[faces[face - 1][k]][0], pips[faces[face - 1][k]][1], 0.065f, kInk);
    } else if (id == "orologio") {
        b.circle(0, 0, 0.4f, kSteelDark);
        b.circle(0, 0, 0.33f, kPaper);
        b.line(0, 0, 0, -0.24f, 0.05f, kInk);
        b.line(0, 0, 0.16f, 0.06f, 0.05f, kInk);
        b.line(-0.3f, -0.12f, -0.08f, 0.02f, 0.03f, col::red); // la crepa
        b.line(-0.08f, 0.02f, -0.2f, 0.2f, 0.03f, col::red);
        b.line(-0.08f, 0.02f, 0.06f, 0.28f, 0.03f, col::red);
    } else if (id == "mappa") {
        b.tri(-0.4f, -0.3f, -0.13f, -0.22f, -0.13f, 0.34f, kPaper), b.tri(-0.4f, -0.3f, -0.13f, 0.34f, -0.4f, 0.26f, kPaper);
        b.tri(-0.13f, -0.22f, 0.13f, -0.3f, 0.13f, 0.26f, Color{214, 200, 170, 255}), b.tri(-0.13f, -0.22f, 0.13f, 0.26f, -0.13f, 0.34f, Color{214, 200, 170, 255});
        b.tri(0.13f, -0.3f, 0.4f, -0.22f, 0.4f, 0.34f, kPaper), b.tri(0.13f, -0.3f, 0.4f, 0.34f, 0.13f, 0.26f, kPaper);
        for (int k = 0; k < 4; ++k) b.line(-0.3f + 0.13f * float(k), 0.16f - 0.08f * float(k), -0.24f + 0.13f * float(k), 0.12f - 0.08f * float(k), 0.035f, kWoodDark);
        b.line(0.2f, -0.16f, 0.32f, -0.04f, 0.05f, col::red), b.line(0.32f, -0.16f, 0.2f, -0.04f, 0.05f, col::red);
    } else if (id == "scudo") {
        b.rect(-0.32f, -0.38f, 0.64f, 0.4f, kSteel, 0.2f);
        b.tri(-0.32f, 0, 0.32f, 0, 0, 0.42f, kSteel);
        b.rect(-0.24f, -0.3f, 0.48f, 0.3f, col::blue, 0.15f);
        b.tri(-0.24f, -0.02f, 0.24f, -0.02f, 0, 0.3f, col::blue);
        b.rect(-0.04f, -0.26f, 0.08f, 0.44f, kPaper), b.rect(-0.18f, -0.12f, 0.36f, 0.08f, kPaper);
    } else if (id == "salvadanaio") {
        DrawEllipse(int(b.x(0)), int(b.y(0.04f)), b.s * 0.36f, b.s * 0.27f, kPink);
        b.circle(0.3f, -0.02f, 0.13f, Color{250, 180, 196, 255}); // il muso
        b.circle(0.27f, -0.02f, 0.025f, kInk), b.circle(0.34f, -0.02f, 0.025f, kInk);
        b.tri(0.04f, -0.2f, 0.2f, -0.22f, 0.1f, -0.38f, kPink);
        b.circle(0.14f, -0.1f, 0.03f, kInk);
        b.rect(-0.14f, -0.24f, 0.2f, 0.045f, kInk, 0.5f);
        b.rect(-0.24f, 0.24f, 0.09f, 0.14f, kPink, 0.3f), b.rect(0.12f, 0.24f, 0.09f, 0.14f, kPink, 0.3f);
        float d = std::fmod(t * 0.5f, 1.6f); // ogni tanto cade una moneta
        if (d < 0.5f) coin(b, -0.04f, -0.46f + d * 0.4f, 0.08f, 0);
    } else if (id == "sconto") {
        b.rect(-0.36f, -0.26f, 0.72f, 0.52f, col::green, 0.2f);
        b.circle(-0.26f, -0.16f, 0.045f, kInk);
        b.glyph("%", -0.2f, 0.42f, kInk);
    } else if (id == "quadrifoglio") {
        b.line(0, 0, 0.14f, 0.42f, 0.05f, Color{60, 140, 70, 255});
        float w = std::sin(t * 1.5f) * 0.02f;
        for (int k = 0; k < 4; ++k) {
            float a = float(k) * 1.5708f + 0.7854f;
            b.circle(std::cos(a) * 0.17f + w, std::sin(a) * 0.17f - 0.06f, 0.16f, k % 2 ? Color{70, 170, 84, 255} : col::green);
        }
        b.circle(w, -0.06f, 0.05f, Color{60, 140, 70, 255});
    } else if (id == "bar" || id == "espresso") {
        bool card = id == "bar";
        if (card) b.rect(-0.4f, -0.3f, 0.8f, 0.6f, Color{96, 60, 40, 255}, 0.15f);
        float u = card ? 0 : -0.02f, k = card ? 0.75f : 1;
        b.rect(u - 0.2f * k, -0.04f * k, 0.4f * k, 0.3f * k, WHITE, 0.3f);
        b.ring(u + 0.24f * k, 0.08f * k, 0.09f * k, 0.04f * k, WHITE);
        b.rect(u - 0.16f * k, 0.0f, 0.32f * k, 0.07f * k, card ? Color{90, 54, 34, 255} : Color{196, 120, 50, 255}); // caffè o tè
        if (!card) { // il tè: il filo della bustina che scende fuori con l'etichetta e la foglia
            b.line(u - 0.06f, -0.02f, u - 0.08f, 0.13f, 0.012f, Color{220, 214, 200, 255});
            b.rect(u - 0.13f, 0.12f, 0.1f, 0.1f, Color{236, 224, 196, 255}, 0.2f);
            b.circle(u - 0.08f, 0.17f, 0.025f, Color{80, 150, 70, 255});
        }
        for (int i = 0; i < (card ? 1 : 2); ++i) { // il fumo
            float ux = u + (card ? 0 : -0.08f + 0.16f * float(i)), ph = t * 2 + float(i);
            for (int j = 0; j < 4; ++j)
                b.circle(ux + std::sin(ph + float(j)) * 0.03f, -0.1f * k - 0.07f * float(j) * k, 0.025f * k, Fade(WHITE, 0.6f - 0.14f * float(j)));
        }
    } else if (id == "amaca") {
        b.rect(-0.42f, -0.36f, 0.07f, 0.76f, kWood, 0.3f), b.rect(0.35f, -0.36f, 0.07f, 0.76f, kWood, 0.3f);
        float sw = std::sin(t * 1.4f) * 0.03f;
        for (int k = 0; k < 9; ++k) {
            float u = -0.36f + 0.08f * float(k), u2 = u + 0.08f;
            auto sag = [&](float q) { return -0.2f + 0.36f * (1 - (q / 0.36f) * (q / 0.36f)) + sw; };
            b.line(u, sag(u), u2, sag(u2), 0.09f, k % 2 ? col::orange : col::gold);
        }
    } else if (id == "calamita") {
        DrawRing(b.p(0, 0.02f), b.s * 0.16f, b.s * 0.36f, 0, 180, 24, col::red);
        b.rect(-0.36f, -0.3f, 0.2f, 0.33f, col::red), b.rect(0.16f, -0.3f, 0.2f, 0.33f, col::red);
        b.rect(-0.36f, -0.4f, 0.2f, 0.12f, WHITE), b.rect(0.16f, -0.4f, 0.2f, 0.12f, WHITE);
        float f = std::fmod(t * 0.8f, 1.f); // una moneta attirata
        coin(b, 0, -0.5f + 0.2f * f, 0.06f * (1 - f * 0.4f), 0);
    } else if (id == "pane") {
        DrawEllipse(int(b.x(0)), int(b.y(0.04f)), b.s * 0.4f, b.s * 0.26f, Color{150, 96, 50, 255});
        DrawEllipse(int(b.x(0)), int(b.y(0)), b.s * 0.36f, b.s * 0.2f, Color{206, 150, 84, 255});
        for (int k = -1; k <= 1; ++k) b.line(float(k) * 0.16f - 0.04f, -0.1f, float(k) * 0.16f + 0.04f, 0.08f, 0.04f, Color{240, 210, 160, 255});
    } else if (id == "aureola") {
        float bob = std::sin(t * 2) * 0.03f;
        DrawEllipse(int(b.x(0)), int(b.y(bob)), b.s * 0.42f, b.s * 0.2f, Fade(col::gold, 0.2f + 0.1f * std::sin(t * 3)));
        DrawEllipse(int(b.x(0)), int(b.y(bob)), b.s * 0.36f, b.s * 0.15f, col::gold);
        DrawEllipse(int(b.x(0)), int(b.y(bob)), b.s * 0.25f, b.s * 0.085f, Color{60, 56, 48, 255});
    } else if (id == "patto_sangue") {
        b.rect(-0.3f, -0.36f, 0.6f, 0.72f, kPaper, 0.1f);
        b.rect(-0.34f, -0.42f, 0.68f, 0.1f, Color{214, 200, 170, 255}, 0.5f), b.rect(-0.34f, 0.32f, 0.68f, 0.1f, Color{214, 200, 170, 255}, 0.5f);
        for (int k = 0; k < 3; ++k) b.rect(-0.2f, -0.24f + 0.11f * float(k), 0.4f - 0.08f * float(k), 0.035f, kSteelDark);
        float d = std::fmod(t * 0.6f, 1.f);
        b.circle(0.1f, 0.14f + d * 0.08f, 0.07f, col::red), b.tri(0.04f, 0.12f + d * 0.08f, 0.16f, 0.12f + d * 0.08f, 0.1f, 0.0f + d * 0.08f, col::red);
    } else if (id == "corno") {
        for (int k = 0; k < 8; ++k) { // il corno: cerchi sempre più piccoli lungo una curva
            float q = float(k) / 7, a = 0.5f + q * 2.2f;
            b.circle(-0.1f + std::cos(a) * 0.26f, 0.08f - std::sin(a) * 0.26f + q * 0.1f, 0.19f * (1 - q * 0.75f), k % 2 ? Color{180, 110, 50, 255} : col::orange);
        }
        coin(b, 0.26f, 0.14f, 0.1f, t), coin(b, 0.1f, 0.28f, 0.09f, t + 1), coin(b, 0.32f, 0.32f, 0.08f, t + 2);
    } else if (id == "occhio_diavolo") {
        DrawEllipse(int(b.x(0)), int(b.y(0)), b.s * 0.42f, b.s * 0.26f, kPaper);
        float look = std::sin(t * 1.3f) * 0.07f;
        b.circle(look, 0, 0.2f, col::red);
        DrawEllipse(int(b.x(look)), int(b.y(0)), b.s * 0.05f, b.s * 0.17f, kInk);
        b.circle(look - 0.07f, -0.08f, 0.035f, WHITE);
    } else if (id == "sigillo") {
        b.circle(0, 0, 0.42f, Color{70, 14, 16, 255});
        b.ring(0, 0, 0.38f, 0.04f, col::red);
        float rot = t * 0.4f;
        for (int k = 0; k < 5; ++k) {
            float a1 = rot + float(k) * 1.2566f - 1.5708f, a2 = rot + float((k + 2) % 5) * 1.2566f - 1.5708f;
            b.line(std::cos(a1) * 0.34f, std::sin(a1) * 0.34f, std::cos(a2) * 0.34f, std::sin(a2) * 0.34f, 0.035f, col::red);
        }
    } else if (id == "zoccolo") {
        b.rect(-0.16f, -0.42f, 0.32f, 0.4f, Color{120, 96, 80, 255}, 0.3f); // la zampa
        b.tri(-0.3f, 0.38f, 0.3f, 0.38f, 0.2f, -0.1f, kInk), b.tri(-0.3f, 0.38f, 0.2f, -0.1f, -0.2f, -0.1f, kInk);
        b.line(0, -0.08f, 0, 0.38f, 0.05f, Color{120, 96, 80, 255});
    } else {
        b.rect(-0.34f, -0.34f, 0.68f, 0.68f, col::purple, 0.25f);
        b.glyph("?", -0.26f, 0.5f, WHITE);
    }
}

void goods_icon(const Offer& o, const Box& b, float t) {
    switch (o.kind) {
    case Goods::Item: item_icon(o.item, b, t); break;
    case Goods::Heart: {
        float beat = 1 + 0.06f * std::max(0.f, std::sin(t * 5));
        heart(Box{b.c, b.s * beat}, col::red);
        break;
    }
    case Goods::Key:
        b.ring(-0.2f, -0.2f, 0.15f, 0.08f, col::gold);
        b.line(-0.1f, -0.1f, 0.3f, 0.3f, 0.08f, col::gold);
        b.line(0.18f, 0.18f, 0.28f, 0.08f, 0.07f, col::gold), b.line(0.28f, 0.28f, 0.38f, 0.18f, 0.07f, col::gold);
        break;
    case Goods::Bomb: {
        b.circle(-0.03f, 0.08f, 0.3f, kInk);
        b.circle(-0.03f, 0.08f, 0.27f, Color{58, 54, 62, 255});
        b.circle(-0.13f, -0.02f, 0.06f, Fade(WHITE, 0.35f));
        b.rect(-0.1f, -0.3f, 0.14f, 0.1f, kSteelDark);
        b.line(-0.03f, -0.3f, 0.12f, -0.42f, 0.035f, kWood), b.line(0.12f, -0.42f, 0.26f, -0.36f, 0.035f, kWood);
        b.circle(0.27f, -0.36f, 0.07f, col::orange), b.circle(0.27f, -0.36f, 0.035f, col::gold); // la miccia accesa, ferma: lampeggiando distraeva
        break;
    }
    case Goods::Battery: {
        b.rect(-0.2f, -0.3f, 0.4f, 0.68f, col::green, 0.2f);
        b.rect(-0.08f, -0.4f, 0.16f, 0.12f, kSteel, 0.3f);
        b.tri(0.06f, -0.18f, -0.12f, 0.06f, 0.02f, 0.06f, kInk), b.tri(-0.06f, 0.26f, 0.12f, 0.02f, -0.02f, 0.02f, kInk);
        break;
    }
    case Goods::Token:
        b.circle(0, 0, 0.36f, Color{50, 100, 170, 255});
        b.circle(0, 0, 0.3f, col::blue);
        b.glyph("T", -0.22f, 0.44f, WHITE);
        break;
    case Goods::Megatoken:
        b.circle(0, 0, 0.44f, Fade(col::purple, 0.2f + 0.12f * std::sin(t * 4)));
        b.circle(0, 0, 0.37f, Color{110, 60, 160, 255});
        b.circle(0, 0, 0.31f, col::purple);
        b.glyph("M", -0.22f, 0.44f, WHITE);
        break;
    case Goods::Score: {
        float rot = std::sin(t * 1.5f) * 0.15f;
        for (int k = 0; k < 5; ++k) {
            float a = rot + float(k) * 1.2566f - 1.5708f;
            b.tri(std::cos(a) * 0.42f, std::sin(a) * 0.42f, std::cos(a + 2.2f) * 0.17f, std::sin(a + 2.2f) * 0.17f, std::cos(a - 2.2f) * 0.17f, std::sin(a - 2.2f) * 0.17f, col::gold);
        }
        b.circle(0, 0, 0.2f, col::gold);
        break;
    }
    case Goods::Coins:
        if (o.amount >= 10) coin(b, -0.14f, 0.1f, 0.22f, t + 1), coin(b, 0.16f, 0.14f, 0.2f, t + 2);
        coin(b, 0, o.amount >= 10 ? -0.1f : 0, o.amount >= 10 ? 0.24f : 0.32f, t);
        break;
    case Goods::Sack:
        b.circle(0, 0.12f, 0.3f, kWood);
        b.tri(-0.22f, -0.02f, 0.22f, -0.02f, 0, -0.26f, kWood);
        b.tri(-0.16f, -0.4f, 0.16f, -0.4f, 0, -0.2f, kWood);
        b.rect(-0.12f, -0.26f, 0.24f, 0.06f, kPaper, 0.5f);
        b.glyph("$", -0.04f, 0.32f, Color{240, 214, 130, 255});
        break;
    case Goods::Chest: chest(b, kWood, col::gold, false); break;
    case Goods::Vault: {
        b.rect(-0.38f, -0.38f, 0.76f, 0.76f, kSteelDark, 0.15f);
        b.rect(-0.3f, -0.3f, 0.6f, 0.6f, kSteel, 0.1f);
        b.circle(0, 0, 0.17f, kSteelDark);
        float a = t * 1.2f;
        b.line(0, 0, std::cos(a) * 0.15f, std::sin(a) * 0.15f, 0.04f, col::gold);
        b.circle(0, 0, 0.04f, col::gold);
        b.rect(0.2f, -0.2f, 0.05f, 0.12f, kInk), b.rect(0.2f, 0.08f, 0.05f, 0.12f, kInk);
        break;
    }
    }
}

void event_icon(const std::string& id, const Box& b, float t) {
    if (id == "muro") {
        b.rect(-0.42f, -0.36f, 0.84f, 0.72f, Color{150, 70, 56, 255});
        for (int r = 0; r < 4; ++r) {
            b.line(-0.42f, -0.36f + 0.18f * float(r), 0.42f, -0.36f + 0.18f * float(r), 0.02f, kInk);
            for (int k = 0; k < 4; ++k) {
                float u = -0.42f + 0.28f * float(k) + (r % 2 ? 0.14f : 0);
                if (u < 0.42f) b.line(u, -0.36f + 0.18f * float(r), u, -0.18f + 0.18f * float(r), 0.02f, kInk);
            }
        }
        b.line(0.02f, -0.36f, -0.08f, -0.12f, 0.04f, kInk), b.line(-0.08f, -0.12f, 0.08f, 0.06f, 0.04f, kInk), b.line(0.08f, 0.06f, -0.02f, 0.36f, 0.04f, kInk);
    } else if (id == "armadietto") {
        b.rect(-0.26f, -0.42f, 0.52f, 0.84f, kSteel, 0.08f);
        b.rect(-0.2f, -0.36f, 0.4f, 0.72f, kSteelDark, 0.06f);
        for (int k = 0; k < 3; ++k) b.rect(-0.12f, -0.3f + 0.06f * float(k), 0.24f, 0.025f, kInk);
        b.rect(0.06f, 0.0f, 0.1f, 0.1f, col::gold, 0.2f), b.ring(0.11f, 0.0f, 0.045f, 0.02f, col::gold);
    } else if (id == "fotocopiatrice") {
        b.rect(-0.38f, -0.1f, 0.76f, 0.46f, kSteel, 0.1f);
        b.rect(-0.3f, -0.26f, 0.6f, 0.18f, kSteelDark, 0.2f);
        b.circle(0.26f, 0.04f, 0.04f, col::green);
        float f = std::fmod(t * 1.2f, 1.f); // i fogli che escono
        b.rect(-0.2f + f * 0.1f, 0.12f + f * 0.3f, 0.34f, 0.18f, Fade(WHITE, 1 - f * 0.6f));
        b.rect(-0.2f, 0.14f, 0.34f, 0.05f, kInk);
    } else if (id == "assistente") {
        b.circle(0, -0.14f, 0.2f, kSkin);
        b.rect(-0.26f, 0.1f, 0.52f, 0.34f, Color{90, 110, 150, 255}, 0.4f);
        b.ring(-0.09f, -0.14f, 0.06f, 0.02f, kInk), b.ring(0.09f, -0.14f, 0.06f, 0.02f, kInk);
        b.line(-0.03f, -0.14f, 0.03f, -0.14f, 0.02f, kInk);
        b.line(-0.12f, -0.15f, -0.06f, -0.15f, 0.02f, kInk), b.line(0.06f, -0.15f, 0.12f, -0.15f, 0.02f, kInk); // occhi chiusi
        float z = std::fmod(t * 0.5f, 1.f);
        ui::text("z", b.x(0.2f + z * 0.1f), b.y(-0.3f - z * 0.16f), b.s * (0.16f + z * 0.1f), Fade(WHITE, 1 - z), true);
    } else if (id == "fontana") {
        b.rect(-0.4f, 0.18f, 0.8f, 0.2f, kSteel, 0.4f);
        b.rect(-0.34f, 0.2f, 0.68f, 0.08f, col::blue, 0.5f);
        b.rect(-0.05f, -0.1f, 0.1f, 0.3f, kSteelDark);
        for (int k = 0; k < 6; ++k) { // gli zampilli
            float q = std::fmod(t * 0.9f + float(k) / 6, 1.f), dir = k % 2 ? 1.f : -1.f;
            b.circle(dir * q * 0.24f, -0.14f - 0.5f * q * (1 - q) + q * 0.3f, 0.03f, Fade(Color{150, 210, 255, 255}, 1 - q * 0.5f));
        }
        coin(b, 0.2f, 0.26f, 0.05f, t);
    } else if (id == "pavimento") {
        b.rect(-0.42f, -0.3f, 0.84f, 0.6f, kWoodDark);
        for (int k = 1; k < 4; ++k) b.line(-0.42f, -0.3f + 0.15f * float(k), 0.42f, -0.3f + 0.15f * float(k), 0.015f, kInk);
        b.rect(-0.2f, -0.18f, 0.4f, 0.36f, kWood, 0.05f);
        b.ring(0.08f, 0, 0.05f, 0.025f, kSteel);
    } else if (id == "gatto") {
        DrawEllipse(int(b.x(0.04f)), int(b.y(0.16f)), b.s * 0.32f, b.s * 0.2f, kInk);
        b.circle(-0.2f, -0.02f, 0.17f, kInk);
        b.tri(-0.34f, -0.1f, -0.24f, -0.14f, -0.32f, -0.3f, kInk), b.tri(-0.16f, -0.14f, -0.06f, -0.1f, -0.08f, -0.3f, kInk);
        bool blink = std::fmod(t, 3.f) < 0.15f;
        if (!blink) b.circle(-0.26f, -0.03f, 0.03f, col::green), b.circle(-0.14f, -0.03f, 0.03f, col::green);
        float tail = std::sin(t * 2) * 0.1f;
        b.line(0.32f, 0.14f, 0.42f, -0.06f + tail, 0.06f, kInk);
        b.circle(-0.2f, 0.12f, 0.035f, col::gold); // la campanella
    } else if (id == "laboratorio") {
        b.rect(-0.07f, -0.42f, 0.14f, 0.3f, Fade(Color{190, 225, 240, 255}, 0.6f));
        b.tri(-0.07f, -0.14f, 0.07f, -0.14f, 0.3f, 0.36f, Fade(Color{190, 225, 240, 255}, 0.6f)), b.tri(-0.07f, -0.14f, 0.3f, 0.36f, -0.3f, 0.36f, Fade(Color{190, 225, 240, 255}, 0.6f));
        b.tri(-0.16f, 0.1f, 0.16f, 0.1f, 0.27f, 0.33f, col::green), b.tri(-0.16f, 0.1f, 0.27f, 0.33f, -0.27f, 0.33f, col::green);
        for (int k = 0; k < 3; ++k) { // le bolle
            float q = std::fmod(t * 0.7f + float(k) * 0.33f, 1.f);
            b.circle(-0.08f + 0.08f * float(k), 0.26f - q * 0.5f, 0.03f, Fade(Color{190, 255, 200, 255}, 1 - q));
        }
    } else if (id == "bacheca") {
        b.rect(-0.42f, -0.34f, 0.84f, 0.68f, kWoodDark, 0.06f);
        b.rect(-0.36f, -0.28f, 0.72f, 0.56f, Color{170, 120, 70, 255});
        b.rect(-0.3f, -0.22f, 0.26f, 0.3f, kPaper), b.rect(0.04f, -0.18f, 0.24f, 0.22f, Color{250, 240, 150, 255}), b.rect(-0.12f, 0.02f, 0.3f, 0.2f, WHITE);
        b.circle(-0.17f, -0.2f, 0.03f, col::red), b.circle(0.16f, -0.16f, 0.03f, col::blue), b.circle(0.03f, 0.04f, 0.03f, col::green);
    } else if (id == "temporale") {
        b.circle(-0.18f, -0.14f, 0.18f, kSteelDark), b.circle(0.04f, -0.22f, 0.22f, kSteelDark), b.circle(0.24f, -0.1f, 0.16f, kSteelDark);
        b.rect(-0.34f, -0.14f, 0.7f, 0.16f, kSteelDark, 0.5f);
        bool flash = std::fmod(t, 2.2f) < 0.25f;
        Color bolt = flash ? WHITE : col::gold;
        b.tri(0.06f, 0.02f, -0.12f, 0.24f, 0.02f, 0.24f, bolt), b.tri(-0.04f, 0.44f, 0.14f, 0.2f, 0.0f, 0.2f, bolt);
        for (int k = 0; k < 3; ++k) {
            float q = std::fmod(t * 1.6f + float(k) * 0.4f, 1.f);
            b.line(-0.28f + 0.22f * float(k) + (k == 1 ? 0.2f : 0), 0.06f + q * 0.3f, -0.31f + 0.22f * float(k) + (k == 1 ? 0.2f : 0), 0.14f + q * 0.3f, 0.025f, Fade(col::blue, 1 - q));
        }
    } else if (id == "planimetria") {
        b.rect(-0.4f, -0.32f, 0.8f, 0.64f, Color{46, 90, 150, 255}, 0.06f);
        b.line(-0.3f, -0.22f, 0.3f, -0.22f, 0.025f, WHITE), b.line(-0.3f, 0.22f, 0.3f, 0.22f, 0.025f, WHITE);
        b.line(-0.3f, -0.22f, -0.3f, 0.22f, 0.025f, WHITE), b.line(0.3f, -0.22f, 0.3f, 0.22f, 0.025f, WHITE);
        b.line(0, -0.22f, 0, 0.04f, 0.025f, WHITE), b.line(-0.3f, 0.04f, 0.12f, 0.04f, 0.025f, WHITE);
        b.circle(0.16f, 0.12f, 0.04f * (1 + 0.3f * std::sin(t * 5)), col::red);
    } else { // un evento senza icona: il punto interrogativo dei nodi
        b.circle(0, 0, 0.4f, Color{60, 170, 170, 255});
        b.glyph("?", -0.3f, 0.6f, WHITE);
    }
}

// Dove vola ciò che si prende: il suo posto nella barra in alto (lo dice la barra a ogni frame)
std::map<int, Vector2>& targets() {
    static std::map<int, Vector2> t;
    return t;
}

struct Flying {
    Offer what;
    Vector2 from, to;
    float t = 0, delay = 0;
};
std::vector<Flying>& flying() {
    static std::vector<Flying> f;
    return f;
}

} // namespace

void draw_item_icon(const std::string& id, Vector2 c, float s, float t) { item_icon(id, Box{c, s}, t); }

std::vector<IconShape> capture_icon(const std::function<void()>& draw) {
    std::vector<IconShape> out;
    g_capture = &out;
    draw();
    g_capture = nullptr;
    return out;
}
void draw_goods_icon(const Offer& o, Vector2 c, float s, float t) { goods_icon(o, Box{c, s}, t); }
void draw_event_icon(const std::string& id, Vector2 c, float s, float t) { event_icon(id, Box{c, s}, t); }

// Un mendicante: incappucciato, con la ciotola; quello del sangue è rosso e chiede cuori, quello delle chiavi blu notte con
// gli occhi d'oro, quello delle bombe verde oliva con la miccia accesa. gone: se n'è andato
void draw_beggar_icon(Vector2 c, float s, float t, int kind, bool gone) {
    Box b{c, s};
    bool blood = kind == 1;
    Color robes[] = {{110, 84, 60, 255}, {120, 26, 30, 255}, {44, 58, 98, 255}, {78, 88, 50, 255}};
    Color robe = gone ? Color{60, 54, 54, 255} : robes[std::clamp(kind, 0, 3)];
    float bob = gone ? 0 : std::sin(t * 1.6f) * 0.015f;
    b.tri(-0.3f, 0.42f, 0.3f, 0.42f, 0, -0.2f + bob, robe);
    b.circle(0, -0.18f + bob, 0.2f, robe);
    b.circle(0, -0.14f + bob, 0.13f, gone ? robe : kInk); // il volto nell'ombra
    if (gone) return;
    b.circle(-0.05f, -0.15f + bob, 0.022f, blood ? col::red : col::gold), b.circle(0.05f, -0.15f + bob, 0.022f, blood ? col::red : col::gold);
    DrawCircleSector(b.p(0.24f, 0.2f), b.s * 0.12f, 0, 180, 16, kWood); // la ciotola
    float q = std::fmod(t * 0.6f, 1.4f);
    if (blood) {
        if (q < 1) b.circle(0.24f, -0.1f + q * 0.28f, 0.035f, Fade(col::red, 1 - q * 0.3f));
    } else if (kind == 2 || kind == 3) { // una chiave o una bomba che cade nella ciotola
        if (q < 1) draw_goods_icon(Offer{kind == 2 ? Goods::Key : Goods::Bomb, "", 1, 0, false}, b.p(0.24f, -0.1f + q * 0.28f), b.s * 0.16f, t);
    } else if (q < 1) {
        coin(b, 0.24f, -0.1f + q * 0.28f, 0.05f, 0);
    }
}

std::string curse_name(int curse) {
    switch (curse) {
    case kCurseRush: return "Curse of rush";
    case kCursePenitence: return "Curse of penitence";
    case kCurseRestless: return "Curse of restless";
    case kCurseFamine: return "Curse of famine";
    case kCurseBlindness: return "Curse of blindness";
    default: return "";
    }
}

std::string curse_desc(int curse) {
    switch (curse) {
    case kCurseRush: return "Il tempo nascosto delle stanze è il 25% più corto, boss compreso";
    case kCursePenitence: return "Il piano è una linea retta di stanze nemico, con due break room";
    case kCurseRestless: return "Ogni pausa dura la metà (pranzo e cena no)";
    case kCurseFamine: return "Pranzo e cena non si possono usare";
    case kCurseBlindness: return "Gli item non ancora presi sono un punto interrogativo";
    default: return "";
    }
}

void draw_curse_icon(int curse, Vector2 c, float s, float t) {
    Box b{c, s};
    Color bg{70, 20, 60, 255}, fg{230, 120, 210, 255};
    b.circle(0, 0, 0.48f, bg);
    b.ring(0, 0, 0.44f, 0.05f, Fade(fg, 0.7f + 0.3f * std::sin(t * 2)));
    switch (curse) {
    case kCurseRush: // una clessidra che corre
        b.tri(-0.18f, -0.24f, 0.18f, -0.24f, 0, 0, fg), b.tri(-0.18f, 0.24f, 0.18f, 0.24f, 0, 0, fg);
        b.line(-0.36f, -0.1f, -0.24f, -0.1f, 0.04f, fg), b.line(-0.38f, 0.06f, -0.24f, 0.06f, 0.04f, fg);
        break;
    case kCursePenitence: // una catena
        b.ring(-0.12f, 0, 0.12f, 0.05f, fg), b.ring(0.12f, 0, 0.12f, 0.05f, fg);
        break;
    case kCurseRestless: // un occhio sbarrato, che non dorme
        DrawEllipse(int(c.x), int(c.y), b.s * 0.3f, b.s * 0.16f, fg);
        b.circle(0, 0, 0.1f, bg);
        b.line(-0.3f, -0.24f, -0.2f, -0.14f, 0.03f, fg), b.line(0.3f, -0.24f, 0.2f, -0.14f, 0.03f, fg), b.line(0, -0.3f, 0, -0.18f, 0.03f, fg);
        break;
    case kCurseFamine: // un piatto vuoto con una crepa
        b.ring(0, 0.02f, 0.26f, 0.05f, fg), b.ring(0, 0.02f, 0.14f, 0.03f, Fade(fg, 0.6f));
        b.line(-0.05f, -0.2f, 0.08f, 0.1f, 0.03f, fg);
        break;
    case kCurseBlindness: // un occhio barrato
        DrawEllipse(int(c.x), int(c.y), b.s * 0.3f, b.s * 0.16f, fg);
        b.circle(0, 0, 0.1f, bg);
        b.line(-0.3f, 0.26f, 0.3f, -0.26f, 0.06f, fg);
        break;
    default: break;
    }
}

float draw_curses(int mask, float x, float y, float s, bool dim) {
    for (int c : kCurses) {
        if (!(mask & c)) continue;
        Vector2 at{x + s / 2, y + s / 2};
        draw_curse_icon(c, at, s, float(GetTime()));
        if (dim) DrawCircleV(at, s * 0.5f, Fade(col::bg, 0.5f));
        if (ui::input_enabled() && CheckCollisionPointCircle(GetMousePosition(), at, s / 2))
            ui::tooltip(curse_name(c) + (dim ? " (dal prossimo piano)" : "") + ": " + curse_desc(c), x, y + s + 6);
        x += s + 6;
    }
    return x;
}

bool blind(const Run& r) { return (r.curses & kCurseBlindness) != 0; }

void draw_smoke(Vector2 c, float s, float t) {
    for (int i = 0; i < 5; ++i) {
        float q = std::fmod(t * 0.35f + float(i) * 0.2f, 1.f);
        DrawCircleV({c.x + std::sin(t + float(i) * 1.7f) * s * 0.12f, c.y - q * s}, s * (0.08f + 0.14f * q), Fade(Color{120, 116, 120, 255}, 0.5f * (1 - q)));
    }
}

void draw_crater(Vector2 c, float s, float t) {
    Box b{c, s};
    DrawEllipse(int(c.x), int(b.y(0.28f)), b.s * 0.42f, b.s * 0.12f, Color{40, 32, 30, 255});
    DrawEllipse(int(c.x), int(b.y(0.28f)), b.s * 0.3f, b.s * 0.07f, Color{18, 14, 14, 255});
    for (int i = 0; i < 7; ++i) { // i sassi tutt'intorno
        float a = float(i) * 0.9f;
        b.circle(std::cos(a) * 0.4f, 0.28f + std::sin(a) * 0.1f, 0.035f, Color{90, 80, 72, 255});
    }
    draw_smoke(b.p(0, 0.2f), s * 0.7f, t);
}

void draw_statue(Statue st, Vector2 c, float s, float t, bool broken) {
    Box b{c, s};
    Color stone{120, 116, 124, 255}, stone_dark{82, 78, 86, 255};
    // Il piedistallo
    if (broken) {
        b.rect(-0.26f, 0.3f, 0.52f, 0.2f, stone_dark);
        b.tri(-0.26f, 0.3f, -0.05f, 0.3f, -0.16f, 0.22f, stone_dark);
        b.line(-0.08f, 0.3f, 0.02f, 0.42f, 0.02f, Color{40, 36, 40, 255});
        b.line(0.02f, 0.42f, -0.04f, 0.5f, 0.02f, Color{40, 36, 40, 255});
    } else {
        b.rect(-0.3f, 0.42f, 0.6f, 0.08f, stone_dark);
        b.rect(-0.24f, 0.28f, 0.48f, 0.15f, stone);
        b.rect(-0.3f, 0.24f, 0.6f, 0.05f, stone_dark);
    }
    // Il colore della figura, per la statua e per le sue macerie
    Color body = st == Statue::Angel ? Color{236, 234, 228, 255}
               : st == Statue::Cat ? Color{232, 184, 60, 255}
               : st == Statue::Dragon ? Color{112, 120, 108, 255}
               : st == Statue::Sphinx ? Color{214, 180, 120, 255}
               : st == Statue::Goddess ? Color{210, 200, 186, 255}
               : st == Statue::Idol ? Color{30, 24, 34, 255}
               : st == Statue::Thinker ? Color{150, 100, 50, 255}
               : st == Statue::Morpheus ? Color{196, 190, 210, 255}
               : Color{60, 56, 70, 255};
    if (broken) { // le macerie
        float k[][3] = {{-0.2f, 0.2f, 0.07f}, {0.12f, 0.22f, 0.09f}, {-0.02f, 0.16f, 0.06f}, {0.26f, 0.42f, 0.05f}, {-0.3f, 0.44f, 0.05f}};
        for (auto& r : k) b.tri(r[0] - r[2], r[1] + r[2], r[0] + r[2], r[1] + r[2], r[0], r[1] - r[2], body);
        if (st == Statue::Angel) b.ring(0.2f, 0.12f, 0.06f, 0.02f, col::gold);
        if (st == Statue::Idol) b.circle(0.12f, 0.2f, 0.015f, col::red);
        draw_smoke(b.p(0, 0.15f), s * 0.6f, t);
        return;
    }
    float bob = std::sin(t * 1.3f) * 0.006f;
    switch (st) {
    case Statue::Angel: // marmo bianco, ali aperte, aureola d'oro
        b.tri(-0.04f, -0.12f, -0.4f, -0.36f, -0.3f, 0.06f, Color{220, 218, 214, 255});
        b.tri(0.04f, -0.12f, 0.4f, -0.36f, 0.3f, 0.06f, Color{220, 218, 214, 255});
        b.tri(-0.14f, 0.24f, 0.14f, 0.24f, 0, -0.18f, body);
        b.circle(0, -0.24f, 0.08f, body);
        b.ring(0, -0.36f + bob, 0.08f, 0.025f, col::gold);
        break;
    case Statue::Cat: { // il gatto della fortuna, con la zampa che saluta
        b.circle(0, 0.08f, 0.17f, body);
        b.circle(0, -0.16f, 0.14f, body);
        b.tri(-0.13f, -0.22f, -0.04f, -0.27f, -0.12f, -0.36f, body);
        b.tri(0.13f, -0.22f, 0.04f, -0.27f, 0.12f, -0.36f, body);
        b.line(-0.06f, -0.17f, -0.02f, -0.17f, 0.015f, kInk), b.line(0.02f, -0.17f, 0.06f, -0.17f, 0.015f, kInk);
        b.circle(0, -0.1f, 0.02f, col::red);
        float wave = std::sin(t * 4) * 0.05f;
        b.line(0.14f, -0.02f, 0.22f, -0.2f + wave, 0.06f, body);
        b.circle(0.22f, -0.21f + wave, 0.04f, body);
        b.circle(0, 0.12f, 0.05f, col::gold);
        break;
    }
    case Statue::Dragon: // di pietra, acciambellato su un mucchio d'oro
        b.circle(-0.12f, 0.2f, 0.05f, col::gold), b.circle(0.0f, 0.21f, 0.05f, col::gold), b.circle(0.12f, 0.2f, 0.05f, col::gold);
        DrawRing(b.p(0, 0.02f), s * 0.1f, s * 0.2f, 180, 450, 24, body);
        b.circle(0.16f, -0.16f, 0.08f, body);
        b.tri(0.2f, -0.2f, 0.34f, -0.12f, 0.2f, -0.1f, body);
        b.tri(0.12f, -0.22f, 0.08f, -0.34f, 0.18f, -0.24f, stone_dark);
        b.circle(0.19f, -0.18f, 0.015f, Color{240, 200, 60, 255});
        break;
    case Statue::Sphinx: // sdraiata, con il copricapo a strisce
        b.rect(-0.3f, 0.06f, 0.5f, 0.18f, body, 0.4f);
        b.rect(0.08f, 0.16f, 0.22f, 0.08f, body, 0.4f);
        b.tri(-0.22f, -0.04f, -0.02f, -0.04f, -0.12f, -0.34f, Color{70, 110, 170, 255});
        b.circle(-0.12f, -0.12f, 0.08f, body);
        b.line(-0.2f, -0.06f, -0.04f, -0.06f, 0.015f, col::gold);
        b.line(-0.19f, -0.0f, -0.05f, -0.0f, 0.015f, col::gold);
        break;
    case Statue::Goddess: { // bendata, davanti alla ruota della fortuna
        DrawRing(b.p(0, -0.08f), s * 0.2f, s * 0.24f, 0, 360, 32, col::gold);
        for (int i = 0; i < 6; ++i) {
            float a = t * 0.8f + float(i) * 1.047f;
            b.line(0, -0.08f, std::cos(a) * 0.22f, -0.08f + std::sin(a) * 0.22f, 0.012f, col::gold);
        }
        b.tri(-0.12f, 0.24f, 0.12f, 0.24f, 0, -0.1f, body);
        b.circle(0, -0.18f, 0.07f, body);
        b.rect(-0.08f, -0.2f, 0.16f, 0.03f, Color{60, 60, 70, 255});
        break;
    }
    case Statue::Idol: { // l'idolo del diavolo, di ossidiana, con gli occhi rossi
        b.tri(-0.16f, 0.24f, 0.16f, 0.24f, 0, -0.14f, body);
        b.circle(0, -0.18f, 0.1f, body);
        b.tri(-0.08f, -0.24f, -0.18f, -0.42f, -0.02f, -0.27f, body);
        b.tri(0.08f, -0.24f, 0.18f, -0.42f, 0.02f, -0.27f, body);
        float glow = 0.6f + 0.4f * std::sin(t * 3);
        b.circle(-0.04f, -0.19f, 0.022f, Fade(col::red, glow)), b.circle(0.04f, -0.19f, 0.022f, Fade(col::red, glow));
        break;
    }
    case Statue::Thinker: // di bronzo, seduto, con il mento sulla mano
        b.rect(-0.16f, 0.12f, 0.32f, 0.12f, Color{110, 74, 40, 255});
        b.tri(-0.12f, 0.14f, 0.08f, 0.14f, -0.02f, -0.12f, body);
        b.circle(0.06f, -0.18f, 0.08f, body);
        b.line(0.08f, 0.02f, 0.06f, -0.1f, 0.05f, body);
        b.line(-0.06f, 0.14f, 0.12f, 0.08f, 0.06f, body);
        break;
    case Statue::Morpheus: { // sdraiato, addormentato, con un papavero in mano
        b.rect(-0.3f, 0.08f, 0.56f, 0.16f, body, 0.5f);
        b.circle(-0.24f, 0.04f, 0.08f, body);
        b.line(-0.28f, 0.02f, -0.2f, 0.02f, 0.012f, kInk);
        b.line(0.14f, 0.08f, 0.2f, -0.14f, 0.012f, Color{60, 120, 60, 255});
        b.circle(0.2f, -0.16f, 0.05f, col::red);
        b.circle(0.2f, -0.16f, 0.015f, kInk);
        float z = std::fmod(t * 0.5f, 1.f);
        ui::text("z", b.x(-0.18f + z * 0.1f), b.y(-0.12f - z * 0.2f), b.s * 0.12f, Fade(col::text, 1 - z), true);
        break;
    }
    case Statue::Keeper: // il Custode: incappucciato, senza volto, un dito sulle labbra
        b.tri(-0.18f, 0.24f, 0.18f, 0.24f, 0, -0.32f, body);
        b.circle(0, -0.16f, 0.11f, body);
        b.circle(0, -0.14f, 0.075f, Color{12, 10, 16, 255});
        b.line(0.0f, -0.02f, 0.0f, -0.12f, 0.022f, Color{200, 190, 180, 255});
        break;
    case Statue::None: break;
    }
}

std::string goods_tip(const Offer& o) {
    std::string name = goods_name(o);
    switch (o.kind) {
    case Goods::Item: {
        const ItemDef* d = item_def(o.item);
        return d ? name + ": " + d->desc : name;
    }
    case Goods::Heart: return name + ": ridà un cuore";
    case Goods::Key: return name + ": apre tesori e lucchetti";
    case Goods::Bomb: return name + ": fa saltare muri e botole";
    case Goods::Battery: return name + ": ricarica l'item attivo";
    case Goods::Token: return name + ": 10 minuti di break";
    case Goods::Megatoken: return name + ": 30 minuti di break, ovunque";
    case Goods::Score: return name + ": minuti per il supermarket";
    case Goods::Sack: return name + ": qualche pickup";
    case Goods::Chest: return name + ": pickup, token, score, a volte un item";
    case Goods::Vault: return name + ": un megatoken, un item raro e altro";
    default: return name;
    }
}

// Un'icona con la sua quantità (se più di una) in basso a destra e il nome al passaggio del mouse
void draw_goods_badge(const Offer& o, Vector2 c, float s, float t, bool tip) {
    draw_goods_icon(o, c, s, t);
    bool counted = o.kind != Goods::Item && o.kind != Goods::Sack && o.kind != Goods::Chest && o.kind != Goods::Vault && o.amount > 1;
    if (counted) {
        std::string n = std::to_string(o.amount);
        float fs = std::max(13.f, s * 0.34f), w = ui::measure(n, fs, true).x;
        DrawRectangleRounded({c.x + s / 2 - w - 6, c.y + s / 2 - fs - 1, w + 8, fs + 2}, 0.5f, 6, Fade(kInk, 0.85f));
        ui::text(n, c.x + s / 2 - w - 2, c.y + s / 2 - fs, fs, WHITE, true);
    }
    if (tip && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), {c.x - s / 2, c.y - s / 2, s, s})) ui::tooltip(goods_tip(o), c.x - s / 2, c.y + s / 2 + 6);
}

// Il bottino in fila: ogni icona entra con un rimbalzo, una dopo l'altra, da t0 (GetTime). Ritorna la larghezza
float draw_loot_row(const std::vector<Offer>& loot, float x, float y, float size, double t0, float max_w) {
    float gap = size * 0.28f, step = size + gap;
    if (max_w > 0 && float(loot.size()) * step > max_w) step = max_w / float(loot.size());
    for (size_t i = 0; i < loot.size(); ++i) {
        float a = float(GetTime() - t0) - 0.07f * float(i);
        if (a < 0) continue;
        float pop = 1 + 0.6f * std::exp(-6 * a) * std::cos(a * 16) - std::exp(-12 * a);
        draw_goods_badge(loot[i], {x + size / 2 + float(i) * step, y + size / 2}, size * std::max(0.05f, pop), float(GetTime()) + float(i), true);
    }
    return float(loot.size()) * step;
}

void hud_target(Goods g, Vector2 p) { targets()[int(g)] = p; }

// Ciò che si è appena preso salta fuori da `from` e vola al suo posto nella barra in alto
void loot_burst(const std::vector<Offer>& loot, Vector2 from) {
    for (size_t i = 0; i < loot.size(); ++i) {
        const Offer& o = loot[i];
        if (o.kind == Goods::Sack || o.kind == Goods::Chest || o.kind == Goods::Vault) continue; // vola il contenuto
        Goods where = o.kind == Goods::Battery || o.kind == Goods::Item ? Goods::Item : o.kind;
        auto it = targets().find(int(where));
        Vector2 to = it != targets().end() ? it->second : Vector2{from.x, -40};
        flying().push_back({o, {from.x + float(int(i % 5) - 2) * 34, from.y - float(i / 5) * 30}, to, 0, 0.08f * float(i)});
    }
}

void draw_loot_bursts(float dt) {
    auto& f = flying();
    for (auto& k : f) {
        k.t += dt;
        float a = k.t - k.delay;
        if (a < 0) continue;
        const float pop = 0.45f, fly = 0.55f;
        Vector2 p = k.from;
        float size = 46;
        if (a < pop) { // salta fuori
            float u = a / pop;
            size *= 1 + 0.5f * std::sin(u * 3.1416f);
            p.y -= 40 * std::sin(u * 3.1416f * 0.5f);
        } else { // e vola via, accelerando
            float u = std::min(1.f, (a - pop) / fly), e = u * u;
            Vector2 start{k.from.x, k.from.y - 40};
            p = {start.x + (k.to.x - start.x) * e, start.y + (k.to.y - start.y) * e - 60 * std::sin(u * 3.1416f) * (1 - u)};
            size *= 1 - 0.45f * e;
        }
        draw_goods_badge(k.what, p, size, float(GetTime()), false);
        if (a >= pop + fly) DrawCircleLinesV(k.to, 10 + (a - pop - fly) * 160, Fade(col::gold, std::max(0.f, 1 - (a - pop - fly) * 6)));
    }
    f.erase(std::remove_if(f.begin(), f.end(), [](const Flying& k) { return k.t - k.delay > 1.2f; }), f.end());
}

// Per le prove (STUDIFY_DEMO=icons): tutte le icone in griglia, con il nome sotto
static bool g_icons_demo = false;
void icons_demo() { g_icons_demo = true; }
bool icons_demo_active() { return g_icons_demo; }
void draw_icons_demo() {
    float t = float(GetTime()), x0 = 60, x = x0, y = 60, s = 64, step = 108;
    auto cell = [&](const std::string& name, const std::function<void(Vector2)>& draw) {
        DrawRectangleRounded({x - 8, y - 8, s + 16, s + 16}, 0.2f, 6, col::panel_hi);
        draw({x + s / 2, y + s / 2});
        ui::text_center(ui::ellipsize(name, step - 6, 12), x + s / 2, y + s + 12, 12, col::dim);
        x += step;
        if (x + s > float(GetScreenWidth()) - 40) x = x0, y += s + 50;
    };
    for (const char* id : {"clessidra", "dado", "orologio", "mappa", "scudo", "salvadanaio", "sconto", "quadrifoglio", "bar", "espresso", "amaca", "calamita", "pane",
                           "aureola", "patto_sangue", "corno", "occhio_diavolo", "sigillo", "zoccolo", "zaino", "piuma", "pace_eterna",
                           "holy_mantle", "eucarestia", "golden_requiem", "redenzione", "blood_thirst", "false_redemption", "king_crimson",
                           "d6", "more_options", "void", "esc_key", "bussola", "gomma", "piede_porco", "campanello", "cuffie", "camomilla",
                           "cuscino", "lente", "mazzo_chiavi", "abaco", "caricabatterie", "rosario", "teschio_oro", "anello_patto", "fiamma_eterna"})
        cell(id, [&](Vector2 c) { draw_item_icon(id, c, s, t); });
    Goods kinds[] = {Goods::Heart, Goods::Key, Goods::Bomb, Goods::Battery, Goods::Token, Goods::Megatoken, Goods::Score, Goods::Coins, Goods::Sack, Goods::Chest, Goods::Vault};
    for (Goods g : kinds) {
        Offer o{g, "", g == Goods::Coins ? 12 : 3, 0, false};
        cell(goods_name(o), [&](Vector2 c) { draw_goods_badge(o, c, s, t, true); });
    }
    for (const char* id : {"muro", "armadietto", "fotocopiatrice", "assistente", "fontana", "pavimento", "gatto", "laboratorio", "bacheca", "temporale", "planimetria"})
        cell(id, [&](Vector2 c) { draw_event_icon(id, c, s, t); });
    cell("mendicante", [&](Vector2 c) { draw_beggar_icon(c, s, t, false, false); });
    cell("del sangue", [&](Vector2 c) { draw_beggar_icon(c, s, t, true, false); });
    cell("delle chiavi", [&](Vector2 c) { draw_beggar_icon(c, s, t, 2, false); });
    cell("delle bombe", [&](Vector2 c) { draw_beggar_icon(c, s, t, 3, false); });
    cell("andato", [&](Vector2 c) { draw_beggar_icon(c, s, t, false, true); });
    cell("cratere", [&](Vector2 c) { draw_crater(c, s, t); });
    const char* statues[] = {"", "angelo", "gatto", "drago", "sfinge", "dea bendata", "idolo", "pensatore", "Morfeo", "Custode"};
    for (int k = 1; k <= 9; ++k) {
        cell(statues[k], [&](Vector2 c) { draw_statue(Statue(k), c, s, t, false); });
        cell(std::string(statues[k]) + " rotto", [&](Vector2 c) { draw_statue(Statue(k), c, s, t, true); });
    }
}

} // namespace sapp
