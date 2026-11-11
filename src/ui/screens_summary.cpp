// Il riepilogo dello studio (DESIGN.md §15.4): nel menu un riquadro con la giornata di oggi; un clic apre la pagina
// intera, con i numeri, i grafici e di cosa si è studiato, per giorno, settimana, mese, anno o da sempre. I conti sono
// in core/summary.hpp; qui si leggono le schede di tutti i world e si disegna.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>

#include "core/summary.hpp"
#include "ui/app_state.hpp"

namespace sapp {

namespace {

// Le voci del tempo, nell'ordine in cui si impilano nelle barre, con il loro colore
struct Slice {
    const char* name;
    Color color;
};
const Slice kSlices[] = {{"Teoria", col::blue},          {"Esercizi", col::orange},        {"Lettura esercizi", col::purple},
                         {"Prove", col::red},            {"Autocorrezione", col::green},   {"Stanze interrotte", col::dim}};
constexpr int kSliceCount = 6;

struct Data {
    double at = -1e9;
    std::vector<StudyItem> items;
    StudyEvents events;
    double first = 0; // la voce più vecchia
};

// Le schede di tutti i world e il registro: si rileggono ogni tanto (una stanza appena finita deve comparire)
Data& data(double now) {
    static Data d;
    if (now - d.at < 20) return d;
    d = Data{};
    d.at = now;
    for (const auto& w : app->worlds) {
        if (!w.built) continue;
        for (const char* kind : {kHistoryRooms, kHistoryExams})
            for (const auto& e : load_history(w.dir, kind)) d.items.push_back(study_item(w.dir, e.data));
    }
    d.events = load_study_events(app->log_path);
    for (const auto& it : d.items) d.first = d.first > 0 ? std::min(d.first, it.t - it.seconds - it.correction) : it.t - it.seconds - it.correction;
    for (const auto& [t, s] : d.events.interrupted) d.first = d.first > 0 ? std::min(d.first, t - s) : t - s;
    return d;
}

// "45 min", "2 h 05 min": preciso al minuto (fmt_duration arrotonda a 5 e a 10, qui i minuti contano)
std::string hm(double seconds) {
    int m = int(std::lround(seconds / 60));
    if (m < 60) return std::to_string(m) + " min";
    return std::to_string(m / 60) + " h " + (m % 60 < 10 ? "0" : "") + std::to_string(m % 60) + " min";
}

// Quanto di ogni voce cade in [from, to): una stanza a cavallo di due ore (o di due giorni) si divide in proporzione
struct Parts {
    double v[kSliceCount] = {0, 0, 0, 0, 0, 0};
    double distracted = 0;
    double total() const {
        double s = 0;
        for (double x : v) s += x;
        return s;
    }
};
Parts parts_in(const Data& d, double from, double to) {
    Parts p;
    auto share = [&](double end, double length) {
        if (length <= 0) return end >= from && end < to ? 1.0 : 0.0;
        return std::max(0.0, std::min(end, to) - std::max(end - length, from)) / length;
    };
    for (const auto& it : d.items) {
        double f = share(it.t, it.seconds + it.correction);
        if (f <= 0) continue;
        if (it.kind == StudyKind::NotStudied) {
            p.distracted += f * it.distracted; // tutto distrazione: non sta tra le voci dello studio
            continue;
        }
        int slot = it.kind == StudyKind::Theory ? 0 : it.kind == StudyKind::Reading ? 2 : it.kind == StudyKind::Exam ? 3 : 1;
        p.v[slot] += f * it.seconds;
        p.v[4] += f * it.correction;
        p.distracted += f * it.distracted;
    }
    for (const auto& [t, s] : d.events.interrupted) p.v[5] += share(t, s) * s;
    return p;
}

// Lo studio di un pezzo del periodo come barra impilata. hours: in ore (se no in minuti)
ChartBar study_bar(const Data& d, const Span& b, bool hours) {
    Parts p = parts_in(d, b.from, b.to);
    double unit = hours ? 3600 : 60;
    ChartBar bar;
    bar.label = b.tick;
    for (int i = 0; i < kSliceCount; ++i) bar.parts.push_back({p.v[i] / unit, kSlices[i].color});
    if (p.total() > 0) {
        bar.tip = b.tick + "  ·  " + hm(p.total());
        for (int i = 0; i < kSliceCount; ++i)
            if (p.v[i] >= 30) bar.tip += std::string("  ·  ") + kSlices[i].name + " " + hm(p.v[i]);
    }
    return bar;
}

Period g_period = Period::Day;
int g_back = 0; // quanti periodi fa
std::map<std::string, World> g_worlds; // i world letti per i nomi degli argomenti (finché la pagina è aperta)

const World* world_for(const std::string& dir) {
    if (app->has_world && app->world.dir == dir) return &app->world;
    auto it = g_worlds.find(dir);
    if (it == g_worlds.end()) {
        World w;
        try {
            w = load_world(dir);
        } catch (const std::exception&) {
        }
        it = g_worlds.emplace(dir, std::move(w)).first;
    }
    return &it->second;
}

// Il tempo per argomento di un world nel periodo: la teoria per le quote della stanza, gli esercizi divisi tra i loro
struct TopicTime {
    std::string title;
    double seconds = 0;
};
std::vector<TopicTime> topic_times(const Data& d, const std::string& dir, double from, double to) {
    const World* w = world_for(dir);
    std::map<std::string, double> by;
    for (const auto& it : d.items) {
        if (it.world != dir || it.t < from || it.t >= to || it.kind == StudyKind::NotStudied) continue;
        double all = it.seconds + it.correction;
        if (!it.topics.empty()) {
            for (const auto& [topic, q] : it.topics) by[topic] += all * q;
        } else if (!it.exercises.empty()) {
            for (const auto& id : it.exercises) {
                const Exercise* e = w->exercise(id);
                by[e ? exercise_topic(*w, *e) : std::string()] += all / double(it.exercises.size());
            }
        } else {
            by[""] += all;
        }
    }
    std::vector<TopicTime> out;
    for (const auto& [id, seconds] : by) {
        std::string title = id.empty() ? "Altro" : id;
        for (const auto& t : w->topics)
            if (t.id == id) title = t.id + "  " + t.title;
        out.push_back({title, seconds});
    }
    std::sort(out.begin(), out.end(), [](const TopicTime& a, const TopicTime& b) { return a.seconds > b.seconds; });
    return out;
}

// ---------------------------------------------------------------- la serie di giorni di fila

// La serie di adesso (per le prove: STUDIFY_STREAK=<giorni> la finge)
Streak streak_now(const Data& d, double now) {
    Streak s = study_streak(d.items, d.events, now);
    if (const char* fake = std::getenv("STUDIFY_STREAK")) s.current = std::atoi(fake), s.best = std::max(s.best, s.current), s.today = true;
    return s;
}

// Una fiamma: cerchi dalla base alla punta, sempre più piccoli, che ondeggiano
void flame(float cx, float base, float h, float w, float t, Color c, float seed) {
    const int n = 14;
    for (int i = 0; i < n; ++i) {
        float u = float(i) / float(n - 1);
        float r = w / 2 * std::pow(1 - u, 0.7f) * (0.88f + 0.12f * std::sin(t * 9 + seed + u * 4));
        float x = cx + std::sin(t * 5 + seed + u * 3.5f) * w * 0.22f * u;
        DrawCircleV({x, base - w / 2 - u * (h - w / 2)}, std::max(r, 1.f), c);
    }
}

// Faville che salgono da (cx, base)
void sparks(float cx, float base, float s, float t, int count, Color c, float alpha) {
    for (int k = 0; k < count; ++k) {
        float u = std::fmod(t * 0.6f + float(k) / float(count), 1.f);
        DrawCircleV({cx + std::sin(float(k) * 2.1f + u * 4) * s * 0.32f, base - s * 0.2f - u * s}, std::max(1.f, s * 0.03f), Fade(c, alpha * (1 - u)));
    }
}

// L'emblema di un traguardo, alto circa s e centrato in (cx, cy): dalla brace alla supernova, ognuno si muove a modo suo
void draw_streak_emblem(float cx, float cy, float s, int tier, float t, float alpha = 1) {
    auto A = [&](Color c, float a = 1) { return Fade(c, alpha * a); };
    const Color deep{200, 50, 30, 255}, hot{255, 236, 150, 255}, sky{90, 190, 255, 255};
    float base = cy + s / 2;
    switch (tier) {
    case 0: // Brace: carboni scuri che respirano
        for (int k = -1; k <= 1; ++k) DrawCircleV({cx + float(k) * s * 0.2f, base - s * 0.22f - (k == 0 ? s * 0.1f : 0)}, s * 0.17f, A(Color{62, 52, 52, 255}));
        DrawCircleV({cx, base - s * 0.26f}, s * 0.12f, A(deep, 0.35f + 0.25f * std::sin(t * 2)));
        break;
    case 1: // Scintilla
        DrawCircleV({cx, cy}, s * 0.32f, A(col::gold, 0.15f + 0.08f * std::sin(t * 7)));
        DrawCircleV({cx, cy}, s * 0.11f, A(hot));
        for (int k = 0; k < 6; ++k) {
            float u = std::fmod(t * 0.9f + float(k) * 0.17f, 1.f), a = float(k) * 1.05f + t;
            DrawCircleV({cx + std::cos(a) * s * 0.42f * u, cy + std::sin(a) * s * 0.42f * u}, s * 0.035f, A(col::gold, 1 - u));
        }
        break;
    case 2: // Fiammella
        flame(cx, base, s * 0.7f, s * 0.38f, t, A(col::orange), 0);
        flame(cx, base - s * 0.04f, s * 0.4f, s * 0.2f, t, A(hot), 2);
        break;
    case 3: // Fuoco
        flame(cx, base, s * 0.98f, s * 0.54f, t, A(deep), 0);
        flame(cx, base - s * 0.03f, s * 0.72f, s * 0.38f, t, A(col::orange), 1);
        flame(cx, base - s * 0.06f, s * 0.42f, s * 0.2f, t, A(hot), 2);
        break;
    case 4: // Falò: la legna, tre fiamme, le faville
        DrawLineEx({cx - s * 0.42f, base - s * 0.02f}, {cx + s * 0.34f, base - s * 0.2f}, s * 0.1f, A(Color{110, 70, 40, 255}));
        DrawLineEx({cx + s * 0.42f, base - s * 0.02f}, {cx - s * 0.34f, base - s * 0.2f}, s * 0.1f, A(Color{90, 56, 32, 255}));
        flame(cx - s * 0.2f, base - s * 0.08f, s * 0.6f, s * 0.3f, t, A(deep), 3);
        flame(cx + s * 0.2f, base - s * 0.08f, s * 0.64f, s * 0.3f, t, A(deep), 5);
        flame(cx, base - s * 0.08f, s * 0.92f, s * 0.46f, t, A(col::orange), 0);
        flame(cx, base - s * 0.12f, s * 0.5f, s * 0.22f, t, A(hot), 2);
        sparks(cx, base, s, t, 6, col::gold, alpha);
        break;
    case 5: // Incendio: un muro di fiamme
        DrawCircleV({cx, cy}, s * 0.62f, A(deep, 0.14f + 0.05f * std::sin(t * 5)));
        for (int k = -2; k <= 2; ++k)
            flame(cx + float(k) * s * 0.2f, base, s * (1.05f - 0.14f * float(std::abs(k))), s * 0.4f, t * 1.3f, A(k % 2 ? deep : col::red), float(k) * 1.7f);
        for (int k = -1; k <= 1; ++k) flame(cx + float(k) * s * 0.2f, base - s * 0.03f, s * (0.74f - 0.1f * float(std::abs(k))), s * 0.3f, t * 1.3f, A(col::orange), float(k) + 4);
        flame(cx, base - s * 0.06f, s * 0.46f, s * 0.2f, t * 1.3f, A(WHITE), 2);
        sparks(cx, base, s * 1.15f, t * 1.4f, 10, hot, alpha);
        break;
    case 6: { // Cometa: la testa bianca e la coda azzurra
        float bob = std::sin(t * 2.2f) * s * 0.05f;
        Vector2 head{cx + s * 0.2f, cy - s * 0.18f + bob};
        for (int i = 16; i >= 1; --i) {
            float u = float(i) / 16;
            DrawCircleV({head.x - u * s * 0.72f + std::sin(t * 6 + u * 5) * s * 0.03f * u, head.y + u * s * 0.6f}, s * 0.2f * (1 - u * 0.8f), A(sky, 0.6f * (1 - u)));
        }
        DrawCircleV(head, s * 0.3f, A(sky, 0.25f + 0.1f * std::sin(t * 8)));
        DrawCircleV(head, s * 0.2f, A(sky));
        DrawCircleV(head, s * 0.12f, A(WHITE));
        for (int k = 0; k < 5; ++k) {
            float u = std::fmod(t * 1.1f + float(k) * 0.2f, 1.f);
            DrawCircleV({head.x - u * s * 0.8f, head.y + u * s * 0.66f + std::sin(float(k) * 3) * s * 0.1f}, s * 0.025f, A(WHITE, 1 - u));
        }
        break;
    }
    case 7: // Sole: i raggi girano
        DrawCircleV({cx, cy}, s * 0.6f, A(col::gold, 0.12f + 0.05f * std::sin(t * 3)));
        for (int k = 0; k < 12; ++k) {
            float a = float(k) * 0.5236f + t * 0.6f, len = s * (0.52f + 0.06f * std::sin(t * 4 + float(k)));
            Vector2 tip{cx + std::cos(a) * len, cy + std::sin(a) * len};
            ui::triangle({cx + std::cos(a - 0.16f) * s * 0.3f, cy + std::sin(a - 0.16f) * s * 0.3f}, tip,
                         {cx + std::cos(a + 0.16f) * s * 0.3f, cy + std::sin(a + 0.16f) * s * 0.3f}, A(k % 2 ? col::orange : col::gold));
        }
        DrawCircleV({cx, cy}, s * 0.32f, A(col::gold));
        DrawCircleV({cx, cy}, s * 0.24f, A(hot));
        break;
    default: // Supernova: anelli che si allargano, raggi di ogni colore, il cuore bianco
        for (int k = 0; k < 3; ++k) {
            float u = std::fmod(t * 0.5f + float(k) / 3, 1.f);
            DrawRing({cx, cy}, s * (0.2f + 0.5f * u), s * (0.2f + 0.5f * u) + 2.5f, 0, 360, 48, A(ColorFromHSV(std::fmod(t * 90 + float(k) * 120, 360.f), 0.6f, 1), 1 - u));
        }
        for (int k = 0; k < 16; ++k) {
            float a = float(k) * 0.3927f - t * 0.9f, len = s * (0.5f + 0.1f * std::sin(t * 6 + float(k) * 1.7f));
            Vector2 tip{cx + std::cos(a) * len, cy + std::sin(a) * len};
            ui::triangle({cx + std::cos(a - 0.1f) * s * 0.2f, cy + std::sin(a - 0.1f) * s * 0.2f}, tip,
                         {cx + std::cos(a + 0.1f) * s * 0.2f, cy + std::sin(a + 0.1f) * s * 0.2f}, A(ColorFromHSV(std::fmod(float(k) * 22.5f + t * 120, 360.f), 0.75f, 1)));
        }
        DrawCircleV({cx, cy}, s * 0.26f, A(col::purple, 0.6f));
        DrawCircleV({cx, cy}, s * (0.17f + 0.02f * std::sin(t * 10)), A(WHITE));
        break;
    }
}

// Un traguardo si conosce se lo si è già raggiunto almeno una volta (o in modalità debug): gli altri sono un mistero
bool tier_known(int tier, const Streak& s) { return app->settings.debug || tier <= streak_tier(std::max(s.current, s.best)); }
std::string tier_name(int tier, const Streak& s) { return tier_known(tier, s) ? kStreakTiers[tier].name : "???"; }

std::string days_text(int n) { return n == 1 ? "giorno di fila" : "giorni di fila"; }

// La festa: la serie è cresciuta (il numero sale, l'emblema scoppia), e se si è passato un traguardo il vecchio emblema
// diventa il nuovo. Sotto, la scala di tutti i traguardi. view: solo da guardare (un clic sulla striscia)
struct Party {
    double t0 = -1;
    int from = 0, to = 0;
    bool view = false;
    Streak streak; // per sapere quali traguardi si conoscono
} g_party;

void start_party(int from, int to, bool view, const Streak& streak) {
    g_party = {GetTime(), from, to, view, streak};
    if (view) return;
    int a = streak_tier(from), b = streak_tier(to);
    PlaySound(b > a ? (b >= 5 ? app->snd.complete : app->snd.fanfare) : app->snd.coin);
    spawn_confetti(b > a ? 80 + b * 40 : 30);
}

void draw_party() {
    if (g_party.t0 < 0) return;
    float W = float(GetScreenWidth()), H = float(GetScreenHeight()), cx = app_width() / 2, t = float(GetTime());
    float a = float(GetTime() - g_party.t0);
    int tier_from = streak_tier(g_party.from), tier_to = streak_tier(g_party.to);
    bool up = tier_to > tier_from && !g_party.view;
    float morph = up ? 1.4f : 0; // fino a qui si vede il traguardo di prima
    float life = g_party.view ? 1e9f : up ? 6.5f : 3.6f;
    float fade = std::clamp(a / 0.25f, 0.f, 1.f) * std::clamp((life - a) / 0.4f, 0.f, 1.f);
    if (a > life || (a > 0.4f && (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) || IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_ENTER)))) {
        g_party.t0 = -1;
        return;
    }
    DrawRectangle(0, 0, int(W), int(H), Fade(BLACK, 0.86f * fade));
    float cy = H * 0.34f, size = std::min(220.f, H * 0.3f);
    // Raggi che girano dietro l'emblema
    for (int k = 0; k < 14; ++k) {
        float ang = float(k) * 0.4488f + t * 0.35f;
        ui::triangle({cx, cy}, {cx + std::cos(ang - 0.07f) * H, cy + std::sin(ang - 0.07f) * H}, {cx + std::cos(ang + 0.07f) * H, cy + std::sin(ang + 0.07f) * H},
                     Fade(col::gold, 0.05f * fade));
    }
    bool before = up && a < morph;
    float since = before ? a : a - morph;
    // Entra rimbalzando; al passaggio di traguardo trema, lampeggia e rinasce più grande
    float pop = 1 + 0.5f * std::exp(-5 * since) * std::cos(since * 14) - std::exp(-9 * since);
    float shake = before && a > morph - 0.5f ? std::sin(a * 90) * 6 * (a - (morph - 0.5f)) * 2 : 0;
    draw_streak_emblem(cx + shake, cy, size * std::max(0.05f, pop), before ? tier_from : tier_to, t, fade);
    if (up && a >= morph) {
        float f = a - morph;
        DrawRectangle(0, 0, int(W), int(H), Fade(WHITE, std::max(0.f, 0.55f - f * 2.2f)));
        for (int k = 0; k < 3; ++k) {
            float u = f * 0.9f - float(k) * 0.18f;
            if (u > 0 && u < 1) DrawRing({cx, cy}, size * (0.4f + 2.4f * u), size * (0.4f + 2.4f * u) + 6 * (1 - u), 0, 360, 64, Fade(col::gold, (1 - u) * fade));
        }
    } else if (!g_party.view) {
        float u = a * 1.1f;
        if (u < 1) DrawRing({cx, cy}, size * (0.4f + 1.4f * u), size * (0.4f + 1.4f * u) + 4 * (1 - u), 0, 360, 64, Fade(col::gold, (1 - u) * fade));
    }
    // Il numero sale da quello di prima
    float count = g_party.view ? 1 : std::clamp((a - 0.2f) / 1.0f, 0.f, 1.f);
    count = 1 - (1 - count) * (1 - count);
    int shown = g_party.from + int(std::lround(float(g_party.to - g_party.from) * count));
    float ny = cy + size * 0.74f;
    ui::text_center(std::to_string(shown), cx, ny, 110, Fade(col::gold, fade), true);
    ui::text_center(days_text(shown), cx, ny + 112, 26, Fade(col::text, fade), true);
    if (up && a >= morph) {
        float f = std::clamp((a - morph - 0.2f) / 0.4f, 0.f, 1.f);
        ui::text_center("NUOVO TRAGUARDO", cx, ny + 156 + (1 - f) * 16, 18, Fade(col::dim, f * fade), true);
        ui::text_center(kStreakTiers[tier_to].name, cx, ny + 180 + (1 - f) * 16, 40, Fade(col::gold, f * fade), true);
    } else if (!up) {
        ui::text_center(kStreakTiers[tier_to].name, cx, ny + 156, 26, Fade(col::gold, fade), true);
    }
    // La scala dei traguardi: quelli raggiunti accesi, il prossimo con i giorni che mancano
    float step = std::min(110.f, (app_width() - 80) / float(kStreakTierCount)), lx = cx - step * float(kStreakTierCount - 1) / 2, ly = H - 110;
    int lit = before ? tier_from : tier_to;
    DrawLineEx({lx, ly}, {lx + step * float(kStreakTierCount - 1), ly}, 3, Fade(col::line, fade));
    DrawLineEx({lx, ly}, {lx + step * float(lit), ly}, 3, Fade(col::gold, fade));
    for (int i = 0; i < kStreakTierCount; ++i) {
        float x = lx + step * float(i);
        bool on = i <= lit;
        DrawCircleV({x, ly}, 22, Fade(col::bg, fade));
        float grow = i == tier_to && up && a >= morph ? 1 + 0.6f * std::exp(-4 * (a - morph)) : 1;
        bool known = tier_known(i, g_party.streak) && (i <= lit || !up || a >= morph); // quello nuovo si svela al lampo
        if (known) draw_streak_emblem(x, ly - 2, 34 * grow, i, t, (on ? 1.f : 0.22f) * fade);
        else ui::text_center("?", x, ly - 15, 28, Fade(col::dim, 0.7f * fade), true);
        ui::text_center(known ? kStreakTiers[i].name : "???", x, ly + 28, 13, Fade(on ? col::text : col::dim, fade), on);
        ui::text_center(i == 0 ? "" : std::to_string(kStreakTiers[i].days) + (kStreakTiers[i].days == 1 ? " giorno" : " giorni"), x, ly + 46, 12, Fade(col::dim, fade));
    }
    if (!g_party.view && a > 1.2f) ui::text_center("clic per continuare", cx, H - 30, 13, Fade(col::dim, 0.7f * fade));
}

