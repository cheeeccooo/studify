// La mappa del piano tra una stanza e l'altra, e i nodi che non sono stanze: break room, shop, tesoro.
#include <algorithm>
#include <cmath>

#include "ui/app_state.hpp"

namespace sapp {

namespace {

struct NodeLook {
    Color color;
    std::string label; // tipo di stanza, sotto il nodo (solo se rivelato)
    std::string title;
    std::string info;
    bool hardcore = false; // hardcore e rivelato
    int eyes = 0;          // occhi del teschio se il tipo è rivelato: 0 vuoti, 1 libri, 2 orologi, 3 cuori
    bool enigmista = false; // il boss dell'ultimo piano: l'Enigmista
};

// La Mappa, o un evento sul piano corrente, rivela tipo e hardcore delle stanze
bool floor_revealed() {
    const Run& r = app->game.run;
    return r.has("mappa") || r.revealed_floor == r.floor;
}

NodeLook look(const Node& n) {
    bool known = floor_revealed();
    NodeLook l;
    switch (n.type) {
    case NodeType::Boss:
        l = {col::purple, "", "Boss del piano", "Prova d'esame  ·  token e ricompense grandi"};
        if (app->game.run.read_exercises || app->game.run.theory_only) l.info = "Token e ricompense grandi";
        if (enigmista_floor(app->game.run)) {
            l.color = col::green; // l'Enigmista è verde
            l.title = "L'Enigmista";
            l.info = "Il boss di fine run: prova d'esame  ·  token e ricompense grandi";
            l.enigmista = true;
        }
        break;
    case NodeType::Break: return {col::blue, "", "Break room", "Qui si spendono i token: 10 minuti ciascuno"};
    case NodeType::Shop: return {col::gold, "", "Shop", "Item, pickup e contenitori in cambio di coins"};
    case NodeType::Treasure: return {col::green, "", "Tesoro", "Scegli un item tra tre"};
    case NodeType::Event: return {Color{60, 170, 170, 255}, "", "Evento", "Una scena e qualche scelta: chiavi e bombe tornano utili"};
    case NodeType::Gamble: return {Color{200, 110, 60, 255}, "", "Sala giochi", "Slot machine e mendicanti"};
    case NodeType::Devil: return {Color{120, 20, 24, 255}, "", "Diavolo", "Item che non trovi altrove, in cambio di token o cuori"};
    case NodeType::Enemy: {
        bool big = n.size == RoomSize::Big;
        l = {big ? col::orange : col::red, "", big ? "Stanza grande" : "Stanza nemico",
             big ? "Obiettivo doppio  ·  premio: una cassa e un token in più" : "Studio vero: token in base ai minuti"};
        break;
    }
    }
    if (!known) {
        if (n.type == NodeType::Enemy) l.info += "  ·  teoria o esercizi?";
        if (l.enigmista) l.info = "Simulazione d'esame su quello che hai fatto  ·  a tempo, allo scadere si consegna";
        return l;
    }
    switch (predict_kind(app->game, n)) {
    case RoomKind::Theory: l.label = "teoria", l.info += "  ·  teoria", l.eyes = 1; break;
    case RoomKind::Exercises: l.label = "a tempo", l.info += "  ·  esercizi a tempo", l.eyes = 2; break;
    case RoomKind::Lives: l.label = "a vite", l.info += "  ·  esercizi a vite", l.eyes = 3; break;
    case RoomKind::Reading: l.label = "da leggere", l.info += "  ·  esercizi da leggere", l.eyes = 1; break;
    }
    l.hardcore = n.hardcore;
    if (l.enigmista) { // simulazione d'esame: per forza a tempo, l'etichetta non serve
        l.label.clear();
        l.eyes = 0;
        l.info = "Simulazione d'esame su quello che hai fatto  ·  a tempo, allo scadere si consegna";
    }
    if (n.hardcore) l.info += "  ·  HARDCORE";
    return l;
}


// Occhio del teschio: vuoto, oppure un libro, un orologio o un cuore (il tipo di stanza rivelato)
void draw_eye(Vector2 e, float r, int kind, Color hole, bool dim) {
    Color paper = dim ? Color{150, 150, 150, 255} : Color{250, 246, 235, 255};
    switch (kind) {
    case 1: { // libro aperto: due pagine inclinate con la copertina sotto
        Color cover = dim ? Color{70, 80, 100, 255} : Color{40, 110, 210, 255};
        float w = r * 0.85f, h = r * 1.1f;
        DrawCircleV(e, r * 1.3f, Color{28, 20, 22, 255}); // orbita scura, se no le pagine spariscono sull'osso
        DrawRectangleRec({e.x - w - r * 0.12f, e.y - h * 0.45f, 2 * w + r * 0.24f, h + r * 0.15f}, cover);
        ui::triangle({e.x, e.y - h * 0.35f}, {e.x - w, e.y - h * 0.55f}, {e.x - w, e.y + h * 0.45f}, paper);
        ui::triangle({e.x, e.y - h * 0.35f}, {e.x - w, e.y + h * 0.45f}, {e.x, e.y + h * 0.6f}, paper);
        ui::triangle({e.x, e.y - h * 0.35f}, {e.x + w, e.y - h * 0.55f}, {e.x + w, e.y + h * 0.45f}, paper);
        ui::triangle({e.x, e.y - h * 0.35f}, {e.x + w, e.y + h * 0.45f}, {e.x, e.y + h * 0.6f}, paper);
        DrawLineEx({e.x, e.y - h * 0.35f}, {e.x, e.y + h * 0.6f}, 1, cover);
        break;
    }
    case 2: { // orologio
        Color ink{28, 20, 22, 255};
        DrawCircleV(e, r * 1.25f, ink);
        DrawCircleV(e, r, paper);
        DrawLineEx(e, {e.x, e.y - r * 0.75f}, 1.4f, ink);
        DrawLineEx(e, {e.x + r * 0.55f, e.y + r * 0.1f}, 1.4f, ink);
        break;
    }
    case 3: { // cuore
        Color red = dim ? Color{110, 60, 60, 255} : Color{230, 40, 60, 255};
        float h = r * 0.55f;
        DrawCircleV({e.x - h, e.y - h * 0.5f}, h * 1.05f, red);
        DrawCircleV({e.x + h, e.y - h * 0.5f}, h * 1.05f, red);
        DrawTriangle({e.x - h * 2.0f, e.y - h * 0.2f}, {e.x, e.y + r * 1.25f}, {e.x + h * 2.0f, e.y - h * 0.2f}, red);
        DrawTriangle({e.x - h * 2.0f, e.y - h * 0.2f}, {e.x + h * 2.0f, e.y - h * 0.2f}, {e.x, e.y + r * 1.25f}, red);
        break;
    }
    default: DrawCircleV(e, r, hole);
    }
}

} // namespace

void draw_room_symbol(RoomKind kind, Vector2 c, float r) { draw_eye(c, r, kind == RoomKind::Reading ? 1 : int(kind) + 1, Color{28, 20, 22, 255}, false); }

// L'Enigmista: un giullare con la maschera, il cappello a due punte con i sonagli e un punto di domanda sulla fronte
void draw_enigmista(Vector2 p, float s, bool dim) {
    Color dark = dim ? Color{60, 55, 70, 255} : Color{46, 26, 74, 255}, violet = dim ? Color{90, 70, 100, 255} : Color{150, 70, 200, 255};
    Color face = dim ? Color{150, 145, 140, 255} : Color{246, 238, 222, 255}, ink{28, 20, 22, 255};
    Color bell = dim ? Color{120, 110, 80, 255} : col::gold;
    // Il cappello a due punte, una scura e una viola, che si piegano verso l'esterno con il sonaglio in cima
    for (int side = -1; side <= 1; side += 2) {
        float d = float(side);
        Color c = side < 0 ? dark : violet;
        Vector2 in{p.x, p.y - s * 0.5f}, out{p.x + d * s * 0.72f, p.y - s * 0.32f};
        Vector2 mid{p.x + d * s * 0.62f, p.y - s * 1.0f}, tip{p.x + d * s * 1.08f, p.y - s * 0.86f};
        ui::triangle(in, out, mid, c);
        ui::triangle(mid, out, tip, c);
        DrawCircleV(tip, s * 0.16f, bell);
    }
    DrawCircleV({p.x, p.y + s * 0.12f}, s * 0.66f, face); // il viso
    DrawRectangleRounded({p.x - s * 0.74f, p.y - s * 0.5f, s * 1.48f, s * 0.22f}, 0.6f, 6, dark); // la fascia del cappello
    // Il punto di domanda tra le due punte
    float q = s * 0.8f;
    ui::text_center("?", p.x, p.y - s * 1.32f, q, bell, true);
    // La maschera: una fascia scura sugli occhi, con due fessure
    DrawRectangleRounded({p.x - s * 0.62f, p.y - s * 0.12f, s * 1.24f, s * 0.32f}, 0.8f, 8, ink);
    DrawEllipse(int(p.x - s * 0.28f), int(p.y + s * 0.04f), s * 0.14f, s * 0.07f, face);
    DrawEllipse(int(p.x + s * 0.28f), int(p.y + s * 0.04f), s * 0.14f, s * 0.07f, face);
    // Il sorriso storto
    DrawLineEx({p.x - s * 0.3f, p.y + s * 0.42f}, {p.x + s * 0.05f, p.y + s * 0.5f}, std::max(1.5f, s * 0.08f), ink);
    DrawLineEx({p.x + s * 0.05f, p.y + s * 0.5f}, {p.x + s * 0.32f, p.y + s * 0.36f}, std::max(1.5f, s * 0.08f), ink);
}

// Il Demiurgo: l'occhio dell'architetto in un triangolo d'oro, con i raggi
void draw_demiurgo(Vector2 p, float s, bool dim) {
    Color gold = dim ? Color{120, 110, 80, 255} : col::gold, ink{28, 20, 22, 255};
    Color white = dim ? Color{160, 155, 150, 255} : Color{250, 246, 235, 255};
    float t = float(GetTime()) * 0.3f;
    for (int i = 0; i < 12; ++i) { // i raggi, che girano piano
        float a = t + float(i) * PI / 6;
        DrawLineEx({p.x + std::cos(a) * s * 0.78f, p.y + std::sin(a) * s * 0.78f},
                   {p.x + std::cos(a) * s * (i % 2 ? 0.98f : 1.1f), p.y + std::sin(a) * s * (i % 2 ? 0.98f : 1.1f)},
                   std::max(1.5f, s * 0.07f), Fade(gold, 0.8f));
    }
    Vector2 top{p.x, p.y - s * 0.82f}, l{p.x - s * 0.82f, p.y + s * 0.55f}, r{p.x + s * 0.82f, p.y + s * 0.55f};
    ui::triangle(top, l, r, gold);
    Vector2 top2{p.x, p.y - s * 0.6f}, l2{p.x - s * 0.64f, p.y + s * 0.44f}, r2{p.x + s * 0.64f, p.y + s * 0.44f};
    ui::triangle(top2, l2, r2, ink);
    // L'occhio
    Vector2 e{p.x, p.y + s * 0.1f};
    DrawEllipse(int(e.x), int(e.y), s * 0.36f, s * 0.2f, white);
    DrawCircleV(e, s * 0.13f, gold);
    DrawCircleV(e, s * 0.06f, ink);
}

namespace {

// Teschio centrato in p, largo circa 2*s. horns: con le corna (boss). eyes: vedi NodeLook
void draw_skull(Vector2 p, float s, Color bone, Color hole, bool horns, int eyes = 0, bool dim = false) {
    if (horns) {
        Color horn{120, 14, 28, 255};
        for (int side = -1; side <= 1; side += 2) { // corna ricurve verso l'alto, che escono dal cranio
            float d = float(side);
            Vector2 a1{p.x + d * s * 0.45f, p.y - s * 0.7f}, a2{p.x + d * s * 0.85f, p.y - s * 0.05f};
            Vector2 m1{p.x + d * s * 1.25f, p.y - s * 0.55f}, m2{p.x + d * s * 0.95f, p.y - s * 0.85f};
            Vector2 tip{p.x + d * s * 1.3f, p.y - s * 1.45f};
            ui::triangle(a1, a2, m1, horn);
            ui::triangle(a1, m1, m2, horn);
            ui::triangle(m2, m1, tip, horn);
        }
    }
    DrawCircleV({p.x, p.y - s * 0.15f}, s * 0.78f, bone);                                  // cranio
    DrawRectangleRounded({p.x - s * 0.45f, p.y + s * 0.25f, s * 0.9f, s * 0.55f}, 0.4f, 6, bone); // mandibola
    float er = eyes ? s * 0.27f : s * 0.21f; // occhi
    draw_eye({p.x - s * 0.33f, p.y - s * 0.12f}, er, eyes, hole, dim);
    draw_eye({p.x + s * 0.33f, p.y - s * 0.12f}, er, eyes, hole, dim);
    ui::triangle({p.x, p.y + s * 0.12f}, {p.x - s * 0.1f, p.y + s * 0.32f}, {p.x + s * 0.1f, p.y + s * 0.32f}, hole); // naso
    for (int i = -1; i <= 1; ++i) // denti
        DrawLineEx({p.x + float(i) * s * 0.2f, p.y + s * 0.52f}, {p.x + float(i) * s * 0.2f, p.y + s * 0.8f}, 1.6f, hole);
}

void draw_fire(Vector2 p, float s) {
    Color wood{120, 75, 40, 255};
    DrawLineEx({p.x - s * 0.7f, p.y + s * 0.75f}, {p.x + s * 0.7f, p.y + s * 0.35f}, s * 0.22f, wood);
    DrawLineEx({p.x - s * 0.7f, p.y + s * 0.35f}, {p.x + s * 0.7f, p.y + s * 0.75f}, s * 0.22f, wood);
    float flick = 0.08f * std::sin(float(GetTime()) * 9);
    auto flame = [&](float sc, Color c) {
        DrawCircleV({p.x, p.y + s * 0.15f}, s * 0.42f * sc, c);
        ui::triangle({p.x - s * 0.41f * sc, p.y + s * 0.08f}, {p.x + s * 0.41f * sc, p.y + s * 0.08f},
            {p.x + s * flick, p.y - s * (0.85f + flick) * sc}, c);
    };
    flame(1.f, Color{240, 110, 30, 255});
    flame(0.6f, Color{255, 210, 70, 255});
}

void draw_devil(Vector2 p, float s, Color face, Color ink) {
    ui::triangle({p.x - s * 0.62f, p.y - s * 0.35f}, {p.x - s * 0.25f, p.y - s * 0.6f}, {p.x - s * 0.75f, p.y - s * 1.05f}, ink);
    ui::triangle({p.x + s * 0.62f, p.y - s * 0.35f}, {p.x + s * 0.25f, p.y - s * 0.6f}, {p.x + s * 0.75f, p.y - s * 1.05f}, ink);
    DrawCircleV(p, s * 0.72f, face);
    // Occhi a fessura, inclinati verso il centro
    DrawLineEx({p.x - s * 0.42f, p.y - s * 0.28f}, {p.x - s * 0.12f, p.y - s * 0.12f}, s * 0.14f, ink);
    DrawLineEx({p.x + s * 0.42f, p.y - s * 0.28f}, {p.x + s * 0.12f, p.y - s * 0.12f}, s * 0.14f, ink);
    // Sorriso largo e pizzetto
    DrawRing({p.x, p.y + s * 0.02f}, s * 0.36f, s * 0.48f, 20, 160, 16, ink);
    ui::triangle({p.x - s * 0.13f, p.y + s * 0.62f}, {p.x + s * 0.13f, p.y + s * 0.62f}, {p.x, p.y + s * 0.98f}, ink);
}

void draw_chest(Vector2 p, float s, Color c, Color ink) {
    DrawRectangleRounded({p.x - s * 0.75f, p.y - s * 0.55f, s * 1.5f, s * 0.6f}, 0.6f, 6, ColorBrightness(c, -0.15f));
    DrawRectangleRec({p.x - s * 0.75f, p.y - s * 0.05f, s * 1.5f, s * 0.7f}, c);
    DrawRectangleLinesEx({p.x - s * 0.75f, p.y - s * 0.55f, s * 1.5f, s * 1.2f}, 2, ink);
    DrawLineEx({p.x - s * 0.75f, p.y - s * 0.05f}, {p.x + s * 0.75f, p.y - s * 0.05f}, 2, ink);
    DrawRectangleRec({p.x - s * 0.12f, p.y - s * 0.15f, s * 0.24f, s * 0.3f}, col::gold);
}

void draw_die(Vector2 p, float s, Color c, Color ink) {
    DrawRectangleRounded({p.x - s * 0.7f, p.y - s * 0.7f, s * 1.4f, s * 1.4f}, 0.3f, 6, c);
    float d = s * 0.38f, r = s * 0.14f;
    for (Vector2 o : {Vector2{-d, -d}, Vector2{d, d}, Vector2{0, 0}, Vector2{d, -d}, Vector2{-d, d}})
        DrawCircleV({p.x + o.x, p.y + o.y}, r, ink);
}

// Corona di spuntoni intorno al cerchio: la stanza è hardcore
void draw_spikes(Vector2 p, float rad, bool dim) {
    int n = 14;
    float t = float(GetTime()) * 0.4f;
    Color metal = dim ? Color{70, 60, 60, 255} : Color{200, 200, 210, 255};
    Color glow = dim ? Color{60, 20, 20, 255} : Color{230, 40, 40, 255};
    DrawCircleV(p, rad + 5, glow);
    for (int i = 0; i < n; ++i) {
        float a = t + float(i) * 2 * PI / float(n), w = PI / float(n) * 0.75f;
        Vector2 b1{p.x + std::cos(a - w) * (rad + 2), p.y + std::sin(a - w) * (rad + 2)};
        Vector2 b2{p.x + std::cos(a + w) * (rad + 2), p.y + std::sin(a + w) * (rad + 2)};
        Vector2 tip{p.x + std::cos(a) * (rad + 15), p.y + std::sin(a) * (rad + 15)};
        ui::triangle(b1, b2, tip, metal);
    }
}

void draw_node_icon(const Node& n, const NodeLook& l, Vector2 p, float rad, Color c, bool past) {
    Color ink = past ? ColorBrightness(c, -0.5f) : Color{28, 20, 22, 255};
    Color bone = past ? col::dim : Color{240, 232, 214, 255};
    float s = rad * 0.62f;
    switch (n.type) {
    case NodeType::Enemy: draw_skull({p.x, p.y + 1}, l.eyes ? rad * 0.7f : s, bone, c, false, l.eyes, past); break;
    case NodeType::Boss:
        if (l.enigmista) draw_enigmista({p.x, p.y + rad * 0.12f}, rad * 0.72f, past);
        else draw_skull({p.x, p.y + rad * 0.15f}, rad * 0.68f, bone, ink, true, l.eyes, past);
        break;
    case NodeType::Shop: ui::text_center("$", p.x, p.y - 15, 30, past ? col::dim : col::bg, true); break;
    case NodeType::Event: ui::text_center("?", p.x, p.y - 15, 30, past ? col::dim : col::text, true); break;
    case NodeType::Break: draw_fire(p, s); break;
    case NodeType::Devil: draw_devil(p, s, past ? col::dim : Color{230, 70, 50, 255}, ink); break;
    case NodeType::Treasure: draw_chest(p, s, past ? col::dim : Color{150, 95, 45, 255}, ink); break;
    case NodeType::Gamble: draw_die(p, s, bone, ink); break;
    }
}

Rectangle map_area() {
    float W = app_width(), H = float(GetScreenHeight());
    return {356, 116, W - 372, H - 116 - 124};
}

Vector2 node_pos(const Node& n, int layers, Rectangle a) {
    float pad = 22, top = 40; // margine dai bordi e spazio per l'intestazione
    float dx = (a.width - 2 * pad) / float(std::max(1, layers));
    float dy = (a.height - top - pad) / 4.f;
    return {a.x + pad + dx * (float(n.layer) + 0.5f), a.y + top + dy * (n.lane + 0.5f)};
}

void draw_map(double now) {
    Run& r = app->game.run;
    if (r.floor >= int(r.floors.size())) return;
    const auto& nodes = r.floors[size_t(r.floor)];
    Rectangle a = map_area();
    ui::panel(a, Color{30, 23, 25, 255});
    int layers = 0;
    for (const auto& n : nodes) layers = std::max(layers, n.layer + 1);
    int cur_layer = r.node >= 0 ? nodes[size_t(r.node)].layer : -1;
    auto choices = r.choices();
    auto is_choice = [&](int i) { return std::find(choices.begin(), choices.end(), i) != choices.end(); };

    // Collegamenti: quelli percorribili adesso in oro
    for (int i = 0; i < int(nodes.size()); ++i)
        for (int k : nodes[size_t(i)].next) {
            Vector2 p = node_pos(nodes[size_t(i)], layers, a), q = node_pos(nodes[size_t(k)], layers, a);
            bool live = i == r.node && r.node_done && is_choice(k);
            bool past = nodes[size_t(k)].layer <= cur_layer;
            DrawLineEx(p, q, live ? 5.f : 3.f, live ? col::gold : past ? Fade(col::line, 0.35f) : col::line);
        }

    float pulse = 0.5f + 0.5f * std::sin(float(GetTime()) * 5);
    int hovered = -1;
    for (int i = 0; i < int(nodes.size()); ++i) {
        const Node& n = nodes[size_t(i)];
        NodeLook l = look(n);
        Vector2 p = node_pos(n, layers, a);
        float rad = n.type == NodeType::Boss ? 30.f : n.size == RoomSize::Big && n.type == NodeType::Enemy ? 26.f : 22.f;
        bool choice = is_choice(i);
        bool past = n.layer < cur_layer || (n.layer == cur_layer && i != r.node);
        Color c = past ? ColorBrightness(l.color, -0.65f) : l.color;
        if (choice) DrawCircleV(p, rad + (l.hardcore ? 16 : 7) + pulse * 4, Fade(col::gold, 0.45f));
        if (l.hardcore) draw_spikes(p, rad, past);
        if (i == r.node) DrawCircleV(p, rad + 6, col::text);
        DrawCircleV(p, rad, c);
        draw_node_icon(n, l, p, rad, c, past);
        if (!l.label.empty())
            ui::text_center(l.label, p.x, p.y + rad + (l.hardcore ? 14 : 4), 14, past ? col::dim : col::text);
        if (ui::input_enabled() && CheckCollisionPointCircle(GetMousePosition(), p, rad + 4)) hovered = i;
    }

    ui::text("Piano " + std::to_string(r.floor + 1), a.x + 16, a.y + 12, 20, col::dim, true);
    if (hovered >= 0) {
        const Node& n = nodes[size_t(hovered)];
        NodeLook l = look(n);
        Vector2 p = node_pos(n, layers, a);
        std::string line = l.title + "  ·  " + l.info;
        Vector2 m = ui::measure(line, 17);
        float tx = std::clamp(p.x - m.x / 2 - 12, a.x + 4, a.x + a.width - m.x - 28);
        float ty = p.y > a.y + a.height / 2 ? p.y - 70 : p.y + 40;
        DrawRectangleRounded({tx, ty, m.x + 24, 34}, 0.4f, 8, col::panel_hi);
        ui::text(line, tx + 12, ty + 8, 17, col::text);
        if (is_choice(hovered)) {
            ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
                PlaySound(app->snd.click);
                if (choose_node(app->game, hovered, now)) save_all();
                else show_toast("Niente da studiare in questa stanza: scegli un altro percorso");
            }
        }
    }
    if (!choices.empty() && r.node_done)
        ui::text_right("Scegli il percorso: clicca un nodo illuminato", a.x + a.width - 16, a.y + 12, 17, col::dim);
}

std::string price_label(int price) { return std::to_string(price) + " coins"; }

// Dalla break room si può guardare la mappa prima di scegliere: vale per quella break room soltanto
static std::string break_peek;
static std::string break_key(const Run& r) { return std::to_string(r.seed) + ":" + std::to_string(r.floor) + ":" + std::to_string(r.node); }

void draw_break_panel(double now, Rectangle a) {
    Run& r = app->game.run;
    ui::panel(a, col::panel);
    float cx = a.x + a.width / 2, y = a.y + 30;
    ui::text_center("BREAK ROOM", cx, y, 40, col::blue, true);
    y += 60;
    ui::text_center("Qui puoi riposare. Il break ferma i tempi della run; alla sveglia si torna allo studio.", cx, y, 18, col::dim);
    y += 50;
    int tk = available_tokens(app->game);
    int mins = int(token_minutes(r));
    float bw = 360, bx = cx - bw / 2;
    if (btn({bx, y, bw, 64}, "1 TOKEN  ·  " + std::to_string(mins) + " MIN", tk >= 1, col::blue, 22) || (tk > 0 && enter_pressed())) {
        take_break(app->game, now, 1);
        save_all();
        return;
    }
    y += 76;
    if (max_break_tokens(r) >= 2) {
        if (btn({bx, y, bw, 64}, "2 TOKEN  ·  " + std::to_string(mins * 2) + " MIN", tk >= 2, col::blue, 22)) {
            take_break(app->game, now, 2);
            save_all();
            return;
        }
        y += 76;
    }
    if (r.has("bar")) {
        if (btn({bx, y, bw, 64}, "BREAK AL BAR  ·  " + price_label(kBarBreakPrice), r.coins >= kBarBreakPrice, col::gold, 20)) {
            buy_break(app->game, now);
            save_all();
            return;
        }
        y += 76;
    }
    if (btn({bx, y, bw, 56}, "PROSEGUI SENZA BREAK", true, col::panel_hi, 20)) {
        skip_break_room(app->game);
        save_all();
        return;
    }
    y += 68;
    if (btn({bx, y, bw, 56}, "GUARDA LA MAPPA", true, col::panel_hi, 20)) break_peek = break_key(r); // e poi si torna qui
    if (tk == 0) ui::text_center("Nessun token disponibile", cx, y + 70, 17, col::dim);
}

// Pulsante di una scelta con il suo costo; ritorna true se cliccato
std::string cost_text(const EventChoice& c) {
    std::vector<std::string> parts;
    if (c.keys) parts.push_back(std::to_string(c.keys) + (c.keys == 1 ? " chiave" : " chiavi"));
    if (c.bombs) parts.push_back(std::to_string(c.bombs) + (c.bombs == 1 ? " bomba" : " bombe"));
    if (c.coins) parts.push_back(std::to_string(c.coins) + " coins");
    std::string s;
    for (size_t i = 0; i < parts.size(); ++i) s += (i ? ", " : "") + parts[i];
    return s;
}

void draw_treasure_panel(Rectangle a);
void draw_event_panel(Rectangle a) {
    Run& r = app->game.run;
    if (r.secret) {
        draw_treasure_panel(a);
        return;
    }
    const EventDef* d = event_def(r.event);
    ui::panel(a, col::panel);
    float x = a.x + 30, w = a.width - 60, y = a.y + 24;
    if (!d) {
        ui::text("Un corridoio vuoto.", x, y, 26, col::text, true);
        if (btn({x, a.y + a.height - 80, 260, 56}, "PROSEGUI", true, col::panel_hi, 20)) leave_node(app->game), save_all();
        return;
    }
    ui::text(d->title, x, y, 34, Color{90, 200, 200, 255}, true);
    y += 54;
    y += ui::text_wrapped(d->text, x, y, w, 20, col::text, 5) + 20;
    if (r.event_result.empty()) {
        for (int i = 0; i < int(d->choices.size()); ++i) {
            const EventChoice& c = d->choices[size_t(i)];
            std::string cost = cost_text(c);
            std::string label = c.label + (cost.empty() ? "" : "  (" + cost + ")");
            bool ok = can_afford(r, c);
            if (btn({x, y, std::min(w, 560.f), 52}, label, ok, cost.empty() ? col::panel_hi : col::blue, 19)) {
                std::vector<Offer> loot;
                std::vector<Event> events;
                event_choose(app->game, i, &loot, &events);
                handle_events(events);
                app->node_loot = loot_text(loot);
                PlaySound(loot.empty() ? app->snd.click : app->snd.coin);
                save_all();
                return;
            }
            y += 62;
        }
    } else {
        y += ui::text_wrapped(r.event_result, x, y, w, 22, col::gold, 4) + 12;
        if (!app->node_loot.empty()) y += ui::text_wrapped("Ottieni: " + app->node_loot, x, y, w, 18, col::green, 3) + 12;
        if (btn({x, a.y + a.height - 80, 260, 56}, "PROSEGUI", true, col::green, 20) || enter_pressed()) {
            app->node_loot.clear();
            leave_node(app->game);
            save_all();
        }
    }
}

void draw_devil_panel(Rectangle a) {
    Run& r = app->game.run;
    Color red{170, 30, 34, 255};
    DrawRectangleRounded(a, 0.08f, 8, Color{38, 10, 12, 255});
    DrawRectangleRoundedLinesEx(a, 0.08f, 8, 2, red);
    ui::text("IL DIAVOLO", a.x + 24, a.y + 18, 36, red, true);
    ui::text("\"Tutto ha un prezzo, studente.\"", a.x + 250, a.y + 30, 19, col::text);
    float gap = 16, cw = (a.width - 48 - gap * 2) / 3, ch = 240;
    for (int i = 0; i < int(r.devil.size()); ++i) {
        const DevilDeal& d = r.devil[size_t(i)];
        const ItemDef* def = item_def(d.item);
        if (!def) continue;
        Rectangle c{a.x + 24 + float(i) * (cw + gap), a.y + 84, cw, ch};
        draw_offer_card(c, def->name, std::string(def->active ? "Attivo\n" : "Passivo\n") + def->desc, red);
        std::string price = d.tokens ? std::to_string(d.tokens) + " token"
                          : d.hearts ? std::to_string(d.hearts / 2) + (d.hearts / 2 == 1 ? " cuore" : " cuori") + " di danno"
                                     : "1 cuore per sempre";
        bool ok = !d.taken && d.tokens <= available_tokens(app->game) && (!d.slots || r.max_hearts - d.slots >= 2) &&
                  (!d.hearts || r.hearts > d.hearts);
        if (d.taken) {
            DrawRectangleRounded(c, 0.08f, 8, Fade(BLACK, 0.6f));
            ui::text_center("PRESO", c.x + c.width / 2, c.y + c.height / 2 - 12, 22, col::dim, true);
            continue;
        }
        if (btn({c.x + 14, c.y + c.height - 54, c.width - 28, 42}, price, ok, red, 17)) {
            std::vector<Event> events;
            if (devil_take(app->game, i, &events)) {
                handle_events(events);
                PlaySound(app->snd.death);
                save_all();
            }
        }
    }
    if (btn({a.x + a.width - 224, a.y + 14, 200, 46}, "ESCI", true, col::panel_hi, 18) || back_pressed()) {
        leave_node(app->game);
        save_all();
    }
}

void draw_angel_panel(Rectangle a) {
    Run& r = app->game.run;
    Color light{250, 240, 200, 255};
    DrawRectangleRounded(a, 0.08f, 8, Color{60, 56, 48, 255});
    DrawRectangleRoundedLinesEx(a, 0.08f, 8, 2, light);
    float cx = a.x + a.width / 2;
    ui::text_center("ANGEL ROOM", cx, a.y + 30, 44, light, true);
    ui::text_center("Hai battuto il boss senza prendere danni.", cx, a.y + 90, 20, col::text);
    const ItemDef* d = item_def("aureola");
    bool owned = r.has("aureola");
    Rectangle c{cx - 200, a.y + 140, 400, 180};
    draw_offer_card(c, owned ? "Cassa dell'angelo" : (d ? d->name : "Aureola"),
                    owned ? "Hai già l'Aureola: l'angelo ti lascia una cassa." : (d ? d->desc : ""), light);
    if (btn({cx - 200, c.y + c.height + 20, 190, 56}, "PRENDI", true, col::green, 20) || enter_pressed()) {
        std::vector<Offer> loot;
        angel_take(app->game, &loot);
        if (!loot.empty()) show_toast("Ottieni: " + loot_text(loot), 5);
        PlaySound(app->snd.fanfare);
        save_all();
    }
    if (btn({cx + 10, c.y + c.height + 20, 190, 56}, "LASCIA", true, col::panel_hi, 20)) {
        angel_leave(app->game);
        save_all();
    }
}

std::string goods_desc(const Offer& o) {
    switch (o.kind) {
    case Goods::Item: {
        const ItemDef* d = item_def(o.item);
        return d ? d->desc : "";
    }
    case Goods::Heart: return "Ridà un cuore.";
    case Goods::Key: return "Apre porte e lucchetti negli eventi.";
    case Goods::Bomb: return "Fa saltare muri negli eventi: a volte c'è una stanza segreta.";
    case Goods::Battery: return "Ricarica del tutto l'item attivo.";
    case Goods::Token: return "10 minuti di break.";
    case Goods::Score: return "Minuti per il supermarket, incassati a fine run.";
    case Goods::Sack: return "Contiene qualche pickup.";
    case Goods::Chest: return "Più roba: pickup, token, score, a volte un item.";
    case Goods::Vault: return "Leggendario: un megatoken, un item raro e molto altro.";
    default: return "";
    }
}

Color goods_color(const Offer& o) {
    switch (o.kind) {
    case Goods::Item: return col::purple;
    case Goods::Heart: return col::red;
    case Goods::Token: case Goods::Battery: return col::blue;
    case Goods::Vault: case Goods::Chest: case Goods::Sack: return col::orange;
    default: return col::gold;
    }
}

void draw_shop_panel(Rectangle a) {
    Run& r = app->game.run;
    ui::panel(a, col::panel);
    ui::text("SHOP", a.x + 24, a.y + 18, 36, col::gold, true);
    ui::text("Hai " + std::to_string(r.coins) + " coins" + (r.has("sconto") ? "  ·  tessera sconto: -15%" : ""), a.x + 140,
             a.y + 30, 19, col::text);
    int cols = 4;
    float gap = 12, cw = (a.width - 48 - gap * float(cols - 1)) / float(cols), ch = 150;
    for (int i = 0; i < int(r.shop.size()); ++i) {
        const Offer& o = r.shop[size_t(i)];
        Rectangle c{a.x + 24 + float(i % cols) * (cw + gap), a.y + 76 + float(i / cols) * (ch + gap), cw, ch};
        draw_offer_card(c, goods_name(o), goods_desc(o), goods_color(o));
        if (o.sold) {
            DrawRectangleRounded(c, 0.08f, 8, Fade(col::bg, 0.7f));
            ui::text_center("VENDUTO", c.x + c.width / 2, c.y + c.height / 2 - 12, 22, col::dim, true);
            continue;
        }
        if (btn({c.x + 12, c.y + c.height - 46, c.width - 24, 36}, price_label(o.price), r.coins >= o.price, col::green, 17)) {
            std::vector<Offer> loot;
            if (buy(app->game, i, &loot) == 0) {
                PlaySound(app->snd.coin);
                if (loot.size() > 1) show_toast(loot_text(loot), 6);
                save_all();
            }
        }
    }
    if (btn({a.x + a.width - 244, a.y + 14, 220, 46}, "ESCI DALLO SHOP", true, col::panel_hi, 18) || back_pressed()) {
        leave_node(app->game);
        save_all();
    }
}

void draw_treasure_panel(Rectangle a) {
    Run& r = app->game.run;
    ui::panel(a, col::panel);
    bool secret = r.secret;
    bool locked = treasure_locked(r);
    ui::text(secret ? "STANZA SEGRETA" : locked ? "TESORO CHIUSO" : "TESORO", a.x + 24, a.y + 18, 36, col::green, true);
    std::string hint = locked ? (r.keys > 0 ? "Usa una chiave per aprirlo e scegli un item (hai " + std::to_string(r.keys) +
                                                 (r.keys == 1 ? " chiave)" : " chiavi)")
                                            : "Serve una chiave: non ne hai. Le trovi nelle stanze, negli eventi e nello shop.")
                         : "Scegli un item: gli altri restano qui.";
    ui::text(hint, a.x + (secret ? 330 : locked ? 300 : 190), a.y + 30, 19, locked && r.keys == 0 ? col::orange : col::text);
    float gap = 16, cw = (a.width - 48 - gap * 2) / 3, ch = 220;
    for (int i = 0; i < int(r.treasure.size()); ++i) {
        const ItemDef* d = item_def(r.treasure[size_t(i)]);
        if (!d) continue;
        Rectangle c{a.x + 24 + float(i) * (cw + gap), a.y + 90, cw, ch};
        std::string kind = d->active ? "Attivo (" + std::to_string(d->charge) + " stanze)" : "Passivo";
        draw_offer_card(c, d->name, kind + "\n" + d->desc, d->rarity >= 3 ? col::gold : d->rarity == 2 ? col::purple : col::green);
        if (btn({c.x + 14, c.y + c.height - 54, c.width - 28, 42}, locked ? "APRI E PRENDI" : "PRENDI", !locked || r.keys > 0,
                 col::green, 20)) {
            if (d->active && !r.active.empty()) show_toast("Sostituisce " + item_def(r.active)->name);
            take_treasure(app->game, i);
            PlaySound(app->snd.coin);
            save_all();
            return;
        }
    }
    if (btn({a.x + a.width - 224, a.y + 14, 200, 46}, "LASCIA", true, col::panel_hi, 18)) {
        leave_node(app->game);
        save_all();
    }
}

// Inventario in basso: attivo e passivi, con la descrizione al passaggio del mouse
void draw_inventory(Rectangle a, double now) {
    Run& r = app->game.run;
    ui::text("OGGETTI", a.x, a.y, 15, col::dim, true);
    float x = a.x, y = a.y + 22;
    std::string tip;
    if (!r.active.empty()) {
        draw_active_button({x, y, 200, 58}, now);
        x += 212;
    }
    for (const auto& id : r.items) {
        const ItemDef* d = item_def(id);
        if (!d) continue;
        float w = ui::measure(d->name, 17, true).x + 28;
        if (x + w > a.x + a.width) break;
        Rectangle c{x, y + 10, w, 38};
        DrawRectangleRounded(c, 0.4f, 8, col::panel_hi);
        ui::text(d->name, c.x + 14, c.y + 9, 17, col::text, true);
        if (CheckCollisionPointRec(GetMousePosition(), c)) tip = d->name + ": " + d->desc;
        x += w + 8;
    }
    if (r.active.empty() && r.items.empty()) ui::text("Nessun oggetto: si trovano negli shop, nei tesori e nei contenitori.", a.x, y + 18, 17, col::dim);
    if (!tip.empty()) {
        Vector2 m = ui::measure(tip, 17);
        DrawRectangleRounded({a.x, a.y - 44, m.x + 24, 34}, 0.4f, 8, col::panel_hi);
        ui::text(tip, a.x + 12, a.y - 36, 17, col::text);
    }
}

} // namespace

