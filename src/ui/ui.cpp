// I mattoni dell'interfaccia: vedi ui.hpp.
#include "ui/ui.hpp"
#include "ui/math.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <sstream>
#include <string>
#include <vector>

namespace ui {

namespace {

// Due grandezze per peso: il testo piccolo resta nitido, quello grande non sgrana.
Font regular_small, regular_big, bold_small, bold_big;
bool input_on = true;
constexpr float kSmallBase = 36;
constexpr float kBigBase = 112;

Font load(const char* path, int size) {
    if (!*path) return GetFontDefault();
    std::vector<int> cps;
    for (int c = 32; c <= 126; ++c) cps.push_back(c);
    for (int c = 160; c <= 255; ++c) cps.push_back(c);
    for (int c : {0x2019, 0x201C, 0x201D, 0x2026, 0x2013, 0x2014, 0x2022, 0x00D7}) cps.push_back(c);
    // Greco e i simboli matematici che Fira Sans ha (per le correzioni del Demiurgo); gli altri si sostituiscono
    for (int c = 0x391; c <= 0x3C9; ++c)
        if (c != 0x3A2) cps.push_back(c);
    for (int c : {0x2016, 0x2070, 0x2074, 0x2075, 0x2076, 0x2077, 0x2078, 0x2079, 0x207A, 0x207B, 0x207F, 0x2080, 0x2081, 0x2082,
                  0x2083, 0x2084, 0x2085, 0x2086, 0x2087, 0x2088, 0x2089, 0x2113, 0x2190, 0x2191, 0x2192, 0x2193, 0x2202, 0x2205,
                  0x2206, 0x220F, 0x2211, 0x2212, 0x221A, 0x221E, 0x222B, 0x2248, 0x2260, 0x2264, 0x2265, 0x22C5, 0x00B2, 0x00B3})
        cps.push_back(c);
    std::sort(cps.begin(), cps.end());
    cps.erase(std::unique(cps.begin(), cps.end()), cps.end());
    Font f = FileExists(path) ? LoadFontEx(path, size, cps.data(), int(cps.size())) : GetFontDefault();
    SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
    return f;
}

// Simboli che il font non ha: si scrivono come si farebbe a mano
const std::pair<const char*, const char*> kMathFallback[] = {
    {"≡", "="}, {"↔", "<->"}, {"⇒", "=>"}, {"⇔", "<=>"}, {"∈", " in "}, {"∉", " non in "}, {"∀", "per ogni "},
    {"∃", "esiste "}, {"∇", "grad "}, {"∘", "o"}, {"⊆", " sottoins. "}, {"⊂", " sottoins. "}, {"∪", " U "}, {"∩", " inters. "},
    {"ℝ", "R"}, {"ℕ", "N"}, {"ℤ", "Z"}, {"ℚ", "Q"}, {"ℂ", "C"}, {"∥", "‖"}, {"⟨", "<"}, {"⟩", ">"}, {"↦", "->"},
    {"≅", "~"}, {"≃", "~"}, {"∼", "~"}, {"≪", "<<"}, {"≫", ">>"}};

const Font& pick(float size, bool bold) {
    if (bold) return size > kSmallBase ? bold_big : bold_small;
    return size > kSmallBase ? regular_big : regular_small;
}

float spacing(float size) { return size * 0.02f; }

} // namespace

static const char* first_existing(std::initializer_list<const char*> paths) {
    for (const char* p : paths)
        if (p && FileExists(p)) return p;
    return "";
}

static std::string g_font_files[2];
const std::string& font_file(bool bold) { return g_font_files[bold ? 1 : 0]; }

void init_fonts(const std::string& root) {
    std::string reg_bundled = root + "/assets/fonts/FiraSans-Regular.ttf";
    std::string bold_bundled = root + "/assets/fonts/FiraSans-Bold.ttf";
    const char* reg = first_existing({reg_bundled.c_str(), "/System/Library/Fonts/Supplemental/Arial.ttf",
                                      "C:/Windows/Fonts/arial.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"});
    const char* bold = first_existing({bold_bundled.c_str(), "/System/Library/Fonts/Supplemental/Arial Bold.ttf",
                                       "C:/Windows/Fonts/arialbd.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"});
    g_font_files[0] = reg;
    g_font_files[1] = bold;
    regular_small = load(reg, int(kSmallBase));
    regular_big = load(reg, int(kBigBase));
    bold_small = load(bold, int(kSmallBase));
    bold_big = load(bold, int(kBigBase));
}

void unload_fonts() {
    for (Font* f : {&regular_small, &regular_big, &bold_small, &bold_big})
        if (f->texture.id != GetFontDefault().texture.id) UnloadFont(*f);
}

void set_input_enabled(bool enabled) { input_on = enabled; }
bool input_enabled() { return input_on; }

Vector2 measure(const std::string& s, float size, bool bold) {
    return MeasureTextEx(pick(size, bold), s.c_str(), size, spacing(size));
}

std::string plain_math(std::string s) {
    for (const auto& [from, to] : kMathFallback)
        for (size_t p = s.find(from); p != std::string::npos; p = s.find(from, p + std::strlen(to)))
            s.replace(p, std::strlen(from), to);
    return s;
}

void text(const std::string& s, float x, float y, float size, Color c, bool bold) {
    DrawTextEx(pick(size, bold), s.c_str(), {std::round(x), std::round(y)}, size, spacing(size), c);
}

static float digit_cell(float size, bool bold) {
    float w = 0;
    for (char d = '0'; d <= '9'; ++d) w = std::max(w, measure(std::string(1, d), size, bold).x);
    return w;
}

float measure_clock(const std::string& s, float size, bool bold) {
    float cell = digit_cell(size, bold), w = 0;
    for (char ch : s) w += std::isdigit(static_cast<unsigned char>(ch)) ? cell : measure(std::string(1, ch), size, bold).x;
    return w + spacing(size) * float(s.size() > 0 ? s.size() - 1 : 0);
}

void clock(const std::string& s, float x, float y, float size, Color c, bool bold) {
    float cell = digit_cell(size, bold);
    for (char ch : s) {
        std::string one(1, ch);
        float w = measure(one, size, bold).x;
        if (std::isdigit(static_cast<unsigned char>(ch))) {
            text(one, x + (cell - w) / 2, y, size, c, bold);
            w = cell;
        } else {
            text(one, x, y, size, c, bold);
        }
        x += w + spacing(size);
    }
}

void clock_right(const std::string& s, float rx, float y, float size, Color c, bool bold) {
    clock(s, rx - measure_clock(s, size, bold), y, size, c, bold);
}

void clock_center(const std::string& s, float cx, float y, float size, Color c, bool bold) {
    clock(s, cx - measure_clock(s, size, bold) / 2, y, size, c, bold);
}

void text_center(const std::string& s, float cx, float y, float size, Color c, bool bold) {
    text(s, cx - measure(s, size, bold).x / 2, y, size, c, bold);
}

void text_right(const std::string& s, float rx, float y, float size, Color c, bool bold) {
    text(s, rx - measure(s, size, bold).x, y, size, c, bold);
}

void panel(Rectangle r, Color c) {
    DrawRectangleRounded(r, 0.08f, 8, c);
    DrawRectangleRoundedLinesEx(r, 0.08f, 8, 2, col::line);
}

// Ritagli annidati. BeginScissorMode/EndScissorMode di raylib non si annidano: chiudere un ritaglio interno (un campo
// di testo dentro una pagina che scorre) toglieva anche quello esterno, e il contenuto finiva sopra il titolo.
static std::vector<Rectangle> g_clips;
static void apply_clip() {
    if (g_clips.empty()) EndScissorMode();
    else BeginScissorMode(int(g_clips.back().x), int(g_clips.back().y), int(g_clips.back().width), int(g_clips.back().height));
}

void clip_begin(int x, int y, int w, int h) {
    Rectangle r{float(x), float(y), float(std::max(0, w)), float(std::max(0, h))};
    if (!g_clips.empty()) r = GetCollisionRec(r, g_clips.back()); // fuori dal ritaglio esterno: vuoto
    g_clips.push_back(r);
    apply_clip();
}
void clip_end() {
    if (!g_clips.empty()) g_clips.pop_back();
    apply_clip();
}
bool mouse_in_clip() { return g_clips.empty() || CheckCollisionPointRec(GetMousePosition(), g_clips.back()); }
static bool hot(Rectangle r) { return input_on && mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), r); }

