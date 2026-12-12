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
    const Run& run = app->game.run;
    bool known = floor_revealed() || (run.compass_floor == run.floor && n.layer <= run.compass_layer); // la Bussola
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
    case NodeType::Bedroom: return {Color{90, 70, 140, 255}, "", "Bedroom", "Un letto: un sonno di 5 minuti o un token"};
    case NodeType::Enemy: {
        bool big = n.size == RoomSize::Big;
        l = {big ? col::orange : col::red, "", big ? "Stanza grande" : "Stanza nemico",
             big ? "Obiettivo doppio  ·  premio: una cassa in più" : "Studio vero: token in base ai minuti"};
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

// Un lucchetto piccolo: l'arco e il corpo con il buco della chiave
void draw_padlock(Vector2 p, float s, bool dim) {
    Color metal = dim ? Color{120, 110, 90, 255} : Color{235, 190, 70, 255}, ink{28, 20, 22, 255};
    DrawRing({p.x, p.y - s * 0.12f}, s * 0.22f, s * 0.34f, 180, 360, 16, metal);
    DrawRectangleRounded({p.x - s * 0.42f, p.y - s * 0.12f, s * 0.84f, s * 0.62f}, 0.25f, 4, metal);
    DrawCircleV({p.x, p.y + s * 0.1f}, s * 0.09f, ink);
    DrawRectangleRec({p.x - s * 0.04f, p.y + s * 0.12f, s * 0.08f, s * 0.2f}, ink);
}

// Il segno dei nodi chiusi (§5): un lucchetto per chiave, una bomba per bomba, in basso a destra del nodo
void draw_lock_marks(const Node& n, Vector2 p, float rad, bool dim) {
    NodeLock l = node_lock(app->game.run, n);
    int count = l.keys + l.bombs;
    if (count == 0) return;
    float s = 15, x = p.x + rad * 0.75f, y = p.y + rad * 0.75f;
    DrawRectangleRounded({x - s * 0.7f, y - s * 0.75f, s * (0.9f * float(count) + 0.5f), s * 1.5f}, 0.5f, 6, Fade(col::bg, 0.85f));
    for (int i = 0; i < count; ++i) {
        Vector2 q{x + float(i) * s * 0.9f, y};
        if (i < l.keys) draw_padlock(q, s, dim);
        else draw_goods_icon(Offer{Goods::Bomb, "", 1, 0, false}, q, s * 1.1f, float(GetTime()));
    }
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

// Un letto visto di lato: testiera, materasso, cuscino e coperta. burnt: bruciato dopo un'esplosione
void draw_bed(Vector2 p, float s, bool dim, bool burnt) {
    Color wood = dim ? Color{90, 80, 70, 255} : burnt ? Color{40, 30, 26, 255} : Color{130, 84, 50, 255};
    Color sheet = dim ? Color{150, 150, 150, 255} : burnt ? Color{60, 54, 50, 255} : Color{240, 236, 226, 255};
    Color blanket = dim ? Color{110, 110, 120, 255} : burnt ? Color{50, 40, 40, 255} : Color{70, 110, 200, 255};
    DrawRectangleRec({p.x - s * 0.85f, p.y - s * 0.7f, s * 0.16f, s * 1.25f}, wood);  // testiera
    DrawRectangleRec({p.x + s * 0.72f, p.y - s * 0.15f, s * 0.13f, s * 0.7f}, wood);  // pediera
    DrawRectangleRec({p.x - s * 0.72f, p.y + s * 0.18f, s * 1.45f, s * 0.2f}, wood);  // telaio
    DrawRectangleRounded({p.x - s * 0.7f, p.y - s * 0.12f, s * 1.42f, s * 0.32f}, 0.4f, 6, sheet);
    DrawRectangleRounded({p.x - s * 0.66f, p.y - s * 0.32f, s * 0.42f, s * 0.24f}, 0.6f, 6, sheet); // cuscino
    DrawRectangleRounded({p.x - s * 0.2f, p.y - s * 0.2f, s * 0.9f, s * 0.32f}, 0.4f, 6, blanket);
    DrawRectangleRec({p.x - s * 0.8f, p.y + s * 0.38f, s * 0.1f, s * 0.2f}, wood); // gambe
    DrawRectangleRec({p.x + s * 0.72f, p.y + s * 0.38f, s * 0.1f, s * 0.2f}, wood);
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
    case NodeType::Bedroom: draw_bed(p, s * 1.2f, past, false); break;
    }
}

} // namespace

// Il simbolo di un nodo, nel suo cerchio colorato (le facce dei medaglioni della mappa 2.5D)
void draw_node_symbol(const Node& n, Vector2 c, float rad) {
    NodeLook l = look(n);
    DrawCircleV(c, rad, l.color);
    DrawRing(c, rad * 0.86f, rad, 0, 360, 48, ColorBrightness(l.color, -0.35f));
    draw_node_icon(n, l, c, rad * 0.8f, l.color, false);
}

Rectangle map_area() {
    float W = app_width(), H = float(GetScreenHeight());
    return {356, 116, W - 372, H - 116 - 124};
}

namespace {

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
        if (!past && i != r.node) draw_lock_marks(n, p, rad, false);
        if (!l.label.empty())
            ui::text_center(l.label, p.x, p.y + rad + (l.hardcore ? 14 : 4), 14, past ? col::dim : col::text);
        if (ui::input_enabled() && CheckCollisionPointCircle(GetMousePosition(), p, rad + 4)) hovered = i;
    }

    ui::text("Piano " + std::to_string(r.floor + 1), a.x + 16, a.y + 12, 20, col::dim, true);
    if (r.curses || r.curses_next) { // le maledizioni del piano, e quelle prese per il prossimo
        float cx = draw_curses(r.curses, a.x + 110, a.y + 8, 28, false);
        draw_curses(r.curses_next, cx + 6, a.y + 8, 28, true);
    }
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
    y += 20;
    int tk = available_tokens(app->game);
    int mins = int(token_minutes(r));
    float bw = 360, bx = cx - bw / 2;
    if (r.break_used) { // break fatto: si esce, o si guarda la mappa prima
        ui::text_center("Break fatto. Quando vuoi, si riparte.", cx, y, 22, col::dim);
        y += 60;
    } else if (btn({bx, y, bw, 64}, "1 TOKEN  ·  " + std::to_string(mins) + " MIN", tk >= 1, col::blue, 22) || (tk > 0 && enter_pressed())) {
        take_break(app->game, now, 1);
        save_all();
        return;
    }
    if (!r.break_used) y += 76;
    if (!r.break_used && max_break_tokens(r) >= 2) {
        if (btn({bx, y, bw, 64}, "2 TOKEN  ·  " + std::to_string(mins * 2) + " MIN", tk >= 2, col::blue, 22)) {
            take_break(app->game, now, 2);
            save_all();
            return;
        }
        y += 76;
    }
    if (!r.break_used && r.has("bar")) {
        if (btn({bx, y, bw, 64}, "AL BAR  ·  " + std::to_string(int(bar_minutes(r))) + " MIN  ·  " + price_label(kBarBreakPrice), r.coins >= kBarBreakPrice, col::gold, 20)) {
            buy_break(app->game, now);
            save_all();
            return;
        }
        y += 76;
    }
    if (btn({bx, y, bw, 56}, "ESCI", true, r.break_used ? col::green : col::panel_hi, 20)) {
        skip_break_room(app->game);
        save_all();
        return;
    }
    y += 68;
    if (btn({bx, y, bw, 56}, "GUARDA LA MAPPA", true, col::panel_hi, 20)) break_peek = break_key(r); // e poi si torna qui
    draw_room_statue({a.x + a.width - 110, a.y + 12, 90, 90});
}