std::string loot_text(const std::vector<Offer>& loot) {
    std::string s;
    for (size_t i = 0; i < loot.size(); ++i) {
        bool container = loot[i].kind == Goods::Sack || loot[i].kind == Goods::Chest || loot[i].kind == Goods::Vault;
        s += (i ? (container ? "  ·  " : ", ") : "") + goods_name(loot[i]) + (container ? ":" : "");
    }
    return s;
}

void draw_active_button(Rectangle r, double now) {
    Run& run = app->game.run;
    const ItemDef* d = item_def(run.active);
    if (!d) return;
    bool ok = can_use_active(app->game, now);
    int max = active_max_charge(run);
    if (btn(r, d->name, ok, col::purple, 17)) {
        if (use_active(app->game, now)) {
            PlaySound(app->snd.coin);
            show_toast(d->name + " usata");
            save_all();
        }
    }
    float seg = (r.width - 16 - 4 * float(max - 1)) / float(std::max(1, max));
    for (int i = 0; i < max; ++i)
        DrawRectangle(int(r.x + 8 + float(i) * (seg + 4)), int(r.y + r.height - 9), int(seg), 5,
                      i < run.charge ? col::gold : col::bg);
    if (CheckCollisionPointRec(GetMousePosition(), r)) {
        std::string tip = d->desc + (run.charge < max ? "  (carica " + std::to_string(run.charge) + "/" + std::to_string(max) + ")" : "");
        Vector2 m = ui::measure(tip, 16);
        float tx = std::min(r.x, app_width() - m.x - 40);
        DrawRectangleRounded({tx, r.y + r.height + 6, m.x + 24, 32}, 0.4f, 8, col::panel_hi);
        ui::text(tip, tx + 12, r.y + r.height + 13, 16, col::text);
    }
}

