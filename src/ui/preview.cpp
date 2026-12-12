// TEST NEW FEATURE (menu di debug): un'anteprima delle stanze 2.5D di roadto2_5D.md, staccata dal gioco. Non tocca run,
// profilo o salvataggi: serve a provare lo stile (luce, volumi, hover, trascinamento fisico, porta, mappa) prima di
// rifare le stanze vere.
#include <algorithm>
#include <cmath>
#include <functional>

#include "ui/app_state.hpp"
#include "ui/scene.hpp"

namespace sapp {

namespace {

using scene::Shape;
using scene::trs;

// ---------------------------------------------------------------- colori

const Color kStone{112, 106, 112, 255}, kStoneDark{70, 66, 72, 255}, kWoodC{120, 78, 46, 255}, kWoodDarkC{76, 48, 30, 255};
const Color kGold{236, 186, 60, 255}, kIron{70, 72, 80, 255}, kMarble{226, 222, 214, 255}, kRug{150, 40, 46, 255};

// ---------------------------------------------------------------- modelli

// Una chiave d'oro: l'anello, il fusto, i denti. Centrata sull'origine, lunga circa 0,8 lungo X
void model_key(Matrix m) {
    scene::draw(Shape::Torus, scene::then(trs({-0.3f, 0, 0}, {90, 0, 0}, {0.26f, 0.26f, 0.26f}), m), kGold, 0.05f, 0.3f);
    scene::draw(Shape::Cylinder, scene::then(trs({-0.18f, 0, 0}, {0, 0, -90}, {0.07f, 0.62f, 0.07f}), m), kGold, 0.05f, 0.3f);
    scene::draw(Shape::Cube, scene::then(trs({0.32f, -0.07f, 0}, {0, 0, 0}, {0.06f, 0.14f, 0.05f}), m), kGold, 0.05f, 0.3f);
    scene::draw(Shape::Cube, scene::then(trs({0.2f, -0.06f, 0}, {0, 0, 0}, {0.05f, 0.11f, 0.05f}), m), kGold, 0.05f, 0.3f);
}

// Una bomba: la sfera nera lucida, il tappo di ferro, la miccia piegata con la punta accesa
void model_bomb(Matrix m, float t) {
    scene::draw(Shape::Sphere, scene::then(trs({0, 0, 0}, {0, 0, 0}, {0.56f, 0.56f, 0.56f}), m), Color{40, 38, 46, 255}, 0, 0.35f);
    scene::draw(Shape::Cylinder, scene::then(trs({0, 0.24f, 0}, {0, 0, 0}, {0.16f, 0.1f, 0.16f}), m), kIron, 0, 0.2f);
    scene::draw(Shape::Cylinder, scene::then(trs({0, 0.32f, 0}, {0, 0, -25}, {0.035f, 0.18f, 0.035f}), m), kWoodC);
    float flick = 0.8f + 0.2f * std::sin(t * 40);
    scene::draw(Shape::Sphere, scene::then(trs({0.08f, 0.5f, 0}, {0, 0, 0}, {0.09f * flick, 0.09f * flick, 0.09f * flick}), m),
                Color{255, 190, 80, 255}, 3, 0);
}

// Un mucchietto di monete
void model_coins(Matrix m, int n = 4) {
    for (int i = 0; i < n; ++i)
        scene::draw(Shape::Cylinder, scene::then(trs({float(i % 2) * 0.05f, float(i) * 0.06f, float(i % 3) * 0.03f}, {0, float(i) * 30, 0}, {0.34f, 0.05f, 0.34f}), m),
                    kGold, 0.1f, 0.3f);
}

void model_heart(Matrix m) {
    Color red{220, 40, 60, 255};
    scene::draw(Shape::Sphere, scene::then(trs({-0.13f, 0.08f, 0}, {0, 0, 0}, {0.3f, 0.3f, 0.26f}), m), red, 0.15f, 0.4f);
    scene::draw(Shape::Sphere, scene::then(trs({0.13f, 0.08f, 0}, {0, 0, 0}, {0.3f, 0.3f, 0.26f}), m), red, 0.15f, 0.4f);
    scene::draw(Shape::Cone, scene::then(trs({0, 0.06f, 0}, {180, 0, 0}, {0.53f, 0.34f, 0.3f}), m), red, 0.15f, 0.4f);
}

void model_chest(Matrix m) {
    scene::draw(Shape::Cube, scene::then(trs({0, 0.18f, 0}, {0, 0, 0}, {0.8f, 0.36f, 0.5f}), m), kWoodC, 0, 0.15f);
    scene::draw(Shape::Cylinder, scene::then(trs({-0.4f, 0.36f, 0}, {0, 0, -90}, {0.5f, 0.8f, 0.26f}), m), kWoodDarkC, 0, 0.15f);
    scene::draw(Shape::Cube, scene::then(trs({0, 0.3f, 0.26f}, {0, 0, 0}, {0.14f, 0.18f, 0.04f}), m), kGold, 0.1f, 0.3f);
    for (float x : {-0.3f, 0.3f}) scene::draw(Shape::Cube, scene::then(trs({x, 0.3f, 0}, {0, 0, 0}, {0.06f, 0.62f, 0.54f}), m), kIron);
}

// Un item: un gettone spesso, con l'icona di oggi sulle due facce, che gira piano
void model_token(Matrix m, Texture2D face, float t, Color rim) {
    Matrix spin = MatrixRotateY(std::sin(t * 0.8f) * 0.5f);
    Matrix mm = MatrixMultiply(spin, m);
    scene::draw(Shape::Cylinder, scene::then(trs({0, 0, -0.06f}, {90, 0, 0}, {0.8f, 0.12f, 0.8f}), mm), rim, 0.1f, 0.35f);
    scene::draw_textured(face, scene::then(trs({0, 0, 0.065f}, {0, 0, 180}, {0.66f, 1, 0.66f}), mm), WHITE, 0.6f);
    scene::draw_textured(face, scene::then(trs({0, 0, -0.065f}, {0, 180, 180}, {0.66f, 1, 0.66f}), mm), WHITE, 0.6f);
}

// Un piedistallo di pietra
void model_pedestal(Vector3 at, float h = 0.7f) {
    scene::draw(Shape::Cylinder, trs({at.x, 0, at.z}, {0, 0, 0}, {0.8f, 0.12f, 0.8f}), kStoneDark);
    scene::draw(Shape::Cylinder, trs({at.x, 0.12f, at.z}, {0, 0, 0}, {0.56f, h - 0.22f, 0.56f}), kStone);
    scene::draw(Shape::Cylinder, trs({at.x, h - 0.1f, at.z}, {0, 0, 0}, {0.74f, 0.1f, 0.74f}), kStoneDark);
}

// Il drago di pietra acciambellato sul mucchio d'oro (la statua del tesoro)
void model_dragon(Vector3 at, float t, float glow) {
    scene::draw(Shape::Cylinder, trs({at.x, 0, at.z}, {0, 0, 0}, {2.0f, 0.3f, 2.0f}), kStoneDark);
    scene::draw(Shape::Cylinder, trs({at.x, 0.3f, at.z}, {0, 0, 0}, {1.7f, 0.5f, 1.7f}), kStone, 0, 0.1f + glow * 0.3f);
    for (int i = 0; i < 14; ++i) { // il mucchio d'oro
        float a = float(i) * 2.4f, r = 0.2f + 0.05f * float(i % 5);
        scene::draw(Shape::Cylinder, trs({at.x + std::cos(a) * r, 0.8f + float(i) * 0.012f, at.z + std::sin(a) * r}, {float(i * 7 % 20), 0, 0}, {0.22f, 0.04f, 0.22f}), kGold, 0.15f, 0.3f);
    }
    Color scale{104, 116, 100, 255};
    scene::draw(Shape::Torus, trs({at.x, 1.0f, at.z}, {0, 0, 0}, {1.05f, 1.6f, 1.05f}), scale, 0, 0.12f + glow * 0.3f);
    scene::draw(Shape::Torus, trs({at.x, 1.32f, at.z}, {0, 30, 0}, {0.75f, 1.4f, 0.75f}), scale, 0, 0.12f + glow * 0.3f);
    // collo e testa, che respira
    float breath = std::sin(t * 1.3f) * 2;
    scene::draw(Shape::Cylinder, trs({at.x + 0.25f, 1.35f, at.z + 0.1f}, {-20 + breath, 0, -18}, {0.32f, 0.95f, 0.32f}), scale);
    Vector3 head{at.x + 0.55f, 2.25f + breath * 0.01f, at.z + 0.32f};
    scene::draw(Shape::Sphere, trs(head, {0, 20, 0}, {0.55f, 0.42f, 0.5f}), scale, 0, 0.2f + glow * 0.3f);
    scene::draw(Shape::Cone, trs({head.x + 0.2f, head.y - 0.04f, head.z + 0.18f}, {80, 40, 0}, {0.3f, 0.5f, 0.24f}), scale);
    for (float s : {-1.f, 1.f})
        scene::draw(Shape::Cone, trs({head.x - 0.06f + s * 0.1f, head.y + 0.16f, head.z - 0.1f}, {-35, 0, s * 15}, {0.1f, 0.38f, 0.1f}), Color{200, 190, 170, 255});
    scene::draw(Shape::Sphere, trs({head.x + 0.1f, head.y + 0.06f, head.z + 0.22f}, {0, 0, 0}, {0.07f, 0.07f, 0.07f}), Color{255, 210, 60, 255}, 2.5f, 0);
}

// Le macerie al posto della statua
void model_rubble(Vector3 at) {
    scene::draw(Shape::Cylinder, trs({at.x, 0, at.z}, {0, 0, 0}, {2.0f, 0.3f, 2.0f}), kStoneDark);
    scene::draw(Shape::Cylinder, trs({at.x - 0.1f, 0.3f, at.z}, {0, 0, 6}, {1.6f, 0.32f, 1.6f}), kStone);
    for (int i = 0; i < 9; ++i) {
        float a = float(i) * 0.7f, r = 0.3f + 0.12f * float(i % 4);
        scene::draw(Shape::Cube, trs({at.x + std::cos(a) * r, 0.72f + float(i % 3) * 0.1f, at.z + std::sin(a) * r}, {float(i * 37), float(i * 53), float(i * 19)},
                                    {0.3f, 0.22f, 0.26f}), i % 3 ? kStone : Color{104, 116, 100, 255});
    }
}

// Il guscio di una stanza: pavimento a piastrelle, parete di fondo, pareti laterali basse, torce
void room_shell(Color floor_a, Color floor_b, Color wall, float t, float w = 12, float d = 9) {
    for (int ix = 0; ix < int(w); ++ix)
        for (int iz = 0; iz < int(d); ++iz) {
            Color c = (ix + iz) % 2 ? floor_a : floor_b;
            float jitter = float((ix * 7 + iz * 13) % 5) * 0.004f;
            scene::draw(Shape::Cube, trs({-w / 2 + float(ix) + 0.5f, -0.06f + jitter, -d / 2 + float(iz) + 0.5f}, {0, 0, 0}, {0.97f, 0.12f, 0.97f}), c, 0, 0.02f);
        }
    scene::draw(Shape::Cube, trs({0, -0.2f, 0}, {0, 0, 0}, {w + 1, 0.2f, d + 1}), Color{20, 18, 20, 255});
    scene::draw(Shape::Cube, trs({0, 2.6f, -d / 2 - 0.3f}, {0, 0, 0}, {w + 1.2f, 5.4f, 0.6f}), wall);
    for (float x : {-w / 2 - 0.3f, w / 2 + 0.3f}) scene::draw(Shape::Cube, trs({x, 1.0f, -0.6f}, {0, 0, 0}, {0.6f, 2.2f, d - 0.6f}), ColorBrightness(wall, -0.15f));
    // le cornici di pietra della parete di fondo
    for (int i = -2; i <= 2; ++i) scene::draw(Shape::Cube, trs({float(i) * 2.6f, 2.6f, -d / 2 + 0.02f}, {0, 0, 0}, {0.36f, 5.4f, 0.2f}), ColorBrightness(wall, -0.2f));
    for (float x : {-3.9f, 3.9f}) { // le torce, con la fiamma che trema
        scene::draw(Shape::Cylinder, trs({x, 2.2f, -d / 2 + 0.25f}, {25, 0, 0}, {0.12f, 0.7f, 0.12f}), kWoodDarkC);
        float f = 0.85f + 0.15f * std::sin(t * 13 + x) * std::sin(t * 7.3f);
        scene::draw(Shape::Sphere, trs({x, 2.95f, -d / 2 + 0.55f}, {0, 0, 0}, {0.28f * f, 0.4f * f, 0.28f * f}), Color{255, 170, 60, 255}, 3, 0);
    }
}

scene::Light warm_light(float t) {
    scene::Light l;
    l.fill_pos = {std::sin(t * 9) * 0.05f - 3.9f, 3.0f, -3.4f}; // la torcia di sinistra, che trema
    l.fill = Color{255, 150, 70, 255};
    return l;
}

Camera3D overview_cam() {
    Camera3D c{};
    c.position = {0, 7.6f, 8.6f};
    c.target = {0, 0.6f, -0.8f};
    c.up = {0, 1, 0};
    c.fovy = 44;
    c.projection = CAMERA_PERSPECTIVE;
    return c;
}

// ---------------------------------------------------------------- le icone di oggi, come facce

void face_item(Vector2 c, float s, const std::string& key) { draw_item_icon(key, c, s, 0); }
void face_goods(Vector2 c, float s, const std::string& key) {
    Goods g = Goods(std::atoi(key.c_str() + 2));
    draw_goods_icon(Offer{g, "", 1, 0, false}, c, s, 0);
}
void face_node(Vector2 c, float s, const std::string& key) {
    Node n;
    n.type = NodeType(std::atoi(key.c_str() + 2));
    n.size = key.find("big") != std::string::npos ? RoomSize::Big : RoomSize::Normal;
    draw_node_symbol(n, c, s * 0.5f);
}

// ---------------------------------------------------------------- stato

enum class Test { Map, Treasure, Lock, Rug, Fountain };

// Un oggetto trascinato (chiave, bomba, coins): segue il mouse con una molla, si inclina, cade e rimbalza se lasciato
struct Drag {
    int kind = -1; // 0 chiave, 1 bomba, 2 coins
    scene::Spring3 pos;
    Vector3 fall_v{0, 0, 0};
    bool falling = false;
    float fall_t = 0;
};

struct Preview {
    Test test = Test::Map;
    RenderTexture2D rt{};
    int rt_w = 0, rt_h = 0;
    float t = 0;
    Vector2 last_mouse{0, 0};
    Vector3 mouse_world_prev{0, 0, 0};
    scene::Particles fx;
    Drag drag;
    scene::Spring shake;
    std::string bubble;     // il fumetto dell'esito
    Vector3 bubble_at{0, 0, 0};
    float bubble_t = -10;
    // Tesoro
    scene::Prop items[3], statue;
    bool statue_broken = false;
    int taken = -1;
    // Porta chiusa
    int lock_state = 0;  // 0 chiusa, 1 la chiave gira, 2 il lucchetto cade, 3 aperta
    float lock_t = 0;
    scene::Spring3 lock_fall;
    float lock_spin = 0;
    scene::Spring door_angle;
    // Tappeto
    scene::Spring3 rug;
    Vector3 rug_target{0, 0, 0};
    bool rug_grab = false;
    Vector3 rug_grab_off{0, 0, 0};
    int hatch_state = 0; // 0 chiusa, 1 aperta (chiave), 2 saltata (bomba)
    scene::Spring hatch_angle;
    // Fontana
    int coins_in = 0;
    // Mappa e porta
    std::vector<Node> map;
    scene::Prop nodes[32];
    int door_node = -1;   // il nodo della porta aperta
    int door_phase = 0;   // 0 niente, 1 la finestra esce, 2 aspetta, 3 la porta si apre e si entra, 4 nella stanza, 5 si esce
    float door_t = 0;
    Rectangle door_from{0, 0, 0, 0};
};

Preview& pv() {
    static Preview p;
    return p;
}

void say(const std::string& text, Vector3 at) {
    pv().bubble = text;
    pv().bubble_at = at;
    pv().bubble_t = pv().t;
}

void reset_test(Test t) {
    Preview& p = pv();
    Preview fresh;
    fresh.rt = p.rt, fresh.rt_w = p.rt_w, fresh.rt_h = p.rt_h, fresh.t = p.t;
    fresh.test = t;
    fresh.rug.x = {0.4f, 0, 0.6f};
    fresh.rug_target = fresh.rug.x;
    fresh.map = generate_floors(12345, 1, 1)[0];
    for (int i = 0; i < 3; ++i) fresh.items[i].pos = {-2.6f + 2.6f * float(i), 1.3f, 1.2f}, fresh.items[i].radius = 0.6f;
    fresh.statue.pos = {0, 1.4f, -2.6f};
    fresh.statue.radius = 1.4f;
    p = fresh;
}

// ---------------------------------------------------------------- trascinamento

// Disegna l'oggetto trascinato, o che cade, con la sua ombra
void draw_drag(float t) {
    Drag& d = pv().drag;
    if (d.kind < 0) return;
    Vector3 x = d.pos.x;
    float alpha = d.falling ? std::clamp(1 - (d.fall_t - 0.9f) * 3, 0.f, 1.f) : 1;
    if (alpha <= 0) return;
    // si inclina nella direzione in cui va, come un peso appeso
    Vector3 v = d.falling ? d.fall_v : d.pos.v;
    Matrix m = scene::trs(x, {std::clamp(v.z * 7, -35.f, 35.f), d.falling ? d.fall_t * 300 : 0, std::clamp(-v.x * 7, -35.f, 35.f)});
    float h = std::max(0.f, x.y);
    scene::shadow({x.x, 0, x.z}, 0.35f + h * 0.12f, 0.6f * alpha / (1 + h * 0.5f));
    if (d.kind == 0) model_key(MatrixMultiply(MatrixScale(1.3f, 1.3f, 1.3f), m));
    else if (d.kind == 1) model_bomb(MatrixMultiply(MatrixScale(1.2f, 1.2f, 1.2f), m), t);
    else model_coins(MatrixMultiply(MatrixScale(1.3f, 1.3f, 1.3f), m), 5);
}

// Aggiorna il trascinamento. drop: chiamata al rilascio con il punto sotto il mouse; ritorna true se l'oggetto è stato usato
void update_drag(const Camera3D& cam, Rectangle view, float dt, const std::function<bool(int kind, const Ray& ray)>& drop) {
    Preview& p = pv();
    Drag& d = p.drag;
    if (d.kind < 0) return;
    if (d.falling) { // cade, rimbalza e sparisce: torna nella barra
        d.fall_t += dt;
        d.fall_v.y -= 16 * dt;
        d.pos.x = Vector3Add(d.pos.x, Vector3Scale(d.fall_v, dt));
        if (d.pos.x.y < 0.25f) {
            d.pos.x.y = 0.25f;
            d.fall_v.y *= -0.45f;
            d.fall_v.x *= 0.7f, d.fall_v.z *= 0.7f;
        }
        if (d.fall_t > 1.3f) d.kind = -1;
        return;
    }
    Ray ray = scene::mouse_ray(cam, view);
    Vector3 target;
    if (scene::ray_plane(ray, 1.6f, &target)) {
        target.x = std::clamp(target.x, -5.5f, 5.5f);
        target.z = std::clamp(target.z, -4.f, 4.2f);
        d.pos.step(target, dt, 110, 12);
    }
    if (p.t > 0.2f && static_cast<int>(p.t * 60) % 3 == 0 && d.kind == 1) {
        Vector3 spark = Vector3Add(d.pos.x, {0.12f, 0.62f, 0});
        p.fx.sparks(spark, 1);
    }
    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
        if (drop(d.kind, ray)) d.kind = -1;
        else d.falling = true, d.fall_v = d.pos.v, d.fall_t = 0;
    }
}

// La barra degli oggetti da trascinare, in alto a sinistra della vista: chiave, bomba, coins
void draw_drag_bar(Rectangle view, const Camera3D& cam) {
    Preview& p = pv();
    const char* names[] = {"Chiave", "Bomba", "Coins"};
    Goods kinds[] = {Goods::Key, Goods::Bomb, Goods::Coins};
    for (int i = 0; i < 3; ++i) {
        Rectangle b{view.x + 16 + float(i) * 84, view.y + 14, 72, 72};
        bool hover = CheckCollisionPointRec(GetMousePosition(), b);
        DrawRectangleRounded(b, 0.25f, 8, Fade(BLACK, hover ? 0.55f : 0.4f));
        DrawRectangleRoundedLinesEx(b, 0.25f, 8, 2, Fade(col::gold, hover ? 0.9f : 0.4f));
        draw_goods_icon(Offer{kinds[i], "", 1, 0, false}, {b.x + 36, b.y + 32 - (hover ? 3.f : 0.f)}, hover ? 48.f : 44.f, p.t);
        ui::text_center(names[i], b.x + 36, b.y + 54, 13, col::text);
        if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && p.drag.kind < 0) {
            p.drag = Drag{};
            p.drag.kind = i;
            Vector3 start;
            if (scene::ray_plane(scene::mouse_ray(cam, view), 1.6f, &start)) p.drag.pos.x = Vector3Add(start, {0, 1.2f, 0});
        }
    }
}

