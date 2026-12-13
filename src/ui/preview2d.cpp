// TEST NEW FEATURE (menu di debug), branch 2d: le stanze disegnate in codice, come le icone, ma in prospettiva, con la
// camera in prima persona di Doom. La porta si vede di fronte, si apre, si cammina attraverso la soglia e la stanza è
// davanti; uscendo si torna indietro. Niente immagini: un piccolo disegnatore in prospettiva (i poligoni si tagliano sul
// piano vicino all'occhio, si proiettano, si disegnano dal più lontano al più vicino) con la luce delle torce su ogni
// vertice e il buio che cresce con la distanza. Non tocca run, profilo o salvataggi.
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <cstdlib>
#include <map>
#include <sstream>

#include "ui/app_state.hpp"

#include <raymath.h> // dopo raylib.h
#include <rlgl.h>

namespace sapp {

namespace {

// ---------------------------------------------------------------- numeri a caso, ripetibili

struct Rnd {
    uint32_t s;
    explicit Rnd(uint32_t seed) : s(seed * 2654435761u + 1) {}
    float f() {
        s ^= s << 13, s ^= s >> 17, s ^= s << 5;
        return float(s & 0xffffff) / float(0x1000000);
    }
    float r(float a, float b) { return a + (b - a) * f(); }
};

Color mix(Color a, Color b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    return {(unsigned char)(a.r + (b.r - a.r) * t), (unsigned char)(a.g + (b.g - a.g) * t), (unsigned char)(a.b + (b.b - a.b) * t),
            (unsigned char)(a.a + (b.a - a.a) * t)};
}
Color shade(Color c, float k) {
    return {(unsigned char)std::clamp(c.r * k, 0.f, 255.f), (unsigned char)std::clamp(c.g * k, 0.f, 255.f),
            (unsigned char)std::clamp(c.b * k, 0.f, 255.f), c.a};
}

// ---------------------------------------------------------------- la camera e la luce

// Il mondo: x a destra, y in avanti (verso il fondo della stanza), z in alto
struct Cam {
    Vector3 pos{0, 0, 1.65f};
    float yaw = 0, pitch = 0; // radianti; pitch negativo guarda in basso
    float fov = 62;           // verticale, gradi
    Rectangle view{0, 0, 800, 600};
    Vector3 f, r, u;
    float focal = 500, cx = 400, cy = 300;
    void setup() {
        f = {std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch)};
        r = {std::cos(yaw), -std::sin(yaw), 0};
        u = Vector3CrossProduct(r, f);
        focal = view.height / 2 / std::tan(fov * DEG2RAD / 2);
        cx = view.x + view.width / 2, cy = view.y + view.height / 2;
    }
    Vector3 to_cam(Vector3 p) const {
        Vector3 d = Vector3Subtract(p, pos);
        return {Vector3DotProduct(d, r), Vector3DotProduct(d, u), Vector3DotProduct(d, f)};
    }
    Vector2 proj(Vector3 c) const { return {cx + c.x / c.z * focal, cy - c.y / c.z * focal}; }
    bool screen(Vector3 world, Vector2* out, float* depth = nullptr) const {
        Vector3 c = to_cam(world);
        if (c.z < 0.06f) return false;
        *out = proj(c);
        if (depth) *depth = c.z;
        return true;
    }
    float px(float size, float depth) const { return size * focal / std::max(depth, 0.06f); }
    Ray mouse_ray() const {
        Vector2 m = GetMousePosition();
        float x = (m.x - cx) / focal, y = -(m.y - cy) / focal;
        Vector3 d = Vector3Normalize(Vector3Add(Vector3Add(f, Vector3Scale(r, x)), Vector3Scale(u, y)));
        return {pos, d};
    }
};

struct PointLight {
    Vector3 p;
    Vector3 col;
    float power;
};

struct Lights {
    std::vector<PointLight> pts;
    Vector3 ambient{0.3f, 0.27f, 0.32f};
    Vector3 fog{0.03f, 0.025f, 0.03f};
    float fog_k = 0.075f;
    Vector3 cam{0, 0, 0};
    // La luce di un punto: l'ambiente (più dall'alto), le torce che calano con la distanza, e il buio di Doom
    Color lit(Color base, Vector3 p, Vector3 n) const {
        Vector3 c = Vector3Scale(ambient, 0.75f + 0.35f * std::max(n.z, 0.f));
        for (const auto& L : pts) {
            Vector3 d = Vector3Subtract(L.p, p);
            float dist = Vector3Length(d);
            float diff = std::max(Vector3DotProduct(n, Vector3Scale(d, 1 / std::max(dist, 0.01f))), 0.f);
            float att = L.power / (1 + dist * dist * 0.55f);
            c = Vector3Add(c, Vector3Scale(L.col, att * (0.25f + 0.75f * diff)));
        }
        float k = std::exp(-Vector3Distance(p, cam) * fog_k);
        Vector3 b{base.r / 255.f, base.g / 255.f, base.b / 255.f};
        Vector3 o{b.x * c.x * k + fog.x * (1 - k), b.y * c.y * k + fog.y * (1 - k), b.z * c.z * k + fog.z * (1 - k)};
        auto to8 = [](float v) { return (unsigned char)std::clamp(std::pow(v, 0.85f) * 255.f, 0.f, 255.f); };
        return {to8(o.x), to8(o.y), to8(o.z), base.a};
    }
};

// ---------------------------------------------------------------- la lista da disegnare

struct Vert {
    Vector3 c; // in coordinate della camera
    Color col;
    Vector2 uv{0, 0};
};

struct Piece {
    float depth = 0;
    int n = 0;
    unsigned tex = 0;            // una texture sul poligono (la faccia delle icone gonfiate)
    std::array<Vert, 12> v;      // un poligono convesso, già tagliato
    std::function<void()> fn;    // o un disegno libero (sfere, icone, linee, fiamme)
};

struct Painter {
    Cam cam;
    Lights light;
    std::vector<Piece> list;
    Rectangle bounds{0, 0, 0, 0}; // l'ultimo oggetto: il suo rettangolo sullo schermo (per l'hover)
    bool track = false;

    void begin(const Cam& c) {
        cam = c;
        cam.setup();
        light.cam = cam.pos;
        list.clear();
    }
    void track_begin() { track = true, bounds = {1e9f, 1e9f, -1e9f, -1e9f}; }
    Rectangle track_end() {
        track = false;
        return bounds.width < bounds.x ? Rectangle{0, 0, 0, 0} : Rectangle{bounds.x, bounds.y, bounds.width - bounds.x, bounds.height - bounds.y};
    }
    void grow(Vector2 p, float pad = 0) {
        if (!track) return;
        bounds.x = std::min(bounds.x, p.x - pad), bounds.y = std::min(bounds.y, p.y - pad);
        bounds.width = std::max(bounds.width, p.x + pad), bounds.height = std::max(bounds.height, p.y + pad);
    }

    // Un poligono nel mondo, con la sua normale (per la luce e per non disegnare le facce girate). bias: spinge avanti o
    // indietro nell'ordine (i dettagli sulle facce)
    void poly(std::initializer_list<Vector3> pts, Vector3 n, Color base, float bias = 0, bool two_sided = false, const Color* cols = nullptr) {
        poly_n(pts.begin(), int(pts.size()), n, base, bias, two_sided, cols);
    }
    void poly_n(const Vector3* pts, int count, Vector3 n, Color base, float bias = 0, bool two_sided = false, const Color* cols = nullptr,
                const Vector2* uvs = nullptr, unsigned tex = 0) {
        Vector3 center{0, 0, 0};
        for (int i = 0; i < count; ++i) center = Vector3Add(center, pts[i]);
        center = Vector3Scale(center, 1.f / float(count));
        if (!two_sided && Vector3DotProduct(n, Vector3Subtract(cam.pos, center)) <= 0) return;
        if (two_sided && Vector3DotProduct(n, Vector3Subtract(cam.pos, center)) < 0) n = Vector3Negate(n);
        // In camera, poi tagliato sul piano vicino (Sutherland-Hodgman su un piano)
        std::array<Vert, 12> in{};
        int k = 0;
        for (int i = 0; i < count && k < 12; ++i)
            in[size_t(k++)] = {cam.to_cam(pts[i]), cols ? cols[i] : light.lit(base, pts[i], n), uvs ? uvs[i] : Vector2{0, 0}};
        const float near = 0.06f;
        std::array<Vert, 12> out{};
        int m = 0;
        for (int a = 0; a < k; ++a) {
            const Vert& A = in[size_t(a)];
            const Vert& B = in[size_t((a + 1) % k)];
            bool ina = A.c.z >= near, inb = B.c.z >= near;
            if (ina && m < 12) out[size_t(m++)] = A;
            if (ina != inb && m < 12) {
                float t = (near - A.c.z) / (B.c.z - A.c.z);
                out[size_t(m++)] = {Vector3Lerp(A.c, B.c, t), mix(A.col, B.col, t), Vector2Lerp(A.uv, B.uv, t)};
            }
        }
        if (m < 3) return;
        Piece pc;
        pc.n = m;
        pc.v = out;
        pc.tex = tex;
        float d = 0;
        for (int a = 0; a < m; ++a) d += out[size_t(a)].c.z, grow(cam.proj(out[size_t(a)].c));
        pc.depth = d / float(m) + bias;
        list.push_back(std::move(pc));
    }
    void quad(Vector3 a, Vector3 b, Vector3 c, Vector3 d, Color base, float bias = 0, bool two_sided = false) {
        Vector3 n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(d, a)));
        poly({a, b, c, d}, n, base, bias, two_sided);
    }
    // Una scatola orientata: centro e i tre semiassi (ognuno con la sua lunghezza)
    void obox(Vector3 c, Vector3 ex, Vector3 ey, Vector3 ez, Color base, float bias = 0, float top_light = 1.12f) {
        auto P = [&](float sx, float sy, float sz) {
            return Vector3Add(c, Vector3Add(Vector3Scale(ex, sx), Vector3Add(Vector3Scale(ey, sy), Vector3Scale(ez, sz))));
        };
        Vector3 nx = Vector3Normalize(ex), ny = Vector3Normalize(ey), nz = Vector3Normalize(ez);
        poly({P(1, -1, -1), P(1, 1, -1), P(1, 1, 1), P(1, -1, 1)}, nx, base, bias);
        poly({P(-1, 1, -1), P(-1, -1, -1), P(-1, -1, 1), P(-1, 1, 1)}, Vector3Negate(nx), base, bias);
        poly({P(1, 1, -1), P(-1, 1, -1), P(-1, 1, 1), P(1, 1, 1)}, ny, base, bias);
        poly({P(-1, -1, -1), P(1, -1, -1), P(1, -1, 1), P(-1, -1, 1)}, Vector3Negate(ny), base, bias);
        poly({P(-1, -1, 1), P(1, -1, 1), P(1, 1, 1), P(-1, 1, 1)}, nz, shade(base, top_light), bias);
        poly({P(-1, 1, -1), P(1, 1, -1), P(1, -1, -1), P(-1, -1, -1)}, Vector3Negate(nz), base, bias);
    }
    void box(Vector3 c, Vector3 size, Color base, float bias = 0) {
        obox(c, {size.x / 2, 0, 0}, {0, size.y / 2, 0}, {0, 0, size.z / 2}, base, bias);
    }
    // Un cilindro verticale (base a z0), con il coperchio
    void cylinder(Vector3 base, float rad, float h, Color col, int seg = 18, float bias = 0, float r_top = -1) {
        if (r_top < 0) r_top = rad;
        for (int i = 0; i < seg; ++i) {
            float a0 = 2 * PI * float(i) / float(seg), a1 = 2 * PI * float(i + 1) / float(seg), am = (a0 + a1) / 2;
            Vector3 n{std::cos(am), std::sin(am), (rad - r_top) / std::max(h, 0.01f)};
            poly({{base.x + std::cos(a0) * rad, base.y + std::sin(a0) * rad, base.z}, {base.x + std::cos(a1) * rad, base.y + std::sin(a1) * rad, base.z},
                  {base.x + std::cos(a1) * r_top, base.y + std::sin(a1) * r_top, base.z + h}, {base.x + std::cos(a0) * r_top, base.y + std::sin(a0) * r_top, base.z + h}},
                 Vector3Normalize(n), col, bias);
        }
        if (r_top > 0.001f) {
            // il coperchio: un poligono a ventaglio, a spicchi
            for (int i = 0; i < seg; i += 2) {
                float a0 = 2 * PI * float(i) / float(seg), a1 = 2 * PI * float(i + 1) / float(seg), a2 = 2 * PI * float(i + 2) / float(seg);
                poly({{base.x, base.y, base.z + h}, {base.x + std::cos(a0) * r_top, base.y + std::sin(a0) * r_top, base.z + h},
                      {base.x + std::cos(a1) * r_top, base.y + std::sin(a1) * r_top, base.z + h}, {base.x + std::cos(a2) * r_top, base.y + std::sin(a2) * r_top, base.z + h}},
                     {0, 0, 1}, shade(col, 1.1f), bias - 0.001f);
            }
        }
    }
    // Una sfera: un cerchio sfumato, con la luce dalla parte delle torce e il riflesso
    void sphere(Vector3 c, float rad, Color base, float gloss = 0.4f, float bias = 0, float glow = 0) {
        Vector2 s;
        float d;
        if (!cam.screen(c, &s, &d)) return;
        float pr = cam.px(rad, d);
        grow(s, pr);
        Color mid = light.lit(base, c, Vector3Normalize(Vector3Subtract(cam.pos, c)));
        Color dark = shade(mid, 0.45f);
        // da dove arriva la luce, sullo schermo
        Vector2 ld{0, -1};
        float best = 0;
        for (const auto& L : light.pts) {
            float w = L.power / (1 + Vector3DistanceSqr(L.p, c) * 0.55f);
            if (w > best) {
                Vector2 ls;
                if (cam.screen(L.p, &ls)) best = w, ld = Vector2Normalize(Vector2Subtract(ls, s));
            }
        }
        Piece pc;
        pc.depth = d + bias;
        pc.fn = [=]() {
            DrawCircleV(s, pr, dark);
            DrawCircleGradient({float(s.x + ld.x * pr * 0.22f), float(s.y + ld.y * pr * 0.22f)}, pr * 0.82f, shade(mid, 1.15f), Fade(mid, 0));
            DrawCircleV({s.x + ld.x * pr * 0.12f, s.y + ld.y * pr * 0.12f}, pr * 0.6f, Fade(mid, 0.55f));
            if (glow > 0) DrawCircleV(s, pr, Fade(base, glow));
            if (gloss > 0) DrawCircleV({s.x + ld.x * pr * 0.45f, s.y + ld.y * pr * 0.45f}, pr * 0.16f, Fade(WHITE, gloss));
        };
        list.push_back(std::move(pc));
    }
    // Una linea nel mondo, spessa in proporzione alla distanza
    void line(Vector3 a, Vector3 b, float w, Color col, float bias = -0.002f) {
        Vector3 ca = cam.to_cam(a), cb = cam.to_cam(b);
        if (ca.z < 0.06f && cb.z < 0.06f) return;
        if (ca.z < 0.06f) ca = Vector3Lerp(ca, cb, (0.06f - ca.z) / (cb.z - ca.z));
        if (cb.z < 0.06f) cb = Vector3Lerp(cb, ca, (0.06f - cb.z) / (ca.z - cb.z));
        Vector2 sa = cam.proj(ca), sb = cam.proj(cb);
        float th = std::max(1.f, cam.px(w, (ca.z + cb.z) / 2));
        Color c = light.lit(col, Vector3Lerp(a, b, 0.5f), Vector3Normalize(Vector3Subtract(cam.pos, a)));
        Piece pc;
        pc.depth = (ca.z + cb.z) / 2 + bias;
        pc.fn = [=]() { DrawLineEx(sa, sb, th, c); };
        list.push_back(std::move(pc));
    }
    // Un disegno libero, a una profondità
    void custom(Vector3 at, std::function<void(Vector2 s, float px_per_m)> fn, float bias = 0) {
        Vector2 s;
        float d;
        if (!cam.screen(at, &s, &d)) return;
        float k = cam.px(1, d);
        Piece pc;
        pc.depth = d + bias;
        pc.fn = [=]() { fn(s, k); };
        list.push_back(std::move(pc));
    }
    void flush() {
        std::stable_sort(list.begin(), list.end(), [](const Piece& a, const Piece& b) { return a.depth > b.depth; });
        rlDisableBackfaceCulling();
        for (const auto& p : list) {
            if (p.fn) {
                p.fn();
                continue;
            }
            rlSetTexture(p.tex ? p.tex : rlGetTextureIdDefault()); // senza: la texture bianca, non quella rimasta dall'ultimo disegno
            rlBegin(RL_TRIANGLES);
            for (int i = 1; i + 1 < p.n; ++i) {
                for (int j : {0, i, i + 1}) {
                    const Vert& v = p.v[size_t(j)];
                    Vector2 s = cam.proj(v.c);
                    rlColor4ub(v.col.r, v.col.g, v.col.b, v.col.a);
                    rlTexCoord2f(v.uv.x, v.uv.y);
                    rlVertex2f(s.x, s.y);
                }
            }
            rlEnd();
            if (p.tex) rlSetTexture(0);
        }
        rlEnableBackfaceCulling();
    }
};