void draw_map_screen(double now) {
    Run& r = app->game.run;
    float H = float(GetScreenHeight());
    float x = 24, w = 316, top = 116;

    // Colonna sinistra: tempo tra le stanze
    double t = between_elapsed(r, now);
    double m = penalty_multiplier(t, kChooseGrace);
    Color c = t < kChooseGrace ? col::green : (t < kQuarterAt ? col::orange : col::red);
    ui::text("TRA LE STANZE", x, top + 4, 18, col::dim, true);
    ui::clock(ui::fmt_time(t), x, top + 28, 72, c);
    std::string info;
    if (t < kChooseGrace) info = "Reward pieni ancora per " + ui::fmt_left(kChooseGrace - t);
    else if (t < kQuarterAt) info = "Reward al " + std::to_string(int(m * 100)) + "%, un quarto tra " + ui::fmt_left(kQuarterAt - t);
    else info = "Reward a un quarto, run persa tra " + ui::fmt_left(kLostAt - t);
    ui::text_wrapped(info, x, top + 112, w, 18, c, 2);
    draw_secondary_actions(now, top + 170, true, x, w);
    // Gli switch: valgono da subito per tutte le stanze dopo, perché il tipo di una stanza si decide entrandoci
    if (!r.final_boss) {
        float sy = top + 170 + 152 + 14;
        ui::text("Esercizi in sola lettura", x, sy + 5, 17, col::text, true);
        if (ui::toggle({x + w - 56, sy, 56, 30}, r.read_exercises)) {
            if (r.read_exercises) r.theory_only = false;
            run_switches_changed(app->game);
            save_all();
        }
        sy += 40;
        // Solo teoria: senza teoria da leggere non si accende, la run non avrebbe stanze
        bool can = r.theory_only || run_has_theory(app->game);
        ui::text("Solo teoria", x, sy + 5, 17, can ? col::text : col::dim, true);
        if (can && ui::toggle({x + w - 56, sy, 56, 30}, r.theory_only)) {
            if (r.theory_only) r.read_exercises = false;
            run_switches_changed(app->game);
            save_all();
        }
        sy += 38;
        if (r.read_exercises || r.theory_only)
            ui::text_wrapped(r.theory_only ? "Niente esercizi: finita la teoria, finita la run. I boss sono di teoria." : "Soluzioni subito, senza autocorrezione: lo stato degli esercizi non cambia. I boss sono di teoria.", x, sy, w, 14, col::dim, 3);
    }

    Rectangle a = map_area();
    const Node* n = r.current_node();
    if (r.angel) draw_angel_panel(a);
    else if (n && n->type == NodeType::Break && break_peek == break_key(r)) { // la mappa, solo da guardare
        draw_map(now);
        if (btn({a.x + a.width / 2 - 180, a.y + a.height - 76, 360, 56}, "TORNA ALLA BREAK ROOM", true, col::blue, 20) || back_pressed()) break_peek.clear();
    } else if (n && n->type == NodeType::Break) draw_break_panel(now, a);
    else if (n && n->type == NodeType::Event) draw_event_panel(a);
    else if (n && n->type == NodeType::Gamble) draw_gamble_panel(a, now);
    else if (n && n->type == NodeType::Devil) draw_devil_panel(a);
    else if (n && n->type == NodeType::Shop) draw_shop_panel(a);
    else if (n && n->type == NodeType::Treasure) draw_treasure_panel(a);
    else draw_map(now);
    draw_inventory({a.x, H - 108, a.width, 100}, now);
}

void draw_offer_card(Rectangle c, const std::string& title, const std::string& desc, Color accent) {
    ui::panel(c, col::panel_hi);
    DrawRectangleRounded({c.x, c.y, c.width, 6}, 1, 4, accent);
    ui::clip_begin(int(c.x + 10), int(c.y + 10), int(c.width - 20), int(c.height - 20));
    ui::text(title, c.x + 14, c.y + 16, 20, col::text, true);
    ui::text_wrapped(desc, c.x + 14, c.y + 46, c.width - 28, 15, col::dim, 3);
    ui::clip_end();
}

} // namespace sapp