// ---------------------------------------------------------------- le prove

Camera3D shaken(Camera3D c) {
    float s = pv().shake.x;
    c.position.x += std::sin(pv().t * 60) * s * 0.15f;
    c.position.y += std::cos(pv().t * 53) * s * 0.12f;
    return c;
}

Vector3 mouse_vel_world(const Ray& r) {
    Vector3 here;
    if (!scene::ray_plane(r, 1.0f, &here)) return {0, 0, 0};
    Vector3 v = Vector3Subtract(here, pv().mouse_world_prev);
    pv().mouse_world_prev = here;
    return v;
}

// Il tesoro: tre piedistalli con gli item, il drago sul fondo; hover, una bomba sulla statua
void test_treasure(const Camera3D& cam, Rectangle view, float dt, bool draw, bool input) {
    Preview& p = pv();
    static const char* ids[3] = {"zaino", "piuma", "d6"};
    Texture2D faces[3];
    for (int i = 0; i < 3; ++i) faces[i] = scene::bake(256, ids[i], face_item);
    Ray ray = scene::mouse_ray(cam, view);
    Vector3 mv = mouse_vel_world(ray);
    if (!draw) {
        bool can = input && p.drag.kind < 0;
        for (int i = 0; i < 3; ++i) {
            p.items[i].update(ray, mv, dt, can && p.taken < 0);
            if (can && p.taken < 0 && p.items[i].hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                p.taken = i;
                say("Preso: " + item_def(ids[i])->name, p.items[i].pos);
                PlaySound(app->snd.coin);
            }
        }
        p.statue.update(ray, mv, dt, input && !p.statue_broken);
        update_drag(cam, view, dt, [&](int kind, const Ray& r) {
            if (kind != 1 || p.statue_broken || !GetRayCollisionSphere(r, p.statue.pos, p.statue.radius).hit) return false;
            p.statue_broken = true;
            p.fx.explosion({p.statue.pos.x, 1.4f, p.statue.pos.z}, 1.3f);
            p.shake.v = 9;
            PlaySound(app->snd.boom);
            say("Il drago custodiva un tesoro in più!", p.statue.pos);
            return true;
        });
        return;
    }
    room_shell(Color{92, 86, 92, 255}, Color{80, 74, 82, 255}, Color{74, 70, 78, 255}, p.t);
    for (int i = 0; i < 18; ++i) { // monete sparse sul pavimento
        float a = float(i) * 2.1f, r = 1.5f + float(i % 5) * 0.7f;
        scene::draw(Shape::Cylinder, trs({std::cos(a) * r, 0.01f, std::sin(a) * r * 0.6f + 0.4f}, {float(i * 13 % 30), 0, 0}, {0.22f, 0.03f, 0.22f}), kGold, 0.1f, 0.2f);
    }
    if (p.statue_broken) model_rubble({0, 0, -2.6f});
    else {
        scene::shadow({0, 0, -2.6f}, 1.6f, 0.5f);
        model_dragon({0, 0, -2.6f}, p.t, p.statue.glow.x + (p.drag.kind == 1 && GetRayCollisionSphere(ray, p.statue.pos, p.statue.radius).hit ? 1.f : 0.f));
    }
    for (int i = 0; i < 3; ++i) {
        Vector3 at = p.items[i].pos;
        model_pedestal({at.x, 0, at.z}, 0.75f);
        if (p.taken >= 0 && p.taken != i) { // gli altri affondano, spenti
            continue;
        }
        if (p.taken == i) continue;
        float bob = std::sin(p.t * 2 + float(i)) * 0.06f;
        scene::shadow({at.x, 0, at.z}, 0.45f, 0.35f);
        Matrix m = MatrixMultiply(p.items[i].wobble(), MatrixTranslate(at.x, at.y + bob, at.z));
        model_token(m, faces[i], p.t + float(i), p.items[i].hover ? kGold : Color{200, 200, 210, 255});
    }
}