// Davanti a un nodo chiuso (§5): cosa serve per aprirlo e quanto se ne ha; APRI o PASSA OLTRE
void draw_lock_panel(Rectangle a) {
    Run& r = app->game.run;
    const Node* n = r.current_node();
    if (!n) return;
    NodeLook l = look(*n);
    NodeLock lock = node_lock(r, *n);
    ui::panel(a, col::panel);
    float cx = a.x + a.width / 2, y = a.y + 40, t = float(GetTime());
    ui::text_center(l.title, cx, y, 40, l.color, true);
    y += 64;
    ui::text_center(n->type == NodeType::Gamble || n->type == NodeType::Bedroom ? "È chiusa." : "È chiuso.", cx, y, 22, col::dim);
    y += 56;
    // Il lucchetto (o le bombe) grandi, con quante se ne hanno
    int need = lock.keys + lock.bombs;
    float s = 64, x0 = cx - (float(need) * s * 1.2f) / 2 + s * 0.6f;
    for (int i = 0; i < need; ++i) {
        Vector2 q{x0 + float(i) * s * 1.2f, y + s / 2};
        if (i < lock.keys) draw_padlock(q, s, false);
        else draw_goods_icon(Offer{Goods::Bomb, "", 1, 0, false}, q, s, t);
    }
    y += s + 30;
    bool keys = lock.keys > 0;
    int have = keys ? r.keys : r.bombs, cost = keys ? lock.keys : lock.bombs;
    draw_goods_icon(Offer{keys ? Goods::Key : Goods::Bomb, "", 1, 0, false}, {cx - 40, y + 16}, 34, t);
    ui::text(std::to_string(have), cx - 14, y + 2, 28, have >= cost ? col::gold : col::red, true);
    y += 60;
    float bw = 360, bx = cx - bw / 2;
    std::string what = keys ? (cost == 1 ? "1 CHIAVE" : std::to_string(cost) + " CHIAVI") : (cost == 1 ? "1 BOMBA" : std::to_string(cost) + " BOMBE");
    bool can = r.keys >= lock.keys && r.bombs >= lock.bombs;
    if (btn({bx, y, bw, 64}, "APRI (" + what + ")", can, col::green, 22) || (can && enter_pressed())) {
        if (unlock_node(app->game)) {
            PlaySound(app->snd.coin);
            save_all();
        }
        return;
    }
    y += 76;
    if (btn({bx, y, bw, 56}, "PASSA OLTRE", true, col::panel_hi, 20) || back_pressed()) {
        leave_node(app->game);
        save_all();
    }
}

// La bedroom: un letto, per un sonno di 5 minuti o per un token; usato il letto si resta, e si esce con ESCI
void draw_bedroom_panel(double now, Rectangle a) {
    Run& r = app->game.run;
    Color violet{150, 120, 220, 255};
    ui::panel(a, Color{36, 30, 48, 255});
    float cx = a.x + a.width / 2, y = a.y + 30;
    ui::text("BEDROOM", a.x + 24, a.y + 18, 36, violet, true);
    draw_bed({cx, y + 130}, 150, r.bed == 1 || r.bed == 2, r.bed == 3);
    if (r.bed == 3) draw_smoke({cx, y + 110}, 120, float(GetTime()));
    bomb_target(Target::Bed, {cx - 140, y + 20, 280, 200});
    y += 250;
    float bw = 360, bx = cx - bw / 2;
    if (r.bed == 3) {
        ui::text_center("Il letto è bruciato.", cx, y + 10, 22, col::dim);
    } else if (r.bed == 0) {
        if (btn({bx, y, bw, 60}, "DORMI " + std::to_string(int(nap_minutes(r))) + " MIN", true, col::blue, 22)) {
            bed_sleep(app->game, now);
            save_all();
            return;
        }
        y += 72;
        if (btn({bx, y, bw, 60}, "PRENDI UN TOKEN", true, col::gold, 22)) {
            if (bed_token(app->game)) {
                loot_burst({Offer{Goods::Token, "", 1, 0, false}}, {cx, y});
                PlaySound(app->snd.coin);
                save_all();
            }
            return;
        }
    } else {
        ui::text_center(r.bed == 1 ? "Hai dormito. Quando vuoi, si riparte." : "Il token è tuo. Il letto resta lì.", cx, y + 10, 22, col::dim);
    }
    draw_room_statue({a.x + a.width - 224 - 92, a.y + 2, 80, 76});
    if (btn({a.x + a.width - 224, a.y + 14, 200, 46}, "ESCI", true, r.bed ? col::green : col::panel_hi, 18) || back_pressed()) {
        leave_node(app->game);
        save_all();
    }
}

// Dopo aver preso qualcosa: l'elenco in icone, e le icone che volano alla barra in alto
void got_loot(const std::vector<Offer>& loot, Vector2 from) {
    app->node_loot = loot_text(loot);
    app->node_loot_items = loot;
    app->node_loot_t0 = GetTime();
    loot_burst(loot, from);
}

