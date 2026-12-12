// TEST NEW FEATURE (menu di debug), branch 2d: le stanze in 2D che simulano la profondità, come Isaac. Gli sfondi e gli
// oggetti sono sprite renderizzati in Blender (tools/sprites/studify_sprites.py) con la stessa camera inclinata; qui si
// compongono: ogni oggetto si posa sul pavimento nel punto giusto, alla scala della prospettiva, in ordine di profondità,
// con la sua ombra; reagisce al mouse con molle (si alza, oscilla, si inclina); chiavi, bombe e coins si trascinano con
// un'altezza simulata dall'ombra. Non tocca run, profilo o salvataggi.
#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>

#include <nlohmann/json.hpp>

#include "ui/app_state.hpp"

#include <raymath.h> // dopo raylib.h
#include <rlgl.h>

namespace sapp {

namespace {

// ---------------------------------------------------------------- gli sprite

struct Sprite {
    Texture2D tex{};
    Image img{};          // per il clic sul pixel vero, non sul rettangolo
    Vector2 foot{0, 0};   // il punto a terra, in pixel dello sprite
    float px_per_m = 97.35f;
    bool ok = false;
};

std::map<std::string, Sprite>& sprites() {
    static std::map<std::string, Sprite> s;
    return s;
}

const Sprite& spr(const std::string& name) {
    auto& all = sprites();
    auto it = all.find(name);
    if (it != all.end()) return it->second;
    Sprite s;
    std::string dir = app->root + "/assets/sprites/";
    s.img = LoadImage((dir + name + ".png").c_str());
    if (s.img.data) {
        s.tex = LoadTextureFromImage(s.img);
        SetTextureFilter(s.tex, TEXTURE_FILTER_BILINEAR);
        s.ok = true;
        s.foot = {s.img.width / 2.f, float(s.img.height)};
        std::ifstream in(dir + "sprites.json");
        try {
            auto j = nlohmann::json::parse(in);
            if (j.contains(name)) {
                s.foot = {j[name]["foot"][0].get<float>(), j[name]["foot"][1].get<float>()};
                s.px_per_m = j[name].value("px_per_m", 97.35f);
            }
        } catch (const std::exception&) {
        }
    }
    return all[name] = s;
}

// ---------------------------------------------------------------- la camera di Blender, per proiettare

// Una camera di Blender (Z in alto) come camera di raylib (Y in alto): da un punto del mondo al pixel dello sfondo
struct Proj {
    Camera3D cam{};
    float w = 1600, h = 1100;
};

Vector3 b2r(Vector3 b) { return {b.x, b.z, -b.y}; }

Proj blender_cam(Vector3 target, float tilt, float dist, float lens, float w = 1600, float h = 1100) {
    Proj p;
    p.w = w, p.h = h;
    float t = tilt * DEG2RAD;
    Vector3 loc{target.x, target.y - dist * std::sin(t), target.z + dist * std::cos(t)};
    p.cam.position = b2r(loc);
    p.cam.target = b2r(target);
    p.cam.up = {0, 1, 0};
    float hfov = 2 * std::atan(18.f / lens);
    p.cam.fovy = 2 * std::atan(std::tan(hfov / 2) * h / w) * RAD2DEG;
    p.cam.projection = CAMERA_PERSPECTIVE;
    return p;
}

Proj room_proj() { return blender_cam({0, 0.5f, 0}, 38, 21, 46); }
Proj map_proj() { return blender_cam({0, 0.2f, 0}, 34, 17.5f, 40); }

// Dove sta lo sfondo nella vista: la copre tutta, centrato
struct Frame {
    Rectangle view;
    float s = 1, ox = 0, oy = 0;
    Vector2 to_screen(Vector2 bg) const { return {ox + bg.x * s, oy + bg.y * s}; }
    Vector2 to_bg(Vector2 sc) const { return {(sc.x - ox) / s, (sc.y - oy) / s}; }
};

Frame fit(Rectangle view, float w = 1600, float h = 1100, float zoom = 1, Vector2 focus = {800, 550}) {
    Frame f;
    f.view = view;
    f.s = std::max(view.width / w, view.height / h) * zoom;
    // il punto focus dello sfondo resta dov'è mentre si zooma
    Vector2 c{view.x + view.width / 2, view.y + view.height / 2};
    float base = std::max(view.width / w, view.height / h);
    Vector2 at_base{c.x + (focus.x - w / 2) * base, c.y + (focus.y - h / 2) * base};
    f.ox = at_base.x - focus.x * f.s;
    f.oy = at_base.y - focus.y * f.s;
    return f;
}

Vector2 project(const Proj& p, const Frame& f, Vector3 world) {
    Vector2 bg = GetWorldToScreenEx(b2r(world), p.cam, int(p.w), int(p.h));
    return f.to_screen(bg);
}

// Pixel per metro sullo schermo in quel punto: la prospettiva fa più grande ciò che è vicino
float scale_at(const Proj& p, const Frame& f, Vector3 world) {
    Vector2 a = project(p, f, {world.x - 0.5f, world.y, world.z}), b = project(p, f, {world.x + 0.5f, world.y, world.z});
    return Vector2Distance(a, b);
}

// Dal mouse al pavimento (z = h)
bool mouse_floor(const Proj& p, const Frame& f, float h, Vector3* out) {
    Vector2 bg = f.to_bg(GetMousePosition());
    Ray r = GetScreenToWorldRayEx(bg, p.cam, int(p.w), int(p.h));
    if (std::fabs(r.direction.y) < 1e-5f) return false;
    float t = (h - r.position.y) / r.direction.y;
    if (t < 0) return false;
    Vector3 q = Vector3Add(r.position, Vector3Scale(r.direction, t));
    *out = {q.x, -q.z, q.y};
    return true;
}

// ---------------------------------------------------------------- molle e ombre

struct Spring {
    float x = 0, v = 0;
    void step(float target, float dt, float k = 140, float damp = 13) {
        v += (k * (target - x) - damp * v) * dt;
        x += v * dt;
    }
};

Texture2D blob() {
    static Texture2D t{};
    if (!t.id) {
        Image img = GenImageGradientRadial(128, 128, 0.0f, Color{0, 0, 0, 255}, Color{0, 0, 0, 0});
        t = LoadTextureFromImage(img);
        UnloadImage(img);
        SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    }
    return t;
}

void shadow(Vector2 at, float w, float a) {
    float h = w * 0.42f;
    DrawTexturePro(blob(), {0, 0, 128, 128}, {at.x - w / 2, at.y - h / 2, w, h}, {0, 0}, 0, Fade(WHITE, std::clamp(a, 0.f, 1.f)));
}

void vignette(Rectangle view, float a = 0.8f) {
    static Texture2D t{};
    if (!t.id) {
        Image img = GenImageGradientRadial(256, 256, 0.4f, Color{0, 0, 0, 0}, Color{0, 0, 0, 255});
        t = LoadTextureFromImage(img);
        UnloadImage(img);
        SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    }
    BeginScissorMode(int(view.x), int(view.y), int(view.width), int(view.height));
    DrawTexturePro(t, {0, 0, 256, 256}, {view.x - view.width * 0.2f, view.y - view.height * 0.2f, view.width * 1.4f, view.height * 1.4f}, {0, 0}, 0,
                   Fade(WHITE, a));
    EndScissorMode();
}

// Un oggetto della stanza: uno sprite posato sul pavimento, che reagisce al mouse
struct Prop {
    std::string sprite;
    Vector3 at{0, 0, 0};  // nel mondo di Blender: x destra, y in fondo, z su
    Spring lift, tilt, glow;
    bool hover = false;
    Rectangle rect{0, 0, 0, 0};
};

// Il mouse è su un pixel pieno dello sprite?
bool hit_sprite(const Sprite& s, Rectangle r) {
    Vector2 m = GetMousePosition();
    if (!CheckCollisionPointRec(m, r) || !s.ok) return false;
    int px = int((m.x - r.x) / r.width * float(s.img.width)), py = int((m.y - r.y) / r.height * float(s.img.height));
    if (px < 0 || py < 0 || px >= s.img.width || py >= s.img.height) return false;
    Color c = GetImageColor(s.img, px, py);
    return c.a > 40;
}

// Aggiorna e disegna un oggetto. mouse_v: la velocità del mouse, per la spinta quando ci passa vicino
void draw_prop(Prop& p, const Proj& pr, const Frame& f, float dt, Vector2 mouse_v, bool enabled, float extra_glow = 0) {
    const Sprite& s = spr(p.sprite);
    if (!s.ok) return;
    Vector2 foot = project(pr, f, p.at);
    float k = scale_at(pr, f, p.at) / s.px_per_m;
    float w = float(s.img.width) * k, h = float(s.img.height) * k;
    // il mouse che passa vicino lo spinge: oscilla sul suo piede, come un peso
    Vector2 m = GetMousePosition();
    float near = Vector2Distance(m, {foot.x, foot.y - h * 0.4f});
    if (enabled && near < std::max(w, h) * 0.7f) p.tilt.v += mouse_v.x * 0.9f * (1 - near / (std::max(w, h) * 0.7f));
    p.lift.step(p.hover ? 8.f : 0.f, dt, 160, 13);
    p.glow.step(p.hover || extra_glow > 0 ? 1.f : 0.f, dt, 90, 14);
    p.tilt.step(0, dt, 70, 5);
    float scale = 1 + p.lift.x * 0.006f;
    Rectangle dst{foot.x, foot.y - p.lift.x, w * scale, h * scale};
    Vector2 origin{s.foot.x * k * scale, s.foot.y * k * scale};
    p.rect = {dst.x - origin.x, dst.y - origin.y, dst.width, dst.height};
    p.hover = enabled && hit_sprite(s, p.rect);
    shadow({foot.x, foot.y + 2}, w * 0.75f, 0.55f - p.lift.x * 0.02f);
    DrawTexturePro(s.tex, {0, 0, float(s.img.width), float(s.img.height)}, dst, origin, p.tilt.x, WHITE);
    float g = std::max(p.glow.x, extra_glow);
    if (g > 0.01f) { // il bordo di luce: lo stesso sprite, sommato, appena più grande
        BeginBlendMode(BLEND_ADDITIVE);
        DrawTexturePro(s.tex, {0, 0, float(s.img.width), float(s.img.height)}, {dst.x, dst.y, dst.width * 1.02f, dst.height * 1.02f},
                       {origin.x * 1.02f, origin.y * 1.02f}, p.tilt.x, Fade(Color{255, 200, 120, 255}, 0.22f * g));
        EndBlendMode();
    }
}

// ---------------------------------------------------------------- particelle 2D

struct Bit {
    Vector2 p, v;
    float life, age = 0, size, spin = 0, rot = 0;
    Color c;
    int kind; // 0 scheggia, 1 fumo, 2 scintilla, 3 fuoco
    float floor_y;
};

struct Fx {
    std::vector<Bit> bits;
    float shake = 0, flash = 0;
    void boom(Vector2 at, float s) {
        for (int i = 0; i < 30; ++i) {
            float a = float(GetRandomValue(0, 628)) / 100, sp = float(GetRandomValue(150, 520)) * s;
            bits.push_back({at, {std::cos(a) * sp, -std::fabs(std::sin(a)) * sp - 120 * s}, 1.6f, 0, float(GetRandomValue(4, 11)) * s,
                            float(GetRandomValue(-900, 900)), 0, i % 3 ? Color{100, 96, 92, 255} : Color{80, 96, 70, 255}, 0,
                            at.y + float(GetRandomValue(0, 60)) * s});
        }
        for (int i = 0; i < 12; ++i) {
            float a = float(GetRandomValue(0, 628)) / 100;
            bits.push_back({at, {std::cos(a) * 90 * s, std::sin(a) * 60 * s - 40 * s}, 0.45f, 0, 40 * s, 0, 0,
                            i % 2 ? Color{255, 170, 60, 255} : Color{255, 235, 150, 255}, 3, 0});
        }
        for (int i = 0; i < 16; ++i) {
            float a = float(GetRandomValue(0, 628)) / 100;
            bits.push_back({{at.x + std::cos(a) * 20 * s, at.y}, {std::cos(a) * 50 * s, -float(GetRandomValue(30, 90)) * s}, 1.8f, 0,
                            26 * s, 0, 0, Color{110, 104, 108, 255}, 1, 0});
        }
        for (int i = 0; i < 26; ++i) {
            float a = float(GetRandomValue(0, 628)) / 100, sp = float(GetRandomValue(100, 420)) * s;
            bits.push_back({at, {std::cos(a) * sp, std::sin(a) * sp - 100 * s}, 0.6f, 0, 2.5f, 0, 0,
                            i % 2 ? Color{255, 220, 120, 255} : Color{255, 140, 40, 255}, 2, at.y + 40 * s});
        }
        shake = 1, flash = 1;
    }
    void sparks(Vector2 at, int n) {
        for (int i = 0; i < n; ++i) {
            float a = float(GetRandomValue(0, 628)) / 100, sp = float(GetRandomValue(30, 160));
            bits.push_back({at, {std::cos(a) * sp, std::sin(a) * sp - 60}, 0.4f, 0, 2, 0, 0,
                            i % 2 ? Color{255, 220, 120, 255} : Color{255, 150, 50, 255}, 2, at.y + 30});
        }
    }
    void dust(Vector2 at, int n, Color c) {
        for (int i = 0; i < n; ++i) {
            float a = float(GetRandomValue(0, 628)) / 100;
            bits.push_back({at, {std::cos(a) * 60, -float(GetRandomValue(10, 60))}, 0.9f, 0, 10, 0, 0, c, 1, 0});
        }
    }
    void update(float dt) {
        for (auto& b : bits) {
            b.age += dt;
            if (b.kind == 0 || b.kind == 2) { // gravità, e rimbalzano sul pavimento
                b.v.y += 1100 * dt;
                b.p = Vector2Add(b.p, Vector2Scale(b.v, dt));
                b.rot += b.spin * dt;
                if (b.p.y > b.floor_y) b.p.y = b.floor_y, b.v.y *= -0.35f, b.v.x *= 0.6f, b.spin *= 0.5f;
            } else if (b.kind == 1) {
                b.v = Vector2Scale(b.v, 1 - dt * 1.4f);
                b.v.y -= 25 * dt;
                b.p = Vector2Add(b.p, Vector2Scale(b.v, dt));
            } else {
                b.v = Vector2Scale(b.v, 1 - dt * 4);
                b.p = Vector2Add(b.p, Vector2Scale(b.v, dt));
            }
        }
        std::erase_if(bits, [](const Bit& b) { return b.age > b.life; });
        shake = std::max(0.f, shake - dt * 2.2f);
        flash = std::max(0.f, flash - dt * 5);
    }
    void draw() const {
        for (const auto& b : bits) {
            float q = b.age / b.life;
            if (b.kind == 0) DrawRectanglePro({b.p.x, b.p.y, b.size, b.size * 0.7f}, {b.size / 2, b.size * 0.35f}, b.rot, Fade(b.c, std::min(1.f, (1 - q) * 3)));
            else if (b.kind == 1) DrawCircleV(b.p, b.size * (1 + q * 2), Fade(b.c, 0.4f * (1 - q)));
        }
        BeginBlendMode(BLEND_ADDITIVE);
        for (const auto& b : bits) {
            float q = b.age / b.life;
            if (b.kind == 2) DrawCircleV(b.p, b.size, Fade(b.c, 1 - q));
            else if (b.kind == 3) DrawCircleV(b.p, b.size * (0.5f + q * 1.5f), Fade(b.c, 0.9f * (1 - q)));
        }
        EndBlendMode();
    }
};

// ---------------------------------------------------------------- il trascinamento

// Un oggetto trascinato: segue il mouse con una molla, in aria (l'ombra resta a terra sotto di lui), si inclina nella
// direzione in cui va; lasciato fuori da un bersaglio cade, rimbalza e sparisce
struct Drag {
    int kind = -1; // 0 chiave, 1 bomba, 2 coins
    Vector2 p{0, 0}, v{0, 0};
    float height = 70;  // pixel tra l'oggetto e la sua ombra
    float hv = 0;
    bool falling = false;
    float t = 0;
};

const char* drag_sprite(int kind) { return kind == 0 ? "key" : kind == 1 ? "bomb" : "coins"; }

// ---------------------------------------------------------------- stato

enum class Test { Map, Treasure, Lock };

struct State {
    Test test = Test::Map;
    float t = 0;
    Vector2 last_mouse{0, 0}, mouse_v{0, 0};
    Fx fx;
    Drag drag;
    std::string bubble;
    Vector2 bubble_at{0, 0};
    float bubble_t = -10;
    // Tesoro
    Prop pedestals[3], dragon;
    bool dragon_broken = false;
    int taken = -1;
    // Porta chiusa
    Prop door, padlock;
    int lock_state = 0; // 0 chiusa, 1 la chiave gira, 2 il lucchetto cade, 3 aperta
    float lock_t = 0;
    Vector2 lock_p{0, 0}, lock_v{0, 0};
    float lock_rot = 0, lock_floor = 0;
    // Mappa
    std::vector<Node> map;
    Prop medals[32];
    int door_node = -1, door_phase = 0; // 1 la finestra esce, 2 aspetta, 3 la porta si apre e si entra, 4 dentro, 5 si esce
    float door_t = 0;
    Rectangle door_from{0, 0, 0, 0};
};

State& st() {
    static State s;
    return s;
}

void say(const std::string& text, Vector2 at) {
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
    for (int i = 0; i < 3; ++i) fresh.pedestals[i] = Prop{"pedestal", {-3.2f + 3.2f * float(i), -1.2f, 0}};
    fresh.dragon = Prop{"dragon", {0, 2.6f, 0}};
    fresh.door = Prop{"wdoor_0", {0, 4.35f, 0}};
    fresh.padlock = Prop{"padlock", {0.72f, 4.05f, 1.0f}};
    s = fresh;
}

void draw_bubble() {
    State& s = st();
    float age = s.t - s.bubble_t;
    if (s.bubble.empty() || age > 3.5f) return;
    float a = std::min(1.f, age * 5) * std::min(1.f, (3.5f - age) * 2);
    float w = ui::measure(s.bubble, 18, true).x + 32;
    Rectangle b{s.bubble_at.x - w / 2, s.bubble_at.y - 52 - (1 - std::min(1.f, age * 5)) * 10, w, 40};
    DrawRectangleRounded(b, 0.4f, 8, Fade(Color{250, 244, 230, 255}, a));
    ui::triangle({s.bubble_at.x - 8, b.y + b.height - 1}, {s.bubble_at.x + 8, b.y + b.height - 1}, {s.bubble_at.x, b.y + b.height + 10},
                 Fade(Color{250, 244, 230, 255}, a));
    ui::text_center(s.bubble, s.bubble_at.x, b.y + 10, 18, Fade(Color{40, 30, 30, 255}, a), true);
}

// La barra degli oggetti da trascinare, in alto a sinistra della vista
void drag_bar(Rectangle view) {
    State& s = st();
    const char* names[] = {"Chiave", "Bomba", "Coins"};
    for (int i = 0; i < 3; ++i) {
        Rectangle b{view.x + 16 + float(i) * 88, view.y + 14, 76, 76};
        bool hover = CheckCollisionPointRec(GetMousePosition(), b) && s.drag.kind < 0;
        DrawRectangleRounded(b, 0.25f, 8, Fade(BLACK, hover ? 0.6f : 0.45f));
        DrawRectangleRoundedLinesEx(b, 0.25f, 8, 2, Fade(col::gold, hover ? 0.9f : 0.4f));
        const Sprite& sp = spr(drag_sprite(i));
        float k = 54.f / float(std::max(sp.img.width, sp.img.height)) * (hover ? 1.12f : 1.f);
        if (sp.ok)
            DrawTexturePro(sp.tex, {0, 0, float(sp.img.width), float(sp.img.height)},
                           {b.x + 38, b.y + 34 - (hover ? 3.f : 0.f), sp.img.width * k, sp.img.height * k},
                           {sp.img.width * k / 2, sp.img.height * k / 2}, 0, WHITE);
        ui::text_center(names[i], b.x + 38, b.y + 58, 13, col::text);
        if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            s.drag = Drag{};
            s.drag.kind = i;
            s.drag.p = GetMousePosition();
            s.drag.height = 10;
        }
    }
}

// Aggiorna e disegna il trascinato; drop(kind, punto a terra sullo schermo) ritorna true se l'ha usato
template <class F>
void drag_update(float dt, const Proj& pr, const Frame& f, F drop) {
    State& s = st();
    Drag& d = s.drag;
    if (d.kind < 0) return;
    const Sprite& sp = spr(drag_sprite(d.kind));
    float k = 1.25f * scale_at(pr, f, {0, 0, 0}) / sp.px_per_m;
    if (d.falling) {
        d.t += dt;
        d.hv -= 2200 * dt;
        d.height += d.hv * dt;
        d.p = Vector2Add(d.p, Vector2Scale(d.v, dt));
        d.v = Vector2Scale(d.v, 1 - dt * 2);
        if (d.height < 0) {
            d.height = 0;
            d.hv *= -0.42f;
            if (std::fabs(d.hv) > 120) s.fx.dust({d.p.x, d.p.y}, 3, Color{120, 110, 100, 255});
        }
        if (d.t > 1.3f) d.kind = -1;
    } else {
        // segue il mouse con un ritardo da molla; si alza in aria
        Vector2 target = GetMousePosition();
        target.y += 70; // il punto a terra sta sotto il mouse: l'oggetto è in aria, sopra la sua ombra
        Vector2 a = Vector2Subtract(Vector2Scale(Vector2Subtract(target, d.p), 120), Vector2Scale(d.v, 12));
        d.v = Vector2Add(d.v, Vector2Scale(a, dt));
        d.p = Vector2Add(d.p, Vector2Scale(d.v, dt));
        float ha = 120 * (70 - d.height) - 12 * d.hv;
        d.hv += ha * dt;
        d.height += d.hv * dt;
        if (d.kind == 1 && GetRandomValue(0, 2) == 0)
            s.fx.sparks({d.p.x + 10 * k, d.p.y - d.height - float(sp.img.height) * k * 0.75f}, 1);
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
            if (drop(d.kind, d.p)) d.kind = -1;
            else d.falling = true, d.t = 0, d.hv = 0;
        }
    }
    float alpha = d.falling ? std::clamp(1 - (d.t - 0.9f) * 3, 0.f, 1.f) : 1;
    shadow(d.p, float(sp.img.width) * k * 0.8f, 0.55f * alpha / (1 + d.height * 0.008f));
    float rot = d.falling ? d.t * 400 : std::clamp(d.v.x * 0.05f, -35.f, 35.f); // si inclina nella direzione in cui va
    DrawTexturePro(sp.tex, {0, 0, float(sp.img.width), float(sp.img.height)}, {d.p.x, d.p.y - d.height, sp.img.width * k, sp.img.height * k},
                   {sp.foot.x * k, sp.foot.y * k}, rot, Fade(WHITE, alpha));
}