// La porta chiusa: un lucchetto, si trascina la chiave; scatta, cade, la porta si apre
void model_door(Vector3 at, float angle_deg, Texture2D* symbol, Color wood) {
    // lo stipite
    scene::draw(Shape::Cube, trs({at.x - 1.15f, at.y + 1.5f, at.z}, {0, 0, 0}, {0.3f, 3.2f, 0.5f}), kStoneDark);
    scene::draw(Shape::Cube, trs({at.x + 1.15f, at.y + 1.5f, at.z}, {0, 0, 0}, {0.3f, 3.2f, 0.5f}), kStoneDark);
    scene::draw(Shape::Cube, trs({at.x, at.y + 3.2f, at.z}, {0, 0, 0}, {2.6f, 0.4f, 0.55f}), kStoneDark);
    // dietro la porta: la luce della stanza
    scene::draw(Shape::Cube, trs({at.x, at.y + 1.5f, at.z - 0.2f}, {0, 0, 0}, {2.0f, 3.0f, 0.05f}), Color{255, 220, 150, 255}, 1.6f, 0);
    // l'anta, che gira sul cardine di sinistra
    Matrix hinge = MatrixMultiply(MatrixRotateY(angle_deg * DEG2RAD), MatrixTranslate(at.x - 1.0f, at.y, at.z + 0.05f));
    scene::draw(Shape::Cube, scene::then(trs({1.0f, 1.5f, 0}, {0, 0, 0}, {2.0f, 3.0f, 0.16f}), hinge), wood, 0, 0.12f);
    for (float y : {0.5f, 1.5f, 2.5f}) scene::draw(Shape::Cube, scene::then(trs({1.0f, y, 0.09f}, {0, 0, 0}, {1.9f, 0.12f, 0.04f}), hinge), kIron);
    scene::draw(Shape::Sphere, scene::then(trs({1.75f, 1.45f, 0.14f}, {0, 0, 0}, {0.14f, 0.14f, 0.1f}), hinge), kGold, 0.1f, 0.4f);
    if (symbol) scene::draw_textured(*symbol, scene::then(trs({1.0f, 2.25f, 0.1f}, {0, 0, 180}, {0.9f, 1, 0.9f}), hinge), WHITE, 0.5f);
}