// Il costo di una scelta in icone, allineato a destra dentro il tasto
void draw_cost_icons(const EventChoice& c, Rectangle b, bool ok) {
    float x = b.x + b.width - 16, cy = b.y + b.height / 2, t = float(GetTime());
    auto one = [&](Goods g, int n) {
        if (n <= 0) return;
        std::string num = std::to_string(n);
        float w = ui::measure(num, 18, true).x;
        x -= w;
        ui::text(num, x, cy - 9, 18, ok ? WHITE : col::dim, true);
        x -= 30;
        draw_goods_icon(Offer{g, "", 1, 0, false}, {x + 14, cy}, 26, t);
        x -= 10;
    };
    one(Goods::Coins, c.coins), one(Goods::Bomb, c.bombs), one(Goods::Key, c.keys);
}

// Una porta nel muro, socchiusa, con la luce che filtra
void draw_secret_door(Vector2 p, float s, float t) {
    Color stone{70, 64, 72, 255}, dark{20, 16, 22, 255}, wood{110, 70, 40, 255};
    DrawRectangleRounded({p.x - s * 0.45f, p.y - s * 0.6f, s * 0.9f, s * 1.2f}, 0.15f, 6, stone);
    DrawRectangleRounded({p.x - s * 0.32f, p.y - s * 0.48f, s * 0.64f, s * 1.08f}, 0.35f, 8, dark);
    float glow = 0.35f + 0.15f * std::sin(t * 2);
    DrawRectangleRec({p.x - s * 0.32f, p.y - s * 0.2f, s * 0.1f, s * 0.8f}, Fade(Color{255, 220, 140, 255}, glow));
    ui::triangle({p.x - s * 0.22f, p.y - s * 0.44f}, {p.x - s * 0.22f, p.y + s * 0.6f}, {p.x + s * 0.32f, p.y + s * 0.5f}, wood);
    ui::triangle({p.x - s * 0.22f, p.y - s * 0.44f}, {p.x + s * 0.32f, p.y + s * 0.5f}, {p.x + s * 0.32f, p.y - s * 0.3f}, wood);
    DrawCircleV({p.x + s * 0.22f, p.y + s * 0.08f}, s * 0.04f, col::gold);
}

// La secret room: quello che c'era dentro, come carte; se ne prende una, e si esce con ESCI
void draw_secret_panel(Rectangle a) {
    Run& r = app->game.run;
    Color mist{170, 150, 210, 255};
    ui::panel(a, Color{28, 24, 36, 255});
    ui::text("SECRET ROOM", a.x + 24, a.y + 18, 36, mist, true);
    float t = float(GetTime());
    int n = int(r.secret_offer.size());
    float gap = 16, cw = std::min(300.f, (a.width - 48 - gap * float(std::max(0, n - 1))) / float(std::max(1, n))), ch = 280;
    float x0 = a.x + a.width / 2 - (cw * float(n) + gap * float(n - 1)) / 2;
    for (int i = 0; i < n; ++i) {
        const Offer o = r.secret_offer[size_t(i)];
        Rectangle c{x0 + float(i) * (cw + gap), a.y + 100, cw, ch};
        const ItemDef* d = o.kind == Goods::Item ? item_def(o.item) : nullptr;
        bool hidden = d && blind(r) && r.secret_taken != i;
        draw_offer_card(c, hidden ? "???" : goods_name(o), hidden ? "" : d ? d->desc : goods_tip(o), mist, [&](Vector2 p, float s) {
            if (hidden) draw_item_icon("???", p, s, t);
            else draw_goods_icon(o, p, s, t + float(i));
        });
        if (r.secret_taken >= 0 || (d && r.has(o.item))) {
            bool mine = r.secret_taken == i;
            DrawRectangleRounded(c, 0.08f, 8, Fade(BLACK, mine ? 0.3f : 0.6f));
            ui::text_center(mine ? "PRESO" : r.secret_taken >= 0 ? "" : "GIÀ TUO", c.x + c.width / 2, c.y + c.height / 2 - 12, 22,
                            mine ? col::green : col::dim, true);
            continue;
        }
        if (btn({c.x + 14, c.y + c.height - 54, c.width - 28, 42}, "PRENDI", true, col::green, 20)) {
            Vector2 from{c.x + c.width / 2, c.y + 70};
            auto take = [i, o, from](int slot) {
                std::vector<Offer> loot;
                if (!secret_take(app->game, i, &loot, slot)) return;
                loot_burst(loot.empty() ? std::vector<Offer>{o} : loot, from);
                PlaySound(app->snd.coin);
                save_all();
            };
            if (o.kind == Goods::Item && needs_slot_choice(r, o.item)) ask_active_slot(o.item, take);
            else take(-1);
            return;
        }
    }
    if (n == 0) ui::text_center("La stanza è vuota.", a.x + a.width / 2, a.y + a.height / 2 - 20, 26, mist);
    draw_room_statue({a.x + a.width - 224 - 92, a.y + 2, 80, 76});
    if (btn({a.x + a.width - 224, a.y + 14, 200, 46}, "ESCI", true, r.secret_taken >= 0 || n == 0 ? col::green : col::panel_hi, 18) ||
        back_pressed()) {
        leave_node(app->game);
        save_all();
    }
}