// ---------------------------------------------------------------- le prove

void draw_room(const std::string& bg, const Frame& f) {
    const Sprite& s = spr(bg);
    if (s.ok) DrawTexturePro(s.tex, {0, 0, float(s.img.width), float(s.img.height)}, {f.ox, f.oy, s.img.width * f.s, s.img.height * f.s}, {0, 0}, 0, WHITE);
}

// Il tesoro: tre piedistalli con gli item che fluttuano sopra, il drago in fondo; una bomba sul drago
void test_treasure(Rectangle view, const Frame& f, float dt, bool input) {
    State& s = st();
    Proj pr = room_proj();
    draw_room("room_treasure", f);
    static const char* ids[3] = {"zaino", "piuma", "d6"};
    bool can = input && s.drag.kind < 0;
    // In ordine di profondità: prima il drago (in fondo), poi i piedistalli
    bool hot_dragon = s.drag.kind == 1 && !s.drag.falling && CheckCollisionPointRec(GetMousePosition(), s.dragon.rect);
    s.dragon.sprite = s.dragon_broken ? "dragon_broken" : "dragon";
    draw_prop(s.dragon, pr, f, dt, s.mouse_v, input && !s.dragon_broken, hot_dragon ? 1.f : 0.f);
    for (int i = 0; i < 3; ++i) {
        Prop& p = s.pedestals[i];
        draw_prop(p, pr, f, dt, s.mouse_v, can && s.taken < 0);
        if (s.taken >= 0) continue;
        // l'item fluttua sopra il piedistallo, con la sua ombra sul piano
        Vector3 top{p.at.x, p.at.y, 0.85f};
        Vector2 at = project(pr, f, top);
        float k = scale_at(pr, f, top);
        float bob = std::sin(s.t * 2.2f + float(i)) * 6;
        shadow({at.x, at.y}, k * 0.55f, 0.45f);
        float size = k * 0.8f * (p.hover ? 1.08f : 1.f);
        draw_item_icon(ids[i], {at.x, at.y - k * 0.55f + bob - p.lift.x}, size, s.t);
        if (p.hover) {
            const ItemDef* d = item_def(ids[i]);
            ui::text_center(d ? d->name : ids[i], at.x, at.y - k * 1.35f, 20, col::text, true);
            if (d) ui::text_center(d->desc, at.x, at.y - k * 1.35f + 24, 14, col::dim);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                s.taken = i;
                say("Preso: " + (d ? d->name : std::string(ids[i])), at);
                PlaySound(app->snd.coin);
            }
        }
    }
    drag_update(dt, pr, f, [&](int kind, Vector2 ground) {
        (void)ground;
        if (kind != 1 || s.dragon_broken || !CheckCollisionPointRec(GetMousePosition(), s.dragon.rect)) return false;
        s.dragon_broken = true;
        Vector2 c = project(pr, f, {0, 2.6f, 1.0f});
        s.fx.boom(c, scale_at(pr, f, s.dragon.at) / 100);
        PlaySound(app->snd.boom);
        say("Il drago custodiva un tesoro in più!", c);
        return true;
    });
    (void)view;
}