// ---------------------------------------------------------------- molle e particelle

struct Spring {
    float x = 0, v = 0;
    void step(float target, float dt, float k = 140, float damp = 13) {
        v += (k * (target - x) - damp * v) * dt;
        x += v * dt;
    }
};

struct Bit {
    Vector3 p, v;
    float life, age = 0, size, spin = 0;
    Color c;
    int kind; // 0 scheggia, 1 fumo, 2 scintilla, 3 fuoco, 4 polvere nella luce
};

struct Fx {
    std::vector<Bit> bits;
    float shake = 0, flash = 0;
    float rnd() { return float(GetRandomValue(0, 10000)) / 10000; }
    void boom(Vector3 at, float s = 1) {
        for (int i = 0; i < 40; ++i) {
            float a = rnd() * 6.28f, up = 0.4f + rnd() * 0.6f, sp = (3 + rnd() * 5) * s;
            bits.push_back({at, {std::cos(a) * sp * (1 - up * 0.5f), std::sin(a) * sp * (1 - up * 0.5f), up * sp}, 1.8f, 0, (0.05f + rnd() * 0.1f) * s,
                            rnd() * 900 - 450, i % 3 ? Color{105, 100, 96, 255} : Color{86, 104, 76, 255}, 0});
        }
        for (int i = 0; i < 14; ++i) {
            Vector3 d{rnd() - 0.5f, rnd() - 0.5f, rnd() * 0.8f};
            bits.push_back({at, Vector3Scale(d, 3 * s), 0.5f, 0, 0.45f * s, 0, i % 2 ? Color{255, 170, 60, 255} : Color{255, 236, 150, 255}, 3});
        }
        for (int i = 0; i < 18; ++i) {
            Vector3 d{rnd() - 0.5f, rnd() - 0.5f, 0.4f + rnd() * 0.6f};
            bits.push_back({Vector3Add(at, Vector3Scale(d, 0.3f)), Vector3Scale(d, 1.1f * s), 2.0f, 0, 0.35f * s, 0, Color{110, 104, 106, 255}, 1});
        }
        for (int i = 0; i < 30; ++i) {
            float a = rnd() * 6.28f, sp = 2 + rnd() * 5;
            bits.push_back({at, {std::cos(a) * sp, std::sin(a) * sp, 1 + rnd() * 4}, 0.7f, 0, 0.02f, 0, i % 2 ? Color{255, 220, 120, 255} : Color{255, 140, 40, 255}, 2});
        }
        shake = 1, flash = 1;
    }
    void sparks(Vector3 at, int n) {
        for (int i = 0; i < n; ++i) {
            float a = rnd() * 6.28f, sp = 0.4f + rnd() * 1.4f;
            bits.push_back({at, {std::cos(a) * sp, std::sin(a) * sp, 0.6f + rnd() * 1.2f}, 0.45f, 0, 0.015f, 0,
                            i % 2 ? Color{255, 220, 120, 255} : Color{255, 150, 50, 255}, 2});
        }
    }
    void dust(Vector3 at, int n, Color c) {
        for (int i = 0; i < n; ++i) {
            float a = rnd() * 6.28f;
            bits.push_back({at, {std::cos(a) * 0.6f, std::sin(a) * 0.6f, 0.2f + rnd() * 0.5f}, 0.9f, 0, 0.12f, 0, c, 1});
        }
    }
    void update(float dt) {
        for (auto& b : bits) {
            b.age += dt;
            if (b.kind == 0 || b.kind == 2) {
                b.v.z -= 12 * dt;
                b.p = Vector3Add(b.p, Vector3Scale(b.v, dt));
                if (b.p.z < b.size) b.p.z = b.size, b.v.z *= -0.35f, b.v.x *= 0.6f, b.v.y *= 0.6f, b.spin *= 0.5f;
            } else if (b.kind == 1) {
                b.v = Vector3Scale(b.v, 1 - dt * 1.4f);
                b.v.z += 0.3f * dt;
                b.p = Vector3Add(b.p, Vector3Scale(b.v, dt));
            } else {
                b.v = Vector3Scale(b.v, 1 - dt * 4);
                b.p = Vector3Add(b.p, Vector3Scale(b.v, dt));
            }
        }
        std::erase_if(bits, [](const Bit& b) { return b.age > b.life; });
        shake = std::max(0.f, shake - dt * 2.2f);
        flash = std::max(0.f, flash - dt * 5);
    }
    void add(Painter& P) const {
        for (const auto& b : bits) {
            float q = b.age / b.life;
            Vector3 p = b.p;
            float size = b.size, spin = b.spin * b.age;
            Color c = b.c;
            int kind = b.kind;
            Color lc = kind == 0 ? P.light.lit(c, p, {0, 0, 1}) : c;
            P.custom(p, [=](Vector2 s, float k) {
                float r = size * k;
                if (kind == 0) DrawRectanglePro({s.x, s.y, r * 2, r * 1.4f}, {r, r * 0.7f}, spin, Fade(lc, std::min(1.f, (1 - q) * 3)));
                else if (kind == 1) DrawCircleV(s, r * (1 + q * 2.5f), Fade(c, 0.4f * (1 - q)));
                else {
                    BeginBlendMode(BLEND_ADDITIVE);
                    if (kind == 2) DrawCircleV(s, std::max(1.5f, r), Fade(c, 1 - q));
                    else DrawCircleV(s, r * (0.5f + q * 1.6f), Fade(c, 0.9f * (1 - q)));
                    EndBlendMode();
                }
            });
        }
    }
};

// ---------------------------------------------------------------- le icone in 3D

// Due modi di dare volume alle icone di oggi, che di fronte restano le stesse:
//  1 gonfiata: la faccia davanti è l'icona disegnata, su una superficie che si curva verso l'osservatore e torna a zero
//    sui bordi della sagoma (lo spessore segue la distanza dal bordo); dietro, la stessa superficie, più scura
//  2 forme 3D: ogni comando di disegno dell'icona diventa un solido (il cerchio una sfera, il rettangolo una scatola, la
//    linea un cilindro, l'anello un toro, il triangolo un prisma), uno davanti all'altro nell'ordine del disegno
int g_icon_mode = 1;

struct IconTri {
    Vector3 p[3];   // in coordinate locali: x a destra, y verso il fondo (davanti = -y), z in alto; l'icona è larga 1
    Vector3 n;
    Color c[3];
    Vector2 uv[3];
};

struct IconMesh {
    std::vector<IconTri> tris;
    unsigned tex = 0;
};

// L'icona disegnata in una texture, e la sua sagoma
struct IconArt {
    RenderTexture2D rt{};
    Image img{};
};

IconArt& icon_art(const std::string& key, const std::function<void(Vector2, float)>& draw) {
    static std::map<std::string, IconArt> cache;
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    IconArt a;
    const int S = 128;
    a.rt = LoadRenderTexture(S, S);
    BeginTextureMode(a.rt);
    ClearBackground(BLANK);
    draw({S / 2.f, S / 2.f}, S * 0.92f);
    EndTextureMode();
    SetTextureFilter(a.rt.texture, TEXTURE_FILTER_BILINEAR);
    a.img = LoadImageFromTexture(a.rt.texture);
    ImageFlipVertical(&a.img); // le render texture sono capovolte
    return cache[key] = a;
}

// 1: la superficie gonfiata, su una griglia
IconMesh inflate(const IconArt& art, float depth = 0.16f) {
    IconMesh m;
    m.tex = art.rt.texture.id;
    const int N = 56;
    int W = art.img.width;
    std::vector<float> alpha(size_t((N + 1) * (N + 1)));
    auto opaque = [&](int x, int y) { return GetImageColor(art.img, std::clamp(x, 0, W - 1), std::clamp(y, 0, W - 1)).a > 60; };
    // la distanza dal bordo, in celle: una distanza a smussi (chamfer) sulla griglia
    std::vector<float> dist(size_t((N + 1) * (N + 1)), 0);
    auto at = [&](int i, int j) -> float& { return dist[size_t(j * (N + 1) + i)]; };
    for (int j = 0; j <= N; ++j)
        for (int i = 0; i <= N; ++i) at(i, j) = opaque(i * (W - 1) / N, j * (W - 1) / N) ? 1e6f : 0;
    for (int pass = 0; pass < 2; ++pass)
        for (int jj = 0; jj <= N; ++jj)
            for (int ii = 0; ii <= N; ++ii) {
                int i = pass ? N - ii : ii, j = pass ? N - jj : jj, d = pass ? 1 : -1;
                float& v = at(i, j);
                if (v == 0) continue;
                auto get = [&](int x, int y) { return x < 0 || y < 0 || x > N || y > N ? 0.f : at(x, y); };
                v = std::min({v, get(i + d, j) + 1, get(i, j + d) + 1, get(i + d, j + d) + 1.414f, get(i - d, j + d) + 1.414f});
            }
    float dmax = 1;
    for (float v : dist) dmax = std::max(dmax, v < 1e5f ? v : 0);
    auto h = [&](int i, int j) {
        float d = at(i, j);
        return d <= 0 ? 0.f : depth * std::sqrt(std::min(1.f, d / std::max(3.f, dmax * 0.6f)));
    };
    auto P = [&](int i, int j, float side) { return Vector3{float(i) / N - 0.5f, -h(i, j) * side, 0.5f - float(j) / N}; };
    auto normal = [&](int i, int j, float side) {
        float dx = (h(std::min(i + 1, N), j) - h(std::max(i - 1, 0), j)) * float(N) / 2;
        float dz = (h(i, std::max(j - 1, 0)) - h(i, std::min(j + 1, N))) * float(N) / 2;
        return Vector3Normalize({dx * side, -side, -dz * side});
    };
    for (int j = 0; j < N; ++j)
        for (int i = 0; i < N; ++i) {
            bool any = false;
            for (int y = j * (W - 1) / N; y <= (j + 1) * (W - 1) / N && !any; y += 2)
                for (int x = i * (W - 1) / N; x <= (i + 1) * (W - 1) / N && !any; x += 2) any = opaque(x, y);
            if (!any) continue;
            for (float side : {1.f, -1.f}) {
                int q[4][2] = {{i, j}, {i + 1, j}, {i + 1, j + 1}, {i, j + 1}};
                Vector3 pts[4];
                Vector2 uv[4];
                Vector3 ns[4];
                for (int k = 0; k < 4; ++k) {
                    pts[k] = P(q[k][0], q[k][1], side);
                    uv[k] = {float(q[k][0]) / N, 1 - float(q[k][1]) / N};
                    ns[k] = normal(q[k][0], q[k][1], side);
                }
                Color base = side > 0 ? WHITE : Color{120, 116, 120, 255};
                int order[2][3] = {{0, 1, 2}, {0, 2, 3}};
                for (auto& o : order) {
                    IconTri t;
                    for (int k = 0; k < 3; ++k) {
                        int id = side > 0 ? o[k] : o[2 - k];
                        t.p[k] = pts[id], t.uv[k] = uv[id], t.c[k] = base;
                    }
                    t.n = Vector3Normalize(Vector3Add(Vector3Add(ns[o[0]], ns[o[1]]), ns[o[2]]));
                    m.tris.push_back(t);
                }
            }
        }
    return m;
}