// La striscia della serie in cima al riepilogo: l'emblema del traguardo, i giorni, quanto manca al prossimo e gli
// ultimi 7 giorni. Un clic mostra la scala dei traguardi
void draw_streak_strip(Rectangle r, const Data& d, const Streak& s, double now) {
    bool hover = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), r);
    ui::panel(r, hover ? col::panel_hi : col::panel);
    float t = float(GetTime());
    int tier = streak_tier(s.current);
    bool risk = s.current > 0 && !s.today;
    draw_streak_emblem(r.x + 48, r.y + r.height / 2 - 2, 62, tier, t, risk ? 0.45f + 0.2f * std::sin(t * 3) : 1);
    float x = r.x + 96;
    std::string n = std::to_string(s.current);
    ui::text(n, x, r.y + 6, 44, risk ? col::orange : col::gold, true);
    float nw = ui::measure(n, 44, true).x;
    ui::text(days_text(s.current), x + nw + 10, r.y + 14, 16, col::text, true);
    ui::text(std::string(kStreakTiers[tier].name) + "  ·  record " + std::to_string(s.best), x + nw + 10, r.y + 34, 13, col::dim);
    std::string hint = risk ? "oggi non ancora: 10 minuti per non perderla" : s.current == 0 ? "10 minuti di studio oggi la accendono" : "";
    if (!hint.empty()) ui::text(ui::ellipsize(hint, r.width - 110, 13), x, r.y + 58, 13, col::orange);
    // A destra: gli ultimi 7 giorni e la strada verso il prossimo traguardo
    float rw = 176, rx = r.x + r.width - rw - 16;
    if (rx > x + nw + 150) {
        for (int i = 0; i < 7; ++i) {
            Span day = period_span(Period::Day, now, 6 - i);
            bool done = parts_in(d, day.from, day.to).total() >= kStreakMinSeconds || (std::getenv("STUDIFY_STREAK") && 6 - i < s.current);
            Vector2 c{rx + 10 + float(i) * 26, r.y + 22};
            DrawCircleV(c, 9, done ? col::gold : col::panel_hi);
            if (i == 6 && !done) DrawCircleLinesV(c, 9, col::orange);
            if (done) ui::draw_check(c.x, c.y, 9, col::ink);
        }
        if (tier + 1 < kStreakTierCount && hint.empty()) {
            int from = kStreakTiers[tier].days, to = kStreakTiers[tier + 1].days, left = to - s.current;
            ui::progress_bar({rx, r.y + 46, rw - 8, 7}, float(s.current - from) / float(to - from), col::gold);
            ui::text(tier_name(tier + 1, s) + " tra " + std::to_string(left) + (left == 1 ? " giorno" : " giorni"), rx, r.y + 60, 13, col::dim);
        } else if (hint.empty()) {
            ui::text("il traguardo più alto", rx, r.y + 52, 13, col::gold, true);
        }
    }
    if (hover) {
        ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) PlaySound(app->snd.click), start_party(s.current, s.current, true, s);
    }
}

} // namespace

