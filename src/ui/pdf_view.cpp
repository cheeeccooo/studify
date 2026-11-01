#include "ui/pdf_view.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <memory>
#include <set>
#include <vector>

#include "ui/ui.hpp"

namespace ui {

namespace {

std::unique_ptr<st::pdf::Renderer> renderer;
std::vector<PdfView*> views; // viste aperte, per consegnare le immagini pronte

// Pagine singole (testi e soluzioni trascritti)
struct PageTex {
    Texture2D tex{};
    double used = 0;
};
std::map<std::string, PageTex> page_cache;     // chiave: percorso#pagina#larghezza
std::set<std::string> page_pending;
constexpr size_t kMaxPageImages = 120;
std::string page_key(const std::string& path, int page, int width) {
    return path + "#" + std::to_string(page) + "#" + std::to_string(width);
}

constexpr float kMargin = 16, kGap = 14, kToolbar = 46;
constexpr float kMinZoom = 0.1f, kMaxZoom = 3.f; // 1 = la pagina (o la coppia) larga quanto l'area

bool spread = false;                     // vista doppia: due pagine affiancate
// Lo zoom che si sta scrivendo a mano (uno alla volta, nella vista che l'ha aperto)
TextField zoom_field;
const PdfView* zoom_editing = nullptr;

// Zoom in percentuale, sempre su valori tondi: passo di 5 fino al 50%, di 10 fino al 200%, di 25 oltre
int zoom_step(int pct, bool up) {
    int s = (up ? pct < 50 : pct <= 50) ? 5 : (up ? pct < 200 : pct <= 200) ? 10 : 25;
    int next = up ? (pct / s + 1) * s : ((pct + s - 1) / s - 1) * s;
    return std::clamp(next, int(kMinZoom * 100), int(kMaxZoom * 100));
}
std::function<void(bool)> spread_changed; // per salvare la scelta
constexpr size_t kMaxTextures = 14;
constexpr int kWidthBucket = 128; // larghezze arrotondate: ridimensionare non rifà tutto a ogni pixel

void free_textures(PdfView& v) {
    for (auto& [p, t] : v.textures) UnloadTexture(t.tex);
    v.textures.clear();
}

void deliver_ready() {
    if (!renderer) return;
    for (auto& img : renderer->take_ready()) {
        std::string key = page_key(img.path, img.page, img.width);
        if (page_pending.count(key)) {
            page_pending.erase(key);
            Image im{img.rgba.data(), img.w, img.h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
            PageTex& pt = page_cache[key];
            if (pt.tex.id) UnloadTexture(pt.tex);
            pt.tex = LoadTextureFromImage(im);
            SetTextureFilter(pt.tex, TEXTURE_FILTER_BILINEAR);
            pt.used = GetTime();
            if (page_cache.size() > kMaxPageImages) {
                auto victim = page_cache.begin();
                for (auto it = page_cache.begin(); it != page_cache.end(); ++it)
                    if (it->second.used < victim->second.used) victim = it;
                UnloadTexture(victim->second.tex);
                page_cache.erase(victim);
            }
        }
        for (PdfView* v : views) {
            if (v->path != img.path) continue;
            auto& slot = v->textures[img.page];
            if (slot.tex.id) UnloadTexture(slot.tex);
            Image im{img.rgba.data(), img.w, img.h, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
            slot.tex = LoadTextureFromImage(im);
            SetTextureFilter(slot.tex, TEXTURE_FILTER_BILINEAR);
            slot.width = img.width;
            slot.used = GetTime();
        }
    }
}

void evict(PdfView& v, int keep_from, int keep_to) {
    while (v.textures.size() > kMaxTextures) {
        auto victim = v.textures.end();
        for (auto it = v.textures.begin(); it != v.textures.end(); ++it) {
            if (it->first >= keep_from && it->first <= keep_to) continue;
            if (victim == v.textures.end() || it->second.used < victim->second.used) victim = it;
        }
        if (victim == v.textures.end()) break;
        UnloadTexture(victim->second.tex);
        v.textures.erase(victim);
    }
}

} // namespace

void pdf_init() {
    if (!renderer) renderer = std::make_unique<st::pdf::Renderer>();
}

st::pdf::Renderer* pdf_renderer() { return renderer.get(); }

void pdf_goto(PdfView& v, int page) { v.jump_to = std::max(0, page), v.jump_end = false; }
void pdf_goto_end(PdfView& v, int page) { v.jump_to = std::max(0, page), v.jump_end = true; }

void pdf_set_spread(bool on, std::function<void(bool)> on_change) {
    spread = on;
    spread_changed = std::move(on_change);
}

const Texture2D* pdf_page_image(const std::string& path, int page, int width_px) {
    if (!renderer || path.empty() || page < 0) return nullptr;
    deliver_ready();
    width_px = std::max(64, (width_px + 63) / 64 * 64);
    std::string key = page_key(path, page, width_px);
    auto it = page_cache.find(key);
    if (it != page_cache.end()) {
        it->second.used = GetTime();
        return &it->second.tex;
    }
    if (!page_pending.count(key)) {
        page_pending.insert(key);
        renderer->request(path, page, width_px);
    }
    return nullptr;
}

int pdf_printed_page(const std::string& path, int physical) {
    if (!renderer || path.empty()) return physical;
    st::pdf::DocInfo info = renderer->info(path);
    return info.loaded ? physical + info.page_offset : physical;
}

Vector2 pdf_page_size(const std::string& path, int page) {
    if (!renderer || path.empty()) return {0, 0};
    st::pdf::DocInfo info = renderer->info(path);
    if (!info.loaded || page < 0 || page >= int(info.page_sizes.size())) return {0, 0};
    return {info.page_sizes[size_t(page)].first, info.page_sizes[size_t(page)].second};
}

float draw_pdf_page(const std::string& path, int page, float x, float y, float scale, float max_w) {
    Vector2 size = pdf_page_size(path, page);
    if (size.x <= 0) {
        text("...", x, y, 18, col::dim);
        return 24;
    }
    float w = std::min(max_w, size.x * scale), h = w * size.y / size.x;
    float dpi = GetWindowScaleDPI().x;
    if (const Texture2D* t = pdf_page_image(path, page, int(w * dpi))) {
        DrawTexturePro(*t, {0, 0, float(t->width), float(t->height)}, {x, y, w, h}, {0, 0}, 0, WHITE);
    } else {
        DrawRectangleRec({x, y, w, h}, Color{245, 242, 236, 255});
    }
    return h;
}

void pdf_shutdown() {
    for (PdfView* v : views) free_textures(*v);
    views.clear();
    for (auto& [k, t] : page_cache) UnloadTexture(t.tex);
    page_cache.clear();
    page_pending.clear();
    renderer.reset();
}

void pdf_open(PdfView& v, const std::string& path, int page, int hl_from, int hl_to) {
    if (std::find(views.begin(), views.end(), &v) == views.end()) views.push_back(&v);
    if (v.path != path) {
        free_textures(v);
        v.path = path;
        v.zoom = 1;
        v.scroll_x = 0;
        v.back.clear();
        if (renderer) renderer->drop_other_documents(path);
    }
    v.hl_from = hl_from;
    v.hl_to = hl_to;
    v.jump_to = std::max(0, page);
    v.jump_end = false;
}

void pdf_close(PdfView& v) {
    if (zoom_editing == &v) zoom_editing = nullptr;
    free_textures(v);
    std::erase(views, &v);
    v.path.clear();
}

namespace {

// Un frame del visualizzatore: l'impaginazione delle pagine, l'input, le texture da chiedere, il disegno
struct Frame {
    PdfView& v;
    const st::pdf::DocInfo& info;
    Rectangle view;
    int n, per_row;
    float page_w = 0, content_w = 0, total_h = 0;
    std::vector<float> top, left, row_top; // y di ogni pagina, x nella riga, y di ogni riga (più la fine)
    bool over_link = false;   // il mouse è su un collegamento
    Rectangle over_rect{};
    std::string over_text;

    Frame(PdfView& view_, const st::pdf::DocInfo& info_, Rectangle area)
        : v(view_), info(info_), view(area), n(int(info_.page_sizes.size())), per_row(spread && n > 1 ? 2 : 1), top(size_t(n)),
          left(size_t(n)) {
        layout();
    }

    // Impaginazione: tutte le pagine larghe uguale, una per riga o due affiancate (vista doppia)
    void layout() {
        float avail = (view.width - 2 * kMargin - float(per_row - 1) * kGap) / float(per_row);
        page_w = std::max(40.f, avail * v.zoom);
        content_w = float(per_row) * page_w + float(per_row - 1) * kGap;
        row_top.clear();
        float y = kMargin;
        for (int i = 0; i < n; i += per_row) {
            float h_row = 0;
            for (int k = 0; k < per_row && i + k < n; ++k) {
                auto [w, h] = info.page_sizes[size_t(i + k)];
                top[size_t(i + k)] = y;
                left[size_t(i + k)] = float(k) * (page_w + kGap);
                h_row = std::max(h_row, page_w * h / std::max(1.f, w));
            }
            row_top.push_back(y);
            y += h_row + kGap;
        }
        row_top.push_back(y);
        total_h = y + kMargin;
    }
    // Prima pagina della riga che contiene y
    int page_at(float y) const {
        int r = int(std::upper_bound(row_top.begin(), row_top.end(), y) - row_top.begin()) - 1;
        return std::min(n - 1, std::clamp(r, 0, int(row_top.size()) - 2) * per_row);
    }
    void go_to(int p) { v.scroll = top[size_t(std::clamp(p, 0, n - 1))] - kMargin - 14; } // con l'etichetta INIZIO in vista
    void go_to_end(int p) { // il fondo della pagina a metà della vista
        p = std::clamp(p, 0, n - 1);
        auto [w, h] = info.page_sizes[size_t(p)];
        v.scroll = top[size_t(p)] + page_w * h / std::max(1.f, w) - view.height / 2;
    }
    void set_zoom(float z) { // il centro della vista resta dov'era
        float anchor = (v.scroll + view.height / 2) / std::max(1.f, total_h);
        v.zoom = std::clamp(z, kMinZoom, kMaxZoom);
        layout();
        v.scroll = anchor * total_h - view.height / 2;
    }
    void set_spread(bool on) {
        int page = v.current;
        spread = on;
        per_row = spread && n > 1 ? 2 : 1;
        layout();
        go_to(page);
        if (spread_changed) spread_changed(spread);
    }
    void zoom_in() { set_zoom(float(zoom_step(int(std::lround(v.zoom * 100)), true)) / 100); }
    void zoom_out() { set_zoom(float(zoom_step(int(std::lround(v.zoom * 100)), false)) / 100); }
    Rectangle track() const { return {view.x + view.width - 16, view.y, 16, view.height}; }

    // Rotella (verticale; Shift o trackpad per l'orizzontale; Ctrl/Cmd per lo zoom), tastiera, trascinamento della
    // barra; poi lo scorrimento entro i limiti e la pagina corrente
    void read_input() {
        bool hover = input_enabled() && CheckCollisionPointRec(GetMousePosition(), view);
        bool mod = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL) || IsKeyDown(KEY_LEFT_SUPER) || IsKeyDown(KEY_RIGHT_SUPER);
        if (hover) {
            Vector2 wheel = GetMouseWheelMoveV();
            if (mod && wheel.y != 0) {
                // Una tacca, uno scatto: il trackpad manda frazioni, si accumulano
                v.wheel_zoom += wheel.y;
                if (v.wheel_zoom >= 1) zoom_in(), v.wheel_zoom = 0;
                else if (v.wheel_zoom <= -1) zoom_out(), v.wheel_zoom = 0;
            } else {
                v.scroll -= wheel.y * 60;
                v.scroll_x -= (IsKeyDown(KEY_LEFT_SHIFT) ? wheel.y : wheel.x) * 60;
            }
        }
        if (input_enabled() && !typing()) {
            // Frecce o WASD: su e giù scorrono, sinistra e destra cambiano pagina (o coppia di pagine)
            float step = view.height * 0.9f;
            if (IsKeyPressed(KEY_PAGE_DOWN) || IsKeyPressedRepeat(KEY_PAGE_DOWN) || IsKeyPressed(KEY_SPACE)) v.scroll += step;
            if (IsKeyPressed(KEY_PAGE_UP) || IsKeyPressedRepeat(KEY_PAGE_UP)) v.scroll -= step;
            if (IsKeyDown(KEY_DOWN) || (!mod && IsKeyDown(KEY_S))) v.scroll += 14;
            if (IsKeyDown(KEY_UP) || IsKeyDown(KEY_W)) v.scroll -= 14;
            if (key_next()) go_to(v.current + per_row);
            if (key_prev()) go_to(v.current - per_row);
            if (IsKeyPressed(KEY_HOME)) go_to(0);
            if (IsKeyPressed(KEY_END)) go_to(n - 1);
            // Ctrl/Cmd + più, meno e zero. I tasti sono quelli della tastiera americana: sull'italiana il + sta dove
            // l'americana ha ], il - dove ha /
            auto pressed = [](std::initializer_list<int> keys) {
                for (int k : keys)
                    if (IsKeyPressed(k) || IsKeyPressedRepeat(k)) return true;
                return false;
            };
            if (mod && pressed({KEY_EQUAL, KEY_KP_ADD, KEY_RIGHT_BRACKET})) zoom_in();
            if (mod && pressed({KEY_MINUS, KEY_KP_SUBTRACT, KEY_SLASH})) zoom_out();
            if (mod && pressed({KEY_ZERO, KEY_KP_0})) set_zoom(1);
        }
        // Barra di scorrimento: clic o trascinamento per saltare in un punto del documento
        if (total_h > view.height && input_enabled()) {
            float th = std::max(30.f, view.height * view.height / total_h);
            bool on_track = CheckCollisionPointRec(GetMousePosition(), track());
            if (on_track) ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (on_track && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) v.dragging = true;
            if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) v.dragging = false;
            if (v.dragging) {
                float t = (GetMousePosition().y - view.y - th / 2) / std::max(1.f, view.height - th);
                v.scroll = std::clamp(t, 0.f, 1.f) * (total_h - view.height);
            }
        }
        float total_w = content_w + 2 * kMargin;
        v.scroll = std::clamp(v.scroll, 0.f, std::max(0.f, total_h - view.height));
        v.scroll_x = std::clamp(v.scroll_x, 0.f, std::max(0.f, total_w - view.width));
        v.current = page_at(v.scroll + view.height * 0.4f);
    }

    // Le pagine visibili (first..last), più una prima e una dopo, alla larghezza want_w; l'ultima richiesta ha la
    // precedenza: prima le pagine in alto
    void request_textures(int first, int last, int want_w) {
        for (int p : {first - 1, last + 1})
            if (p >= 0 && p < n && (!v.textures.count(p) || v.textures[p].width != want_w)) renderer->request(v.path, p, want_w);
        for (int p = last; p >= first; --p)
            if (!v.textures.count(p) || v.textures[p].width != want_w) renderer->request(v.path, p, want_w);
    }

    // Le pagine dell'obiettivo: una cornice sottile dagli angoli arrotondati, staccata dalla pagina, che respira piano;
    // all'inizio e alla fine due etichette piccole appoggiate sulla cornice (INIZIO in alto a sinistra, FINE in basso a destra)
    void draw_target_frame(Rectangle r, int p) const {
        float glow = 0.5f + 0.5f * std::sin(float(GetTime()) * 2.f);
        const float gap = 10, rad = 12;
        Rectangle fr{r.x - gap, r.y - gap, r.width + 2 * gap, r.height + 2 * gap};
        float rr = std::min(1.f, 2 * rad / std::min(fr.width, fr.height));
        DrawRectangleRoundedLinesEx({fr.x - 3, fr.y - 3, fr.width + 6, fr.height + 6}, rr, 12, 3, Fade(col::gold, 0.10f + 0.10f * glow));
        DrawRectangleRoundedLinesEx(fr, rr, 12, 2, Fade(col::gold, 0.85f));
        auto label = [&](const char* t, float lx, float ly, Color c) { // centrata in verticale sulla linea della cornice
            Vector2 m = measure(t, 14, true);
            Rectangle tag{lx, ly - 12, m.x + 22, 24};
            DrawRectangleRounded(tag, 0.5f, 8, col::bg);
            DrawRectangleRoundedLinesEx(tag, 0.5f, 8, 1.5f, c);
            text(t, tag.x + 11, tag.y + 5, 14, c, true);
            return tag.width;
        };
        if (p == v.hl_from) label("INIZIO", fr.x + 18, fr.y, col::green);
        if (p == v.hl_to) {
            float w = measure("FINE", 14, true).x + 22;
            label("FINE", fr.x + fr.width - 18 - w, fr.y + fr.height, col::gold);
        }
    }

    Rectangle page_rect(int p) const {
        float x0 = view.x + std::max(kMargin, (view.width - content_w) / 2) - v.scroll_x;
        auto [w, h] = info.page_sizes[size_t(p)];
        return Rectangle{x0 + left[size_t(p)], view.y + top[size_t(p)] - v.scroll, page_w, page_w * h / std::max(1.f, w)};
    }

    // Segue un collegamento: dentro al documento si può tornare indietro con TORNA. Fuori si aprono solo le pagine web e
    // la posta: un PDF può contenere indirizzi di ogni tipo
    void follow(const st::pdf::Link& l) {
        if (l.page >= 0 && l.page < n) {
            v.back.push_back(v.scroll / std::max(1.f, total_h));
            auto [w, h] = info.page_sizes[size_t(l.page)];
            if (l.page_y < 0) go_to(l.page);
            else v.scroll = top[size_t(l.page)] + page_w * h / std::max(1.f, w) * l.page_y - 24;
        } else if (web_address(l.uri)) {
            OpenURL(l.uri.c_str());
        }
    }
    static bool web_address(const std::string& uri) {
        std::string low = uri;
        for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
        return low.rfind("http://", 0) == 0 || low.rfind("https://", 0) == 0 || low.rfind("mailto:", 0) == 0;
    }

    // I collegamenti sotto il mouse: la manina, il riquadro, dove porta; il clic vale se comincia e finisce sullo stesso
    void read_links(int first, int last) {
        Vector2 mouse = GetMousePosition();
        bool in_view = input_enabled() && CheckCollisionPointRec(mouse, view) && !CheckCollisionPointRec(mouse, track()) && !v.dragging;
        if (in_view) {
            for (int p = first; p <= last && !over_link; ++p) {
                Rectangle r = page_rect(p);
                if (!CheckCollisionPointRec(mouse, r)) continue;
                float fx = (mouse.x - r.x) / r.width, fy = (mouse.y - r.y) / r.height;
                for (const auto& l : renderer->links(v.path, p)) {
                    if (fx < l.x0 || fx > l.x1 || fy < l.y0 || fy > l.y1) continue;
                    if (l.page < 0 && !web_address(l.uri)) continue;
                    over_link = true;
                    over_rect = {r.x + l.x0 * r.width, r.y + l.y0 * r.height, (l.x1 - l.x0) * r.width, (l.y1 - l.y0) * r.height};
                    over_text = l.page >= 0 ? "Vai a p. " + std::to_string(l.page + 1 + info.page_offset) : l.uri;
                    set_cursor(MOUSE_CURSOR_POINTING_HAND);
                    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) v.link_down = true;
                    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && v.link_down) follow(l);
                    break;
                }
            }
        }
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) || !over_link) v.link_down = false;
    }

    void draw_pages(int first, int last) {
        ui::clip_begin(int(view.x), int(view.y), int(view.width), int(view.height));
        for (int p = first; p <= last; ++p) {
            Rectangle r = page_rect(p);
            auto it = v.textures.find(p);
            if (it != v.textures.end()) {
                it->second.used = GetTime();
                Texture2D& t = it->second.tex;
                DrawTexturePro(t, {0, 0, float(t.width), float(t.height)}, r, {0, 0}, 0, WHITE);
            } else {
                DrawRectangleRec(r, Color{245, 242, 236, 255});
                text_center("pagina " + std::to_string(p + 1) + "...", r.x + r.width / 2, r.y + 30, 18, col::dim);
            }
        }
        // Cornici ed etichette dopo tutte le pagine: escono dai bordi (FINE sotto l'ultima pagina) e la pagina dopo non
        // deve coprirle; anche quella appena sopra la vista, che può lasciare la sua etichetta in cima
        for (int p = std::max(0, first - per_row); p <= last; ++p)
            if (p >= v.hl_from && p <= v.hl_to) draw_target_frame(page_rect(p), p);
        if (over_link) DrawRectangleRec(over_rect, Fade(col::blue, 0.18f));
        ui::clip_end();
        if (over_link) tooltip(over_text, over_rect.x, std::min(over_rect.y + over_rect.height + 4, view.y + view.height - 30), col::text);
    }

    // Lo zoom in percentuale, scrivibile a mano: clic sul numero, Invio per applicarlo, Esc o clic fuori per lasciar perdere
    void draw_zoom_field(Rectangle zr) {
        if (zoom_editing == &v) {
            text_field(zr, zoom_field, "", 18);
            std::string digits;
            for (char c : zoom_field.text)
                if (std::isdigit(static_cast<unsigned char>(c)) && digits.size() < 3) digits += c;
            zoom_field.text = digits;
            if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) {
                if (!digits.empty()) set_zoom(float(std::clamp(std::stoi(digits), int(kMinZoom * 100), int(kMaxZoom * 100))) / 100);
                zoom_editing = nullptr;
            } else if (IsKeyPressed(KEY_ESCAPE) || !zoom_field.active) {
                zoom_editing = nullptr;
            }
            return;
        }
        bool over = input_enabled() && CheckCollisionPointRec(GetMousePosition(), zr);
        if (over) {
            set_cursor(MOUSE_CURSOR_IBEAM);
            DrawRectangleRounded(zr, 0.2f, 8, col::panel_hi);
        }
        text_center(std::to_string(int(std::lround(v.zoom * 100))) + "%", zr.x + 28, zr.y + 7, 18, over ? col::text : col::dim);
        if (over && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            zoom_editing = &v;
            zoom_field.text = std::to_string(int(std::lround(v.zoom * 100)));
            zoom_field.active = true;
        }
    }

    // Pagina precedente e successiva, il numero stampato (in vista doppia la coppia), zoom, adatta, 1 o 2 pagine
    void draw_toolbar(Rectangle tb) {
        DrawRectangleRec(tb, col::panel);
        float bx = tb.x + 8, by = tb.y + 6, bh = kToolbar - 12;
        if (button({bx, by, 40, bh}, "<", v.current > 0, col::panel_hi, 20)) go_to(v.current - per_row);
        bx += 46;
        int printed = v.current + 1 + info.page_offset;
        std::string pages = std::to_string(printed) + (per_row == 2 && v.current + 1 < n ? "-" + std::to_string(printed + 1) : "");
        std::string label = "p. " + pages + (info.page_offset ? "" : " / " + std::to_string(n));
        text(label, bx + 6, by + 7, 19, col::text, true);
        bx += measure(label, 19, true).x + 18;
        if (button({bx, by, 40, bh}, ">", v.current + per_row < n, col::panel_hi, 20)) go_to(v.current + per_row);
        bx += 58;
        if (button({bx, by, 40, bh}, "-", v.zoom > kMinZoom + 1e-3f, col::panel_hi, 22)) zoom_out();
        bx += 46;
        draw_zoom_field({bx + 2, by, 56, bh});
        bx += 60;
        if (button({bx, by, 40, bh}, "+", v.zoom < kMaxZoom - 1e-3f, col::panel_hi, 22)) zoom_in();
        bx += 46;
        if (button({bx, by, 90, bh}, "adatta", v.zoom != 1, col::panel_hi, 16)) set_zoom(1);
        bx += 104;
        // Una pagina per riga o due affiancate: la scelta vale per tutti i PDF e resta salvata
        if (button({bx, by, 124, bh}, spread ? "2 PAGINE" : "1 PAGINA", n > 1, spread ? col::blue : col::panel_hi, 16)) set_spread(!spread);
        bx += 134;
        // Dopo aver seguito un collegamento: si torna dov'era
        if (!v.back.empty() && button({std::min(bx, tb.x + tb.width - 106), by, 96, bh}, "TORNA", true, col::blue, 16)) {
            v.scroll = v.back.back() * total_h;
            v.back.pop_back();
        }
    }

    void draw_scrollbar() const {
        if (total_h <= view.height) return;
        Rectangle t = track();
        float th = std::max(30.f, view.height * view.height / total_h);
        float ty = view.y + (view.height - th) * (v.scroll / (total_h - view.height));
        bool active = v.dragging || CheckCollisionPointRec(GetMousePosition(), t);
        DrawRectangleRec(t, Fade(col::bg, active ? 0.6f : 0.3f));
        DrawRectangleRounded({t.x + 4, ty, 8, th}, 1, 6, Fade(col::text, active ? 0.75f : 0.4f));
    }
};

} // namespace