// 2: i solidi, dai comandi dell'icona. Coordinate dell'icona (u a destra, v in basso, larghezza 1) in locali
IconMesh solids(const std::vector<IconShape>& shapes) {
    IconMesh m;
    auto L = [](float u, float v, float d) { return Vector3{u, d, -v}; }; // d: profondità (negativa = verso chi guarda)
    auto tri = [&](Vector3 a, Vector3 b, Vector3 c, Color col) {
        IconTri t;
        t.p[0] = a, t.p[1] = b, t.p[2] = c;
        t.n = Vector3Normalize(Vector3CrossProduct(Vector3Subtract(b, a), Vector3Subtract(c, a)));
        t.c[0] = t.c[1] = t.c[2] = col;
        m.tris.push_back(t);
    };
    auto quad = [&](Vector3 a, Vector3 b, Vector3 c, Vector3 d, Color col) { tri(a, b, c, col), tri(a, c, d, col); };
    // un ellissoide: centro, raggi
    auto ellipsoid = [&](Vector3 c, Vector3 r, Color col) {
        const int A = 14, B = 8;
        auto pt = [&](int i, int j) {
            float th = 2 * PI * float(i) / A, ph = PI * float(j) / B - PI / 2;
            return Vector3{c.x + std::cos(ph) * std::cos(th) * r.x, c.y + std::cos(ph) * std::sin(th) * r.y, c.z + std::sin(ph) * r.z};
        };
        for (int j = 0; j < B; ++j)
            for (int i = 0; i < A; ++i) {
                Vector3 a = pt(i, j), b = pt(i + 1, j), cc = pt(i + 1, j + 1), d = pt(i, j + 1);
                IconTri t1, t2;
                auto nrm = [&](Vector3 p) { return Vector3Normalize({(p.x - c.x) / (r.x * r.x), (p.y - c.y) / (r.y * r.y), (p.z - c.z) / (r.z * r.z)}); };
                t1.p[0] = a, t1.p[1] = cc, t1.p[2] = b;
                t2.p[0] = a, t2.p[1] = d, t2.p[2] = cc;
                for (auto* t : {&t1, &t2}) {
                    t->n = nrm(Vector3Scale(Vector3Add(Vector3Add(t->p[0], t->p[1]), t->p[2]), 1.f / 3));
                    t->c[0] = t->c[1] = t->c[2] = col;
                    m.tris.push_back(*t);
                }
            }
    };
    // un cilindro tra due punti
    auto cylinder = [&](Vector3 a, Vector3 b, float rad, Color col) {
        Vector3 ax = Vector3Normalize(Vector3Subtract(b, a));
        Vector3 ref = std::fabs(ax.y) < 0.9f ? Vector3{0, 1, 0} : Vector3{1, 0, 0};
        Vector3 e1 = Vector3Normalize(Vector3CrossProduct(ax, ref)), e2 = Vector3CrossProduct(ax, e1);
        const int K = 10;
        for (int i = 0; i < K; ++i) {
            float t0 = 2 * PI * float(i) / K, t1 = 2 * PI * float(i + 1) / K;
            Vector3 o0 = Vector3Add(Vector3Scale(e1, std::cos(t0) * rad), Vector3Scale(e2, std::sin(t0) * rad));
            Vector3 o1 = Vector3Add(Vector3Scale(e1, std::cos(t1) * rad), Vector3Scale(e2, std::sin(t1) * rad));
            quad(Vector3Add(a, o0), Vector3Add(b, o0), Vector3Add(b, o1), Vector3Add(a, o1), col);
            tri(a, Vector3Add(a, o0), Vector3Add(a, o1), col);
            tri(b, Vector3Add(b, o1), Vector3Add(b, o0), col);
        }
    };
    // ogni forma sta davanti a quelle disegnate prima che copre: il fronte un poco più avanti del loro
    struct Prev {
        Rectangle r;
        float front;
    };
    std::vector<Prev> prev;
    for (const auto& sh : shapes) {
        if (sh.c.a < 140) continue; // i riflessi trasparenti: in 3D li fa la luce
        const float* a = sh.a;
        Rectangle r{};
        float half = 0.05f;
        switch (sh.kind) {
        case IconShape::Circle: r = {a[0] - a[2], a[1] - a[2], 2 * a[2], 2 * a[2]}, half = std::max(0.04f, a[2] * 0.8f); break;
        case IconShape::Rect: r = {a[0], a[1], a[2], a[3]}, half = std::min(a[2], a[3]) * 0.45f + 0.03f; break;
        case IconShape::Line:
            r = {std::min(a[0], a[2]) - a[4], std::min(a[1], a[3]) - a[4], std::fabs(a[2] - a[0]) + 2 * a[4], std::fabs(a[3] - a[1]) + 2 * a[4]},
            half = std::max(0.015f, a[4] / 2);
            break;
        case IconShape::Tri:
            r.x = std::min({a[0], a[2], a[4]}), r.y = std::min({a[1], a[3], a[5]});
            r.width = std::max({a[0], a[2], a[4]}) - r.x, r.height = std::max({a[1], a[3], a[5]}) - r.y;
            break;
        case IconShape::Ring: r = {a[0] - a[2] - a[3], a[1] - a[2] - a[3], 2 * (a[2] + a[3]), 2 * (a[2] + a[3])}, half = std::max(0.012f, a[3] / 2); break;
        }
        float front = -half;
        for (const auto& q : prev)
            if (CheckCollisionRecs(r, q.r)) front = std::min(front, q.front - 0.012f);
        prev.push_back({r, front});
        float lift = front + half; // il centro della forma in profondità
        switch (sh.kind) {
        case IconShape::Circle: ellipsoid(L(a[0], a[1], lift), {a[2], half, a[2]}, sh.c); break;
        case IconShape::Rect: {
            float d = half;
            Vector3 p0 = L(a[0], a[1] + a[3], lift - d), p1 = L(a[0] + a[2], a[1], lift + d);
            Vector3 lo{p0.x, std::min(p0.y, p1.y), std::min(p0.z, p1.z)}, hi{p1.x, std::max(p0.y, p1.y), std::max(p0.z, p1.z)};
            Vector3 v[8] = {{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {lo.x, lo.y, hi.z},
                            {lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}};
            quad(v[0], v[1], v[2], v[3], sh.c); // davanti
            quad(v[5], v[4], v[7], v[6], sh.c); // dietro
            quad(v[3], v[2], v[6], v[7], sh.c); // sopra
            quad(v[4], v[5], v[1], v[0], sh.c); // sotto
            quad(v[4], v[0], v[3], v[7], sh.c); // sinistra
            quad(v[1], v[5], v[6], v[2], sh.c); // destra
            break;
        }
        case IconShape::Line: cylinder(L(a[0], a[1], lift), L(a[2], a[3], lift), std::max(0.015f, a[4] / 2), sh.c); break;
        case IconShape::Tri: {
            float d = 0.05f;
            Vector3 f[3] = {L(a[0], a[1], lift - d), L(a[2], a[3], lift - d), L(a[4], a[5], lift - d)};
            Vector3 bk[3] = {L(a[0], a[1], lift + d), L(a[2], a[3], lift + d), L(a[4], a[5], lift + d)};
            Vector3 nn = Vector3CrossProduct(Vector3Subtract(f[1], f[0]), Vector3Subtract(f[2], f[0]));
            if (nn.y > 0) std::swap(f[1], f[2]), std::swap(bk[1], bk[2]);
            tri(f[0], f[1], f[2], sh.c);
            tri(bk[0], bk[2], bk[1], sh.c);
            for (int k = 0; k < 3; ++k) quad(f[k], bk[k], bk[(k + 1) % 3], f[(k + 1) % 3], sh.c);
            break;
        }
        case IconShape::Ring: {
            const int K = 18;
            for (int i = 0; i < K; ++i) {
                float t0 = 2 * PI * float(i) / K, t1 = 2 * PI * float(i + 1) / K;
                cylinder(L(a[0] + std::cos(t0) * a[2], a[1] + std::sin(t0) * a[2], lift), L(a[0] + std::cos(t1) * a[2], a[1] + std::sin(t1) * a[2], lift),
                         std::max(0.012f, a[3] / 2), sh.c);
            }
            break;
        }
        }
    }
    return m;
}

// Il modello 3D di un'icona, nel modo scelto, una volta sola
const IconMesh& icon_mesh(const std::string& key, const std::function<void(Vector2, float)>& draw) {
    static std::map<std::string, IconMesh> cache;
    std::string k = key + (g_icon_mode == 1 ? ":1" : ":2");
    auto it = cache.find(k);
    if (it != cache.end()) return it->second;
    if (g_icon_mode == 1) return cache[k] = inflate(icon_art(key, draw));
    return cache[k] = solids(capture_icon([&] { draw({0, 0}, 1); }));
}

// Disegna l'icona in 3D: centro, larghezza, giro attorno alla verticale e inclinazione nel suo piano (gradi)
void icon3d(Painter& P, const std::string& key, const std::function<void(Vector2, float)>& draw, Vector3 at, float size, float yaw_deg, float roll_deg = 0,
            float bias = 0) {
    const IconMesh& m = icon_mesh(key, draw);
    float yaw = yaw_deg * DEG2RAD, roll = roll_deg * DEG2RAD;
    // la rotazione: prima nel piano dell'icona (attorno alla profondità), poi attorno alla verticale
    auto R = [&](Vector3 p) {
        Vector3 q{p.x * std::cos(roll) - p.z * std::sin(roll), p.y, p.x * std::sin(roll) + p.z * std::cos(roll)};
        return Vector3{q.x * std::cos(yaw) - q.y * std::sin(yaw), q.x * std::sin(yaw) + q.y * std::cos(yaw), q.z};
    };
    for (const auto& t : m.tris) {
        Vector3 w[3];
        Color c[3];
        Vector3 n = R(t.n);
        for (int k = 0; k < 3; ++k) {
            w[k] = Vector3Add(at, Vector3Scale(R(t.p[k]), size));
            // la luce: di fronte il colore dell'icona com'è, sui fianchi più scuro; un po' della luce della stanza
            Vector3 to_cam = Vector3Normalize(Vector3Subtract(P.cam.pos, w[k]));
            float facing = std::max(Vector3DotProduct(n, to_cam), 0.f);
            Color room = P.light.lit(Color{200, 200, 200, 255}, w[k], n);
            float warm = (room.r + room.g + room.b) / (3 * 200.f);
            float f = (0.45f + 0.55f * facing) * (0.8f + 0.35f * std::min(warm, 1.2f));
            float fog = std::exp(-Vector3Distance(w[k], P.cam.pos) * P.light.fog_k * 0.6f);
            Color base = t.c[k];
            c[k] = {(unsigned char)std::clamp(base.r * f * fog, 0.f, 255.f), (unsigned char)std::clamp(base.g * f * fog, 0.f, 255.f),
                    (unsigned char)std::clamp(base.b * f * fog, 0.f, 255.f), base.a};
        }
        P.poly_n(w, 3, n, WHITE, bias, false, c, m.tex ? t.uv : nullptr, m.tex);
    }
}

// Le icone che servono, come disegno
std::function<void(Vector2, float)> item_art(const std::string& id) {
    return [id](Vector2 c, float s) { draw_item_icon(id, c, s, 0); };
}
std::function<void(Vector2, float)> goods_art(Goods g, int amount = 1) {
    return [g, amount](Vector2 c, float s) { draw_goods_icon(Offer{g, "", amount, 0, false}, c, s, 0); };
}

// ---------------------------------------------------------------- la cripta del tesoro

constexpr float RW = 10, RD = 13, RH = 4.4f; // larghezza, profondità, altezza; la porta d'ingresso a y = 0
constexpr float DOOR_W = 1.9f, DOOR_H = 2.7f;
// Gli strati del disegno: da dentro una stanza il pavimento e il soffitto non coprono mai niente, e le pareti interne
// nemmeno gli oggetti: si disegnano prima (spinti indietro), e tra loro restano in ordine di distanza
constexpr float kFloorLayer = 1000, kWallLayer = 500;

const Color kStoneA{108, 100, 104, 255}, kStoneB{80, 74, 80, 255}, kMortar{26, 22, 24, 255};
const Color kWoodA{118, 74, 40, 255}, kWoodB{86, 52, 28, 255}, kIron{62, 62, 70, 255}, kGoldC{236, 182, 60, 255};

// Un muro di mattoni in un rettangolo verticale: origine o, direzione lungo il muro e altezza; la normale verso la stanza.
// hole: un buco per la porta (in coordinate lungo il muro)
void brick_wall(Painter& P, Vector3 o, Vector3 along, float length, float height, Vector3 n, uint32_t seed, float hole_a = -1, float hole_b = -1,
                float hole_h = 0, float layer = kWallLayer) {
    Rnd R(seed);
    Vector3 up{0, 0, 1};
    Vector3 back = Vector3Scale(n, -0.02f);
    // la malta dietro, tutta intera (scura)
    auto at = [&](float s, float z, float out) { return Vector3Add(Vector3Add(o, Vector3Scale(along, s)), Vector3Add(Vector3Scale(up, z), Vector3Scale(n, out))); };
    float row_h = 0.36f;
    int rows = int(height / row_h);
    // la malta dietro, a pezzi di un metro (così si ordina bene), senza coprire il buco della porta
    for (int k = 0; k < rows; ++k) {
        float z0 = float(k) * row_h, z1 = z0 + row_h;
        for (float a = 0; a < length - 0.01f; a += 1.0f) {
            float b = std::min(a + 1.0f, length);
            if (hole_a >= 0 && z0 < hole_h && b > hole_a && a < hole_b) {
                if (a < hole_a) P.quad(at(a, z0, -0.02f), at(hole_a, z0, -0.02f), at(hole_a, z1, -0.02f), at(a, z1, -0.02f), kMortar, layer + 0.02f);
                if (b > hole_b) P.quad(at(hole_b, z0, -0.02f), at(b, z0, -0.02f), at(b, z1, -0.02f), at(hole_b, z1, -0.02f), kMortar, layer + 0.02f);
                continue;
            }
            P.quad(at(a, z0, -0.02f), at(b, z0, -0.02f), at(b, z1, -0.02f), at(a, z1, -0.02f), kMortar, layer + 0.02f);
        }
    }
    (void)back;
    for (int k = 0; k < rows; ++k) {
        float z0 = float(k) * row_h + 0.02f, z1 = z0 + row_h - 0.04f;
        float s = k % 2 ? -0.35f : 0;
        while (s < length) {
            float w = R.r(0.55f, 0.95f);
            float a = std::max(s, 0.f) + 0.02f, b = std::min(s + w, length) - 0.02f;
            s += w;
            if (b - a < 0.08f) continue;
            if (hole_a >= 0 && z0 < hole_h && b > hole_a && a < hole_b) { // il buco della porta
                if (a < hole_a) b = hole_a - 0.02f;
                else if (b > hole_b) a = hole_b + 0.02f;
                else continue;
                if (b - a < 0.08f) continue;
            }
            float out = R.r(0.0f, 0.06f);
            Color c = mix(kStoneB, kStoneA, R.f());
            if (R.f() < 0.12f) c = mix(c, Color{70, 84, 62, 255}, 0.45f); // il muschio
            // la faccia e i due bordi che sporgono: sopra più chiaro, sotto più scuro
            P.quad(at(a, z0, out), at(b, z0, out), at(b, z1, out), at(a, z1, out), c, layer);
            P.poly({at(a, z1, out), at(b, z1, out), at(b, z1, -0.02f), at(a, z1, -0.02f)}, up, shade(c, 1.25f), layer + 0.005f);
            P.poly({at(a, z0, -0.02f), at(b, z0, -0.02f), at(b, z0, out), at(a, z0, out)}, Vector3Negate(up), shade(c, 0.6f), layer + 0.005f);
            P.poly({at(a, z0, -0.02f), at(a, z0, out), at(a, z1, out), at(a, z1, -0.02f)}, Vector3Negate(along), shade(c, 0.8f), layer + 0.005f);
            P.poly({at(b, z0, out), at(b, z0, -0.02f), at(b, z1, -0.02f), at(b, z1, out)}, along, shade(c, 0.9f), layer + 0.005f);
            if (R.f() < 0.1f) { // una crepa
                float cx = R.r(a, b), cz = R.r(z0, z1);
                P.line(at(cx, cz, out + 0.005f), at(cx + R.r(-0.15f, 0.15f), cz + R.r(-0.12f, 0.12f), out + 0.005f), 0.012f, Color{20, 18, 20, 255}, layer - 0.01f);
            }
        }
    }
}

// Il pavimento a lastre, con le loro fughe, qualche crepa, monete e sassolini
void flagstones(Painter& P, float x0, float x1, float y0, float y1, uint32_t seed) {
    Rnd R(seed);
    float tile = 0.95f;
    for (float y = y0; y < y1 - 0.01f; y += tile)
        for (float x = x0; x < x1 - 0.01f; x += tile) {
            float a = x + 0.03f, b = std::min(x + tile, x1) - 0.03f, c = y + 0.03f, d = std::min(y + tile, y1) - 0.03f;
            float h = R.r(0.0f, 0.03f);
            Color col = mix(Color{84, 78, 82, 255}, Color{118, 110, 112, 255}, R.f());
            float bx = std::min(x + tile, x1), by = std::min(y + tile, y1);
            P.quad({x, y, -0.02f}, {bx, y, -0.02f}, {bx, by, -0.02f}, {x, by, -0.02f}, kMortar, kFloorLayer + 0.05f); // la fuga
            P.quad({a, c, h}, {b, c, h}, {b, d, h}, {a, d, h}, col, kFloorLayer + 0.02f);
            P.poly({{a, c, -0.02f}, {b, c, -0.02f}, {b, c, h}, {a, c, h}}, {0, -1, 0}, shade(col, 0.7f), kFloorLayer + 0.021f);
            if (R.f() < 0.14f) { // una crepa a zig zag
                Vector3 p{R.r(a, b), R.r(c, d), h + 0.003f};
                for (int k = 0; k < 3; ++k) {
                    Vector3 q{std::clamp(p.x + R.r(-0.25f, 0.25f), a, b), std::clamp(p.y + R.r(-0.25f, 0.25f), c, d), p.z};
                    P.line(p, q, 0.012f, Color{30, 26, 28, 255}, kFloorLayer + 0.015f);
                    p = q;
                }
            }
            if (R.f() < 0.12f) // muschio nelle fughe
                P.line({a, d + 0.02f, 0.0f}, {b, d + 0.02f, 0.0f}, 0.035f, Color{60, 80, 50, 255}, kFloorLayer + 0.019f);
        }
}

// Una torcia sul muro: staffa di ferro, manico, fiamma che trema e il suo alone
void torch(Painter& P, Vector3 at, Vector3 n, float t, float seed) {
    P.obox(Vector3Add(at, Vector3Scale(n, 0.06f)), {0.07f, 0, 0}, Vector3Scale(n, 0.06f), {0, 0, 0.12f}, kIron);
    Vector3 tip = Vector3Add(at, Vector3Add(Vector3Scale(n, 0.32f), {0, 0, 0.38f}));
    Vector3 bot = Vector3Add(at, Vector3Add(Vector3Scale(n, 0.1f), {0, 0, -0.05f}));
    P.line(bot, tip, 0.06f, kWoodB);
    P.cylinder(Vector3Add(tip, {0, 0, -0.06f}), 0.08f, 0.1f, kIron, 10, 0, 0.1f);
    Vector3 flame = Vector3Add(tip, {0, 0, 0.18f});
    P.custom(flame, [t, seed](Vector2 s, float k) {
        float f = 0.85f + 0.15f * std::sin(t * 13 + seed) * std::sin(t * 7.3f + seed * 2);
        BeginBlendMode(BLEND_ADDITIVE);
        DrawCircleGradient({float(s.x), float(s.y)}, std::min(k * 0.7f * f, 160.f), Fade(Color{255, 140, 50, 255}, 0.35f), Fade(Color{255, 120, 40, 255}, 0));
        for (int i = 0; i < 3; ++i) { // tre lingue di fuoco, dal rosso al giallo
            float w = k * (0.12f - 0.03f * float(i)) * f, h = k * (0.36f - 0.07f * float(i)) * f;
            float sway = std::sin(t * 9 + float(i) + seed) * k * 0.025f;
            Color c = i == 0 ? Color{255, 110, 30, 220} : i == 1 ? Color{255, 180, 60, 230} : Color{255, 245, 190, 255};
            DrawEllipse(int(s.x), int(s.y), w, w * 0.9f, c);
            ui::triangle({s.x - w, s.y}, {s.x + w, s.y}, {s.x + sway, s.y - h}, c);
        }
        EndBlendMode();
    }, -0.05f);
}

// Un piedistallo di pietra a gradini, con le scheggiature
void pedestal(Painter& P, Vector3 at, float lift, uint32_t seed) {
    Rnd R(seed);
    Color st = mix(Color{122, 114, 116, 255}, Color{140, 132, 134, 255}, R.f());
    P.box({at.x, at.y, 0.08f}, {0.95f, 0.95f, 0.16f}, shade(st, 0.8f));
    P.box({at.x, at.y, 0.5f}, {0.62f, 0.62f, 0.68f}, st);
    P.box({at.x, at.y, 0.89f + lift}, {0.86f, 0.86f, 0.12f}, shade(st, 0.88f));
    for (int k = 0; k < 3; ++k) { // le scheggiature sugli spigoli
        float zz = R.r(0.25f, 0.8f);
        P.line({at.x - 0.31f + 0.002f, at.y - 0.312f, zz}, {at.x - 0.31f + R.r(0.03f, 0.1f), at.y - 0.312f, zz + R.r(-0.08f, 0.08f)}, 0.01f, Color{40, 36, 38, 255});
    }
    P.line({at.x - 0.31f, at.y - 0.315f, 0.18f}, {at.x + 0.31f, at.y - 0.315f, 0.18f}, 0.012f, Color{60, 56, 58, 255});
}

// Il drago di pietra sul mucchio d'oro: collo che sale, testa con le corna, ali chiuse, la coda attorno
void dragon(Painter& P, Vector3 at, float t, bool broken, Rnd R) {
    Color base = Color{92, 88, 92, 255}, scale = Color{86, 104, 82, 255}, horn = Color{214, 202, 176, 255};
    P.cylinder({at.x, at.y, 0}, 1.25f, 0.3f, shade(base, 0.8f), 24);
    P.cylinder({at.x, at.y, 0.3f}, 1.05f, 0.35f, base, 24);
    for (int i = 0; i < 6; ++i) { // le incisioni sul basamento
        float a = float(i) * 1.047f + 0.5f;
        P.line({at.x + std::cos(a) * 1.06f, at.y + std::sin(a) * 1.06f, 0.36f}, {at.x + std::cos(a) * 1.06f, at.y + std::sin(a) * 1.06f, 0.6f}, 0.02f, shade(base, 0.6f));
    }
    if (broken) {
        for (int i = 0; i < 16; ++i) {
            float a = R.r(0, 6.28f), d = R.r(0.1f, 1.4f), s = R.r(0.12f, 0.32f);
            Vector3 c{at.x + std::cos(a) * d, at.y + std::sin(a) * d * 0.8f, 0.65f + s * 0.4f};
            float rr = R.r(0, 6.28f);
            P.obox(c, {std::cos(rr) * s, std::sin(rr) * s, 0}, {-std::sin(rr) * s * 0.8f, std::cos(rr) * s * 0.8f, 0}, {0, 0, s * 0.6f}, i % 3 ? scale : base);
        }
        for (int i = 0; i < 12; ++i) P.sphere({at.x + R.r(-1.2f, 1.2f), at.y + R.r(-0.9f, 0.6f), 0.66f}, 0.06f, kGoldC, 0.6f);
        return;
    }
    // il mucchio d'oro
    for (int i = 0; i < 70; ++i) {
        float a = R.r(0, 6.28f), d = std::sqrt(R.f()) * 0.85f;
        P.sphere({at.x + std::cos(a) * d, at.y + std::sin(a) * d, 0.66f + (0.85f - d) * 0.35f + R.r(0, 0.05f)}, R.r(0.055f, 0.08f), mix(kGoldC, Color{255, 220, 120, 255}, R.f()), 0.8f, 0, 0.35f);
    }
    // la coda attorno al mucchio
    for (int i = 0; i < 22; ++i) {
        float a = 3.6f + float(i) * 0.2f;
        P.sphere({at.x + std::cos(a) * 0.95f, at.y + std::sin(a) * 0.95f, 0.72f + std::sin(float(i) * 0.4f) * 0.04f}, 0.13f - float(i) * 0.004f, scale, 0.15f);
    }
    // le ali chiuse, membrane con le nervature
    for (float sx : {-1.f, 1.f}) {
        Vector3 root{at.x + sx * 0.35f, at.y + 0.35f, 1.4f};
        Vector3 tip{at.x + sx * 1.05f, at.y + 0.55f, 2.6f}, low{at.x + sx * 0.95f, at.y + 0.45f, 1.0f};
        P.poly({root, tip, low}, {0, -1, 0}, shade(scale, 0.75f), 0.05f, true);
        for (float q : {0.35f, 0.65f}) P.line(root, Vector3Lerp(tip, low, q), 0.025f, shade(scale, 0.5f), 0.04f);
        P.line(root, tip, 0.05f, scale, 0.04f);
    }
    // il corpo e il collo: sfere che salgono e girano verso di noi
    float breath = std::sin(t * 1.3f) * 0.03f;
    const float neck[][4] = {{0, 0.25f, 0.95f, 0.42f}, {0.02f, 0.15f, 1.3f, 0.36f}, {0.05f, 0.0f, 1.62f, 0.3f}, {0.08f, -0.14f, 1.9f, 0.26f}, {0.1f, -0.26f, 2.12f, 0.24f}};
    for (const auto& s : neck) P.sphere({at.x + s[0], at.y + s[1], s[2] + breath}, s[3], scale, 0.12f);
    for (int k = 1; k < 5; ++k) // la cresta
        P.line({at.x + neck[k][0], at.y + neck[k][1] + neck[k][3] * 0.8f, neck[k][2] + breath},
               {at.x + neck[k][0], at.y + neck[k][1] + neck[k][3] * 1.25f, neck[k][2] + 0.18f + breath}, 0.05f, shade(scale, 0.7f), -0.02f);
    Vector3 head{at.x + 0.14f, at.y - 0.45f, 2.38f + breath};
    P.sphere(head, 0.3f, scale, 0.15f);
    P.sphere({head.x + 0.04f, head.y - 0.3f, head.z - 0.1f}, 0.2f, scale, 0.12f, -0.02f);  // il muso
    P.sphere({head.x + 0.04f, head.y - 0.4f, head.z - 0.12f}, 0.14f, shade(scale, 0.95f), 0.1f, -0.03f);
    P.sphere({head.x + 0.04f, head.y - 0.3f, head.z - 0.26f}, 0.14f, shade(scale, 0.8f), 0.08f, -0.015f); // la mascella
    for (float sx : {-1.f, 1.f}) {
        // le corna: linee che si assottigliano
        Vector3 h0{head.x + sx * 0.17f, head.y + 0.08f, head.z + 0.2f};
        Vector3 h1{head.x + sx * 0.3f, head.y + 0.28f, head.z + 0.55f}, h2{head.x + sx * 0.36f, head.y + 0.5f, head.z + 0.66f};
        P.line(h0, h1, 0.07f, horn, -0.04f);
        P.line(h1, h2, 0.04f, horn, -0.04f);
        // gli occhi accesi
        Vector3 eye{head.x + sx * 0.14f, head.y - 0.22f, head.z + 0.06f};
        P.custom(eye, [t](Vector2 s, float k) {
            float g = 0.8f + 0.2f * std::sin(t * 3);
            BeginBlendMode(BLEND_ADDITIVE);
            DrawCircleGradient({float(s.x), float(s.y)}, k * 0.18f, Fade(Color{255, 190, 40, 255}, 0.5f * g), Fade(Color{255, 160, 20, 255}, 0));
            EndBlendMode();
            DrawCircleV(s, k * 0.045f, Color{255, 220, 70, 255});
            DrawCircleV(s, k * 0.018f, Color{40, 20, 10, 255});
        }, -0.06f);
        P.sphere({head.x + sx * 0.06f, head.y - 0.56f, head.z - 0.06f}, 0.022f, Color{20, 16, 16, 255}, 0, -0.05f); // le narici
    }
    for (int k = 0; k < 4; ++k) // i denti
        P.line({head.x - 0.08f + float(k) * 0.05f, head.y - 0.45f, head.z - 0.17f}, {head.x - 0.08f + float(k) * 0.05f, head.y - 0.45f, head.z - 0.24f}, 0.018f,
               Color{230, 224, 200, 255}, -0.05f);
}

// La porta d'ingresso nel muro davanti (a y = 0): stipite di pietra, anta di assi con fasce di ferro e borchie, l'anello,
// il buco della serratura; si apre verso l'interno girando sul cardine di sinistra. lock: il lucchetto (0 niente)
void door(Painter& P, float angle_deg, float t, const Node* symbol_node) {
    float x0 = -DOOR_W / 2, x1 = DOOR_W / 2;
    Color frame = Color{70, 64, 68, 255};
    // lo stipite, con l'architrave
    P.box({x0 - 0.18f, 0, DOOR_H / 2}, {0.36f, 0.5f, DOOR_H}, frame);
    P.box({x1 + 0.18f, 0, DOOR_H / 2}, {0.36f, 0.5f, DOOR_H}, frame);
    P.box({0, 0, DOOR_H + 0.2f}, {DOOR_W + 0.9f, 0.56f, 0.4f}, shade(frame, 0.95f));
    P.box({0, 0, 0.03f}, {DOOR_W, 0.5f, 0.06f}, shade(frame, 0.8f));
    // l'anta: assi, che girano sul cardine
    float a = angle_deg * DEG2RAD;
    Vector3 hinge{x0, 0.05f, 0};
    Vector3 ax{std::cos(a), std::sin(a), 0}, ay{-std::sin(a), std::cos(a), 0};
    auto L = [&](float u, float v, float z) { return Vector3Add(hinge, Vector3Add(Vector3Scale(ax, u), Vector3Add(Vector3Scale(ay, v), {0, 0, z}))); };
    Rnd R(91);
    for (int i = 0; i < 5; ++i) {
        float u = 0.02f + float(i) * DOOR_W / 5, w = DOOR_W / 5 - 0.025f;
        Color c = mix(kWoodB, kWoodA, R.f());
        P.obox(L(u + w / 2, 0, DOOR_H / 2 - 0.02f), Vector3Scale(ax, w / 2), Vector3Scale(ay, 0.05f), {0, 0, DOOR_H / 2 - 0.03f}, c, 0, 1);
        for (int g = 0; g < 4; ++g) { // le venature
            float uu = u + w * R.r(0.2f, 0.8f);
            P.line(L(uu, -0.052f, R.r(0.1f, 0.6f)), L(uu + R.r(-0.02f, 0.02f), -0.052f, R.r(1.6f, 2.6f)), 0.008f, shade(c, 0.7f), -0.01f);
        }
    }
    for (float z : {0.45f, 1.35f, 2.25f}) { // le fasce di ferro con le borchie
        P.obox(L(DOOR_W / 2, -0.07f, z), Vector3Scale(ax, DOOR_W / 2 - 0.02f), Vector3Scale(ay, 0.015f), {0, 0, 0.07f}, kIron, -0.01f);
        for (int b = 0; b < 6; ++b) P.sphere(L(0.12f + float(b) * (DOOR_W - 0.24f) / 5, -0.09f, z), 0.025f, Color{120, 120, 130, 255}, 0.8f, -0.02f);
    }
    // l'anello e la serratura
    Vector3 ring = L(DOOR_W - 0.3f, -0.1f, 1.15f);
    P.custom(ring, [](Vector2 s, float k) {
        DrawRing(s, k * 0.07f, k * 0.095f, 0, 360, 24, Color{150, 120, 60, 255});
        DrawRing({s.x - 1, s.y - 1}, k * 0.07f, k * 0.08f, 200, 340, 12, Color{230, 200, 120, 255});
    }, -0.03f);
    P.obox(L(DOOR_W - 0.3f, -0.08f, 1.38f), Vector3Scale(ax, 0.06f), Vector3Scale(ay, 0.01f), {0, 0, 0.09f}, Color{150, 120, 60, 255}, -0.02f);
    P.custom(L(DOOR_W - 0.3f, -0.095f, 1.38f), [](Vector2 s, float k) {
        DrawCircleV({s.x, s.y - k * 0.02f}, k * 0.018f, BLACK);
        DrawRectangleV({s.x - k * 0.008f, s.y - k * 0.02f}, {k * 0.016f, k * 0.05f}, BLACK);
    }, -0.04f);
    // il simbolo della stanza, inchiodato sull'anta
    if (symbol_node) {
        Node n = *symbol_node;
        P.custom(L(DOOR_W / 2, -0.11f, 2.0f), [n](Vector2 s, float k) {
            DrawCircleV({s.x + 2, s.y + 3}, k * 0.26f, Fade(BLACK, 0.4f));
            draw_node_symbol(n, s, k * 0.24f);
        }, -0.05f);
    }
    (void)t;
}

// Il lucchetto: corpo d'oro, l'arco d'acciaio (alzato quando scatta), il buco della chiave
void padlock(Painter& P, Vector3 at, float open, float rot, float glow) {
    P.custom(at, [open, rot, glow](Vector2 s, float k) {
        rlPushMatrix();
        rlTranslatef(s.x, s.y, 0);
        rlRotatef(rot, 0, 0, 1);
        float w = k * 0.26f, h = k * 0.22f;
        DrawRing({0, -h * 0.5f - open * k * 0.12f}, k * 0.075f, k * 0.105f, 180, 360, 24, Color{190, 192, 200, 255});
        DrawRing({-1, -h * 0.5f - open * k * 0.12f - 1}, k * 0.08f, k * 0.09f, 200, 300, 12, WHITE);
        DrawRectangleRounded({-w / 2, -h / 2, w, h}, 0.25f, 6, Color{180, 130, 40, 255});
        DrawRectangleRounded({-w / 2 + 2, -h / 2 + 2, w - 4, h * 0.5f}, 0.25f, 6, Color{236, 190, 80, 255});
        DrawCircleV({0, 0}, k * 0.025f, Color{30, 20, 10, 255});
        DrawRectangleV({-k * 0.01f, 0}, {k * 0.02f, k * 0.06f}, Color{30, 20, 10, 255});
        if (glow > 0) DrawRectangleRounded({-w / 2 - 3, -h / 2 - 3, w + 6, h + 6}, 0.3f, 6, Fade(Color{255, 210, 120, 255}, 0.3f * glow));
        rlPopMatrix();
    }, -0.1f);
}

// ---------------------------------------------------------------- i modelli da Blender

// assets/models/<nome>.mesh: materiali (colore dell'icona, quanto riflette, lucentezza, tipo) e triangoli con le normali
struct MeshMat {
    Color c{255, 255, 255, 255};
    float spec = 0, shin = 1;
    bool flame = false, outline = false;
};
struct MeshTri {
    int m = 0;
    Vector3 p[3], n[3];
    float h[3];
};
struct GameMesh {
    std::vector<MeshMat> mats;
    std::vector<MeshTri> tris;
};

const GameMesh* game_mesh(const std::string& name) {
    static std::map<std::string, GameMesh> cache;
    auto it = cache.find(name);
    if (it != cache.end()) return it->second.tris.empty() ? nullptr : &it->second;
    GameMesh& g = cache[name];
    char* text = LoadFileText((app->root + "/assets/models/" + name + ".mesh").c_str());
    if (!text) return nullptr;
    std::istringstream in(text);
    UnloadFileText(text);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string tag;
        ls >> tag;
        if (tag == "mat") {
            std::string nm, kind;
            int r, gg, b;
            MeshMat m;
            ls >> nm >> r >> gg >> b >> m.spec >> m.shin >> kind;
            m.c = {(unsigned char)r, (unsigned char)gg, (unsigned char)b, 255};
            m.flame = kind == "flame";
            m.outline = nm == "contorno";
            g.mats.push_back(m);
        } else if (tag == "t") {
            MeshTri t;
            ls >> t.m;
            for (int k = 0; k < 3; ++k) ls >> t.p[k].x >> t.p[k].y >> t.p[k].z >> t.n[k].x >> t.n[k].y >> t.n[k].z >> t.h[k];
            g.tris.push_back(t);
        }
    }
    return g.tris.empty() ? nullptr : &g;
}