// Nel menu: la giornata di oggi in piccolo, con le barre degli ultimi 7 giorni. Un clic apre la pagina
void draw_summary_mini(Rectangle r, double now) {
    Data& d = data(now);
    Span today = period_span(Period::Day, now, 0);
    Summary s = summarize(d.items, d.events, today.from, today.to);
    bool hover = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), r);
    ui::panel(r, hover ? col::panel_hi : col::panel);
    float x = r.x + 22, y = r.y + 14;
    ui::text("OGGI", x, y, 16, col::gold, true);
    // La serie: l'emblema del traguardo e i giorni; pulsa se è cresciuta e non è ancora stata festeggiata nel riepilogo
    Streak streak = streak_now(d, now);
    {
        bool fresh = streak.current > app->profile.streak_seen;
        float t = float(GetTime());
        draw_streak_emblem(x + 66, y + 7, fresh ? 24 + 3 * std::sin(t * 6) : 22, streak_tier(streak.current), t, streak.today || streak.current == 0 ? 1 : 0.5f);
        int tier = streak_tier(streak.current);
        std::string text = std::to_string(streak.current) + " " + days_text(streak.current);
        if (fresh) text += "  +" + std::to_string(streak.current - app->profile.streak_seen);
        else if (tier + 1 < kStreakTierCount) { // quanto manca al prossimo traguardo
            int left = kStreakTiers[tier + 1].days - streak.current;
            text += "  ·  " + tier_name(tier + 1, streak) + " tra " + std::to_string(left);
        }
        ui::text(ui::ellipsize(text, r.width - 84 - 22 - 110, 15, true), x + 84, y, 15, streak.today || streak.current == 0 ? col::gold : col::orange, true);
    }
    ui::text_right("RIEPILOGO >", r.x + r.width - 20, y, 14, hover ? col::text : col::dim, true);
    ui::text(hm(s.study), x, y + 22, 44, col::text, true);
    std::string line = s.study <= 0 ? "Ancora niente oggi"
                     : "effettivo " + hm(s.focused()) + "  ·  distrazione " + hm(s.distracted);
    ui::text(line, x, y + 76, 15, col::dim);
    std::string what;
    auto add = [&](const char* name, double v) {
        if (v >= 30) what += (what.empty() ? "" : "  ·  ") + std::string(name) + " " + hm(v);
    };
    add("teoria", s.theory), add("esercizi", s.exercises + s.reading + s.exams), add("correzione", s.correction);
    if (s.rooms > 0) what += "  ·  " + std::to_string(s.rooms) + (s.rooms == 1 ? " stanza" : " stanze");
    ui::text(ui::ellipsize(what, r.width - 44, 15), x, y + 98, 15, col::dim);
    // Gli ultimi 7 giorni, oggi a destra: quanto si è studiato, in barre senza assi
    float bw = 14, gap = 6, bx = r.x + r.width - 22 - 7 * (bw + gap) + gap, base = y + 70, top = y + 26;
    double most = 1;
    double days[7];
    for (int i = 0; i < 7; ++i) {
        Span day = period_span(Period::Day, now, 6 - i);
        days[i] = parts_in(d, day.from, day.to).total();
        most = std::max(most, days[i]);
    }
    for (int i = 0; i < 7; ++i) {
        float h = std::max(2.f, float(days[i] / most) * (base - top));
        DrawRectangleRounded({bx + float(i) * (bw + gap), base - h, bw, h}, 0.3f, 4, i == 6 ? col::gold : Fade(col::blue, days[i] > 0 ? 0.8f : 0.25f));
    }
    if (hover) {
        ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
            PlaySound(app->snd.click);
            g_period = Period::Day;
            g_back = 0;
            g_worlds.clear();
            go(Screen::Summary);
        }
    }
}