void test_lock(const Camera3D& cam, Rectangle view, float dt, bool draw, bool input) {
    Preview& p = pv();
    Vector3 door{0, 0, -3.2f}, lock{0.75f, 1.25f, -2.9f};
    Texture2D sym = scene::bake(256, "n:3", face_node); // lo shop
    if (!draw) {
        Ray ray = scene::mouse_ray(cam, view);
        (void)input;
        update_drag(cam, view, dt, [&](int kind, const Ray& r) {
            if (kind != 0 || p.lock_state != 0 || !GetRayCollisionSphere(r, lock, 0.6f).hit) return false;
            p.lock_state = 1, p.lock_t = 0;
            return true;
        });
        p.lock_t += dt;
        if (p.lock_state == 1 && p.lock_t > 0.6f) { // la chiave ha girato: il lucchetto scatta e cade
            p.lock_state = 2, p.lock_t = 0;
            p.lock_fall.x = lock, p.lock_fall.v = {0.6f, 1.5f, 1.4f};
            PlaySound(app->snd.click);
        }
        if (p.lock_state == 2) {
            p.lock_fall.v.y -= 14 * dt;
            p.lock_fall.x = Vector3Add(p.lock_fall.x, Vector3Scale(p.lock_fall.v, dt));
            p.lock_spin += dt * 400;
            if (p.lock_fall.x.y < 0.18f) {
                p.lock_fall.x.y = 0.18f;
                p.lock_fall.v.y *= -0.35f;
                p.lock_fall.v.x *= 0.6f, p.lock_fall.v.z *= 0.6f;
                if (std::fabs(p.lock_fall.v.y) > 1) p.fx.dust({p.lock_fall.x.x, 0.1f, p.lock_fall.x.z}, 4, Color{130, 120, 110, 255});
            }
            if (p.lock_t > 0.5f) p.door_angle.step(-100, dt, 18, 5);
            if (p.lock_t > 2.5f) p.lock_state = 3, say("La porta è aperta.", door);
        }
        if (p.lock_state == 3) p.door_angle.step(-100, dt, 18, 5);
        (void)ray;
        return;
    }
    room_shell(Color{86, 80, 86, 255}, Color{76, 70, 78, 255}, Color{70, 66, 74, 255}, p.t);
    model_door(door, p.door_angle.x, &sym, kWoodC);
    // il lucchetto: corpo d'oro, l'arco, il buco della chiave; mentre la chiave gira, la chiave è dentro
    Vector3 at = p.lock_state >= 2 ? p.lock_fall.x : lock;
    Matrix m = scene::trs(at, {p.lock_state >= 2 ? p.lock_spin * 0.4f : 0, 0, p.lock_state >= 2 ? p.lock_spin : 0});
    bool hot = p.drag.kind == 0 && p.lock_state == 0 && GetRayCollisionSphere(scene::mouse_ray(cam, view), lock, 0.6f).hit;
    if (p.lock_state >= 2) scene::shadow({at.x, 0, at.z}, 0.3f, 0.5f);
    float open = p.lock_state >= 2 ? 0.12f : 0;
    scene::draw(Shape::Cube, scene::then(trs({0, 0, 0}, {0, 0, 0}, {0.42f, 0.36f, 0.16f}), m), kGold, hot ? 0.6f : 0.08f, hot ? 0.8f : 0.3f);
    scene::draw(Shape::Torus, scene::then(trs({0, 0.2f + open, 0}, {90, 0, 0}, {0.26f, 0.5f, 0.3f}), m), Color{180, 180, 190, 255}, 0, 0.4f);
    scene::draw(Shape::Cylinder, scene::then(trs({0, -0.02f, 0.08f}, {90, 0, 0}, {0.06f, 0.02f, 0.06f}), m), Color{20, 16, 16, 255});
    if (p.lock_state == 1) { // la chiave infilata che gira
        float turn = std::min(1.f, p.lock_t / 0.5f) * 90;
        model_key(scene::trs({lock.x, lock.y - 0.02f, lock.z + 0.42f}, {0, 90, turn}, {1.1f, 1.1f, 1.1f}));
    }
}