// Il colore di un punto del modello alla luce della stanza: l'ambiente e le torce come tutto il resto, più il riflesso
// di ogni torcia (Blinn-Phong); la fiamma fa luce da sé, a fasce come un disegno
Color mesh_shade(const Painter& P, const MeshMat& m, Vector3 w, Vector3 n, float h) {
    Vector3 to_cam = Vector3Normalize(Vector3Subtract(P.cam.pos, w));
    float fog = std::exp(-Vector3Distance(w, P.cam.pos) * P.light.fog_k);
    if (m.flame) {
        float v = (1 - std::fabs(Vector3DotProduct(n, to_cam))) + 0.55f * h;
        Color c = v < 0.2f ? Color{255, 246, 210, 255} : v < 0.42f ? Color{244, 192, 64, 255} : v < 0.88f ? Color{236, 140, 50, 255} : Color{206, 90, 36, 255};
        float k = 0.4f + 0.6f * fog;
        return {(unsigned char)(c.r * k), (unsigned char)(c.g * k), (unsigned char)(c.b * k), 255};
    }
    if (m.outline) n = Vector3Negate(n); // lo scafo del contorno ha le normali rovesciate
    Color c = P.light.lit(m.c, w, n);
    if (m.spec <= 0) return c;
    Vector3 sp{0, 0, 0};
    for (const auto& L : P.light.pts) {
        Vector3 d = Vector3Subtract(L.p, w);
        float dist = Vector3Length(d);
        Vector3 l = Vector3Scale(d, 1 / std::max(dist, 0.01f));
        if (Vector3DotProduct(n, l) <= 0) continue;
        Vector3 hh = Vector3Normalize(Vector3Add(l, to_cam));
        float s = std::pow(std::max(Vector3DotProduct(n, hh), 0.f), m.shin) * m.spec * L.power / (1 + dist * dist * 0.55f);
        sp = Vector3Add(sp, Vector3Scale(L.col, s));
    }
    auto add = [&](unsigned char a, float b) { return (unsigned char)std::clamp(a + b * 255 * fog, 0.f, 255.f); };
    return {add(c.r, sp.x), add(c.g, sp.y), add(c.b, sp.z), 255};
}