void draw_event_panel(Rectangle a) {
    Run& r = app->game.run;
    if (r.secret) {
        draw_secret_panel(a);
        return;
    }
    const EventDef* d = event_def(r.event);
    ui::panel(a, col::panel);
    float x = a.x + 30, w = a.width - 60, y = a.y + 24;
    if (!d) {
        ui::text("Un corridoio vuoto.", x, y, 26, col::text, true);
        if (btn({x, a.y + a.height - 80, 260, 56}, "ESCI", true, col::panel_hi, 20)) leave_node(app->game), save_all();
        return;
    }
    // L'evento: la sua figura a sinistra, il racconto accanto
    const float icon = 132;
    DrawRectangleRounded({x, y, icon, icon}, 0.12f, 8, col::panel_hi);
    draw_event_icon(d->id, {x + icon / 2, y + icon / 2}, icon * 0.86f, float(GetTime()));
    float tx = x + icon + 24, tw = w - icon - 24 - 100; // a destra la sfinge
    draw_room_statue({a.x + a.width - 110, a.y + 12, 90, 90});
    ui::text(d->title, tx, y, 32, Color{90, 200, 200, 255}, true);
    float th = ui::text_wrapped(d->text, tx, y + 48, tw, 19, col::text, 5);
    y += std::max(icon, 48 + th) + 24;
    if (r.event_result.empty()) {
        if (r.crowbar) ui::text("Il piede di porco paga una chiave o una bomba.", x, y - 18, 16, col::gold);
        for (int i = 0; i < int(d->choices.size()); ++i) {
            const EventChoice& c = d->choices[size_t(i)];
            bool ok = can_afford(r, c), costs = c.keys || c.bombs || c.coins;
            Rectangle b{x, y, std::min(w, 560.f), 52};
            bool clicked = btn(b, c.label, ok, costs ? col::blue : col::panel_hi, 19);
            draw_cost_icons(c, b, ok);
            if (clicked) {
                std::vector<Offer> loot;
                std::vector<Event> events;
                event_choose(app->game, i, &loot, &events);
                handle_events(events);
                got_loot(loot, {b.x + b.width / 2, b.y});
                PlaySound(loot.empty() ? app->snd.click : app->snd.coin);
                save_all();
                return;
            }
            y += 62;
        }
    } else {
        y += ui::text_wrapped(r.event_result, x, y, w, 22, col::gold, 4) + 16;
        if (!app->node_loot.empty()) draw_loot_row(app->node_loot_items, x, y, 52, app->node_loot_t0, w);
        // La porta della secret room: si entra con ENTRA, nello stesso nodo
        if (r.secret_door) {
            draw_secret_door({x + w - 90, a.y + a.height - 150}, 130, float(GetTime()));
            if (btn({x + 280, a.y + a.height - 80, 260, 56}, "ENTRA", true, col::purple, 20)) {
                app->node_loot.clear();
                enter_secret(app->game);
                PlaySound(app->snd.click);
                save_all();
                return;
            }
        }
        if (btn({x, a.y + a.height - 80, 260, 56}, "ESCI", true, r.secret_door ? col::panel_hi : col::green, 20) ||
            (!r.secret_door && enter_pressed())) {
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
    float gap = 16, cw = (a.width - 48 - gap * 2) / 3, ch = 330, t = float(GetTime());
    for (int i = 0; i < int(r.devil.size()); ++i) {
        const DevilDeal& d = r.devil[size_t(i)];
        const ItemDef* def = item_def(d.item);
        if (!def) continue;
        Rectangle c{a.x + 24 + float(i) * (cw + gap), a.y + 84, cw, ch};
        bool hidden = blind(r) && !d.taken;
        draw_offer_card(c, hidden ? "???" : def->name, hidden ? "" : def->desc, red, [&](Vector2 p, float s) { draw_item_icon(hidden ? "???" : d.item, p, s, t); });
        if (d.taken || r.has(d.item)) {
            DrawRectangleRounded(c, 0.08f, 8, Fade(BLACK, 0.6f));
            ui::text_center(d.taken ? "PRESO" : "GIÀ TUO", c.x + c.width / 2, c.y + c.height / 2 - 12, 22, col::dim, true);
            continue;
        }
        // Due prezzi: un cuore massimo per sempre, o 5 token. Quello che non si può pagare è spento
        for (int k = 0; k < 2; ++k) {
            bool tokens = k == 1;
            Rectangle b{c.x + 14, c.y + c.height - (tokens ? 50.f : 98.f), c.width - 28, 40};
            bool can = devil_can_pay(app->game, tokens);
            std::string label = devil_free(r) ? "GRATIS" : tokens ? std::to_string(kDevilTokens) + " TOKEN" : "1 CUORE MASSIMO";
            if (devil_free(r) && tokens) continue; // l'Anello del patto: un tasto solo
            if (btn(b, label, can, red, 16)) {
                std::string item = d.item;
                Vector2 from{c.x + c.width / 2, c.y + 70};
                auto deal = [i, item, from, tokens](int slot) {
                    std::vector<Event> events;
                    if (devil_take(app->game, i, &events, slot, tokens)) {
                        handle_events(events);
                        loot_burst({Offer{Goods::Item, item, 1, 0, false}}, from);
                        PlaySound(app->snd.death);
                        save_all();
                    }
                };
                if (needs_slot_choice(r, item)) ask_active_slot(item, deal);
                else deal(-1);
            }
            if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), b))
                ui::tooltip(tokens ? "Token del profilo, come per i break" : "Un cuore in meno per tutta la run", b.x, b.y + b.height + 6);
        }
    }
    draw_room_statue({a.x + a.width - 224 - 92, a.y + 2, 80, 76});
    if (btn({a.x + a.width - 224, a.y + 14, 200, 46}, "ESCI", true, col::panel_hi, 18) || back_pressed()) {
        leave_node(app->game);
        save_all();
    }
}