// L'enigma del tappeto: il tappeto si trascina via, sotto c'è una botola con la stella e la serratura
void test_rug(const Camera3D& cam, Rectangle view, float dt, bool draw, bool input) {
    Preview& p = pv();
    Vector3 hatch{0.4f, 0, 0.6f};
    Ray ray = scene::mouse_ray(cam, view);
    if (!draw) {
        Vector3 on;
        bool over_rug = scene::ray_plane(ray, 0.05f, &on) && std::fabs(on.x - p.rug.x.x) < 1.6f && std::fabs(on.z - p.rug.x.z) < 1.1f;
        if (input && p.drag.kind < 0 && over_rug && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) p.rug_grab = true, p.rug_grab_off = Vector3Subtract(p.rug.x, on);
        if (p.rug_grab) {
            if (scene::ray_plane(ray, 0.05f, &on)) p.rug_target = Vector3Add(on, p.rug_grab_off);
            p.rug_target.x = std::clamp(p.rug_target.x, -4.f, 4.f), p.rug_target.z = std::clamp(p.rug_target.z, -3.f, 3.f);
            if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) p.rug_grab = false;
        }
        p.rug.step(p.rug_target, dt, 40, 9);
        update_drag(cam, view, dt, [&](int kind, const Ray& r) {
            bool uncovered = Vector3Distance(p.rug.x, hatch) > 1.6f;
            if (!uncovered || p.hatch_state != 0 || !GetRayCollisionSphere(r, {hatch.x, 0.1f, hatch.z}, 0.9f).hit) return false;
            if (kind == 0) {
                p.hatch_state = 1;
                PlaySound(app->snd.click);
                say("Scale che scendono in una stanza segreta!", hatch);
            } else if (kind == 1) {
                p.hatch_state = 2;
                p.fx.explosion({hatch.x, 0.2f, hatch.z}, 1.0f);
                p.shake.v = 7;
                PlaySound(app->snd.boom);
                say("La botola vola via: c'è una stanza segreta!", hatch);
            } else return false;
            return true;
        });
        if (p.hatch_state == 1) p.hatch_angle.step(-110, dt, 30, 6);
        return;
    }
    room_shell(Color{110, 84, 60, 255}, Color{100, 76, 54, 255}, Color{96, 86, 74, 255}, p.t);
    // la botola: assi, una stella di ferro, la serratura; aperta, il buio e i gradini
    if (p.hatch_state != 0) {
        scene::draw(Shape::Cube, trs({hatch.x, -0.02f, hatch.z}, {0, 0, 0}, {1.5f, 0.05f, 1.5f}), Color{10, 8, 10, 255});
        for (int i = 0; i < 4; ++i)
            scene::draw(Shape::Cube, trs({hatch.x, -0.1f - float(i) * 0.25f, hatch.z - 0.5f + float(i) * 0.3f}, {0, 0, 0}, {1.3f, 0.08f, 0.3f}),
                        ColorBrightness(kWoodC, -0.3f - float(i) * 0.15f), 0.05f);
        scene::draw(Shape::Sphere, trs({hatch.x, -0.6f, hatch.z + 0.4f}, {0, 0, 0}, {1.0f, 0.4f, 1.0f}), Color{150, 110, 220, 255}, 0.9f, 0);
    }
    if (p.hatch_state != 2) {
        Matrix h = MatrixMultiply(MatrixRotateX(p.hatch_angle.x * DEG2RAD), MatrixTranslate(hatch.x, 0.02f, hatch.z - 0.75f));
        for (int i = 0; i < 5; ++i) scene::draw(Shape::Cube, scene::then(trs({-0.6f + 0.3f * float(i), 0, 0.75f}, {0, 0, 0}, {0.28f, 0.06f, 1.5f}), h), i % 2 ? kWoodC : kWoodDarkC);
        bool hot = p.drag.kind >= 0 && p.drag.kind < 2 && Vector3Distance(p.rug.x, hatch) > 1.6f && GetRayCollisionSphere(ray, {hatch.x, 0.1f, hatch.z}, 0.9f).hit;
        for (int k = 0; k < 5; ++k) { // la stella
            float a = float(k) * 72 * DEG2RAD;
            scene::draw(Shape::Cube, scene::then(trs({std::sin(a) * 0.18f, 0.05f, 0.75f - std::cos(a) * 0.18f}, {0, -float(k) * 72, 0}, {0.08f, 0.04f, 0.36f}), h), kIron, hot ? 0.8f : 0, hot ? 0.8f : 0.3f);
        }
        scene::draw(Shape::Cylinder, scene::then(trs({0.45f, 0.04f, 1.25f}, {0, 0, 0}, {0.16f, 0.04f, 0.16f}), h), kGold, hot ? 0.6f : 0.1f);
    }
    // il tappeto, che ondeggia mentre si trascina
    float wave = Vector3Length(p.rug.v) * 0.03f;
    scene::shadow({p.rug.x.x, 0, p.rug.x.z}, 1.6f, 0.25f);
    for (int i = 0; i < 8; ++i) {
        float u = -1.4f + 0.4f * float(i);
        float lift = 0.03f + wave * std::sin(p.t * 9 + float(i)) * 0.5f + (p.rug_grab ? 0.05f : 0);
        scene::draw(Shape::Cube, trs({p.rug.x.x + u, lift, p.rug.x.z}, {0, 0, 0}, {0.41f, 0.04f, 2.0f}), i % 2 ? kRug : Color{170, 60, 50, 255}, 0, 0.1f);
    }
    scene::draw(Shape::Cube, trs({p.rug.x.x, 0.06f + wave * 0.2f, p.rug.x.z}, {0, 0, 0}, {2.6f, 0.02f, 0.3f}), kGold, 0.1f);
    // i mobili dell'aula studio
    scene::draw(Shape::Cube, trs({-3.5f, 0.8f, -2.6f}, {0, 0, 0}, {2.4f, 0.1f, 1.2f}), kWoodC);
    for (float x : {-4.5f, -2.5f})
        for (float z : {-3.0f, -2.2f}) scene::draw(Shape::Cube, trs({x, 0.4f, z}, {0, 0, 0}, {0.1f, 0.8f, 0.1f}), kWoodDarkC);
    scene::draw(Shape::Cube, trs({3.6f, 1.6f, -3.9f}, {0, 0, 0}, {2.2f, 3.2f, 0.7f}), kWoodDarkC);
    for (int s = 0; s < 4; ++s)
        for (int b = 0; b < 7; ++b)
            scene::draw(Shape::Cube, trs({2.7f + float(b) * 0.28f, 0.45f + float(s) * 0.75f, -3.6f}, {0, 0, float((b * 7) % 9) - 4}, {0.22f, 0.55f, 0.4f}),
                        b % 3 == 0 ? Color{140, 40, 40, 255} : b % 3 == 1 ? Color{50, 80, 140, 255} : Color{60, 110, 70, 255});
}

// La fontana: si trascinano le coins nell'acqua
void test_fountain(const Camera3D& cam, Rectangle view, float dt, bool draw, bool input) {
    Preview& p = pv();
    Vector3 c{0, 0, -0.8f};
    Ray ray = scene::mouse_ray(cam, view);
    (void)input;
    if (!draw) {
        update_drag(cam, view, dt, [&](int kind, const Ray& r) {
            if (kind != 2 || !GetRayCollisionSphere(r, {c.x, 0.8f, c.z}, 1.7f).hit) return false;
            p.coins_in++;
            p.fx.dust({c.x + 0.4f, 0.9f, c.z + 0.3f}, 10, Color{160, 210, 240, 255});
            PlaySound(app->snd.coin);
            static const char* outcomes[] = {"Plin. Niente.", "Dal fondo affiora un sacchetto.", "L'acqua brilla: mezzo cuore torna.",
                                             "Il desiderio è esaudito: un token per una pausa."};
            say(outcomes[GetRandomValue(0, 3)], c);
            return true;
        });
        return;
    }
    room_shell(Color{120, 130, 110, 255}, Color{110, 120, 100, 255}, Color{90, 100, 96, 255}, p.t);
    bool hot = p.drag.kind == 2 && GetRayCollisionSphere(ray, {c.x, 0.8f, c.z}, 1.7f).hit;
    scene::shadow(c, 2.0f, 0.4f);
    Color stone{176, 168, 160, 255};
    scene::draw(Shape::Cylinder, trs(c, {0, 0, 0}, {3.5f, 0.75f, 3.5f}), stone, 0, hot ? 0.6f : 0.12f);
    scene::draw(Shape::Cylinder, trs({c.x, 0.75f, c.z}, {0, 0, 0}, {3.0f, 0.03f, 3.0f}), Color{50, 110, 160, 255}, 0.3f + 0.08f * std::sin(p.t * 3), 0.7f);
    for (int i = 0; i < p.coins_in + 5; ++i) {
        float a = float(i) * 2.3f, r = 0.4f + float(i % 4) * 0.25f;
        scene::draw(Shape::Cylinder, trs({c.x + std::cos(a) * r, 0.77f, c.z + std::sin(a) * r}, {float(i * 11 % 20), 0, 0}, {0.18f, 0.02f, 0.18f}), kGold, 0.3f);
    }
    scene::draw(Shape::Cylinder, trs({c.x, 0.6f, c.z}, {0, 0, 0}, {0.4f, 1.4f, 0.4f}), stone);
    scene::draw(Shape::Sphere, trs({c.x, 2.1f, c.z}, {0, 0, 0}, {1.1f, 0.4f, 1.1f}), stone);
    for (int k = 0; k < 8; ++k) { // gli zampilli
        float a = float(k) * 0.785f, q = std::fmod(p.t * 1.2f + float(k) * 0.13f, 1.f);
        Vector3 at{c.x + std::cos(a) * (0.3f + q * 0.9f), 2.2f + q * 0.6f - q * q * 1.9f, c.z + std::sin(a) * (0.3f + q * 0.9f)};
        scene::draw(Shape::Sphere, trs(at, {0, 0, 0}, {0.09f, 0.09f, 0.09f}), Color{170, 220, 250, 200}, 0.6f, 0);
    }
}