// Disegna un modello: centro, grandezza (l'icona larga 1 diventa larga size), giro attorno alla verticale e inclinazione
void draw_mesh(Painter& P, const GameMesh& M, Vector3 at, float size, float yaw_deg, float pitch_deg = 0, float bias = 0) {
    float cy = std::cos(yaw_deg * DEG2RAD), sy = std::sin(yaw_deg * DEG2RAD);
    float cp = std::cos(pitch_deg * DEG2RAD), spt = std::sin(pitch_deg * DEG2RAD);
    auto R = [&](Vector3 v) {
        Vector3 q{v.x, v.y * cp - v.z * spt, v.y * spt + v.z * cp}; // inclinazione: attorno all'asse x
        return Vector3{q.x * cy - q.y * sy, q.x * sy + q.y * cy, q.z}; // giro: attorno alla verticale
    };
    for (const auto& t : M.tris) {
        const MeshMat& m = M.mats[size_t(t.m)];
        Vector3 w[3];
        Color c[3];
        for (int k = 0; k < 3; ++k) w[k] = Vector3Add(at, Vector3Scale(R(t.p[k]), size));
        Vector3 fn = Vector3CrossProduct(Vector3Subtract(w[1], w[0]), Vector3Subtract(w[2], w[0]));
        float len = Vector3Length(fn);
        if (len < 1e-9f) continue;
        fn = Vector3Scale(fn, 1 / len);
        if (Vector3DotProduct(fn, Vector3Subtract(P.cam.pos, w[0])) <= 0) continue;
        for (int k = 0; k < 3; ++k) c[k] = mesh_shade(P, m, w[k], R(t.n[k]), t.h[k]);
        P.poly_n(w, 3, fn, WHITE, bias, false, c);
    }
}

// Gli oggetti da trascinare, in 3D: la chiave, la bomba, le coins, dalle loro icone
void model_key(Painter& P, Vector3 at, float rot, float yaw = 0) { icon3d(P, "g:key", goods_art(Goods::Key), at, 0.75f, yaw, -rot); }

void model_bomb(Painter& P, Vector3 at, float t, float yaw = 0) {
    const float size = 0.75f;
    if (const GameMesh* M = game_mesh("bomba")) {
        draw_mesh(P, *M, at, size, yaw);
        return;
    }
    icon3d(P, "g:bomb", goods_art(Goods::Bomb), at, size, yaw);
    // la miccia accesa: in cima, dove la disegna l'icona
    float y = yaw * DEG2RAD;
    Vector3 tip{at.x + 0.27f * size * std::cos(y), at.y + 0.27f * size * std::sin(y) - 0.05f, at.z + 0.36f * size};
    P.custom(tip, [t](Vector2 s, float k) {
        float f = 0.7f + 0.3f * std::sin(t * 40);
        BeginBlendMode(BLEND_ADDITIVE);
        DrawCircleGradient({float(s.x), float(s.y)}, k * 0.12f * f, Fade(Color{255, 200, 90, 255}, 0.9f), Fade(Color{255, 120, 30, 255}, 0));
        EndBlendMode();
    }, -0.3f);
}

void model_coins(Painter& P, Vector3 at, float yaw = 0) { icon3d(P, "g:coins", goods_art(Goods::Coins, 12), at, 0.7f, yaw); }

// L'ombra morbida di un oggetto sul pavimento
void floor_shadow(Painter& P, Vector3 at, float rad, float a) {
    std::vector<Vector3> pts;
    Color dark{0, 0, 0, (unsigned char)(255 * std::clamp(a, 0.f, 1.f))};
    for (int ring = 0; ring < 3; ++ring) {
        float rr = rad * (1.f - 0.25f * float(ring));
        Color c = Fade(dark, 0.35f);
        std::array<Color, 12> cols;
        cols.fill(c);
        std::array<Vector3, 12> p;
        for (int i = 0; i < 12; ++i) p[size_t(i)] = {at.x + std::cos(float(i) * 0.5236f) * rr, at.y + std::sin(float(i) * 0.5236f) * rr, 0.04f + 0.001f * float(ring)};
        // un dodecagono, come due poligoni da sei (il disegnatore li vuole convessi)
        float layer = at.z < 0.1f ? kFloorLayer - 1 : 0.03f;
        P.poly({p[0], p[1], p[2], p[3], p[4], p[5], p[6]}, {0, 0, 1}, dark, layer - 0.001f * float(ring), false, cols.data());
        P.poly({p[6], p[7], p[8], p[9], p[10], p[11], p[0]}, {0, 0, 1}, dark, layer - 0.001f * float(ring), false, cols.data());
    }
}

// La cripta: pavimento, muri, soffitto a travi, colonne, torce, ragnatele, catene, ossa, monete sparse
std::vector<PointLight> g_extra_lights; // luci in più nella stanza (la torcia in mano della prova della bomba)

void crypt(Painter& P, float t, const Node* door_node, float door_angle, bool corridor) {
    // le torce: la loro luce, che trema
    auto flick = [&](float s) { return 0.85f + 0.15f * std::sin(t * 11 + s) * std::sin(t * 6.1f + s * 3); };
    P.light.pts.clear();
    P.light.pts.push_back({{-RW / 2 + 0.6f, 6.5f, 2.6f}, {1.0f, 0.55f, 0.22f}, 2.6f * flick(1)});
    P.light.pts.push_back({{RW / 2 - 0.6f, 6.5f, 2.6f}, {1.0f, 0.55f, 0.22f}, 2.6f * flick(2)});
    P.light.pts.push_back({{-2.2f, RD - 0.6f, 2.6f}, {1.0f, 0.6f, 0.25f}, 2.8f * flick(3)});
    P.light.pts.push_back({{2.2f, RD - 0.6f, 2.6f}, {1.0f, 0.6f, 0.25f}, 2.8f * flick(4)});
    if (corridor) P.light.pts.push_back({{0, -2.0f, 2.8f}, {0.9f, 0.7f, 0.45f}, 1.8f * flick(5)});
    P.light.pts.push_back({Vector3Add(P.cam.pos, {0, 0.6f, 0.6f}), {0.55f, 0.5f, 0.55f}, 1.1f}); // la luce di chi guarda, morbida
    for (const auto& L : g_extra_lights) P.light.pts.push_back(L);
    // il pavimento e il soffitto
    flagstones(P, -RW / 2, RW / 2, 0, RD, 7);
    for (float y = 0; y < RD - 0.01f; y += 1.0f)
        for (float x = -RW / 2; x < RW / 2 - 0.01f; x += 1.0f)
            P.quad({x, y + 1, RH}, {x + 1, y + 1, RH}, {x + 1, y, RH}, {x, y, RH}, Color{40, 34, 36, 255}, kFloorLayer);
    for (float y = 1.0f; y < RD; y += 2.2f) // le travi
        P.box({0, y, RH - 0.18f}, {RW, 0.36f, 0.36f}, kWoodB);
    // i muri
    brick_wall(P, {-RW / 2, RD, 0}, {1, 0, 0}, RW, RH, {0, -1, 0}, 3);
    brick_wall(P, {-RW / 2, 0, 0}, {0, 1, 0}, RD, RH, {1, 0, 0}, 4);
    brick_wall(P, {RW / 2, RD, 0}, {0, -1, 0}, RD, RH, {-1, 0, 0}, 5);
    brick_wall(P, {RW / 2, 0, 0}, {-1, 0, 0}, RW, RH, {0, 1, 0}, 6, RW / 2 - DOOR_W / 2 - 0.02f, RW / 2 + DOOR_W / 2 + 0.02f, DOOR_H + 0.02f);
    // le colonne sul fondo e lungo i muri
    for (float x : {-RW / 2 + 0.35f, RW / 2 - 0.35f})
        for (float y : {3.5f, 8.0f, RD - 0.35f}) {
            P.box({x, y, RH / 2}, {0.6f, 0.6f, RH}, Color{96, 88, 92, 255});
            P.box({x, y, 0.15f}, {0.8f, 0.8f, 0.3f}, Color{78, 72, 76, 255});
            P.box({x, y, RH - 0.5f}, {0.8f, 0.8f, 0.25f}, Color{78, 72, 76, 255});
        }
    // le torce
    torch(P, {-RW / 2, 6.5f, 2.2f}, {1, 0, 0}, t, 1);
    torch(P, {RW / 2, 6.5f, 2.2f}, {-1, 0, 0}, t, 2);
    torch(P, {-2.2f, RD, 2.2f}, {0, -1, 0}, t, 3);
    torch(P, {2.2f, RD, 2.2f}, {0, -1, 0}, t, 4);
    // le ragnatele negli angoli in alto
    for (float sx : {-1.f, 1.f}) {
        Vector3 c{sx * (RW / 2 - 0.65f), RD - 0.02f, RH - 0.38f};
        for (int i = 0; i < 6; ++i) {
            float a = float(i) * 0.3f;
            P.line(c, {c.x - sx * std::cos(a) * 1.1f, c.y, c.z - std::sin(a) * 1.1f}, 0.006f, Color{200, 200, 210, 160}, -0.01f);
        }
        for (float rr : {0.35f, 0.65f, 0.95f})
            for (int i = 0; i < 5; ++i) {
                float a0 = float(i) * 0.3f, a1 = float(i + 1) * 0.3f;
                P.line({c.x - sx * std::cos(a0) * rr, c.y, c.z - std::sin(a0) * rr}, {c.x - sx * std::cos(a1) * rr * 0.92f, c.y, c.z - std::sin(a1) * rr * 0.92f},
                       0.005f, Color{190, 190, 200, 140}, -0.01f);
            }
    }
    // le catene che pendono dal soffitto
    for (float x : {-3.2f, 3.2f}) {
        float sw = std::sin(t * 0.7f + x) * 0.05f;
        for (int i = 0; i < 10; ++i) {
            Vector3 p{x + sw * float(i) / 10, 9.5f, RH - 0.2f - float(i) * 0.16f};
            P.custom(p, [i](Vector2 s, float k) {
                if (i % 2) DrawEllipseLines(int(s.x), int(s.y), k * 0.03f, k * 0.06f, Color{110, 110, 120, 255});
                else DrawEllipseLines(int(s.x), int(s.y), k * 0.015f, k * 0.06f, Color{140, 140, 150, 255});
            }, -0.01f);
        }
    }
    // ossa e un teschio nell'angolo, monete sparse
    Rnd R(17);
    for (int i = 0; i < 5; ++i) {
        Vector3 a{-RW / 2 + R.r(0.5f, 1.6f), RD - R.r(0.5f, 1.8f), 0.05f};
        float ang = R.r(0, 3.14f);
        P.line(a, {a.x + std::cos(ang) * 0.4f, a.y + std::sin(ang) * 0.4f, 0.05f}, 0.05f, Color{210, 200, 176, 255}, -0.01f);
    }
    P.sphere({-RW / 2 + 0.9f, RD - 0.9f, 0.14f}, 0.14f, Color{220, 210, 186, 255}, 0.2f);
    P.custom({-RW / 2 + 0.88f, RD - 1.02f, 0.15f}, [](Vector2 s, float k) {
        DrawCircleV({s.x - k * 0.045f, s.y}, k * 0.035f, Color{30, 24, 24, 255});
        DrawCircleV({s.x + k * 0.045f, s.y}, k * 0.035f, Color{30, 24, 24, 255});
    }, -0.02f);
    for (int i = 0; i < 26; ++i) {
        Vector3 c{R.r(-3.5f, 3.5f), R.r(6.5f, RD - 1), 0.04f};
        P.custom(c, [](Vector2 s, float k) {
            DrawEllipse(int(s.x), int(s.y), k * 0.08f, k * 0.03f, Color{170, 120, 30, 255});
            DrawEllipse(int(s.x), int(s.y - 1), k * 0.075f, k * 0.026f, Color{236, 186, 60, 255});
        }, kFloorLayer - 2);
    }
    // la polvere che galleggia nella luce delle torce
    for (int i = 0; i < 40; ++i) {
        Rnd D(uint32_t(100 + i));
        float x = D.r(-RW / 2 + 0.5f, RW / 2 - 0.5f), y = D.r(1, RD - 0.5f), z = D.r(0.4f, RH - 0.5f);
        z += std::fmod(t * 0.05f * D.r(0.5f, 1.5f), 1.0f) - 0.5f;
        x += std::sin(t * 0.3f + float(i)) * 0.2f;
        P.custom({x, y, z}, [](Vector2 s, float k) {
            BeginBlendMode(BLEND_ADDITIVE);
            DrawCircleV(s, std::max(1.f, k * 0.008f), Fade(Color{255, 200, 140, 255}, 0.35f));
            EndBlendMode();
        }, -0.001f);
    }
    // la porta d'ingresso, e fuori il corridoio
    door(P, door_angle, t, door_node);
    if (corridor) {
        flagstones(P, -1.6f, 1.6f, -6, -0.25f, 9);
        brick_wall(P, {-1.6f, -6, 0}, {0, 1, 0}, 5.75f, 3.2f, {1, 0, 0}, 10, -1, -1, 0, 0);
        brick_wall(P, {1.6f, -0.25f, 0}, {0, -1, 0}, 5.75f, 3.2f, {-1, 0, 0}, 11, -1, -1, 0, 0);
        for (float y = -6; y < -0.26f; y += 1.0f)
            P.quad({-1.6f, std::min(y + 1, -0.25f), 3.2f}, {1.6f, std::min(y + 1, -0.25f), 3.2f}, {1.6f, y, 3.2f}, {-1.6f, y, 3.2f}, Color{30, 26, 28, 255}, kFloorLayer);
        // il muro davanti, visto dal corridoio: la faccia esterna, intorno alla porta; copre la stanza, quindi in ordine normale
        brick_wall(P, {-RW / 2, -0.25f, 0}, {1, 0, 0}, RW, RH, {0, -1, 0}, 12, RW / 2 - DOOR_W / 2 - 0.02f, RW / 2 + DOOR_W / 2 + 0.02f, DOOR_H + 0.02f, 0);
        torch(P, {-1.6f, -2.0f, 2.1f}, {1, 0, 0}, t, 5);
    }
}