// L'angel room: due scelte (tre con More options), se ne prende una e l'altra si spegne; si esce con ESCI
void draw_angel_panel(Rectangle a) {
    Run& r = app->game.run;
    Color light{250, 240, 200, 255};
    DrawRectangleRounded(a, 0.08f, 8, Color{60, 56, 48, 255});
    DrawRectangleRoundedLinesEx(a, 0.08f, 8, 2, light);
    float t = float(GetTime());
    ui::text("ANGEL ROOM", a.x + 24, a.y + 18, 36, light, true);
    int n = int(r.angel_offer.size());
    float gap = 16, cw = std::min(300.f, (a.width - 48 - gap * float(std::max(0, n - 1))) / float(std::max(1, n))), ch = 280;
    float x0 = a.x + a.width / 2 - (cw * float(n) + gap * float(n - 1)) / 2;
    for (int i = 0; i < n; ++i) {
        const Offer o = r.angel_offer[size_t(i)];
        Rectangle c{x0 + float(i) * (cw + gap), a.y + 100, cw, ch};
        const ItemDef* d = o.kind == Goods::Item ? item_def(o.item) : nullptr;
        bool hidden = d && blind(r) && r.angel_taken != i;
        draw_offer_card(c, hidden ? "???" : goods_name(o), hidden ? "" : d ? d->desc : goods_tip(o), light, [&](Vector2 p, float s) {
            if (hidden) draw_item_icon("???", p, s, t);
            else draw_goods_icon(o, p, s, t + float(i));
        });
        if (r.angel_taken >= 0 || (d && r.has(o.item))) { // presa questa o l'altra; o già tua
            bool mine = r.angel_taken == i;
            DrawRectangleRounded(c, 0.08f, 8, Fade(BLACK, mine ? 0.3f : 0.6f));
            ui::text_center(mine ? "PRESO" : r.angel_taken >= 0 ? "" : "GIÀ TUO", c.x + c.width / 2, c.y + c.height / 2 - 12, 22,
                            mine ? col::green : col::dim, true);
            continue;
        }
        if (btn({c.x + 14, c.y + c.height - 54, c.width - 28, 42}, "PRENDI", true, col::green, 20)) {
            Vector2 from{c.x + c.width / 2, c.y + 70};
            auto take = [i, o, from](int slot) {
                std::vector<Offer> loot;
                if (!angel_take(app->game, i, &loot, slot)) return;
                loot_burst(loot.empty() ? std::vector<Offer>{o} : loot, from);
                PlaySound(app->snd.fanfare);
                save_all();
            };
            if (o.kind == Goods::Item && needs_slot_choice(r, o.item)) ask_active_slot(o.item, take);
            else take(-1);
            return;
        }
    }
    if (n == 0) ui::text_center("La stanza è vuota.", a.x + a.width / 2, a.y + a.height / 2, 24, light);
    draw_room_statue({a.x + a.width - 224 - 92, a.y + 2, 80, 76});
    if (btn({a.x + a.width - 224, a.y + 14, 200, 46}, "ESCI", true, r.angel_taken >= 0 ? col::green : col::panel_hi, 18) ||
        back_pressed()) {
        angel_leave(app->game);
        save_all();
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
    float t = float(GetTime());
    ui::text("SHOP", a.x + 24, a.y + 18, 36, col::gold, true);
    if (r.has("sconto")) { // la tessera: tutto a -15%
        draw_item_icon("sconto", {a.x + 170, a.y + 38}, 34, t);
        ui::text("-15%", a.x + 194, a.y + 28, 19, col::green, true);
    }
    int cols = 4, rows = (int(r.shop.size()) + cols - 1) / cols;
    float gap = 12, cw = (a.width - 48 - gap * float(cols - 1)) / float(cols);
    float ch = std::min(160.f, (a.height - 76 - 16 - gap * float(rows - 1)) / float(std::max(1, rows))); // tutte le file nel pannello
    for (int i = 0; i < int(r.shop.size()); ++i) {
        const Offer& o = r.shop[size_t(i)];
        Rectangle c{a.x + 24 + float(i % cols) * (cw + gap), a.y + 76 + float(i / cols) * (ch + gap), cw, ch};
        bool hidden = o.kind == Goods::Item && blind(r) && !o.sold;
        draw_offer_card(c, hidden ? "???" : goods_name(o), hidden ? "" : goods_tip(o), goods_color(o), [&](Vector2 p, float s) {
            if (hidden) draw_item_icon("???", p, s, t);
            else draw_goods_icon(o, p, s, t + float(i));
        }, true);
        if (o.sold || (o.kind == Goods::Item && r.has(o.item))) { // già tuo (in una run salvata prima): non si ricompra
            DrawRectangleRounded(c, 0.08f, 8, Fade(col::bg, 0.7f));
            ui::text_center(o.sold ? "VENDUTO" : "GIÀ TUO", c.x + c.width / 2, c.y + c.height / 2 - 12, 22, col::dim, true);
            continue;
        }
        if (price_button({c.x + 12, c.y + c.height - 46, c.width - 24, 36}, shop_price(r, o), r.coins >= shop_price(r, o))) {
            Offer bought = o;
            Vector2 from{c.x + c.width / 2, c.y + 60};
            auto pay = [i, bought, from](int slot) {
                std::vector<Offer> loot;
                if (buy(app->game, i, &loot, slot) == 0) {
                    PlaySound(app->snd.coin);
                    loot_burst(loot.empty() ? std::vector<Offer>{bought} : loot, from);
                    save_all();
                }
            };
            // Un attivo con gli slot pieni: prima si sceglie quale sostituire, e solo dopo si paga
            if (o.kind == Goods::Item && needs_slot_choice(r, o.item)) ask_active_slot(o.item, pay);
            else pay(-1);
        }
    }
    draw_room_statue({a.x + a.width - 224 - 92, a.y + 2, 80, 76});
    if (btn({a.x + a.width - 224, a.y + 14, 200, 46}, "ESCI", true, col::panel_hi, 18) || back_pressed()) {
        leave_node(app->game);
        save_all();
    }
}

void draw_treasure_panel(Rectangle a) {
    Run& r = app->game.run;
    ui::panel(a, col::panel);
    float t = float(GetTime());
    ui::text("TESORO", a.x + 24, a.y + 18, 36, col::green, true);
    int cards = std::max(3, int(r.treasure.size())); // quattro o cinque con Lente e More options
    float gap = 16, cw = (a.width - 48 - gap * float(cards - 1)) / float(cards), ch = 270;
    for (int i = 0; i < int(r.treasure.size()); ++i) {
        const ItemDef* d = item_def(r.treasure[size_t(i)]);
        if (!d) continue;
        std::string id = r.treasure[size_t(i)];
        Rectangle c{a.x + 24 + float(i) * (cw + gap), a.y + 90, cw, ch};
        bool hidden = blind(r) && r.treasure_taken != i;
        draw_offer_card(c, hidden ? "???" : d->name, hidden ? "" : d->desc,
                        hidden ? col::green : d->rarity >= 3 ? col::gold : d->rarity == 2 ? col::purple : col::green,
                        [&](Vector2 p, float s) { draw_item_icon(hidden ? "???" : id, p, s, t + float(i)); });
        if (r.treasure_taken >= 0 || r.has(id)) { // preso questo o un altro; o già tuo (in una run salvata prima)
            bool mine = r.treasure_taken == i;
            DrawRectangleRounded(c, 0.08f, 8, Fade(BLACK, mine ? 0.3f : 0.6f));
            ui::text_center(mine ? "PRESO" : r.treasure_taken >= 0 ? "" : "GIÀ TUO", c.x + c.width / 2, c.y + c.height / 2 - 12, 22,
                            mine ? col::green : col::dim, true);
            continue;
        }
        if (btn({c.x + 14, c.y + c.height - 54, c.width - 28, 42}, "PRENDI", true, col::green, 20)) {
            Vector2 from{c.x + c.width / 2, c.y + 70};
            auto take = [i, id, from](int slot) {
                if (!take_treasure(app->game, i, slot)) return;
                loot_burst({Offer{Goods::Item, id, 1, 0, false}}, from);
                PlaySound(app->snd.coin);
                save_all();
            };
            if (needs_slot_choice(r, id)) ask_active_slot(id, take);
            else take(-1);
            return;
        }
    }
    draw_room_statue({a.x + a.width - 224 - 92, a.y + 2, 80, 76});
    if (btn({a.x + a.width - 224, a.y + 14, 200, 46}, "ESCI", true, r.treasure_taken >= 0 ? col::green : col::panel_hi, 18) ||
        back_pressed()) {
        leave_node(app->game);
        save_all();
    }
}

// Inventario in basso: l'attivo e i passivi in icone, con nome e descrizione al passaggio del mouse
void draw_inventory(Rectangle a, double now) {
    Run& r = app->game.run;
    float x = a.x, y = a.y + 22, t = float(GetTime());
    hud_target(Goods::Item, {a.x + 40, y + 30});
    for (int s = 0; s < 2; ++s)
        if (!r.slot_item(s).empty()) {
            draw_active_button({x, y, 132, 58}, now, s);
            x += 144;
        }
    for (size_t i = 0; i < r.items.size(); ++i) {
        const ItemDef* d = item_def(r.items[i]);
        if (!d || x + 52 > a.x + a.width) continue;
        Rectangle c{x, y + 4, 50, 50};
        bool hover = CheckCollisionPointRec(GetMousePosition(), c);
        DrawRectangleRounded(c, 0.25f, 8, hover ? col::line : col::panel_hi);
        draw_item_icon(r.items[i], {c.x + 25, c.y + 25}, 40, t + float(i));
        if (hover) ui::tooltip(d->name + ": " + d->desc, std::min(c.x, app_width() - 60 - ui::measure(d->name + ": " + d->desc, 16).x), c.y - 34);
        x += 58;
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

// L'item attivo: la sua icona su un tasto, con le tacche della carica sotto
void draw_active_button(Rectangle r, double now, int slot) {
    Run& run = app->game.run;
    const std::string& id = run.slot_item(slot);
    const ItemDef* d = item_def(id);
    if (!d) return;
    bool ok = can_use_active(app->game, now, slot);
    int max = active_max_charge(run, slot);
    int charge = run.slot_charge(slot);
    if (btn(r, "", ok, col::purple, 17)) {
        if (id == kEscItem) app->esc_slot = slot; // chiede conferma
        else {
            std::vector<Offer> loot;
            double score = run.score_unlocked;
            int tokens = run.tokens_earned;
            if (use_active(app->game, now, slot, &loot)) {
                PlaySound(app->snd.coin);
                if (id == "redenzione") { // il lampo dorato, e quello che si incassa vola nella barra in alto
                    app->redemption_t0 = GetTime();
                    std::vector<Offer> cashed;
                    if (app->game.run.score_unlocked > score + 0.5) cashed.push_back({Goods::Score, "", int(app->game.run.score_unlocked - score)});
                    if (app->game.run.tokens_earned > tokens) cashed.push_back({Goods::Token, "", app->game.run.tokens_earned - tokens});
                    if (!cashed.empty()) loot_burst(cashed, {app_width() / 2, float(GetScreenHeight()) / 2});
                } else if (id == "void") { // le carte cadono nel buco nero, che poi sputa il premio
                    Rectangle a = map_area();
                    app->void_t0 = GetTime();
                    app->void_at = {a.x + a.width / 2, a.y + a.height / 2};
                    if (!loot.empty()) app->void_loot = loot;
                } else if (!loot.empty()) {
                    loot_burst(loot, {r.x + r.width / 2, r.y + r.height / 2});
                }
                show_toast(d->name + " usata");
                save_all();
            }
        }
    }
    draw_item_icon(id, {r.x + r.width / 2, r.y + r.height / 2 - 5}, r.height - 18, float(GetTime()));
    if (!ok) DrawRectangleRounded({r.x, r.y, r.width, r.height - 12}, 0.3f, 8, Fade(col::bg, 0.45f));
    if (id == "blood_thirst") { // al posto delle tacche, il mezzo cuore che costa
        float hx = r.x + r.width / 2, hy = r.y + r.height - 7, h = 5;
        DrawCircleV({hx - h * 0.5f, hy - h * 0.4f}, h * 0.55f, col::red);
        DrawTriangle({hx - h * 1.05f, hy - h * 0.2f}, {hx, hy + h * 0.9f}, {hx, hy - h * 0.4f}, col::red);
    } else if (max > 0) {
        float seg = (r.width - 16 - 4 * float(max - 1)) / float(max);
        for (int i = 0; i < max; ++i)
            DrawRectangle(int(r.x + 8 + float(i) * (seg + 4)), int(r.y + r.height - 9), int(seg), 5,
                          i < charge ? col::gold : col::bg);
    }
    if (CheckCollisionPointRec(GetMousePosition(), r)) {
        std::string tip = d->name + ": " + d->desc + (charge < max ? "  (carica " + std::to_string(charge) + "/" + std::to_string(max) + ")" : "");
        if ((id == "king_crimson" && run.crimson_floor == run.floor) || (id == "false_redemption" && run.false_redemption_floor == run.floor))
            tip += "  (già usato in questo piano)";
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
    Color c = t < kChooseGrace - 60 ? col::green : t < kChooseGrace ? col::orange : col::red;
    ui::text("TRA LE STANZE", x, top + 4, 18, col::dim, true);
    // Solo il conto alla rovescia verso l'allarme; scaduto, da quanto
    ui::clock(t < kChooseGrace ? ui::fmt_left(kChooseGrace - t) : "+" + ui::fmt_time(t - kChooseGrace), x, top + 28, 72, c);
    if (t >= kChooseGrace) ui::text_wrapped("Tempo scaduto: non perdi niente, ma entra in una stanza", x, top + 112, w, 18, c, 2);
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
    else if (node_locked(r)) draw_lock_panel(a);
    else if (n && n->type == NodeType::Break && break_peek == break_key(r)) { // la mappa, solo da guardare
        draw_map(now);
        if (btn({a.x + a.width / 2 - 180, a.y + a.height - 76, 360, 56}, "TORNA ALLA BREAK ROOM", true, col::blue, 20) || back_pressed()) break_peek.clear();
    } else if (n && n->type == NodeType::Break) draw_break_panel(now, a);
    else if (n && n->type == NodeType::Event) draw_event_panel(a);
    else if (n && n->type == NodeType::Gamble) draw_gamble_panel(a, now);
    else if (n && n->type == NodeType::Devil) draw_devil_panel(a);
    else if (n && n->type == NodeType::Shop) draw_shop_panel(a);
    else if (n && n->type == NodeType::Treasure) draw_treasure_panel(a);
    else if (n && n->type == NodeType::Bedroom) draw_bedroom_panel(now, a);
    else draw_map(now);
    draw_inventory({a.x, H - 108, a.width, 100}, now);
}

void draw_offer_card(Rectangle c, const std::string& title, const std::string& desc, Color accent,
                     const std::function<void(Vector2, float)>& icon, bool tip) {
    bool hover = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), c);
    ui::panel(c, col::panel_hi);
    DrawRectangleRounded({c.x, c.y, c.width, 6}, 1, 4, accent);
    float y = c.y + 16;
    if (icon) {
        float s = tip ? std::min(64.f, c.height - 96) : std::min(88.f, c.height * 0.36f);
        icon({c.x + c.width / 2, y + s / 2 + (hover ? -3.f : 0.f)}, s * (hover ? 1.1f : 1.f)); // sotto il mouse si alza
        y += s + 8;
    }
    ui::clip_begin(int(c.x + 8), int(c.y + 8), int(c.width - 16), int(c.height - 16));
    ui::text_center(ui::ellipsize(title, c.width - 20, icon ? 17 : 20, true), c.x + c.width / 2, y, icon ? 17 : 20, col::text, true);
    if (!tip && !desc.empty()) ui::text_wrapped(desc, c.x + 14, y + (icon ? 28 : 30), c.width - 28, 15, col::dim, 4);
    ui::clip_end();
    if (tip && hover && !desc.empty()) ui::tooltip(desc, c.x, c.y + c.height + 6);
}

bool price_button(Rectangle r, int price, bool enabled, Color base) {
    std::string label = std::to_string(price);
    bool clicked = btn(r, label + "     ", enabled, base, 17);
    float w = ui::measure(label + "     ", 17, true).x;
    draw_goods_icon(Offer{Goods::Coins, "", 1, 0, false}, {r.x + r.width / 2 + w / 2 - 10, r.y + r.height / 2}, std::min(24.f, r.height - 10), float(GetTime()));
    return clicked;
}

// ---------------------------------------------------------------- scelta dello slot attivo

void ask_active_slot(const std::string& item, std::function<void(int)> done) {
    app->slot_item = item;
    app->slot_done = std::move(done);
}

// Aperta per un attivo comprato o scelto, o per uno ricevuto senza sceglierlo (fuori dalle stanze, finiti i riepiloghi)
bool active_choice_open() {
    if (app->screen != Screen::Run || !app->has_run) return false;
    const Run& r = app->game.run;
    if (!app->slot_item.empty() || app->esc_slot >= 0) return true;
    return !r.pending_active.empty() && app->overlay == Overlay::None &&
           (r.phase == Phase::Intermezzo || r.phase == Phase::Completed || r.phase == Phase::Checkpoint);
}

void draw_active_choice(double now) {
    if (!active_choice_open()) return;
    Run& r = app->game.run;
    if (app->esc_slot >= 0) { // Esc key: si chiude la run come vinta?
        float W = app_width(), H = float(GetScreenHeight()), cx = W / 2;
        DrawRectangle(0, 0, int(W), int(H), Fade(BLACK, 0.7f));
        Rectangle p{cx - 320, H / 2 - 160, 640, 320};
        ui::panel(p, col::panel);
        DrawRectangleRoundedLinesEx(p, 0.06f, 8, 2, col::gold);
        draw_item_icon(kEscItem, {cx, p.y + 70}, 80, float(GetTime()));
        ui::text_center("CHIUDERE LA RUN COME VINTA?", cx, p.y + 124, 26, col::gold, true);
        ui::text_center("Le stanze e i boss non fatti non danno niente. Esc key sparisce.", cx, p.y + 164, 17, col::dim);
        if (btn({cx - 250, p.y + 220, 240, 56}, "SÌ, HO VINTO", true, col::gold, 20)) {
            int slot = app->esc_slot;
            app->esc_slot = -1;
            if (use_active(app->game, now, slot)) {
                PlaySound(app->snd.fanfare);
                spawn_confetti(180);
                save_all();
            }
            return;
        }
        if (btn({cx + 10, p.y + 220, 240, 56}, "ANNULLA", true, col::panel_hi, 20) || back_pressed()) app->esc_slot = -1;
        return;
    }
    bool pending = app->slot_item.empty();
    std::string item = pending ? r.pending_active.front() : app->slot_item;
    const ItemDef* d = item_def(item);
    float W = app_width(), H = float(GetScreenHeight()), cx = W / 2, t = float(GetTime());
    DrawRectangle(0, 0, int(W), int(H), Fade(BLACK, 0.7f));
    int slots = active_slots(r);
    float pw = 640, ph = 250 + 70 * float(slots + 1);
    Rectangle p{cx - pw / 2, H / 2 - ph / 2, pw, ph};
    ui::panel(p, col::panel);
    DrawRectangleRoundedLinesEx(p, 0.06f, 8, 2, col::purple);
    float y = p.y + 24;
    ui::text_center(pending ? "UN ATTIVO NUOVO" : "QUALE SOSTITUIRE?", cx, y, 28, col::purple, true);
    y += 50;
    draw_item_icon(item, {cx, y + 40}, 76, t);
    y += 92;
    ui::text_center(d ? d->name : item, cx, y, 22, col::text, true);
    y += 30;
    if (d) y += ui::text_wrapped(d->desc, p.x + 40, y, pw - 80, 16, col::dim, 2);
    y += 18;
    auto finish = [&](int slot) {
        if (pending) place_active(app->game, slot), save_all();
        else {
            auto done = std::move(app->slot_done);
            app->slot_item.clear();
            app->slot_done = nullptr;
            if (slot >= 0 && done) done(slot);
        }
    };
    float bw = pw - 120, bx = cx - bw / 2;
    for (int s = 0; s < slots; ++s) {
        const ItemDef* old = item_def(r.slot_item(s));
        Rectangle b{bx, y, bw, 56};
        if (btn(b, "AL POSTO DI " + (old ? old->name : r.slot_item(s)), true, col::purple, 20)) {
            finish(s);
            return;
        }
        y += 68;
    }
    if (btn({bx, y, bw, 52}, pending ? "LASCIALO QUI" : "ANNULLA", true, col::panel_hi, 19) || back_pressed()) finish(-1);
}

// ---------------------------------------------------------------- le bombe

void bomb_target(Target t, Rectangle r) {
    app->bomb_targets.push_back({t, r});
    if (!app->bomb_drag || !CheckCollisionPointRec(GetMousePosition(), r)) return;
    bool ok = can_explode(app->game.run, t);
    float pulse = 0.5f + 0.5f * std::sin(float(GetTime()) * 10);
    DrawRectangleRounded(r, 0.12f, 8, Fade(ok ? col::orange : col::dim, 0.18f + 0.12f * pulse));
    DrawRectangleRoundedLinesEx(r, 0.12f, 8, 3, Fade(ok ? col::orange : col::dim, 0.7f + 0.3f * pulse));
}

void draw_room_statue(Rectangle slot) {
    const Run& r = app->game.run;
    Statue st = statue_here(r);
    if (st == Statue::None) return;
    float s = std::min(slot.width, slot.height);
    draw_statue(st, {slot.x + slot.width / 2, slot.y + slot.height / 2}, s, float(GetTime()), is_exploded(r, Target::Statue));
    bomb_target(Target::Statue, slot);
}

namespace {
// L'esplosione: un lampo, l'onda d'urto che si allarga, le schegge che cadono, il fumo che sale e svanisce (~1 secondo)
void draw_booms() {
    double now = GetTime();
    for (const auto& b : app->booms) {
        float a = float(now - b.t0);
        if (a < 0.12f) DrawCircleV(b.p, 60 + a * 400, Fade(WHITE, 1 - a / 0.12f));
        if (a < 0.55f) {
            float rr = 20 + a / 0.55f * 160;
            DrawRing(b.p, rr - 6, rr, 0, 360, 48, Fade(Color{255, 190, 90, 255}, 1 - a / 0.55f));
        }
        if (a < 0.35f) DrawCircleV(b.p, 50 * (1 - a / 0.35f), Fade(Color{255, 140, 40, 255}, 0.9f));
        for (int i = 0; i < 14; ++i) { // le schegge
            float ang = float(i) * 0.4488f + float(i % 3) * 0.2f, v = 220 + float(i % 4) * 70;
            Vector2 q{b.p.x + std::cos(ang) * v * a, b.p.y + std::sin(ang) * v * a + 380 * a * a};
            if (a < 1.f) DrawRectanglePro({q.x, q.y, 7, 4}, {3.5f, 2}, a * 720 + float(i) * 40, Fade(Color{90, 80, 76, 255}, 1 - a));
        }
        for (int i = 0; i < 6; ++i) { // il fumo
            float q = (a - 0.15f) / 0.95f;
            if (q <= 0 || q >= 1) continue;
            DrawCircleV({b.p.x + (float(i) - 2.5f) * 14 + std::sin(a * 3 + float(i)) * 6, b.p.y - q * 90 - float(i % 2) * 10},
                        14 + q * 26, Fade(Color{110, 106, 110, 255}, 0.55f * (1 - q)));
        }
    }
    std::erase_if(app->booms, [now](const App::Boom& b) { return now - b.t0 > 1.2; });
}
} // namespace

namespace {
void draw_effects() {
    double t = GetTime();
    float W = app_width(), H = float(GetScreenHeight());
    // Redenzione: un lampo dorato sulla stanza e la scritta, per un secondo e mezzo
    float a = float(t - app->redemption_t0);
    if (a >= 0 && a < 1.5f) {
        DrawRectangle(0, 0, int(W), int(H), Fade(Color{255, 215, 110, 255}, 0.45f * (1 - a / 1.5f)));
        float s = 64 + a * 20;
        ui::text_center("REDENZIONE", W / 2 + 3, H / 2 - s / 2 + 3, s, Fade(BLACK, 0.5f * (1 - a / 1.5f)), true);
        ui::text_center("REDENZIONE", W / 2, H / 2 - s / 2, s, Fade(col::gold, 1 - a / 1.5f), true);
    }
    // Void: le carte si piegano verso il buco nero e ci cadono (0,9 s); poi il premio esce
    float v = float(t - app->void_t0);
    if (v >= 0 && v < 1.4f) {
        Vector2 c = app->void_at;
        float r = v < 0.9f ? 20 + v * 60 : 74 * (1 - (v - 0.9f) / 0.5f);
        for (int k = 0; k < 3; ++k)
            DrawRing(c, r * (1.2f + 0.3f * float(k)), r * (1.35f + 0.3f * float(k)), float(t) * 200 + float(k) * 120,
                     float(t) * 200 + float(k) * 120 + 220, 32, Fade(Color{150, 90, 220, 255}, 0.7f - 0.2f * float(k)));
        DrawCircleV(c, r, BLACK);
        if (v < 0.9f)
            for (int i = 0; i < 8; ++i) { // le carte, a spirale verso il centro
                float q = v / 0.9f, ang = float(i) * 0.785f + q * 5;
                float d = (1 - q) * 300;
                Vector2 p{c.x + std::cos(ang) * d, c.y + std::sin(ang) * d * 0.6f};
                DrawRectanglePro({p.x, p.y, 46 * (1 - q * 0.8f), 64 * (1 - q * 0.8f)}, {23 * (1 - q * 0.8f), 32 * (1 - q * 0.8f)}, ang * 57.3f + q * 360,
                                 Fade(col::panel_hi, 1 - q * 0.5f));
            }
        if (v >= 0.9f && !app->void_loot.empty()) {
            loot_burst(app->void_loot, c);
            app->void_loot.clear();
        }
    }
}
} // namespace

void draw_bomb_drag(double now) {
    draw_effects();
    draw_booms();
    if (!app->bomb_drag) return;
    Run& r = app->game.run;
    Vector2 m = GetMousePosition();
    // La bomba segue il mouse, con la miccia che sfavilla
    draw_goods_icon(Offer{Goods::Bomb, "", 1, 0, false}, m, 46, float(GetTime()));
    for (int i = 0; i < 6; ++i) {
        float a = float(GetTime()) * 9 + float(i) * 1.05f;
        float d = 6 + std::fmod(float(GetTime()) * 40 + float(i) * 5, 14.f);
        DrawCircleV({m.x + 14 + std::cos(a) * d, m.y - 22 + std::sin(a) * d}, 2.2f, i % 2 ? col::gold : col::orange);
    }
    if (!IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) return;
    app->bomb_drag = false;
    for (const auto& [t, rect] : app->bomb_targets) {
        if (!CheckCollisionPointRec(m, rect)) continue;
        if (!can_explode(r, t)) break; // fuori da un bersaglio (o una bomba sola sull'idolo): la bomba torna al suo posto
        std::vector<Offer> loot;
        std::vector<Event> events;
        std::string text = explode(app->game, t, now, &loot, &events);
        if (text.empty()) break;
        Vector2 c{rect.x + rect.width / 2, rect.y + rect.height / 2};
        app->booms.push_back({c, GetTime()});
        PlaySound(app->snd.boom);
        handle_events(events);
        if (!loot.empty()) loot_burst(loot, c);
        show_toast(text, 5);
        save_all();
        break;
    }
}

} // namespace sapp