// La vignettatura: i bordi della vista più scuri, come una luce che cala
void vignette(Rectangle view) {
    static Texture2D tex{};
    if (!tex.id) {
        Image img = GenImageGradientRadial(256, 256, 0.35f, Color{0, 0, 0, 0}, Color{0, 0, 0, 255});
        tex = LoadTextureFromImage(img);
        UnloadImage(img);
        SetTextureFilter(tex, TEXTURE_FILTER_BILINEAR);
    }
    BeginScissorMode(int(view.x), int(view.y), int(view.width), int(view.height));
    DrawTexturePro(tex, {0, 0, 256, 256}, {view.x - view.width * 0.15f, view.y - view.height * 0.15f, view.width * 1.3f, view.height * 1.3f}, {0, 0}, 0,
                   Fade(WHITE, 0.75f));
    EndScissorMode();
}

// Il fumetto dell'esito, sopra l'oggetto, per qualche secondo
void draw_bubble(const Camera3D& cam, Rectangle view) {
    Preview& p = pv();
    float age = p.t - p.bubble_t;
    if (p.bubble.empty() || age > 3.5f) return;
    Vector2 s = scene::to_screen(Vector3Add(p.bubble_at, {0, 2.2f, 0}), cam, view);
    float a = std::min(1.f, age * 5) * std::min(1.f, (3.5f - age) * 2);
    float w = ui::measure(p.bubble, 18, true).x + 32;
    Rectangle b{s.x - w / 2, s.y - 40 - (1 - std::min(1.f, age * 5)) * 10, w, 40};
    DrawRectangleRounded(b, 0.4f, 8, Fade(Color{250, 244, 230, 255}, a));
    ui::triangle({s.x - 8, b.y + b.height - 1}, {s.x + 8, b.y + b.height - 1}, {s.x, b.y + b.height + 10}, Fade(Color{250, 244, 230, 255}, a));
    ui::text_center(p.bubble, s.x, b.y + 10, 18, Fade(Color{40, 30, 30, 255}, a), true);
}

// ---------------------------------------------------------------- la mappa 2.5D e la porta

Vector3 node_world(const Node& n) { return {-5.0f + float(n.layer) * 1.1f, 0.3f, -2.4f + n.lane * 1.25f}; }

void draw_map_board(const Camera3D& cam, Rectangle view, float dt, bool draw, bool input) {
    Preview& p = pv();
    Ray ray = scene::mouse_ray(cam, view);
    Vector3 mv = mouse_vel_world(ray);
    if (!draw) {
        for (size_t i = 0; i < p.map.size() && i < 32; ++i) {
            p.nodes[i].pos = node_world(p.map[i]);
            p.nodes[i].pos.y = 0.75f;
            p.nodes[i].radius = 0.42f;
            p.nodes[i].update(ray, mv, dt, input && p.door_phase == 0);
            if (input && p.door_phase == 0 && p.nodes[i].hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
                p.door_node = int(i);
                p.door_phase = 1, p.door_t = 0;
                Vector2 s = scene::to_screen(p.nodes[i].pos, cam, view);
                p.door_from = {s.x - 30, s.y - 30, 60, 60};
                PlaySound(app->snd.click);
            }
        }
        return;
    }
    // il tavolo e la pergamena
    scene::draw(Shape::Cube, trs({0, -0.3f, 0}, {0, 0, 0}, {14, 0.5f, 9}), kWoodDarkC, 0, 0.05f);
    scene::draw(Shape::Cube, trs({0, 0.0f, -0.4f}, {0, 0, 0}, {12.4f, 0.06f, 6.6f}), Color{214, 196, 160, 255}, 0.05f, 0.05f);
    for (float x : {-6.2f, 6.2f}) scene::draw(Shape::Cylinder, trs({x, 0.12f, -0.4f}, {90, 0, 0}, {0.36f, 6.8f, 0.36f}), Color{190, 170, 130, 255});
    // i sentieri a inchiostro, a trattini
    for (const auto& n : p.map)
        for (int k : n.next) {
            Vector3 a = node_world(n), b = node_world(p.map[size_t(k)]);
            for (int s = 0; s < 6; ++s) {
                float q = (float(s) + 0.5f) / 6;
                Vector3 at = Vector3Lerp(a, b, q);
                float ang = std::atan2(b.x - a.x, b.z - a.z) * RAD2DEG;
                scene::draw(Shape::Cube, trs({at.x, 0.045f, at.z}, {0, ang, 0}, {0.05f, 0.01f, 0.14f}), Color{70, 50, 40, 255});
            }
        }
    // le pedine: un medaglione in piedi su una base, con il simbolo del nodo
    for (size_t i = 0; i < p.map.size() && i < 32; ++i) {
        const Node& n = p.map[i];
        std::string key = "n:" + std::to_string(int(n.type)) + (n.size == RoomSize::Big ? "big" : "");
        Texture2D face = scene::bake(192, key, face_node);
        Vector3 at = node_world(n);
        const scene::Prop& pr = p.nodes[i];
        float scale = n.type == NodeType::Boss ? 1.35f : 1.0f;
        scene::shadow({at.x, 0, at.z}, 0.38f * scale, 0.5f);
        scene::draw(Shape::Cylinder, trs({at.x, 0.03f, at.z}, {0, 0, 0}, {0.6f * scale, 0.1f, 0.6f * scale}), kStoneDark);
        Matrix m = MatrixMultiply(pr.wobble(), MatrixTranslate(at.x, 0.62f * scale, at.z));
        Matrix stand = MatrixMultiply(MatrixRotateX(-25 * DEG2RAD), m);
        Color rim = pr.hover ? kGold : Color{150, 120, 80, 255};
        scene::draw(Shape::Cylinder, scene::then(trs({0, 0, -0.04f}, {90, 0, 0}, {0.86f * scale, 0.08f, 0.86f * scale}), stand), rim, pr.glow.x * 0.4f, 0.3f);
        scene::draw_textured(face, scene::then(trs({0, 0, 0.045f}, {0, 0, 180}, {0.78f * scale, 1, 0.78f * scale}), stand), WHITE, 0.5f + pr.glow.x * 0.3f);
        scene::draw(Shape::Cylinder, trs({at.x, 0.1f, at.z - 0.05f}, {-25, 0, 0}, {0.08f, 0.45f * scale, 0.08f}), kStoneDark);
    }
    // la pedina del giocatore, sul nodo di partenza
    Vector3 me = node_world(p.map[0]);
    float hop = std::fabs(std::sin(p.t * 2.5f)) * 0.15f;
    scene::draw(Shape::Cone, trs({me.x - 0.55f, 0.05f + hop, me.z + 0.35f}, {0, 0, 0}, {0.36f, 0.6f, 0.36f}), Color{200, 60, 60, 255}, 0.1f, 0.3f);
    scene::draw(Shape::Sphere, trs({me.x - 0.55f, 0.72f + hop, me.z + 0.35f}, {0, 0, 0}, {0.26f, 0.26f, 0.26f}), Color{200, 60, 60, 255}, 0.1f, 0.3f);
}