// ---------------------------------------------------------------- la mappa sul tavolo

Vector3 node_world(const Node& n) { return {-3.6f + float(n.layer) * 0.8f, 2.2f + (3 - n.lane) * 0.62f, 0.82f}; }

void map_table(Painter& P, float t, const std::vector<Node>& map, const std::array<Spring, 32>& lift, const std::array<Spring, 32>& tilt, int hover) {
    P.light.pts.clear();
    P.light.pts.push_back({{4.4f, 1.0f, 1.4f}, {1.0f, 0.62f, 0.3f}, 1.3f * (0.9f + 0.1f * std::sin(t * 9))});
    P.light.pts.push_back({{-2.5f, 4.0f, 3.0f}, {0.7f, 0.72f, 0.9f}, 1.2f});
    P.light.ambient = {0.3f, 0.28f, 0.32f};
    P.light.fog_k = 0.04f;
    // il tavolo: assi con le venature
    Rnd R(5);
    for (int i = 0; i < 8; ++i) {
        float y = 0.6f + float(i) * 0.7f;
        Color c = mix(kWoodB, kWoodA, R.f());
        P.box({0, y + 0.35f, 0.75f}, {9.4f, 0.66f, 0.08f}, c);
        for (int g = 0; g < 5; ++g) {
            float yy = y + R.r(0.1f, 0.6f);
            P.line({-4.6f, yy, 0.792f}, {4.6f, yy + R.r(-0.05f, 0.05f), 0.792f}, 0.006f, shade(c, 0.75f), 0.01f);
        }
    }
    // la pergamena con i bordi bruciacchiati e le macchie
    std::vector<Vector3> edge;
    for (int i = 0; i <= 24; ++i) {
        float q = float(i) / 24;
        edge.push_back({-4.1f + q * 8.2f, 1.2f + std::sin(q * 31) * 0.03f, 0.8f});
    }
    const float on = -20; // sopra il tavolo: sempre davanti alle assi
    P.quad({-4.1f, 1.2f, 0.8f}, {4.1f, 1.2f, 0.8f}, {4.1f, 5.0f, 0.8f}, {-4.1f, 5.0f, 0.8f}, Color{222, 200, 160, 255}, on + 0.5f);
    for (int i = 0; i < 24; ++i) P.line(edge[size_t(i)], edge[size_t(i + 1)], 0.05f, Color{120, 80, 50, 255}, on + 0.4f);
    P.line({-4.1f, 5.0f, 0.8f}, {4.1f, 5.0f, 0.8f}, 0.05f, Color{120, 80, 50, 255}, on + 0.4f);
    for (int i = 0; i < 8; ++i) {
        Vector3 c{R.r(-3.6f, 3.6f), R.r(1.5f, 4.7f), 0.801f};
        float rr = R.r(0.15f, 0.4f);
        P.custom(c, [rr](Vector2 s, float k) { DrawEllipse(int(s.x), int(s.y), k * rr, k * rr * 0.45f, Fade(Color{150, 110, 60, 255}, 0.18f)); }, on + 0.45f);
    }
    // i rotoli alle estremità
    for (float x : {-4.2f, 4.2f}) {
        for (int i = 0; i < 12; ++i) P.sphere({x, 1.2f + float(i) * 0.34f, 0.92f}, 0.15f, Color{210, 186, 146, 255}, 0.1f, on);
    }
    // la rosa dei venti
    P.custom({3.2f, 4.3f, 0.802f}, [](Vector2 s, float k) {
        for (int i = 0; i < 8; ++i) {
            float a = float(i) * 0.785f, len = (i % 2 ? 0.16f : 0.3f) * k;
            Vector2 tip{s.x + std::cos(a) * len, s.y + std::sin(a) * len * 0.45f};
            ui::triangle({s.x + std::cos(a + 1.57f) * k * 0.03f, s.y + std::sin(a + 1.57f) * k * 0.0135f},
                         {s.x - std::cos(a + 1.57f) * k * 0.03f, s.y - std::sin(a + 1.57f) * k * 0.0135f}, tip, i % 2 ? Color{120, 80, 50, 255} : Color{160, 40, 40, 255});
        }
        DrawEllipseLines(int(s.x), int(s.y), k * 0.2f, k * 0.09f, Color{120, 80, 50, 255});
    }, on + 0.3f);
    // i sentieri a inchiostro
    for (const auto& n : map)
        for (int k : n.next) {
            Vector3 a = node_world(n), b = node_world(map[size_t(k)]);
            a.z = b.z = 0.803f;
            for (int i = 0; i < 6; ++i) P.line(Vector3Lerp(a, b, (float(i) + 0.2f) / 6), Vector3Lerp(a, b, (float(i) + 0.7f) / 6), 0.018f, Color{70, 46, 30, 255}, on + 0.3f);
        }
    // le pedine: un medaglione di bronzo in piedi su una base, con il simbolo; sollevate e inclinate dalle molle
    for (size_t i = 0; i < map.size() && i < 32; ++i) {
        Vector3 at = node_world(map[i]);
        float big = map[i].type == NodeType::Boss ? 1.3f : 1.f;
        P.cylinder({at.x, at.y, 0.8f}, 0.11f * big, 0.05f, Color{60, 54, 56, 255}, 12, on + 0.1f);
        float lz = lift[i].x, sw = tilt[i].x;
        Vector3 face{at.x + sw * 0.01f, at.y - 0.02f, at.z + 0.2f * big + lz};
        Node n = map[i];
        bool hv = int(i) == hover;
        P.custom(face, [n, sw, big, hv](Vector2 s, float k) {
            float r = k * 0.13f * big;
            rlPushMatrix();
            rlTranslatef(s.x, s.y, 0);
            rlRotatef(sw * 2.5f, 0, 0, 1);
            DrawEllipse(0, int(r * 0.12f), r * 1.12f, r * 1.1f, Color{90, 54, 24, 255});            // il bordo, in spessore
            DrawEllipse(0, 0, r * 1.12f, r * 1.1f, hv ? Color{240, 190, 90, 255} : Color{190, 124, 56, 255}); // il bronzo
            DrawEllipseLines(0, 0, int(r * 1.0f), int(r * 0.98f), Color{120, 72, 30, 255});
            draw_node_symbol(n, {0, 0}, r * 0.9f);
            DrawCircleV({-r * 0.5f, -r * 0.55f}, r * 0.12f, Fade(WHITE, 0.35f)); // il riflesso
            rlPopMatrix();
        }, on);
    }
    // la candela e il calamaio, per la scala
    P.cylinder({4.4f, 1.0f, 0.8f}, 0.09f, 0.4f, Color{236, 226, 200, 255}, 12, on);
    P.custom({4.4f, 1.0f, 1.3f}, [t](Vector2 s, float k) {
        float f = 0.85f + 0.15f * std::sin(t * 12);
        BeginBlendMode(BLEND_ADDITIVE);
        DrawCircleGradient({float(s.x), float(s.y)}, k * 0.5f * f, Fade(Color{255, 160, 60, 255}, 0.35f), Fade(Color{255, 120, 40, 255}, 0));
        DrawEllipse(int(s.x), int(s.y), k * 0.03f * f, k * 0.07f * f, Color{255, 230, 150, 255});
        EndBlendMode();
    }, on - 0.5f);
    P.cylinder({-4.5f, 1.0f, 0.8f}, 0.14f, 0.18f, Color{24, 22, 36, 255}, 12, on);
    P.line({-4.5f, 1.0f, 0.98f}, {-4.2f, 1.25f, 1.6f}, 0.02f, Color{240, 236, 226, 255}, on - 0.2f);
}

// ---------------------------------------------------------------- lo stato

enum class Test { Map, Treasure, Lock, Bomb };

struct Drag {
    int kind = -1; // 0 chiave, 1 bomba, 2 coins
    Vector3 p{0, 0, 0}, v{0, 0, 0};
    bool falling = false;
    float t = 0;
};

struct State {
    bool exported = false;
    float bomb_yaw = 0, bomb_pitch = 0, bomb_spin = 1; // la prova della bomba: come è girata, e se gira da sola
    bool torch_fixed = false;                          // la torcia ferma (per le foto), non sul mouse
    Vector3 torch{-1.3f, 3.0f, 2.3f};
    Test test = Test::Map;
    float t = 0;
    Vector2 last_mouse{0, 0}, mouse_v{0, 0};
    Fx fx;
    Drag drag;
    std::string bubble;
    Vector3 bubble_at{0, 0, 0};
    float bubble_t = -10;
    // la stanza
    std::array<Spring, 3> ped_lift{}, ped_tilt{};
    int taken = -1;
    bool dragon_broken = false;
    Rectangle dragon_rect{0, 0, 0, 0};
    // la porta e il lucchetto
    int lock_state = 0; // 0 chiuso, 1 la chiave gira, 2 cade, 3 aperto
    float lock_t = 0;
    Vector3 lock_p{0.55f, -0.16f, 1.38f}, lock_v{0, 0, 0};
    float lock_rot = 0;
    Rectangle lock_rect{0, 0, 0, 0};
    // la camera: dove sta e dove guarda; il cammino attraverso la porta
    float walk = 1;        // 0 davanti alla porta, fuori; 1 dentro la stanza
    float door_angle = 90; // gradi: 0 chiusa
    // la mappa
    std::vector<Node> map;
    std::array<Spring, 32> m_lift{}, m_tilt{};
    std::array<Rectangle, 32> m_rect{};
    int hover = -1;
    int door_node = -1, phase = 0; // 1 la finestra esce, 2 aspetta, 3 si entra, 4 dentro, 5 si esce
    float phase_t = 0;
    Rectangle door_from{0, 0, 0, 0};
};

State& st() {
    static State s;
    return s;
}

void say(const std::string& text, Vector3 at) {
    st().bubble = text;
    st().bubble_at = at;
    st().bubble_t = st().t;
}

void reset(Test t) {
    State& s = st();
    State fresh;
    fresh.t = s.t;
    fresh.test = t;
    fresh.map = generate_floors(12345, 1, 1)[0];
    if (t == Test::Lock) fresh.walk = 0, fresh.door_angle = 0;
    s = fresh;
}

// La camera del cammino: fuori davanti alla porta (walk 0), dentro la stanza (walk 1)
Cam walk_cam(float walk, Rectangle view, Vector2 shake) {
    Cam c;
    c.view = view;
    float w = walk < 0.5f ? walk * 2 : 1;
    float inside = walk < 0.5f ? 0 : (walk - 0.5f) * 2;
    c.pos = {shake.x * 0.02f, -4.2f + w * 4.6f + inside * 1.9f, 1.62f + std::sin(walk * 14) * 0.03f * (walk > 0.02f && walk < 0.98f ? 1 : 0) + shake.y * 0.02f};
    c.pitch = -0.04f - inside * 0.13f; // dentro, uno sguardo un po' in basso per vedere il pavimento
    c.fov = 64;
    return c;
}

Vector3 floor_ray(const Cam& c, float h, bool* ok = nullptr) {
    Ray r = c.mouse_ray();
    if (r.direction.z < -0.01f) {
        float t = (h - r.position.z) / r.direction.z;
        if (ok) *ok = true;
        return Vector3Add(r.position, Vector3Scale(r.direction, t));
    }
    if (ok) *ok = false;
    return Vector3Add(r.position, Vector3Scale(r.direction, 8));
}