// Per le prove (STUDIFY_DEMO=summary[:periodo[:indietro]]): la pagina aperta su un periodo
void summary_demo(int period, int back) {
    g_period = Period(std::clamp(period, 0, 4));
    g_back = std::max(0, back);
    app->screen = Screen::Summary;
    if (const char* seen = std::getenv("STUDIFY_STREAK_SEEN")) app->profile.streak_seen = std::atoi(seen); // la festa da quel numero
}

void draw_summary(double now) {
    float W = app_width(), H = float(GetScreenHeight());
    Data& d = data(now);
    Span span = period_span(g_period, now, g_back, d.first);
    draw_title("RIEPILOGO", span.label);
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", true, col::panel_hi) || back_pressed()) {
        g_worlds.clear();
        go(Screen::Start);
        return;
    }
    // I periodi, e le frecce per andare indietro e tornare avanti
    const char* names[5] = {"GIORNO", "SETTIMANA", "MESE", "ANNO", "TOTALE"};
    float tx = 40, ty = 124;
    for (int i = 0; i < 5; ++i) {
        float tw = ui::measure(names[i], 16, true).x + 40;
        if (btn({tx, ty, tw, 42}, names[i], true, int(g_period) == i ? col::purple : col::panel_hi, 16) && int(g_period) != i) {
            g_period = Period(i);
            g_back = 0;
            app->scroll = 0;
        }
        tx += tw + 10;
    }
    if (g_period != Period::All) {
        bool older = span.from > d.first && d.first > 0;
        if (btn({W - 40 - 110, ty, 50, 42}, "<", older, col::panel_hi, 20) || (older && !ui::typing() && ui::key_prev())) g_back++;
        if (btn({W - 40 - 50, ty, 50, 42}, ">", g_back > 0, col::panel_hi, 20) || (g_back > 0 && !ui::typing() && ui::key_next())) g_back--;
    }
    Summary s = summarize(d.items, d.events, span.from, span.to);

    // La serie, accanto al titolo. Cresciuta dall'ultima volta: si festeggia; persa: si riparte da lì
    Streak streak = streak_now(d, now);
    if (streak.current != app->profile.streak_seen) {
        if (streak.current > app->profile.streak_seen) start_party(app->profile.streak_seen, streak.current, false, streak);
        app->profile.streak_seen = streak.current;
        if (!std::getenv("STUDIFY_STREAK")) save_all();
    }
    Rectangle strip{410, 28, W - 220 - 410, 84};
    if (strip.width >= 300) draw_streak_strip(strip, d, streak, now);

    float top = ty + 58, ph = H - top - 30;
    // A sinistra i numeri
    Rectangle left{40, top, std::max(340.f, W * 0.34f), ph};
    ui::panel(left);
    {
        float x = left.x + 24, y = left.y + 20, bw = left.width - 48;
        ui::clip_begin(int(left.x), int(left.y), int(left.width), int(left.height));
        ui::text("STUDIO", x, y, 16, col::gold, true);
        ui::text(hm(s.study), x, y + 22, 50, col::text, true);
        y += 86;
        auto row = [&](const std::string& k, const std::string& v, Color c = col::text, bool swatch = false, Color sw = {}) {
            float kx = x;
            if (swatch) DrawRectangleRounded({x, y + 5, 12, 12}, 0.3f, 4, sw), kx += 20;
            ui::text(k, kx, y, 18, col::dim);
            ui::text_right(v, x + bw, y, 19, c, true);
            y += 30;
        };
        row("Effettivo", hm(s.focused()), col::green);
        row("Distrazione", hm(s.distracted) + (s.study > 0 ? "  (" + ui::fmt_num(100 * s.distracted / s.study, 0) + "%)" : ""), s.distracted > 0 ? col::orange : col::text);
        if (g_period != Period::Day && s.study > 0) {
            double days = std::max(1.0, std::ceil((std::min(span.to, now) - std::max(span.from, d.first)) / 86400.0));
            row("Media al giorno", hm(s.study / days));
        }
        y += 12;
        ui::text("DOVE È ANDATO IL TEMPO", x, y, 15, col::gold, true);
        y += 28;
        double values[kSliceCount] = {s.theory, s.exercises, s.reading, s.exams, s.correction, s.interrupted};
        for (int i = 0; i < kSliceCount; ++i)
            if (values[i] >= 30 || i < 2) row(kSlices[i].name, hm(values[i]), col::text, true, kSlices[i].color);
        if (s.wasted >= 30) row("Non studiate davvero", hm(s.wasted), col::orange);
        y += 12;
        ui::text("COSA HAI FATTO", x, y, 15, col::gold, true);
        y += 28;
        row("Stanze e sessioni", std::to_string(s.rooms));
        row("Pagine lette", std::to_string(s.pages));
        row("Esercizi giusti", s.questions > 0 ? std::to_string(s.correct) + " su " + std::to_string(s.questions) + "  (" + ui::fmt_num(100.0 * s.correct / s.questions, 0) + "%)" : "nessuno");
        row("Score guadagnato", ui::fmt_num(s.score, 0), col::gold);
        row("Run completate", std::to_string(s.runs_completed), col::green);
        row("Run perse", std::to_string(s.runs_lost), s.runs_lost ? col::red : col::text);
        row("Svago", hm(s.leisure_minutes * 60), col::blue);
        ui::clip_end();
    }

    // A destra i grafici e di cosa si è studiato
    Rectangle right{left.x + left.width + 24, top, W - 40 - (left.x + left.width + 24), ph};
    ui::panel(right);
    static float content_h = 0;
    Rectangle area{right.x + 12, right.y + 10, right.width - 24, right.height - 20};
    ui::scroll_begin(area, app->scroll, content_h);
    float x = right.x + 24, y = right.y + 20 - app->scroll, y0 = y, bw = right.width - 48;
    std::vector<Span> buckets = period_buckets(g_period, span);
    bool hours = g_period != Period::Day; // in una giornata le barre sono le ore: minuti
    const char* per = g_period == Period::Day ? "ora per ora" : g_period == Period::Week || g_period == Period::Month ? "giorno per giorno"
                    : buckets.size() > 0 && buckets[0].to - buckets[0].from > 40 * 86400.0 ? "anno per anno" : "mese per mese";
    auto unit_fmt = [hours](double v) { return hours ? ui::fmt_num(v, v < 10 && std::fmod(v, 1.0) > 0.01 ? 1 : 0) + " h" : ui::fmt_num(v, 0) + "'"; };

    ui::text(std::string("Studio, ") + per, x, y, 16, col::text, true);
    y += 28;
    std::vector<ChartBar> bars;
    for (const auto& b : buckets) bars.push_back(study_bar(d, b, hours));
    draw_bars_chart({x, y, bw, 210}, bars, unit_fmt);
    y += 210 + 8;
    std::vector<std::pair<std::string, Color>> legend;
    double values[kSliceCount] = {s.theory, s.exercises, s.reading, s.exams, s.correction, s.interrupted};
    for (int i = 0; i < kSliceCount; ++i)
        if (values[i] >= 30) legend.push_back({kSlices[i].name, kSlices[i].color});
    y += draw_chart_legend(x, y, bw, legend) + 18;

    ui::text(std::string("Distrazione, ") + per, x, y, 16, col::text, true);
    y += 28;
    bars.clear();
    for (const auto& b : buckets) {
        Parts p = parts_in(d, b.from, b.to);
        double all = p.total() + (p.distracted > p.total() ? p.distracted : 0);
        ChartBar bar;
        bar.label = b.tick;
        bar.parts = {{p.distracted / (hours ? 3600 : 60), col::orange}};
        if (p.distracted > 0) bar.tip = b.tick + "  ·  " + hm(p.distracted) + (all > 0 ? " (" + ui::fmt_num(100 * p.distracted / all, 0) + "% del tempo)" : "");
        bars.push_back(bar);
    }
    if (s.distracted > 0) {
        draw_bars_chart({x, y, bw, 150}, bars, unit_fmt);
        y += 150 + 26;
    } else {
        ui::text("Nessuna distrazione dichiarata in questo periodo.", x, y, 15, col::dim);
        y += 40;
    }

    // Di cosa: ogni world con la sua parte, e sotto i suoi argomenti
    ui::text("Di cosa", x, y, 16, col::text, true);
    y += 30;
    std::vector<std::pair<std::string, double>> worlds(s.worlds.begin(), s.worlds.end());
    std::sort(worlds.begin(), worlds.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    if (worlds.empty()) ui::text("Niente in questo periodo.", x, y, 16, col::dim), y += 28;
    double most = worlds.empty() ? 1 : std::max(1.0, worlds[0].second);
    for (const auto& [dir, seconds] : worlds) {
        ui::text(ui::ellipsize(world_name(dir), bw - 150, 18, true), x, y, 18, col::text, true);
        ui::text_right(hm(seconds), x + bw, y, 18, col::text, true);
        y += 28;
        ui::progress_bar({x, y, bw, 8}, float(seconds / most), col::gold);
        y += 20;
        std::vector<TopicTime> topics = topic_times(d, dir, span.from, span.to);
        double top_topic = topics.empty() ? 1 : std::max(1.0, topics[0].seconds);
        for (const auto& t : topics) {
            if (t.seconds < 30) continue;
            float name_w = bw * 0.5f;
            if (ui::has_latex(t.title)) ui::rich_text(t.title, x + 14, y, name_w - 14, 15, col::dim, 1);
            else ui::text(ui::ellipsize(t.title, name_w - 14, 15), x + 14, y, 15, col::dim);
            ui::progress_bar({x + name_w + 10, y + 5, bw - name_w - 110, 6}, float(t.seconds / top_topic), col::blue);
            ui::text_right(hm(t.seconds), x + bw, y, 15, col::dim);
            y += 24;
        }
        y += 14;
    }
    content_h = y - y0 + 20;
    ui::scroll_end(area, app->scroll, content_h);
    draw_party();
}

} // namespace sapp