void scroll_begin(Rectangle area, float& scroll, float content_h) {
    if (input_on && CheckCollisionPointRec(GetMousePosition(), area)) scroll -= GetMouseWheelMove() * 40;
    scroll = std::clamp(scroll, 0.f, std::max(0.f, content_h - area.height));
    clip_begin(int(area.x), int(area.y), int(area.width), int(area.height));
}

void scroll_end(Rectangle area, float& scroll, float content_h) {
    clip_end();
    scrollbar({area.x + area.width - 2, area.y, 5, area.height}, scroll, content_h, area.height);
}

bool button(Rectangle r, const std::string& label, bool enabled, Color base, float size) {
    bool hover = enabled && hot(r);
    bool down = hover && IsMouseButtonDown(MOUSE_BUTTON_LEFT);
    Color fill = enabled ? (hover ? ColorBrightness(base, 0.15f) : base) : col::panel_hi;
    Rectangle shadow{r.x, r.y + 4, r.width, r.height};
    if (enabled) DrawRectangleRounded(shadow, 0.25f, 8, ColorBrightness(base, -0.55f));
    Rectangle face = down ? Rectangle{r.x, r.y + 3, r.width, r.height} : r;
    DrawRectangleRounded(face, 0.25f, 8, fill);
    // Testo scuro sui colori chiari (oro, verde), chiaro sugli altri.
    float lum = (0.299f * fill.r + 0.587f * fill.g + 0.114f * fill.b) / 255.f;
    Color tc = !enabled ? col::dim : (lum > 0.55f ? col::bg : col::text);
    Vector2 m = measure(label, size, true);
    text(label, face.x + (face.width - m.x) / 2, face.y + (face.height - m.y) / 2, size, tc, true);
    if (hover) set_cursor(MOUSE_CURSOR_POINTING_HAND);
    return hover && IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
}