// La porta chiusa: un lucchetto; la chiave lo gira, scatta, cade; la porta si apre
void test_lock(Rectangle view, const Frame& f, float dt, bool input) {
    State& s = st();
    Proj pr = room_proj();
    draw_room("room_treasure", f);
    s.lock_t += dt;
    int frame = 0;
    if (s.lock_state >= 2) frame = std::min(5, int(std::max(0.f, s.lock_t - 0.35f) / 0.1f));
    s.door.sprite = "wdoor_" + std::to_string(frame);
    draw_prop(s.door, pr, f, dt, s.mouse_v, false);
    bool hot = s.drag.kind == 0 && !s.drag.falling && s.lock_state == 0 && CheckCollisionPointRec(GetMousePosition(), s.padlock.rect);
    if (s.lock_state < 2) {
        draw_prop(s.padlock, pr, f, dt, s.mouse_v, input && s.drag.kind < 0, hot ? 1.f : 0.f);
        if (s.lock_state == 1) { // la chiave infilata che gira
            const Sprite& key = spr("key");
            Vector2 at = project(pr, f, {0.72f, 3.85f, 0.98f});
            float k = scale_at(pr, f, s.padlock.at) / key.px_per_m;
            float turn = std::min(1.f, s.lock_t / 0.45f) * 90;
            DrawTexturePro(key.tex, {0, 0, float(key.img.width), float(key.img.height)}, {at.x, at.y, key.img.width * k, key.img.height * k},
                           {key.img.width * k * 0.85f, key.img.height * k * 0.5f}, -turn, WHITE);
            if (s.lock_t > 0.6f) {
                s.lock_state = 2, s.lock_t = 0;
                s.lock_p = project(pr, f, s.padlock.at);
                s.lock_v = {120, -260};
                s.lock_floor = project(pr, f, {1.1f, 3.0f, 0}).y;
                PlaySound(app->snd.click);
            }
        }
    } else { // il lucchetto cade, gira e rimbalza sul pavimento
        s.lock_v.y += 1500 * dt;
        s.lock_p = Vector2Add(s.lock_p, Vector2Scale(s.lock_v, dt));
        s.lock_rot += s.lock_v.x * dt * 3;
        if (s.lock_p.y > s.lock_floor) {
            s.lock_p.y = s.lock_floor;
            s.lock_v.y *= -0.38f;
            s.lock_v.x *= 0.6f;
            if (std::fabs(s.lock_v.y) > 80) s.fx.dust(s.lock_p, 4, Color{130, 120, 110, 255});
        }
        const Sprite& pl = spr("padlock");
        float k = scale_at(pr, f, s.padlock.at) / pl.px_per_m;
        shadow({s.lock_p.x, s.lock_floor}, pl.img.width * k * 0.7f, 0.5f);
        DrawTexturePro(pl.tex, {0, 0, float(pl.img.width), float(pl.img.height)}, {s.lock_p.x, s.lock_p.y, pl.img.width * k, pl.img.height * k},
                       {pl.foot.x * k, pl.foot.y * k}, s.lock_rot, WHITE);
        if (s.lock_state == 2 && s.lock_t > 1.2f) s.lock_state = 3, say("La porta è aperta.", project(pr, f, {0, 4, 2.2f}));
    }
    drag_update(dt, pr, f, [&](int kind, Vector2) {
        if (kind != 0 || s.lock_state != 0 || !CheckCollisionPointRec(GetMousePosition(), s.padlock.rect)) return false;
        s.lock_state = 1, s.lock_t = 0;
        return true;
    });
    (void)view;
}