void draw_bubble(const Cam& c) {
    State& s = st();
    float age = s.t - s.bubble_t;
    Vector2 at;
    if (s.bubble.empty() || age > 3.5f || !c.screen(s.bubble_at, &at)) return;
    float a = std::min(1.f, age * 5) * std::min(1.f, (3.5f - age) * 2);
    float w = ui::measure(s.bubble, 18, true).x + 32;
    Rectangle b{at.x - w / 2, at.y - 52 - (1 - std::min(1.f, age * 5)) * 10, w, 40};
    DrawRectangleRounded(b, 0.4f, 8, Fade(Color{250, 244, 230, 255}, a));
    ui::triangle({at.x - 8, b.y + b.height - 1}, {at.x + 8, b.y + b.height - 1}, {at.x, b.y + b.height + 10}, Fade(Color{250, 244, 230, 255}, a));
    ui::text_center(s.bubble, at.x, b.y + 10, 18, Fade(Color{40, 30, 30, 255}, a), true);
}

// La barra degli oggetti da trascinare
void drag_bar(Rectangle view, const Cam& c) {
    State& s = st();
    const char* names[] = {"Chiave", "Bomba", "Coins"};
    Goods g[] = {Goods::Key, Goods::Bomb, Goods::Coins};
    for (int i = 0; i < 3; ++i) {
        Rectangle b{view.x + 16 + float(i) * 88, view.y + 14, 76, 76};
        bool hover = CheckCollisionPointRec(GetMousePosition(), b) && s.drag.kind < 0;
        DrawRectangleRounded(b, 0.25f, 8, Fade(BLACK, hover ? 0.6f : 0.45f));
        DrawRectangleRoundedLinesEx(b, 0.25f, 8, 2, Fade(col::gold, hover ? 0.9f : 0.4f));
        draw_goods_icon(Offer{g[i], "", 1, 0, false}, {b.x + 38, b.y + 32 - (hover ? 3.f : 0.f)}, hover ? 46.f : 42.f, s.t);
        ui::text_center(names[i], b.x + 38, b.y + 58, 13, col::text);
        if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            s.drag = Drag{};
            s.drag.kind = i;
            s.drag.p = floor_ray(c, 1.1f);
        }
    }
}

// Il trascinato: in aria nel punto sotto il mouse, con una molla; l'ombra a terra; lasciato fuori cade e rimbalza
template <class F>
void drag_step(Painter& P, const Cam& c, float dt, F drop) {
    State& s = st();
    Drag& d = s.drag;
    if (d.kind < 0) return;
    if (d.falling) {
        d.t += dt;
        d.v.z -= 12 * dt;
        d.p = Vector3Add(d.p, Vector3Scale(d.v, dt));
        if (d.p.z < 0.15f) {
            d.p.z = 0.15f;
            d.v.z *= -0.42f, d.v.x *= 0.7f, d.v.y *= 0.7f;
            if (std::fabs(d.v.z) > 1) s.fx.dust({d.p.x, d.p.y, 0.1f}, 3, Color{120, 110, 100, 255});
        }
        if (d.t > 1.3f) d.kind = -1;
    } else {
        Vector3 target = floor_ray(c, 1.1f);
        target.x = std::clamp(target.x, -RW / 2 + 0.5f, RW / 2 - 0.5f);
        target.y = std::clamp(target.y, 0.8f, RD - 0.5f);
        Vector3 a = Vector3Subtract(Vector3Scale(Vector3Subtract(target, d.p), 110), Vector3Scale(d.v, 12));
        d.v = Vector3Add(d.v, Vector3Scale(a, dt));
        d.p = Vector3Add(d.p, Vector3Scale(d.v, dt));
        if (d.kind == 1 && GetRandomValue(0, 2) == 0) s.fx.sparks({d.p.x + 0.12f, d.p.y, d.p.z + 0.36f}, 1);
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
            if (drop(d.kind)) {
                d.kind = -1;
                return;
            }
            d.falling = true, d.t = 0;
        }
    }
    float alpha = d.falling ? std::clamp(1 - (d.t - 0.9f) * 3, 0.f, 1.f) : 1;
    if (alpha <= 0) return;
    floor_shadow(P, {d.p.x, d.p.y, 0}, 0.25f + d.p.z * 0.06f, 0.6f * alpha / (1 + d.p.z * 0.4f));
    float rot = d.falling ? d.t * 400 : std::clamp(d.v.x * 9, -35.f, 35.f);
    if (d.kind == 0) model_key(P, d.p, rot);
    else if (d.kind == 1) model_bomb(P, d.p, s.t);
    else model_coins(P, d.p);
}

// La stanza del tesoro, vista dalla camera c; input: si può interagire
void room_scene(Painter& P, const Cam& c, float dt, bool input, bool corridor, const Node* door_node) {
    State& s = st();
    P.begin(c);
    crypt(P, s.t, door_node, s.door_angle, corridor);
    Rnd R(33);
    // il drago, in fondo al centro
    P.track_begin();
    floor_shadow(P, {0, RD - 2.0f, 0}, 1.4f, 0.5f);
    dragon(P, {0, RD - 2.0f, 0}, s.t, s.dragon_broken, R);
    s.dragon_rect = P.track_end();
    // i tre piedistalli, con gli item che fluttuano sopra
    static const char* ids[3] = {"zaino", "piuma", "d6"};
    for (int i = 0; i < 3; ++i) {
        Vector3 at{-2.3f + 2.3f * float(i), 7.2f, 0};
        floor_shadow(P, at, 0.62f, 0.45f);
        pedestal(P, at, 0, uint32_t(50 + i));
        if (s.taken >= 0) continue;
        float bob = std::sin(s.t * 2.2f + float(i)) * 0.06f;
        Vector3 it{at.x, at.y, 1.55f + bob + s.ped_lift[size_t(i)].x};
        floor_shadow(P, {at.x, at.y, 0.95f}, 0.25f, 0.0f);
        float tilt = s.ped_tilt[size_t(i)].x;
        const char* id = ids[i];
        bool hv = false;
        Vector2 sc;
        float depth;
        if (c.screen(it, &sc, &depth)) {
            float size = c.px(0.62f, depth);
            hv = input && s.drag.kind < 0 && CheckCollisionPointCircle(GetMousePosition(), sc, size * 0.5f);
            float near = Vector2Distance(GetMousePosition(), sc);
            if (input && near < size) s.ped_tilt[size_t(i)].v += s.mouse_v.x * 0.9f * (1 - near / size);
        }
        s.ped_lift[size_t(i)].step(hv ? 0.12f : 0.f, dt, 140, 12);
        s.ped_tilt[size_t(i)].step(0, dt, 70, 5);
        P.custom(it, [hv](Vector2 sc2, float k) {
            float size = k * 0.62f * (hv ? 1.1f : 1.f);
            BeginBlendMode(BLEND_ADDITIVE);
            DrawCircleGradient({float(sc2.x), float(sc2.y)}, size * 0.8f, Fade(Color{255, 220, 150, 255}, hv ? 0.35f : 0.15f), Fade(Color{255, 200, 120, 255}, 0));
            EndBlendMode();
        }, 0.4f);
        icon3d(P, std::string("i:") + id, item_art(id), it, 0.62f * (hv ? 1.1f : 1.f), std::sin(s.t * 0.6f + float(i)) * 35, -tilt, -0.02f);
        if (hv) {
            const ItemDef* d = item_def(id);
            Vector3 label{at.x, at.y, 2.2f};
            std::string name = d ? d->name : id, desc = d ? d->desc : "";
            P.custom(label, [name, desc](Vector2 sc2, float) {
                ui::text_center(name, sc2.x, sc2.y - 20, 20, col::text, true);
                ui::text_center(desc, sc2.x, sc2.y + 4, 14, col::dim);
            }, -10);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                s.taken = i;
                say("Preso: " + name, it);
                PlaySound(app->snd.coin);
            }
        }
    }
    // a terra, davanti: una chiave, una bomba e le coins, che girano piano
    for (int i = 0; i < 3; ++i) {
        Vector3 at{-1.2f + 1.2f * float(i), 4.4f, 0.36f + std::sin(s.t * 1.7f + float(i)) * 0.03f};
        floor_shadow(P, {at.x, at.y, 0}, 0.3f, 0.5f);
        float yaw = std::sin(s.t * 0.7f + float(i) * 2) * 60;
        if (i == 0) model_key(P, at, 0, yaw);
        else if (i == 1) model_bomb(P, at, s.t, yaw);
        else model_coins(P, at, yaw);
    }
    (void)R;
}

} // namespace

void preview_demo(int test, int state) {
    reset(Test(std::clamp(test, 0, 3)));
    State& s = st();
    if (state == 1 && s.test == Test::Map) s.door_node = 3, s.phase = 2, s.door_from = {700, 400, 60, 60}, s.walk = 0, s.door_angle = 0;
    if (state == 3 && s.test == Test::Map) s.door_node = 3, s.phase = 3, s.phase_t = 1.0f, s.walk = 0.45f, s.door_angle = 85;
    if (state == 1 && s.test == Test::Treasure) s.dragon_broken = true;
    if (state == 1 && s.test == Test::Lock) s.lock_state = 3, s.door_angle = 60, s.walk = 0.1f;
    if (state == 2 && s.test != Test::Bomb) s.drag.kind = 1, s.drag.p = {1.2f, 6.0f, 1.1f};
    // la bomba: lo stato è il giro (0, 45, 90, ...); 10 in poi senza torcia in mano
    if (s.test == Test::Bomb) {
        s.bomb_spin = 0, s.torch_fixed = true;
        s.bomb_yaw = float(state % 10) * 45;
        if (state >= 10) s.torch = {0, -50, 0};
    }
}

// ---------------------------------------------------------------- la pagina