void progress_bar(Rectangle r, float t, Color fill, Color back) {
    t = t < 0 ? 0 : (t > 1 ? 1 : t);
    DrawRectangleRounded(r, 0.5f, 8, back);
    if (t > 0) DrawRectangleRounded({r.x, r.y, std::max(r.height, r.width * t), r.height}, 0.5f, 8, fill);
}

static void heart_shape(Vector2 c, float s, Color color) {
    float r = s * 0.29f;
    DrawCircleV({c.x - s * 0.24f, c.y - s * 0.12f}, r, color);
    DrawCircleV({c.x + s * 0.24f, c.y - s * 0.12f}, r, color);
    DrawTriangle({c.x - s * 0.51f, c.y - s * 0.04f}, {c.x, c.y + s * 0.52f}, {c.x + s * 0.51f, c.y - s * 0.04f}, color);
}

// Metà sinistra del cuore, disegnata come forma (senza ritaglio dello schermo, che su Windows con
// lo schermo scalato finiva nel posto sbagliato e faceva sembrare pieno o vuoto il mezzo cuore).
static void left_half(Vector2 c, float s, Color color) {
    float r = s * 0.29f;
    Vector2 bump{c.x - s * 0.24f, c.y - s * 0.12f};
    DrawCircleSector(bump, r, 90, 270, 24, color);                       // metà esterna della gobba
    DrawRectangleV({bump.x, bump.y - r}, {c.x - bump.x, 2 * r}, color);  // tra la gobba e il centro
    DrawTriangle({c.x - s * 0.51f, c.y - s * 0.04f}, {c.x, c.y + s * 0.52f}, {c.x, c.y - s * 0.04f}, color);
}