// La scena della porta nella finestra: un muro, la porta con il simbolo, una lampada
void draw_door_scene(Texture2D sym, float angle, float t) {
    scene::draw(Shape::Cube, trs({0, -0.1f, 1.5f}, {0, 0, 0}, {10, 0.2f, 6}), Color{80, 72, 70, 255});
    scene::draw(Shape::Cube, trs({-3.2f, 2.0f, -0.1f}, {0, 0, 0}, {4.0f, 4.2f, 0.4f}), Color{110, 100, 104, 255});
    scene::draw(Shape::Cube, trs({3.2f, 2.0f, -0.1f}, {0, 0, 0}, {4.0f, 4.2f, 0.4f}), Color{110, 100, 104, 255});
    scene::draw(Shape::Cube, trs({0, 3.75f, -0.1f}, {0, 0, 0}, {2.4f, 0.9f, 0.4f}), Color{110, 100, 104, 255});
    for (int i = 0; i < 6; ++i) // i mattoni in rilievo
        scene::draw(Shape::Cube, trs({-4.6f + float(i % 3) * 0.9f + (i > 2 ? 6.4f : 0), 0.6f + float(i % 2) * 1.6f, 0.12f}, {0, 0, 0}, {0.8f, 0.36f, 0.06f}), Color{96, 86, 90, 255});
    model_door({0, 0, 0}, angle, &sym, kWoodC);
    for (float x : {-1.6f, 1.6f}) { // due lanterne
        scene::draw(Shape::Cube, trs({x, 2.6f, 0.25f}, {0, 0, 0}, {0.26f, 0.4f, 0.26f}), kIron);
        float f = 0.9f + 0.1f * std::sin(t * 11 + x);
        scene::draw(Shape::Sphere, trs({x, 2.6f, 0.38f}, {0, 0, 0}, {0.2f * f, 0.26f * f, 0.2f * f}), Color{255, 190, 90, 255}, 3, 0);
    }
}

} // namespace

void preview_demo(int test, int state) {
    reset_test(Test(std::clamp(test, 0, 4)));
    Preview& p = pv();
    if (state == 1 && p.test == Test::Map) p.door_node = 3, p.door_phase = 2, p.door_from = {700, 400, 60, 60};
    if (state == 2 && p.test == Test::Map) p.door_node = 3, p.door_phase = 4, p.door_t = 2;
    if (state == 1 && p.test == Test::Treasure) {
        p.statue_broken = true;
        p.fx.explosion({0, 1.4f, -2.6f}, 1.3f);
        for (int i = 0; i < 20; ++i) p.fx.update(1 / 60.f);
    }
    if (state == 1 && p.test == Test::Rug) p.rug.x = p.rug_target = {-2.4f, 0, 1.6f}, p.hatch_state = 1, p.hatch_angle.x = -110;
    if (state == 1 && p.test == Test::Lock) p.lock_state = 3, p.door_angle.x = -100, p.lock_fall.x = {1.2f, 0.18f, -1.8f};
    if (state == 2) { // una bomba in mano, a mezz'aria
        p.drag.kind = 1;
        p.drag.pos.x = {1.5f, 1.6f, 0.5f};
        p.drag.pos.v = {3, 0, 1};
    }
}

// ---------------------------------------------------------------- la pagina