// La mappa: la pergamena sul tavolo, le pedine che reagiscono al mouse; cliccandone una esce la porta
Vector3 node_world(const Node& n) { return {-6.0f + float(n.layer) * 1.33f, -3.0f + n.lane * 1.65f, 0}; }

void test_map(Rectangle view, const Frame& f, float dt, bool input) {
    State& s = st();
    Proj pr = map_proj();
    draw_room("map_table", f);
    // i sentieri a inchiostro, a trattini
    for (const auto& n : s.map)
        for (int k : n.next) {
            Vector3 a = node_world(n), b = node_world(s.map[size_t(k)]);
            for (int i = 0; i < 7; ++i) {
                float q0 = (float(i) + 0.2f) / 7, q1 = (float(i) + 0.75f) / 7;
                Vector2 p0 = project(pr, f, Vector3Lerp(a, b, q0)), p1 = project(pr, f, Vector3Lerp(a, b, q1));
                DrawLineEx(p0, p1, 3 * f.s, Fade(Color{60, 40, 30, 255}, 0.8f));
            }
        }
    // le pedine, dal fondo in avanti
    std::vector<int> order(std::min<size_t>(s.map.size(), 32));
    for (size_t i = 0; i < order.size(); ++i) order[i] = int(i);
    std::sort(order.begin(), order.end(), [&](int a, int b) { return node_world(s.map[size_t(a)]).y > node_world(s.map[size_t(b)]).y; });
    const char* names[] = {"Stanza nemico", "Break room", "Boss", "Shop", "Tesoro", "Evento", "Sala giochi", "Diavolo", "Bedroom"};
    for (int i : order) {
        Prop& p = s.medals[i];
        const Node& n = s.map[size_t(i)];
        p.sprite = "medal";
        p.at = node_world(n);
        draw_prop(p, pr, f, dt, s.mouse_v, input && s.door_phase == 0);
        // il simbolo sul disco, inclinato come il disco
        float k = scale_at(pr, f, p.at);
        float big = n.type == NodeType::Boss ? 1.3f : 1.f;
        Vector2 face = project(pr, f, {p.at.x, p.at.y, 0.5f});
        face.y -= p.lift.x;
        float r = k * 0.33f * big * (p.hover ? 1.06f : 1.f);
        rlPushMatrix();
        rlTranslatef(face.x, face.y, 0);
        rlRotatef(p.tilt.x, 0, 0, 1);
        rlScalef(1, 0.86f, 1);
        draw_node_symbol(n, {0, 0}, r);
        rlPopMatrix();
        if (p.hover) {
            ui::text_center(names[int(n.type)], face.x, face.y - r - 34, 18, col::text, true);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                s.door_node = i, s.door_phase = 1, s.door_t = 0;
                s.door_from = {face.x - r, face.y - r, r * 2, r * 2};
                PlaySound(app->snd.click);
            }
        }
    }
    (void)view;
}

} // namespace