// Un cuore: fill 0 vuoto, 1 mezzo, 2 pieno
static void heart(Vector2 center, float size, int fill) {
    heart_shape(center, size, col::dark_red);
    if (fill == 2) heart_shape(center, size, col::red);
    else if (fill == 1) left_half(center, size, col::red);
}

void hearts_row(float x, float y, float size, int halves, int max_halves) {
    for (int i = 0; i < (max_halves + 1) / 2; ++i) {
        int fill = halves >= 2 * (i + 1) ? 2 : (halves == 2 * i + 1 ? 1 : 0);
        heart({x + size / 2 + i * size * 1.15f, y + size / 2}, size, fill);
    }
}

void triangle(Vector2 a, Vector2 b, Vector2 c, Color col) {
    DrawTriangle(a, b, c, col);
    DrawTriangle(a, c, b, col);
}

// Vale anche il frame precedente: i tasti di conferma possono essere disegnati prima del campo
static bool g_typing = false, g_typing_prev = false;
bool typing() { return g_typing || g_typing_prev; }
static int g_cursor = MOUSE_CURSOR_DEFAULT, g_cursor_applied = -1;
void set_cursor(int cursor) { g_cursor = cursor; }
void begin_frame() {
    if (!g_clips.empty()) g_clips.clear(), EndScissorMode(); // un ritaglio rimasto aperto da un return anticipato
    g_typing_prev = g_typing;
    g_typing = false;
    g_cursor = MOUSE_CURSOR_DEFAULT;
}
static std::string g_tip;
static Vector2 g_tip_at{};
static Color g_tip_color{};
static float g_tip_size = 16;

static const float* g_drag_bar = nullptr; // la barra che si sta trascinando (l'indirizzo del suo scroll)
static float g_drag_grab = 0;               // dove si è preso il cursore, dalla sua cima

void scrollbar(Rectangle track, float& scroll, float content, float view) {
    float max_scroll = content - view;
    if (max_scroll <= 0 || track.height <= 0) {
        if (g_drag_bar == &scroll) g_drag_bar = nullptr;
        return;
    }
    float th = std::clamp(track.height * view / content, 24.f, track.height);
    auto thumb_y = [&] { return track.y + (track.height - th) * std::clamp(scroll / max_scroll, 0.f, 1.f); };
    Vector2 m = GetMousePosition();
    Rectangle hit{track.x - 6, track.y, track.width + 12, track.height};
    bool live = input_enabled();
    bool hover = live && mouse_in_clip() && CheckCollisionPointRec(m, hit);
    if (hover) set_cursor(MOUSE_CURSOR_POINTING_HAND);
    if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        float ty = thumb_y();
        g_drag_bar = &scroll;
        // Sul cursore si tiene il punto preso; sulla guida il cursore salta lì, centrato sul mouse
        g_drag_grab = m.y >= ty && m.y <= ty + th ? m.y - ty : th / 2;
    }
    if (g_drag_bar == &scroll) {
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT) || !live) g_drag_bar = nullptr;
        else scroll = std::clamp((m.y - g_drag_grab - track.y) / std::max(1.f, track.height - th), 0.f, 1.f) * max_scroll;
    }
    bool active = hover || g_drag_bar == &scroll;
    if (active) DrawRectangleRounded(track, 1, 6, Fade(col::panel_hi, 0.8f));
    float ty = thumb_y(), grow = active ? 2.f : 0.f;
    DrawRectangleRounded({track.x - grow, ty, track.width + 2 * grow, th}, 1, 6, Fade(col::text, active ? 0.7f : 0.35f));
}

float verdict_pill(const std::string& s, float x, float y, float size, Color fill) {
    Vector2 m = measure(s, size, true);
    Rectangle r{x, y, m.x + 2 * size * 0.75f, m.y + size * 0.7f};
    DrawRectangleRounded(r, 0.5f, 8, fill);
    text(s, r.x + size * 0.75f, r.y + size * 0.35f, size, col::ink, true);
    return r.width;
}