int pdf_draw(PdfView& v, Rectangle area) {
    deliver_ready();
    DrawRectangleRec(area, Color{14, 11, 12, 255});
    if (v.path.empty() || !renderer) return 0;
    st::pdf::DocInfo info = renderer->info(v.path);
    Rectangle tb{area.x, area.y, area.width, kToolbar};
    Rectangle view{area.x, area.y + kToolbar, area.width, area.height - kToolbar};
    if (info.failed) {
        text_center("Impossibile aprire il PDF: " + info.error, view.x + view.width / 2, view.y + 40, 20, col::red);
        return 0;
    }
    if (!info.loaded || info.page_sizes.empty()) {
        text_center("Apro il PDF...", view.x + view.width / 2, view.y + 40, 20, col::dim);
        return 0;
    }
    Frame f(v, info, view);
    if (v.jump_to >= 0) {
        if (v.jump_end) f.go_to_end(v.jump_to);
        else f.go_to(v.jump_to);
        v.jump_to = -1, v.jump_end = false;
    }
    f.read_input();
    float dpi = GetWindowScaleDPI().x;
    int want_w = std::max(kWidthBucket, int(std::lround(f.page_w * dpi / kWidthBucket)) * kWidthBucket);
    int first = f.page_at(v.scroll), last = std::min(f.n - 1, f.page_at(v.scroll + view.height) + f.per_row - 1);
    f.request_textures(first, last, want_w);
    f.read_links(first, last);
    f.draw_pages(first, last);
    evict(v, first - 1, last + 1);
    f.draw_toolbar(tb);
    f.draw_scrollbar();
    return f.n;
}

} // namespace ui
