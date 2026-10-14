// La mappa del piano tra una stanza e l'altra, e i nodi che non sono stanze: break room, shop, tesoro.
#include <algorithm>
#include <cmath>

#include "ui/app_state.hpp"

namespace sapp {

namespace {

struct NodeLook {
    Color color;
    std::string icon;
    std::string title;
    std::string info;
};

NodeLook look(const Node& n) {
    switch (n.type) {
    case NodeType::Boss: return {col::purple, "B", "Boss del piano", "Prova d'esame  ·  3 token  ·  ricompense grandi"};
    case NodeType::Break: return {col::blue, "Z", "Break room", "Qui si spendono i token: 10 minuti ciascuno"};
    case NodeType::Shop: return {col::gold, "$", "Shop", "Item, pickup e contenitori in cambio di coins"};
    case NodeType::Treasure: return {col::green, "*", "Tesoro", "Scegli un item tra tre"};
    case NodeType::Enemy:
        break;
    }
    bool big = n.size == RoomSize::Big;
    NodeLook l{big ? col::orange : col::red, big ? "!!" : "?", big ? "Stanza grande" : "Stanza nemico",
               big ? "Obiettivo più lungo  ·  2 token" : "1 token"};
    if (app->game.run.has("mappa")) {
        // La Mappa rivela il tipo
        switch (predict_kind(app->game, n)) {
        case RoomKind::Theory: l.icon = "Te", l.info += "  ·  teoria"; break;
        case RoomKind::Exercises: l.icon = "Es", l.info += "  ·  esercizi"; break;
        case RoomKind::Hardcore: l.icon = "Hc", l.info += "  ·  hardcore"; break;
        }
    } else {
        l.info += "  ·  teoria o esercizi?";
    }
    return l;
}

Rectangle map_area() {
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    return {356, 116, W - 372, H - 116 - 124};
}

Vector2 node_pos(const Node& n, int layers, Rectangle a) {
    float dx = a.width / float(std::max(1, layers));
    float dy = a.height / 4.f;
    return {a.x + dx * (float(n.layer) + 0.5f), a.y + dy * (n.lane + 0.5f)};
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
        float rad = n.type == NodeType::Boss ? 30.f : 22.f;
        bool choice = is_choice(i);
        bool past = n.layer < cur_layer || (n.layer == cur_layer && i != r.node);
        Color c = past ? ColorBrightness(l.color, -0.65f) : l.color;
        if (choice) DrawCircleV(p, rad + 7 + pulse * 4, Fade(col::gold, 0.45f));
        if (i == r.node) DrawCircleV(p, rad + 6, col::text);
        DrawCircleV(p, rad, c);
        ui::text_center(l.icon, p.x, p.y - 11, l.icon.size() > 1 ? 18.f : 22.f,
                        past ? col::dim : (l.color.r + l.color.g > 380 ? col::bg : col::text), true);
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
            SetMouseCursor(MOUSE_CURSOR_POINTING_HAND);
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
        skip_break_room(app->game, now);
        save_all();
    }
    if (tk == 0) ui::text_center("Nessun token disponibile", cx, y + 70, 17, col::dim);
}

void draw_offer_card(Rectangle c, const std::string& title, const std::string& desc, Color accent) {
    ui::panel(c, col::panel_hi);
    DrawRectangleRounded({c.x, c.y, c.width, 6}, 1, 4, accent);
    BeginScissorMode(int(c.x + 10), int(c.y + 10), int(c.width - 20), int(c.height - 20));
    ui::text(title, c.x + 14, c.y + 16, 20, col::text, true);
    ui::text_wrapped(desc, c.x + 14, c.y + 46, c.width - 28, 15, col::dim, 3);
    EndScissorMode();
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
    case Goods::Score: return "Minuti per il meta shop, incassati a fine run.";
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
    ui::text("TESORO", a.x + 24, a.y + 18, 36, col::green, true);
    ui::text("Scegli un item: gli altri restano qui.", a.x + 190, a.y + 30, 19, col::text);
    float gap = 16, cw = (a.width - 48 - gap * 2) / 3, ch = 220;
    for (int i = 0; i < int(r.treasure.size()); ++i) {
        const ItemDef* d = item_def(r.treasure[size_t(i)]);
        if (!d) continue;
        Rectangle c{a.x + 24 + float(i) * (cw + gap), a.y + 90, cw, ch};
        std::string kind = d->active ? "Attivo (" + std::to_string(d->charge) + " stanze)" : "Passivo";
        draw_offer_card(c, d->name, kind + "\n" + d->desc, d->rarity >= 3 ? col::gold : d->rarity == 2 ? col::purple : col::green);
        if (btn({c.x + 14, c.y + c.height - 54, c.width - 28, 42}, "PRENDI", true, col::green, 20)) {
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
        float tx = std::min(r.x, float(GetScreenWidth()) - m.x - 40);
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
    ui::text(ui::fmt_time(t), x, top + 28, 72, c, true);
    std::string info;
    if (t < kChooseGrace) info = "Reward pieni ancora per " + ui::fmt_time(kChooseGrace - t);
    else if (t < kQuarterAt) info = "Reward al " + std::to_string(int(m * 100)) + "%, un quarto tra " + ui::fmt_time(kQuarterAt - t);
    else info = "Reward a un quarto, run persa tra " + ui::fmt_time(kLostAt - t);
    ui::text_wrapped(info, x, top + 112, w, 18, c, 2);
    draw_secondary_actions(now, top + 170, true, x, w);

    Rectangle a = map_area();
    const Node* n = r.current_node();
    if (n && n->type == NodeType::Break) draw_break_panel(now, a);
    else if (n && n->type == NodeType::Shop) draw_shop_panel(a);
    else if (n && n->type == NodeType::Treasure) draw_treasure_panel(a);
    else draw_map(now);
    draw_inventory({a.x, H - 108, a.width, 100}, now);
}

} // namespace sapp