void dashed_rounded(Rectangle r, float radius, float dash, float gap, float thick, Color c) {
    // Il perimetro come spezzata (gli angoli in 6 tratti), poi tratti e vuoti lungo di essa
    radius = std::min(radius, std::min(r.width, r.height) / 2);
    std::vector<Vector2> pts;
    const Vector2 centers[4] = {{r.x + r.width - radius, r.y + radius}, {r.x + r.width - radius, r.y + r.height - radius},
                                {r.x + radius, r.y + r.height - radius}, {r.x + radius, r.y + radius}};
    for (int k = 0; k < 4; ++k)
        for (int j = 0; j <= 6; ++j) {
            float a = (-90.f + 90.f * k + 15.f * j) * DEG2RAD;
            pts.push_back({centers[k].x + radius * std::cos(a), centers[k].y + radius * std::sin(a)});
        }
    pts.push_back(pts.front());
    float pos = 0; // dove si è nel ciclo tratto + vuoto
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
        Vector2 p = pts[i], q = pts[i + 1];
        float len = std::hypot(q.x - p.x, q.y - p.y), done = 0;
        while (done < len) {
            float left = pos < dash ? dash - pos : dash + gap - pos, step = std::min(left, len - done);
            if (pos < dash) {
                float t0 = done / len, t1 = (done + step) / len;
                DrawLineEx({p.x + (q.x - p.x) * t0, p.y + (q.y - p.y) * t0}, {p.x + (q.x - p.x) * t1, p.y + (q.y - p.y) * t1}, thick, c);
            }
            done += step;
            pos = std::fmod(pos + step, dash + gap);
        }
    }
}

float answer_row(const std::string& answer, float x, float y, int outcome) {
    const float row = 40, fs = 19, ps = 17;
    const Color neutral{214, 208, 200, 255};
    text("La tua risposta:", x, y + (row - fs) / 2, fs, col::text);
    float ph = measure("Ag", ps, true).y + ps * 0.7f, px = x + measure("La tua risposta:", fs).x + 14, py = y + (row - ph) / 2;
    if (answer.empty()) { // non data: tenue, con il bordo tratteggiato
        Rectangle r{px, py, measure("Assente", ps, true).x + 2 * ps * 0.75f, ph};
        DrawRectangleRounded(r, 0.5f, 8, Fade(neutral, 0.16f));
        dashed_rounded(r, ph / 2, 5, 4, 1.5f, Fade(neutral, 0.7f));
        text("Assente", r.x + ps * 0.75f, r.y + ps * 0.35f, ps, Fade(neutral, 0.75f), true);
        px += r.width + 10;
    } else {
        px += verdict_pill(answer, px, py, ps, neutral) + 10;
    }
    if (outcome >= 0) { // l'esito: una spunta o una croce in una pillola pastello
        Rectangle r{px, py, ph * 1.5f, ph};
        DrawRectangleRounded(r, 0.5f, 8, outcome ? col::ok : col::bad);
        if (outcome) draw_check(r.x + r.width / 2, r.y + r.height / 2, ph * 0.6f, col::ink);
        else draw_cross(r.x + r.width / 2, r.y + r.height / 2, ph * 0.75f, col::ink);
    }
    return row;
}

float note_box(const std::string& note, float x, float y, float w) {
    const float pad = 12, fs = 16;
    float th = text_wrapped(note, 0, 0, w - 2 * pad, fs, Color{0, 0, 0, 0});
    Rectangle b{x, y, w, th + 2 * pad};
    DrawRectangleRounded(b, std::min(1.f, 16 / std::max(1.f, b.height)), 8, col::panel_hi);
    DrawRectangleRoundedLinesEx(b, std::min(1.f, 16 / std::max(1.f, b.height)), 8, 1.f, col::line);
    text_wrapped(note, x + pad, y + pad, w - 2 * pad, fs, col::text);
    return b.height;
}