void draw_preview(double now) {
    (void)now;
    Preview& p = pv();
    float W = app_width(), H = float(GetScreenHeight());
    float dt = std::min(GetFrameTime(), 1 / 30.f);
    p.t += dt;
    if (p.map.empty()) reset_test(Test::Map);
    draw_title("TEST NEW FEATURE", "le stanze 2.5D, in anteprima");
    if (btn({W - 220, 30, 190, 50}, "< DEBUG", true, col::panel_hi, 20) || (back_pressed() && p.door_phase == 0)) {
        go(Screen::Debug);
        return;
    }
    // L'elenco delle prove
    struct Entry { Test t; const char* name; const char* hint; };
    static const Entry entries[] = {
        {Test::Map, "Mappa e porta", "Passa sulle pedine: oscillano e si alzano. Cliccane una: esce la porta; cliccala per entrare, poi ESCI."},
        {Test::Treasure, "Il tesoro", "Gli item sui piedistalli reagiscono al mouse; cliccane uno per prenderlo. Trascina la bomba sul drago."},
        {Test::Lock, "Porta chiusa", "Trascina la chiave sul lucchetto: gira, scatta, il lucchetto cade e la porta si apre."},
        {Test::Rug, "Enigma: il tappeto", "Trascina via il tappeto. Sotto c'è una botola: una chiave la apre, una bomba la fa saltare."},
        {Test::Fountain, "La fontana", "Trascina le coins nella fontana."},
    };
    float lx = 24, ly = 120;
    for (const auto& e : entries) {
        bool on = p.test == e.t;
        if (btn({lx, ly, 300, 48}, e.name, true, on ? col::gold : col::panel_hi, 18)) reset_test(e.t);
        ly += 58;
    }
    for (const auto& e : entries)
        if (e.t == p.test) ui::text_wrapped(e.hint, lx, ly + 10, 300, 16, col::dim, 6);
    if (btn({lx, H - 70, 300, 46}, "RICOMINCIA LA PROVA", true, col::panel_hi, 16)) reset_test(p.test);

    // La vista
    Rectangle view{344, 110, W - 364, H - 130};
    int vw = int(view.width), vh = int(view.height);
    if (p.rt_w != vw || p.rt_h != vh) {
        if (p.rt_w) UnloadRenderTexture(p.rt);
        p.rt = LoadRenderTexture(vw, vh);
        SetTextureFilter(p.rt.texture, TEXTURE_FILTER_BILINEAR);
        p.rt_w = vw, p.rt_h = vh;
    }
    bool inside = CheckCollisionPointRec(GetMousePosition(), view);
    p.shake.step(0, dt, 60, 6);
    p.fx.update(dt);

    Camera3D cam = shaken(overview_cam());
    scene::Light light = warm_light(p.t);

    if (p.test == Test::Map) {
        // La mappa, la finestra della porta, l'ingresso e l'uscita. Fasi: 0 la mappa, 1 la finestra esce dall'icona,
        // 2 aspetta il clic sulla porta, 3 la porta si apre e la camera la attraversa, 4 nella stanza, 5 si esce dalla
        // stanza (la camera torna alla soglia), 6 dall'altra parte: si torna indietro, la porta si chiude, la finestra rientra
        p.door_t += dt;
        Texture2D sym{};
        if (p.door_node >= 0) {
            const Node& n = p.map[size_t(p.door_node)];
            sym = scene::bake(192, "n:" + std::to_string(int(n.type)) + (n.size == RoomSize::Big ? "big" : ""), face_node);
        }
        Camera3D map_cam = cam;
        map_cam.position = {0, 10.4f, 7.6f};
        map_cam.target = {0, 0, -0.3f};
        if (p.door_phase == 0) draw_map_board(map_cam, view, dt, false, inside && p.drag.kind < 0);
        auto lerp_rect = [](Rectangle a, Rectangle b, float q) {
            return Rectangle{a.x + (b.x - a.x) * q, a.y + (b.y - a.y) * q, a.width + (b.width - a.width) * q, a.height + (b.height - a.height) * q};
        };
        auto ease = [](float x) { return scene::ease_in_out(std::clamp(x, 0.f, 1.f)); };
        Rectangle full = view;
        Rectangle win{full.x + full.width * 0.25f, full.y + full.height * 0.12f, full.width * 0.5f, full.height * 0.76f};
        // Dove sta la finestra, quanto è aperta la porta, quanto si è avanzati oltre la soglia
        Rectangle box = win;
        float angle = 0, through = 0, flash = 0;
        switch (p.door_phase) {
        case 1:
            box = lerp_rect(p.door_from, win, scene::ease_out_back(p.door_t / 0.35f));
            if (p.door_t > 0.35f) p.door_phase = 2, p.door_t = 0;
            break;
        case 3:
            angle = -105 * ease(p.door_t / 0.55f);
            through = ease((p.door_t - 0.45f) / 0.75f);
            box = lerp_rect(win, full, ease(p.door_t / 0.9f));
            flash = std::clamp((p.door_t - 0.95f) / 0.3f, 0.f, 1.f);
            if (p.door_t > 1.25f) p.door_phase = 4, p.door_t = 0;
            break;
        case 6:
            through = 1 - ease(p.door_t / 0.8f);
            angle = -105 * (1 - ease((p.door_t - 0.7f) / 0.6f));
            box = p.door_t < 1.5f ? lerp_rect(win, full, 1 - ease((p.door_t - 0.9f) / 0.6f)) : lerp_rect(win, p.door_from, ease((p.door_t - 1.5f) / 0.3f));
            flash = 1 - std::min(1.f, p.door_t / 0.3f);
            if (p.door_t > 1.8f) p.door_phase = 0, p.door_node = -1;
            break;
        default: break;
        }
        Camera3D door_cam{};
        door_cam.up = {0, 1, 0};
        door_cam.fovy = 50;
        door_cam.projection = CAMERA_PERSPECTIVE;
        door_cam.position = {0, 1.7f, 6.5f - through * 8.0f};
        door_cam.target = {0, 1.6f - through * 0.1f, -3.0f};
        Ray dray = scene::mouse_ray(door_cam, box);
        bool door_hover = p.door_phase == 2 && GetRayCollisionBox(dray, {{-1.0f, 0, -0.2f}, {1.0f, 3.0f, 0.3f}}).hit;
        if (p.door_phase == 2 && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            if (door_hover) p.door_phase = 3, p.door_t = 0, PlaySound(app->snd.click);
            else if (!CheckCollisionPointRec(GetMousePosition(), box)) p.door_phase = 0, p.door_node = -1; // fuori: si chiude
        }
        if (p.door_phase == 2 && back_pressed()) p.door_phase = 0, p.door_node = -1;
        // Nella stanza: la camera scende dalla soglia, all'altezza degli occhi, alla sua posizione; uscendo risale
        if (p.door_phase == 4 || p.door_phase == 5) {
            float rise = p.door_phase == 4 ? ease(p.door_t / 0.8f) : 1 - ease(p.door_t / 0.7f);
            Camera3D rc = cam;
            rc.position = Vector3Lerp({0, 1.7f, 7.0f}, cam.position, rise);
            rc.target = Vector3Lerp({0, 1.6f, -2.0f}, cam.target, rise);
            bool ready = p.door_phase == 4 && p.door_t > 0.8f;
            test_treasure(rc, view, dt, false, inside && ready);
            BeginTextureMode(p.rt);
            ClearBackground(Color{12, 10, 12, 255});
            scene::begin(rc, light);
            test_treasure(rc, view, dt, true, false);
            p.fx.draw();
            draw_drag(p.t);
            scene::end();
            EndTextureMode();
            DrawTexturePro(p.rt.texture, {0, 0, float(vw), -float(vh)}, view, {0, 0}, 0, WHITE);
        vignette(view);
            float fade = p.door_phase == 4 ? 1 - std::min(1.f, p.door_t / 0.35f) : std::clamp((p.door_t - 0.45f) / 0.25f, 0.f, 1.f);
            DrawRectangleRec(view, Fade(Color{255, 225, 170, 255}, fade));
            if (ready) {
                draw_drag_bar(view, rc);
                draw_bubble(rc, view);
                Rectangle out{view.x + view.width / 2 - 110, view.y + view.height - 64, 220, 50}; // la porta alle spalle
                if (btn(out, "ESCI", true, col::panel_hi, 18) || back_pressed()) p.door_phase = 5, p.door_t = 0;
            }
            if (p.door_phase == 5 && p.door_t > 0.7f) p.door_phase = 6, p.door_t = 0;
            return;
        }
        // La mappa
        BeginTextureMode(p.rt);
        ClearBackground(Color{18, 14, 14, 255});
        scene::Light ml = light;
        ml.fill_pos = {4, 4, 3};
        ml.fill = Color{140, 160, 220, 255};
        ml.fog_density = 0.01f;
        scene::begin(map_cam, ml);
        draw_map_board(map_cam, view, dt, true, false);
        scene::end();
        EndTextureMode();
        DrawTexturePro(p.rt.texture, {0, 0, float(vw), -float(vh)}, view, {0, 0}, 0, WHITE);
        vignette(view);
        const char* names[] = {"Stanza nemico", "Break room", "Boss", "Shop", "Tesoro", "Evento", "Sala giochi", "Diavolo", "Bedroom"};
        for (size_t i = 0; i < p.map.size() && i < 32; ++i)
            if (p.nodes[i].hover && p.door_phase == 0) {
                Vector2 s = scene::to_screen(Vector3Add(p.nodes[i].pos, {0, 0.7f, 0}), map_cam, view);
                ui::text_center(names[int(p.map[i].type)], s.x, s.y - 24, 18, col::text, true);
            }
        // La finestra della porta, sopra la mappa
        if (p.door_phase != 0) {
            DrawRectangleRec(view, Fade(BLACK, 0.45f));
            static RenderTexture2D door_rt{};
            static int dw = 0, dh = 0;
            int bw = std::max(8, int(box.width)), bh = std::max(8, int(box.height));
            if (dw != bw || dh != bh) {
                if (dw) UnloadRenderTexture(door_rt);
                door_rt = LoadRenderTexture(bw, bh);
                dw = bw, dh = bh;
            }
            BeginTextureMode(door_rt);
            ClearBackground(Color{30, 24, 26, 255});
            scene::Light dl = light;
            dl.fill_pos = {0, 2.6f, 2.0f};
            dl.fill = Color{255, 180, 100, 255};
            dl.fog_density = 0.02f;
            scene::begin(door_cam, dl);
            draw_door_scene(sym, angle, p.t);
            scene::end();
            EndTextureMode();
            Rectangle frame{box.x - 6, box.y - 6, box.width + 12, box.height + 12};
            DrawRectangleRounded(frame, 0.04f, 8, Color{60, 44, 34, 255});
            DrawTexturePro(door_rt.texture, {0, 0, float(bw), -float(bh)}, box, {0, 0}, 0, WHITE);
            vignette(box);
            DrawRectangleRoundedLinesEx(frame, 0.04f, 8, 3, door_hover ? col::gold : Color{150, 110, 70, 255});
            if (p.door_phase == 2) ui::text_center(door_hover ? "Entra" : "Clicca la porta", box.x + box.width / 2, box.y + box.height - 36, 18, col::text, true);
            if (flash > 0) DrawRectangleRec(box, Fade(Color{255, 225, 170, 255}, flash));
        }
        return;
    }

    // Le altre prove: una stanza sola
    auto room = [&](void (*fn)(const Camera3D&, Rectangle, float, bool, bool)) {
        fn(cam, view, dt, false, inside);
        BeginTextureMode(p.rt);
        ClearBackground(Color{12, 10, 12, 255});
        scene::begin(cam, light);
        fn(cam, view, dt, true, false);
        p.fx.draw();
        draw_drag(p.t);
        scene::end();
        EndTextureMode();
        DrawTexturePro(p.rt.texture, {0, 0, float(vw), -float(vh)}, view, {0, 0}, 0, WHITE);
        vignette(view);
        draw_drag_bar(view, cam);
        draw_bubble(cam, view);
    };
    switch (p.test) {
    case Test::Treasure: room(test_treasure); break;
    case Test::Lock: room(test_lock); break;
    case Test::Rug: room(test_rug); break;
    case Test::Fountain: room(test_fountain); break;
    default: break;
    }
    // Nome dell'oggetto sotto il mouse, e il fumetto dell'esito
    if (p.test == Test::Treasure)
        for (int i = 0; i < 3; ++i)
            if (p.items[i].hover && p.taken < 0) {
                static const char* ids[3] = {"zaino", "piuma", "d6"};
                Vector2 s = scene::to_screen(Vector3Add(p.items[i].pos, {0, 0.9f, 0}), cam, view);
                const ItemDef* d = item_def(ids[i]);
                ui::text_center(d ? d->name : ids[i], s.x, s.y - 30, 20, col::text, true);
                if (d) ui::text_center(d->desc, s.x, s.y - 6, 14, col::dim);
            }
}

} // namespace sapp