void draw_preview(double now) {
    (void)now;
    State& s = st();
    float W = app_width(), H = float(GetScreenHeight());
    float dt = std::min(GetFrameTime(), 1 / 30.f);
    s.t += dt;
    if (s.map.empty()) reset(Test::Map);
    Vector2 m = GetMousePosition();
    s.mouse_v = Vector2Scale(Vector2Subtract(m, s.last_mouse), 1 / std::max(dt, 1e-3f) * 0.016f);
    s.last_mouse = m;
    static bool icons_init = false;
    if (!icons_init) {
        icons_init = true;
        if (const char* e = std::getenv("STUDIFY_ICONS")) g_icon_mode = std::atoi(e) == 2 ? 2 : 1;
    }
    if (IsKeyPressed(KEY_I)) g_icon_mode = 3 - g_icon_mode;
    // STUDIFY_EXPORT_ICON=percorso.png: salva l'icona della bomba a 512 px su fondo trasparente (per i modelli in Blender)
    if (const char* path = std::getenv("STUDIFY_EXPORT_ICON"); path && !s.exported) {
        s.exported = true;
        RenderTexture2D rt = LoadRenderTexture(512, 512);
        BeginTextureMode(rt);
        ClearBackground(BLANK);
        // l'alfa si somma (sopra un pixel pieno resta pieno): i riflessi semitrasparenti non bucano l'immagine
        rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE, RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD, RL_FUNC_ADD);
        BeginBlendMode(BLEND_CUSTOM_SEPARATE);
        draw_goods_icon(Offer{Goods::Bomb, "", 1, 0, false}, {256, 256}, 512, 0);
        EndBlendMode();
        EndTextureMode();
        Image img = LoadImageFromTexture(rt.texture);
        ImageFlipVertical(&img);
        ExportImage(img, path);
        UnloadImage(img);
        UnloadRenderTexture(rt);
    }
    // le icone si cuociono nelle texture qui, fuori dallo scissor della vista, che le taglierebbe
    for (const char* id : {"zaino", "piuma", "d6"}) icon_mesh(std::string("i:") + id, item_art(id));
    icon_mesh("g:key", goods_art(Goods::Key)), icon_mesh("g:bomb", goods_art(Goods::Bomb)), icon_mesh("g:coins", goods_art(Goods::Coins, 12));
    draw_title("TEST NEW FEATURE", g_icon_mode == 1 ? "icone in 3D: 1 gonfiate (I per cambiare)" : "icone in 3D: 2 forme ricreate (I per cambiare)");
    if (btn({W - 220, 30, 190, 50}, "< DEBUG", true, col::panel_hi, 20) || (back_pressed() && s.phase == 0)) {
        go(Screen::Debug);
        return;
    }
    struct Entry { Test t; const char* name; const char* hint; };
    static const Entry entries[] = {
        {Test::Map, "Mappa e porta", "La mappa sul tavolo: passa sulle pedine, cliccane una. Esce la porta: cliccala, si apre e ci entri. ESCI per tornare."},
        {Test::Treasure, "Il tesoro", "Gli item fluttuano sopra i piedistalli: cliccane uno. Trascina la bomba sul drago in fondo."},
        {Test::Lock, "Porta chiusa", "Sei nel corridoio, davanti alla porta. Trascina la chiave sul lucchetto: gira, scatta, cade; la porta si apre e entri."},
        {Test::Bomb, "La bomba 3D", "Il modello fatto in Blender, alla luce della cripta. Hai una torcia in mano: segue il mouse. Trascina per girare la bomba; spazio: gira da sola o si ferma."},
    };
    float lx = 24, ly = 120;
    for (const auto& e : entries) {
        if (btn({lx, ly, 300, 48}, e.name, true, s.test == e.t ? col::gold : col::panel_hi, 18)) reset(e.t);
        ly += 58;
    }
    for (const auto& e : entries)
        if (e.t == s.test) ui::text_wrapped(e.hint, lx, ly + 10, 300, 16, col::dim, 6);
    if (btn({lx, H - 70, 300, 46}, "RICOMINCIA LA PROVA", true, col::panel_hi, 16)) reset(s.test);

    Rectangle view{344, 110, W - 364, H - 130};
    bool inside = CheckCollisionPointRec(m, view);
    s.fx.update(dt);
    Vector2 shake{std::sin(s.t * 70) * s.fx.shake, std::cos(s.t * 63) * s.fx.shake};
    DrawRectangleRec(view, Color{6, 5, 6, 255});
    static Painter P;
    auto finish = [&](const Cam& c, bool bar) {
        s.fx.add(P);
        P.flush();
        // la vignettatura
        DrawRectangleGradientV(int(view.x), int(view.y), int(view.width), int(view.height * 0.25f), Fade(BLACK, 0.55f), Fade(BLACK, 0));
        DrawRectangleGradientV(int(view.x), int(view.y + view.height * 0.75f), int(view.width), int(view.height * 0.25f), Fade(BLACK, 0), Fade(BLACK, 0.6f));
        DrawRectangleGradientH(int(view.x), int(view.y), int(view.width * 0.18f), int(view.height), Fade(BLACK, 0.5f), Fade(BLACK, 0));
        DrawRectangleGradientH(int(view.x + view.width * 0.82f), int(view.y), int(view.width * 0.18f), int(view.height), Fade(BLACK, 0), Fade(BLACK, 0.5f));
        if (s.fx.flash > 0) DrawRectangleRec(view, Fade(Color{255, 230, 180, 255}, s.fx.flash * 0.6f));
        EndScissorMode();
        if (bar) drag_bar(view, c);
        draw_bubble(c);
    };

    if (s.test == Test::Treasure) {
        BeginScissorMode(int(view.x), int(view.y), int(view.width), int(view.height));
        Cam c = walk_cam(1, view, shake);
        c.setup();
        room_scene(P, c, dt, inside, false, nullptr);
        drag_step(P, c, dt, [&](int kind) {
            if (kind != 1 || s.dragon_broken || !CheckCollisionPointRec(m, s.dragon_rect)) return false;
            s.dragon_broken = true;
            s.fx.boom({0, RD - 2.0f, 1.2f}, 1.2f);
            PlaySound(app->snd.boom);
            say("Il drago custodiva un tesoro in più!", {0, RD - 2.0f, 2.4f});
            return true;
        });
        finish(c, true);
        return;
    }

    if (s.test == Test::Bomb) {
        BeginScissorMode(int(view.x), int(view.y), int(view.width), int(view.height));
        Cam c = walk_cam(1, view, shake);
        c.setup();
        const Vector3 at{0, 4.3f, 1.25f};
        // la torcia in mano: sul piano un po' davanti alla bomba, dove punta il mouse
        if (inside && !s.torch_fixed) {
            Ray r = c.mouse_ray();
            if (r.direction.y > 0.01f) {
                float k = (at.y - 1.2f - r.position.y) / r.direction.y;
                s.torch = Vector3Add(r.position, Vector3Scale(r.direction, k));
            }
        }
        float fl = 0.9f + 0.1f * std::sin(s.t * 13) * std::sin(s.t * 7.3f);
        g_extra_lights = {{s.torch, {1.0f, 0.62f, 0.3f}, 2.2f * fl}};
        P.begin(c);
        crypt(P, s.t, nullptr, 0, false);
        g_extra_lights.clear();
        if (IsKeyPressed(KEY_SPACE)) s.bomb_spin = s.bomb_spin > 0 ? 0 : 1;
        if (inside && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            Vector2 d = GetMouseDelta();
            s.bomb_yaw += d.x * 0.5f, s.bomb_pitch = std::clamp(s.bomb_pitch + d.y * 0.3f, -60.f, 60.f);
        } else {
            s.bomb_yaw += dt * 25 * s.bomb_spin;
        }
        floor_shadow(P, {at.x, at.y, 0}, 0.55f, 0.55f);
        if (const GameMesh* M = game_mesh("bomba")) draw_mesh(P, *M, at, 1.5f, s.bomb_yaw, s.bomb_pitch);
        else P.custom(at, [](Vector2 sc, float) { ui::text_center("manca assets/models/bomba.mesh", sc.x, sc.y, 18, col::red); });
        // la torcia: la fiammella e il suo alone
        P.custom(s.torch, [fl](Vector2 sc, float k) {
            BeginBlendMode(BLEND_ADDITIVE);
            DrawCircleGradient(sc, k * 0.5f * fl, Fade(Color{255, 190, 100, 255}, 0.35f), Fade(Color{255, 140, 60, 255}, 0));
            EndBlendMode();
            DrawCircleV(sc, k * 0.05f, Color{255, 230, 160, 255});
        }, -1);
        finish(c, false);
        return;
    }

    if (s.test == Test::Lock) {
        BeginScissorMode(int(view.x), int(view.y), int(view.width), int(view.height));
        s.lock_t += dt;
        if (s.lock_state == 2 || s.lock_state == 3) s.door_angle += (95 - s.door_angle) * std::min(1.f, dt * 3);
        if (s.lock_state == 3 && s.lock_t > 0.6f) s.walk = std::min(1.f, s.walk + dt * 0.55f);
        Cam c = walk_cam(s.walk, view, shake);
        c.setup();
        Node shop;
        shop.type = NodeType::Shop;
        room_scene(P, c, dt, inside && s.walk >= 1, true, &shop);
        // il lucchetto sulla porta: prima appeso, poi cade e rimbalza
        if (s.lock_state == 1) {
            float turn = std::min(1.f, s.lock_t / 0.45f) * 90;
            model_key(P, {s.lock_p.x - 0.12f, s.lock_p.y - 0.05f, s.lock_p.z - 0.02f}, -turn);
            if (s.lock_t > 0.6f) s.lock_state = 2, s.lock_t = 0, s.lock_v = {0.6f, -1.2f, 1.6f}, PlaySound(app->snd.click);
        }
        if (s.lock_state >= 2) {
            s.lock_v.z -= 12 * dt;
            s.lock_p = Vector3Add(s.lock_p, Vector3Scale(s.lock_v, dt));
            s.lock_rot += s.lock_v.x * dt * 200;
            if (s.lock_p.z < 0.12f) {
                s.lock_p.z = 0.12f;
                s.lock_v.z *= -0.38f, s.lock_v.x *= 0.6f, s.lock_v.y *= 0.6f;
                if (std::fabs(s.lock_v.z) > 0.8f) s.fx.dust({s.lock_p.x, s.lock_p.y, 0.05f}, 4, Color{130, 120, 110, 255});
            }
            floor_shadow(P, {s.lock_p.x, s.lock_p.y, 0}, 0.12f, 0.5f);
            if (s.lock_state == 2 && s.lock_t > 1.0f) s.lock_state = 3, s.lock_t = 0;
        }
        bool hot = s.drag.kind == 0 && !s.drag.falling && s.lock_state == 0 && CheckCollisionPointRec(m, s.lock_rect);
        P.track_begin();
        padlock(P, s.lock_p, s.lock_state >= 2 ? 1.f : 0.f, s.lock_rot, hot ? 1.f : 0.f);
        Vector2 ls;
        float ld;
        if (c.screen(s.lock_p, &ls, &ld)) s.lock_rect = {ls.x - c.px(0.2f, ld), ls.y - c.px(0.25f, ld), c.px(0.4f, ld), c.px(0.45f, ld)};
        P.track_end();
        // davanti alla porta il trascinato sta nel corridoio
        if (s.drag.kind >= 0) {
            Drag& d = s.drag;
            if (!d.falling) {
                bool ok;
                Vector3 target = floor_ray(c, 1.1f, &ok);
                if (!ok || target.y > -0.4f) { // più in là della porta: resta sulla soglia
                    Ray r = c.mouse_ray();
                    float tt = (-0.6f - r.position.y) / std::max(r.direction.y, 0.01f);
                    target = Vector3Add(r.position, Vector3Scale(r.direction, tt));
                }
                target.x = std::clamp(target.x, -1.4f, 1.4f), target.z = std::clamp(target.z, 0.3f, 2.4f);
                Vector3 a = Vector3Subtract(Vector3Scale(Vector3Subtract(target, d.p), 110), Vector3Scale(d.v, 12));
                d.v = Vector3Add(d.v, Vector3Scale(a, dt));
                d.p = Vector3Add(d.p, Vector3Scale(d.v, dt));
                if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
                    if (d.kind == 0 && s.lock_state == 0 && CheckCollisionPointRec(m, s.lock_rect)) s.lock_state = 1, s.lock_t = 0, d.kind = -1;
                    else d.falling = true, d.t = 0;
                }
            } else {
                d.t += dt;
                d.v.z -= 12 * dt;
                d.p = Vector3Add(d.p, Vector3Scale(d.v, dt));
                if (d.p.z < 0.15f) d.p.z = 0.15f, d.v.z *= -0.42f, d.v.x *= 0.7f, d.v.y *= 0.7f;
                if (d.t > 1.3f) d.kind = -1;
            }
            if (d.kind >= 0) {
                floor_shadow(P, {d.p.x, d.p.y, 0}, 0.2f + d.p.z * 0.05f, 0.5f / (1 + d.p.z * 0.4f));
                float rot = d.falling ? d.t * 400 : std::clamp(d.v.x * 9, -35.f, 35.f);
                if (d.kind == 0) model_key(P, d.p, rot);
                else if (d.kind == 1) model_bomb(P, d.p, s.t);
                else model_coins(P, d.p);
            }
        }
        finish(c, s.walk < 0.05f);
        if (s.walk >= 1) ui::text_center("Sei dentro.", view.x + view.width / 2, view.y + view.height - 50, 20, col::text, true);
        return;
    }

    // ---- La mappa e la porta
    s.phase_t += dt;
    auto ease = [](float x) { x = std::clamp(x, 0.f, 1.f); return x < 0.5f ? 4 * x * x * x : 1 - std::pow(-2 * x + 2, 3.f) / 2; };
    if (s.phase == 4 || s.phase == 5) { // nella stanza; uscendo si torna indietro attraverso la porta
        if (s.phase == 5) {
            s.walk = 1 - ease(s.phase_t / 1.4f);
            s.door_angle = s.walk < 0.25f ? 95 * (s.walk / 0.25f) : 95;
            if (s.phase_t > 1.4f) s.phase = 6, s.phase_t = 0;
        }
        BeginScissorMode(int(view.x), int(view.y), int(view.width), int(view.height));
        Cam c = walk_cam(s.walk, view, shake);
        c.setup();
        room_scene(P, c, dt, inside && s.phase == 4, true, s.door_node >= 0 ? &s.map[size_t(s.door_node)] : nullptr);
        drag_step(P, c, dt, [&](int kind) {
            if (kind != 1 || s.dragon_broken || !CheckCollisionPointRec(m, s.dragon_rect)) return false;
            s.dragon_broken = true;
            s.fx.boom({0, RD - 2.0f, 1.2f}, 1.2f);
            PlaySound(app->snd.boom);
            return true;
        });
        finish(c, s.phase == 4);
        if (s.phase == 4) {
            Rectangle out{view.x + view.width / 2 - 110, view.y + view.height - 64, 220, 50};
            if (btn(out, "ESCI", true, col::panel_hi, 18) || back_pressed()) s.phase = 5, s.phase_t = 0;
        }
        return;
    }
    // La mappa: in piedi davanti al tavolo, lo sguardo in basso
    BeginScissorMode(int(view.x), int(view.y), int(view.width), int(view.height));
    Cam mc;
    mc.view = view;
    mc.pos = {0, -1.6f, 7.4f};
    mc.pitch = -1.0f;
    mc.fov = 50;
    mc.setup();
    P.begin(mc);
    // le molle delle pedine e l'hover (dal rettangolo dell'ultimo fotogramma)
    s.hover = -1;
    for (size_t i = 0; i < s.map.size() && i < 32; ++i) {
        Vector3 at = node_world(s.map[i]);
        Vector2 sc;
        float d;
        if (!mc.screen({at.x, at.y, at.z + 0.2f}, &sc, &d)) continue;
        float r = mc.px(0.15f, d);
        if (inside && s.phase == 0 && CheckCollisionPointCircle(m, sc, r)) s.hover = int(i);
        float near = Vector2Distance(m, sc);
        if (inside && s.phase == 0 && near < r * 2.5f) s.m_tilt[i].v += s.mouse_v.x * 1.2f * (1 - near / (r * 2.5f));
        s.m_lift[i].step(s.hover == int(i) ? 0.12f : 0.f, dt, 150, 12);
        s.m_tilt[i].step(0, dt, 70, 5);
        s.m_rect[i] = {sc.x - r, sc.y - r, r * 2, r * 2};
    }
    map_table(P, s.t, s.map, s.m_lift, s.m_tilt, s.hover);
    P.flush();
    DrawRectangleGradientV(int(view.x), int(view.y), int(view.width), int(view.height * 0.3f), Fade(BLACK, 0.7f), Fade(BLACK, 0));
    EndScissorMode();
    const char* names[] = {"Stanza nemico", "Break room", "Boss", "Shop", "Tesoro", "Evento", "Sala giochi", "Diavolo", "Bedroom"};
    if (s.hover >= 0 && s.phase == 0) {
        Rectangle r = s.m_rect[size_t(s.hover)];
        ui::text_center(names[int(s.map[size_t(s.hover)].type)], r.x + r.width / 2, r.y - 30, 18, col::text, true);
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            s.door_node = s.hover, s.phase = 1, s.phase_t = 0, s.door_from = r;
            s.walk = 0, s.door_angle = 0;
            PlaySound(app->snd.click);
        }
    }
    if (s.phase == 0) return;
    // La finestra della porta: esce dall'icona, con la porta vista di fronte; cliccandola si apre e si cammina dentro.
    // La finestra si allarga fino a tutta la vista mentre si cammina; uscendo, il contrario (fase 6)
    Rectangle win{view.x + view.width * 0.22f, view.y + view.height * 0.08f, view.width * 0.56f, view.height * 0.84f};
    auto lerp = [](Rectangle a, Rectangle b, float q) {
        return Rectangle{a.x + (b.x - a.x) * q, a.y + (b.y - a.y) * q, a.width + (b.width - a.width) * q, a.height + (b.height - a.height) * q};
    };
    Rectangle box = win;
    if (s.phase == 1) {
        float q = std::clamp(s.phase_t / 0.35f, 0.f, 1.f);
        box = lerp(s.door_from, win, 1 + 2.7f * std::pow(q - 1, 3.f) + 1.7f * std::pow(q - 1, 2.f));
        if (s.phase_t > 0.35f) s.phase = 2, s.phase_t = 0;
    } else if (s.phase == 3) {
        s.door_angle = 95 * ease(s.phase_t / 0.6f);
        s.walk = ease((s.phase_t - 0.3f) / 1.5f);
        box = lerp(win, view, ease((s.phase_t - 0.2f) / 0.8f));
        if (s.phase_t > 1.8f) s.phase = 4, s.phase_t = 0, s.walk = 1;
    } else if (s.phase == 6) { // usciti: la porta si chiude e la finestra rientra nell'icona
        s.door_angle = 95 * (1 - ease(s.phase_t / 0.5f));
        box = s.phase_t < 0.8f ? lerp(view, win, ease((s.phase_t - 0.3f) / 0.5f)) : lerp(win, s.door_from, ease((s.phase_t - 0.8f) / 0.3f));
        if (s.phase_t > 1.1f) s.phase = 0, s.door_node = -1;
    }
    DrawRectangleRec(view, Fade(BLACK, 0.55f));
    Rectangle frame_r{box.x - 6, box.y - 6, box.width + 12, box.height + 12};
    DrawRectangleRounded(frame_r, 0.03f, 8, Color{50, 38, 30, 255});
    BeginScissorMode(int(box.x), int(box.y), int(box.width), int(box.height));
    DrawRectangleRec(box, Color{6, 5, 6, 255});
    Cam c = walk_cam(s.walk, box, {0, 0});
    c.setup();
    room_scene(P, c, dt, false, true, s.door_node >= 0 ? &s.map[size_t(s.door_node)] : nullptr);
    P.flush();
    DrawRectangleGradientV(int(box.x), int(box.y + box.height * 0.7f), int(box.width), int(box.height * 0.3f), Fade(BLACK, 0), Fade(BLACK, 0.5f));
    EndScissorMode();
    // la porta sotto il mouse
    Vector2 d0, d1;
    bool hover = false;
    if (s.phase == 2 && c.screen({-DOOR_W / 2, 0, DOOR_H}, &d0) && c.screen({DOOR_W / 2, 0, 0}, &d1))
        hover = CheckCollisionPointRec(m, {d0.x, d0.y, d1.x - d0.x, d1.y - d0.y});
    DrawRectangleRoundedLinesEx(frame_r, 0.03f, 8, 3, hover ? col::gold : Color{150, 110, 70, 255});
    if (s.phase == 2) {
        ui::text_center(hover ? "Entra" : "Clicca la porta", box.x + box.width / 2, box.y + box.height - 40, 20, col::text, true);
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            if (hover) s.phase = 3, s.phase_t = 0, PlaySound(app->snd.click);
            else if (!CheckCollisionPointRec(m, box)) s.phase = 0, s.door_node = -1;
        }
        if (back_pressed()) s.phase = 0, s.door_node = -1;
    }
}

} // namespace sapp