void draw_check(float cx, float cy, float size, Color c) {
    float t = std::max(2.f, size * 0.16f), s = size / 2;
    Vector2 a{cx - s * 0.85f, cy + s * 0.05f}, b{cx - s * 0.25f, cy + s * 0.65f}, d{cx + s * 0.9f, cy - s * 0.7f};
    DrawLineEx(a, b, t, c);
    DrawLineEx(b, d, t, c);
    DrawCircleV(b, t / 2, c); // giunto arrotondato
}

void draw_cross(float cx, float cy, float size, Color c) {
    float t = std::max(2.f, size * 0.16f), s = size * 0.36f;
    DrawLineEx({cx - s, cy - s}, {cx + s, cy + s}, t, c);
    DrawLineEx({cx - s, cy + s}, {cx + s, cy - s}, t, c);
}

void tooltip(const std::string& s, float x, float y, Color c, float size) {
    g_tip = s, g_tip_at = {x, y}, g_tip_color = c, g_tip_size = size;
}

static bool nav(int key, int alt) {
    if (typing() || !input_enabled()) return false;
    return IsKeyPressed(key) || IsKeyPressedRepeat(key) || IsKeyPressed(alt) || IsKeyPressedRepeat(alt);
}
bool key_prev() { return nav(KEY_LEFT, KEY_A); }
bool key_next() { return nav(KEY_RIGHT, KEY_D); }
bool key_up() { return nav(KEY_UP, KEY_W); }
bool key_down() { return nav(KEY_DOWN, KEY_S); }

void end_frame() {
    if (!g_clips.empty()) g_clips.clear(), EndScissorMode();
    if (!g_tip.empty() && has_latex(g_tip)) { // con formule
        float w = rich_width(g_tip, g_tip_size), h = rich_text(g_tip, 0, 0, w + 2, g_tip_size, g_tip_color, 1, false);
        float x = std::min(g_tip_at.x, float(GetScreenWidth()) - w - 32);
        DrawRectangleRounded({x, g_tip_at.y, w + 24, h + 14}, 0.3f, 8, col::panel_hi);
        DrawRectangleRoundedLinesEx({x, g_tip_at.y, w + 24, h + 14}, 0.3f, 8, 1.5f, g_tip_color);
        rich_text(g_tip, x + 12, g_tip_at.y + 7, w + 2, g_tip_size, g_tip_color, 1);
        g_tip.clear();
    }
    if (!g_tip.empty()) {
        Vector2 m = measure(g_tip, g_tip_size);
        float W = float(GetScreenWidth());
        float x = std::min(g_tip_at.x, W - m.x - 32);
        DrawRectangleRounded({x, g_tip_at.y, m.x + 24, m.y + 14}, 0.3f, 8, col::panel_hi);
        DrawRectangleRoundedLinesEx({x, g_tip_at.y, m.x + 24, m.y + 14}, 0.3f, 8, 1.5f, g_tip_color);
        text(g_tip, x + 12, g_tip_at.y + 7, g_tip_size, g_tip_color);
        g_tip.clear();
    }
    if (g_cursor != g_cursor_applied) {
        SetMouseCursor(g_cursor);
        g_cursor_applied = g_cursor;
    }
}

// Digitazione in un campo: caratteri, Backspace (un carattere UTF-8 intero), incolla con Ctrl/Cmd+V; su più righe
// Invio va a capo, su una riga sola l'a capo in coda a ciò che si incolla si toglie. Ritorna true se il testo cambia.
static double g_caret_t0 = 0; // l'ultima modifica: da lì il cursore del testo resta acceso, poi lampeggia
static bool caret_on() { return std::fmod(GetTime() - g_caret_t0, 1.0) < 0.55; }