void preview_demo(int test, int state) {
    reset(Test(std::clamp(test, 0, 2)));
    State& s = st();
    if (state == 1 && s.test == Test::Map) s.door_node = 3, s.door_phase = 2, s.door_from = {700, 400, 60, 60};
    if (state == 2 && s.test == Test::Map) s.door_node = 3, s.door_phase = 4, s.door_t = 2;
    if (state == 1 && s.test == Test::Treasure) s.dragon_broken = true;
    if (state == 1 && s.test == Test::Lock) s.lock_state = 3, s.lock_t = 2, s.lock_p = {900, 560}, s.lock_floor = 560;
    if (state == 2) s.drag.kind = 1, s.drag.p = {900, 600}, s.drag.height = 70;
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
    draw_title("TEST NEW FEATURE", "le stanze 2.5D, in 2D come Isaac");
    if (btn({W - 220, 30, 190, 50}, "< DEBUG", true, col::panel_hi, 20) || (back_pressed() && s.door_phase == 0)) {
        go(Screen::Debug);
        return;
    }
    struct Entry { Test t; const char* name; const char* hint; };
    static const Entry entries[] = {
        {Test::Map, "Mappa e porta", "Passa sulle pedine: oscillano e si alzano. Cliccane una: esce la porta; cliccala per entrare, poi ESCI."},
        {Test::Treasure, "Il tesoro", "Gli item fluttuano sopra i piedistalli; cliccane uno per prenderlo. Trascina la bomba sul drago."},
        {Test::Lock, "Porta chiusa", "Trascina la chiave sul lucchetto: gira, scatta, il lucchetto cade e la porta si apre."},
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
    Vector2 shake{std::sin(s.t * 70) * s.fx.shake * 10, std::cos(s.t * 63) * s.fx.shake * 8};
    Rectangle v2{view.x + shake.x, view.y + shake.y, view.width, view.height};
    DrawRectangleRec(view, Color{8, 6, 8, 255});
    BeginScissorMode(int(view.x), int(view.y), int(view.width), int(view.height));

    if (s.test == Test::Map) {
        s.door_t += dt;
        auto ease = [](float x) { x = std::clamp(x, 0.f, 1.f); return x < 0.5f ? 4 * x * x * x : 1 - std::pow(-2 * x + 2, 3.f) / 2; };
        // Nella stanza (fasi 4 e 5): lo sfondo arriva zoomato dalla soglia e si allarga; uscendo si stringe verso la porta
        if (s.door_phase == 4 || s.door_phase == 5) {
            float q = s.door_phase == 4 ? ease(s.door_t / 0.7f) : 1 - ease(s.door_t / 0.5f);
            Frame f = fit(v2, 1600, 1100, 1.0f + (1 - q) * 0.9f, {800, 260});
            test_treasure(view, f, dt, inside && s.door_phase == 4 && s.door_t > 0.7f);
            s.fx.draw();
            vignette(view);
            EndScissorMode();
            DrawRectangleRec(view, Fade(Color{255, 225, 170, 255}, s.door_phase == 4 ? 1 - std::min(1.f, s.door_t / 0.3f)
                                                                                   : std::clamp((s.door_t - 0.25f) / 0.25f, 0.f, 1.f)));
            if (s.door_phase == 4 && s.door_t > 0.7f) {
                drag_bar(view);
                Rectangle out{view.x + view.width / 2 - 110, view.y + view.height - 64, 220, 50};
                if (btn(out, "ESCI", true, col::panel_hi, 18) || back_pressed()) s.door_phase = 5, s.door_t = 0;
            }
            if (s.door_phase == 5 && s.door_t > 0.5f) s.door_phase = 6, s.door_t = 0;
            draw_bubble();
            return;
        }
        Frame f = fit(v2, 1600, 1100);
        test_map(view, f, dt, inside && s.door_phase == 0);
        vignette(view, 0.6f);
        EndScissorMode();
        if (s.door_phase == 0) return;
        // La finestra della porta: esce dall'icona; cliccata, la porta si apre (i fotogrammi di Blender) e si entra
        // zoomando nella soglia; uscendo, il contrario
        Rectangle win{view.x + view.width * 0.2f, view.y + view.height * 0.1f, view.width * 0.6f, view.height * 0.8f};
        auto lerp = [](Rectangle a, Rectangle b, float q) {
            return Rectangle{a.x + (b.x - a.x) * q, a.y + (b.y - a.y) * q, a.width + (b.width - a.width) * q, a.height + (b.height - a.height) * q};
        };
        Rectangle box = win;
        int frame = 0;
        float zoom = 1, flash = 0;
        if (s.door_phase == 1) {
            float q = std::clamp(s.door_t / 0.35f, 0.f, 1.f);
            float back = 1 + 2.7f * std::pow(q - 1, 3.f) + 1.7f * std::pow(q - 1, 2.f);
            box = lerp(s.door_from, win, back);
            if (s.door_t > 0.35f) s.door_phase = 2, s.door_t = 0;
        } else if (s.door_phase == 3) {
            frame = std::min(5, int(s.door_t / 0.08f));
            zoom = 1 + 5 * ease((s.door_t - 0.45f) / 0.7f);
            box = lerp(win, view, ease(s.door_t / 0.6f));
            flash = std::clamp((s.door_t - 0.85f) / 0.3f, 0.f, 1.f);
            if (s.door_t > 1.15f) s.door_phase = 4, s.door_t = 0;
        } else if (s.door_phase == 6) {
            zoom = 1 + 5 * (1 - ease(s.door_t / 0.6f));
            frame = 5 - std::min(5, int(std::max(0.f, s.door_t - 0.5f) / 0.08f));
            box = s.door_t < 1.0f ? lerp(win, view, 1 - ease((s.door_t - 0.6f) / 0.4f)) : lerp(win, s.door_from, ease((s.door_t - 1.0f) / 0.3f));
            flash = 1 - std::min(1.f, s.door_t / 0.3f);
            if (s.door_t > 1.3f) s.door_phase = 0, s.door_node = -1;
        }
        DrawRectangleRec(view, Fade(BLACK, 0.5f));
        Rectangle frame_r{box.x - 6, box.y - 6, box.width + 12, box.height + 12};
        DrawRectangleRounded(frame_r, 0.04f, 8, Color{50, 38, 30, 255});
        BeginScissorMode(int(box.x), int(box.y), int(box.width), int(box.height));
        DrawRectangleRec(box, Color{14, 11, 12, 255});
        const Sprite& door = spr("door_" + std::to_string(frame));
        // la porta riempie la finestra; lo zoom va verso il centro della soglia
        float k = box.width / (float(door.img.width) * 0.62f) * zoom;
        Vector2 sill{door.img.width / 2.f, door.img.height * 0.5f};
        Vector2 c{box.x + box.width / 2, box.y + box.height / 2};
        DrawTexturePro(door.tex, {0, 0, float(door.img.width), float(door.img.height)}, {c.x, c.y, door.img.width * k, door.img.height * k},
                       {sill.x * k, sill.y * k}, 0, WHITE);
        // il simbolo del nodo sull'anta chiusa
        if (frame == 0 && s.door_node >= 0) {
            Vector2 sym{c.x, c.y - door.img.height * 0.04f * k};
            draw_node_symbol(s.map[size_t(s.door_node)], sym, 30 * k);
        }
        vignette(box, 0.7f);
        EndScissorMode();
        Rectangle door_hit{c.x - 100 * k, c.y - 130 * k, 200 * k, 230 * k};
        bool hover = s.door_phase == 2 && CheckCollisionPointRec(m, door_hit);
        DrawRectangleRoundedLinesEx(frame_r, 0.04f, 8, 3, hover ? col::gold : Color{150, 110, 70, 255});
        if (s.door_phase == 2) {
            ui::text_center(hover ? "Entra" : "Clicca la porta", box.x + box.width / 2, box.y + box.height - 40, 20, col::text, true);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                if (hover) s.door_phase = 3, s.door_t = 0, PlaySound(app->snd.click);
                else if (!CheckCollisionPointRec(m, box)) s.door_phase = 0, s.door_node = -1;
            }
            if (back_pressed()) s.door_phase = 0, s.door_node = -1;
        }
        if (flash > 0) DrawRectangleRec(box, Fade(Color{255, 225, 170, 255}, flash));
        return;
    }

    Frame f = fit(v2, 1600, 1100);
    if (s.test == Test::Treasure) test_treasure(view, f, dt, inside);
    else test_lock(view, f, dt, inside);
    s.fx.draw();
    vignette(view);
    if (s.fx.flash > 0) DrawRectangleRec(view, Fade(Color{255, 230, 180, 255}, s.fx.flash * 0.6f));
    EndScissorMode();
    drag_bar(view);
    draw_bubble();
}

} // namespace sapp