static bool edit_text(TextField& f, bool multiline, bool* submit = nullptr) {
    bool changed = false;
    for (int c = GetCharPressed(); c > 0; c = GetCharPressed()) {
        int len = 0;
        const char* utf8 = CodepointToUTF8(c, &len);
        f.text.append(utf8, size_t(len));
        changed = true;
    }
    if ((IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) && !f.text.empty()) {
        size_t n = f.text.size() - 1;
        while (n > 0 && (static_cast<unsigned char>(f.text[n]) & 0xC0) == 0x80) --n;
        f.text.erase(n);
        changed = true;
    }
    bool enter = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER), shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    if (multiline && submit && enter && !shift) {
        *submit = true;
    } else if (multiline && (enter || IsKeyPressedRepeat(KEY_ENTER))) {
        f.text += '\n';
        changed = true;
    }
    bool mod = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL) || IsKeyDown(KEY_LEFT_SUPER) || IsKeyDown(KEY_RIGHT_SUPER);
    if (mod && IsKeyPressed(KEY_V))
        if (const char* clip = GetClipboardText()) {
            std::string t = clip;
            if (!multiline)
                while (!t.empty() && (t.back() == '\n' || t.back() == '\r')) t.pop_back();
            f.text += t;
            changed = true;
        }
    if (changed) g_caret_t0 = GetTime();
    return changed;
}

float text_area(Rectangle r, TextField& f, const std::string& placeholder, float size, bool* submit) {
    bool hover = hot(r);
    if (input_on && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        if (hover && !f.active) g_caret_t0 = GetTime();
        f.active = hover;
    }
    if (hover) set_cursor(MOUSE_CURSOR_IBEAM);
    if (f.active && input_on) {
        g_typing = true;
        edit_text(f, true, submit);
    }
    // L'altezza segue il testo; l'ultima riga dice dove sta il cursore
    float pad = 10, line_h = size * 1.3f;
    int lines = 1;
    std::string last;
    {
        std::string para;
        std::stringstream in(f.text);
        lines = 0;
        while (std::getline(in, para)) {
            std::string line, word;
            std::stringstream words(para);
            int n = 1;
            while (words >> word) {
                std::string cand = line.empty() ? word : line + " " + word;
                if (!line.empty() && measure(cand, size).x > r.width - 2 * pad) ++n, line = word;
                else line = cand;
            }
            lines += n;
            last = line;
        }
        if (!f.text.empty() && f.text.back() == '\n') lines++, last.clear();
        lines = std::max(lines, 1);
    }
    float h = std::max(r.height, lines * line_h + 2 * pad);
    Rectangle box{r.x, r.y, r.width, h};
    DrawRectangleRounded(box, 0.08f, 8, col::panel_hi);
    DrawRectangleRoundedLinesEx(box, 0.08f, 8, 2, f.active ? col::gold : col::line);
    if (f.text.empty() && !f.active) text(placeholder, r.x + pad, r.y + pad, size, col::dim);
    else text_wrapped(f.text, r.x + pad, r.y + pad, r.width - 2 * pad, size, col::text);
    // Il cursore è disegnato a parte, in fondo al testo: attaccato al testo come carattere lo faceva andare a capo a
    // ogni lampeggio. Gli spazi in coda non sono ancora nella riga: lo spostano loro
    if (f.active && caret_on()) {
        size_t spaces = 0;
        while (spaces < f.text.size() && f.text[f.text.size() - 1 - spaces] == ' ') spaces++;
        float cx = r.x + pad + measure(last, size).x + float(spaces) * measure("a a", size).x - float(spaces) * measure("aa", size).x + 2;
        cx = std::min(cx, r.x + r.width - pad);
        DrawRectangle(int(cx), int(r.y + pad + float(lines - 1) * line_h), 2, int(size), col::gold);
    }
    return h;
}

bool text_field(Rectangle r, TextField& f, const std::string& placeholder, float size) {
    bool hover = hot(r);
    if (input_on && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) f.active = hover;
    if (hover) set_cursor(MOUSE_CURSOR_IBEAM);
    bool changed = false;
    if (f.active && input_on) {
        g_typing = true;
        changed = edit_text(f, false);
    }
    DrawRectangleRounded(r, 0.2f, 8, col::panel_hi);
    DrawRectangleRoundedLinesEx(r, 0.2f, 8, 2, f.active ? col::gold : col::line);
    float pad = 12, ty = r.y + (r.height - size) / 2;
    clip_begin(int(r.x + 4), int(r.y), int(r.width - 8), int(r.height));
    if (f.text.empty() && !f.active) {
        text(placeholder, r.x + pad, ty, size, col::dim);
    } else {
        float w = measure(f.text, size).x;
        float x = r.x + pad - std::max(0.f, w - (r.width - 2 * pad - 4)); // mostra la coda se è lungo
        text(f.text, x, ty, size, col::text);
        if (f.active && caret_on()) DrawRectangle(int(x + w + 2), int(ty), 2, int(size), col::gold);
    }
    clip_end();
    return changed;
}

bool slider(Rectangle r, float& value) {
    bool hover = hot({r.x - 8, r.y - 10, r.width + 16, r.height + 20});
    bool changed = false;
    if (hover && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        float v = std::clamp((GetMousePosition().x - r.x) / r.width, 0.f, 1.f);
        changed = v != value;
        value = v;
    }
    progress_bar(r, value, col::gold);
    DrawCircleV({r.x + r.width * value, r.y + r.height / 2}, r.height, col::text);
    if (hover) set_cursor(MOUSE_CURSOR_POINTING_HAND);
    return changed;
}

bool toggle(Rectangle r, bool& value) {
    bool hover = hot(r);
    bool clicked = hover && IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
    if (clicked) value = !value;
    DrawRectangleRounded(r, 1.f, 12, value ? col::green : col::panel_hi);
    float rad = r.height / 2 - 3;
    DrawCircleV({value ? r.x + r.width - rad - 3 : r.x + rad + 3, r.y + r.height / 2}, rad, col::text);
    if (hover) set_cursor(MOUSE_CURSOR_POINTING_HAND);
    return clicked;
}

float text_wrapped(const std::string& s, float x, float y, float width, float size, Color c, int max_lines) {
    float line_h = size * 1.3f;
    int lines = 0;
    std::string para;
    std::stringstream in(s);
    while (std::getline(in, para)) {
        std::string line, word;
        std::stringstream words(para);
        auto flush = [&] {
            if (max_lines && lines >= max_lines) return;
            text(line, x, y + lines * line_h, size, c);
            lines++;
            line.clear();
        };
        while (words >> word) {
            std::string candidate = line.empty() ? word : line + " " + word;
            if (!line.empty() && measure(candidate, size).x > width) {
                flush();
                line = word;
            } else {
                line = candidate;
            }
        }
        if (!line.empty() || para.empty()) flush();
    }
    return lines * line_h;
}

std::string ellipsize(const std::string& s, float width, float size, bool bold) {
    if (measure(s, size, bold).x <= width) return s;
    std::string t = s;
    while (!t.empty()) {
        size_t n = t.size(); // toglie un carattere UTF-8 intero
        while (n > 0 && (static_cast<unsigned char>(t[n - 1]) & 0xC0) == 0x80) --n;
        t.resize(n > 0 ? n - 1 : 0);
        while (!t.empty() && t.back() == ' ') t.pop_back();
        if (measure(t + "...", size, bold).x <= width) return t + "...";
    }
    return "";
}

std::string fmt_time(double seconds) {
    if (seconds < 0) seconds = 0;
    long s = long(seconds);
    char buf[32];
    if (s >= 3600) std::snprintf(buf, sizeof buf, "%ld:%02ld:%02ld", s / 3600, (s / 60) % 60, s % 60);
    else std::snprintf(buf, sizeof buf, "%ld:%02ld", s / 60, s % 60);
    return buf;
}

std::string fmt_left(double seconds) { return fmt_time(std::ceil(seconds - 1e-6)); }

std::string fmt_num(double v, int decimals) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
    return buf;
}

std::string fmt_duration(double minutes) {
    if (minutes < 55) return std::to_string(std::max(5, int(std::lround(minutes / 5)) * 5)) + " min";
    if (minutes >= 600) return std::to_string(int(std::lround(minutes / 60))) + " h";
    int tens = int(std::lround(minutes / 10)); // a 10 minuti
    return std::to_string(tens / 6) + " h" + (tens % 6 ? " " + std::to_string(tens % 6 * 10) + " min" : "");
}

} // namespace ui
