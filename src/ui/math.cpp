// Le formule: MicroTeX sopra raylib. Font, TextLayout e Graphics2D di MicroTeX implementati con i font e le
// primitive di raylib, una cache delle formule interpretate, misura e disegno di una formula. Il testo con formule è
// in rich_text.cpp, i fogli di esercizi e soluzioni in sheets.cpp.
#include "ui/math.hpp"
#include "ui/math_internal.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <set>
#include <cstdint>
#include <fstream>
#include <list>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

#include <raylib.h>

// raylib definisce i colori come macro, MicroTeX anche: si tolgono quelli di raylib prima dei suoi header
#undef LIGHTGRAY
#undef GRAY
#undef DARKGRAY
#undef YELLOW
#undef GOLD
#undef ORANGE
#undef PINK
#undef RED
#undef MAROON
#undef GREEN
#undef LIME
#undef DARKGREEN
#undef SKYBLUE
#undef BLUE
#undef DARKBLUE
#undef PURPLE
#undef VIOLET
#undef DARKPURPLE
#undef BEIGE
#undef BROWN
#undef DARKBROWN
#undef WHITE
#undef BLACK
#undef BLANK
#undef MAGENTA
#undef RAYWHITE
#undef PI // MicroTeX ha la sua costante PI

#include "core/formula.h"
#include "latex.h"
#include "ui/pdf_view.hpp"
#include "ui/ui.hpp"

namespace ui {

namespace {

// --- Font: i TTF di MicroTeX (e quelli dell'interfaccia per il testo), caricati in raylib a ogni dimensione usata

// Metriche verticali di un TTF, per mettere i glifi sulla linea di base: raylib li carica con l'altezza
// ascendente - discendente pari alla dimensione, MicroTeX li vuole con l'em pari alla dimensione.
struct TtfMetrics {
    float units_per_em = 1000, ascent = 800, descent = -200;
};

TtfMetrics read_metrics(const std::string& file) {
    TtfMetrics m;
    std::ifstream in(file, std::ios::binary);
    std::vector<unsigned char> b((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    auto u16 = [&](size_t o) { return o + 2 <= b.size() ? int(b[o] << 8 | b[o + 1]) : 0; };
    auto s16 = [&](size_t o) { return int(int16_t(uint16_t(u16(o)))); };
    auto u32 = [&](size_t o) { return o + 4 <= b.size() ? size_t(b[o]) << 24 | size_t(b[o + 1]) << 16 | size_t(b[o + 2]) << 8 | b[o + 3] : 0; };
    int tables = u16(4);
    for (int i = 0; i < tables; ++i) {
        size_t rec = 12 + size_t(i) * 16;
        if (rec + 16 > b.size()) break;
        std::string tag(b.begin() + long(rec), b.begin() + long(rec) + 4);
        size_t off = u32(rec + 8);
        if (tag == "head") m.units_per_em = float(std::max(16, u16(off + 18)));
        if (tag == "hhea") m.ascent = float(s16(off + 4)), m.descent = float(s16(off + 6));
    }
    return m;
}

struct FontCache {
    std::map<std::string, TtfMetrics> metrics;
    std::map<std::pair<std::string, int>, ::Font> fonts; // (file, dimensione caricata in pixel) -> font
};
FontCache& cache() {
    static FontCache c;
    return c;
}

// Il font del file per glifi alti `em` pixel (em: dimensione logica); si carica alla risoluzione dello schermo
const ::Font& font_for(const std::string& file, float em, float* draw_size, float* baseline) {
    FontCache& fc = cache();
    auto mi = fc.metrics.find(file);
    if (mi == fc.metrics.end()) mi = fc.metrics.emplace(file, read_metrics(file)).first;
    const TtfMetrics& m = mi->second;
    float line = em * (m.ascent - m.descent) / m.units_per_em; // dimensione raylib per quell'em
    float dpi = GetWindowScaleDPI().y;
    int px = std::max(6, int(std::lround(line * dpi / 2)) * 2); // a passi di 2 pixel: poche dimensioni diverse
    auto key = std::make_pair(file, px);
    auto it = fc.fonts.find(key);
    if (it == fc.fonts.end()) {
        std::vector<int> cps;
        for (int c = 0; c < 256; ++c) cps.push_back(c);
        // Il testo dentro le formule (\text) usa i font dell'interfaccia: lettere accentate e punteggiatura tipografica
        for (int c : {0x2019, 0x201C, 0x201D, 0x2026, 0x2013, 0x2014}) cps.push_back(c);
        // I font Computer Modern hanno glifi più alti dell'em e solo una parte dei caratteri chiesti: raylib lo segnala
        // a ogni dimensione, ma è normale. Si tacciono gli avvisi solo qui.
        SetTraceLogLevel(LOG_ERROR);
        ::Font f = LoadFontEx(file.c_str(), px, cps.data(), int(cps.size()));
        SetTraceLogLevel(LOG_WARNING);
        SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
        it = fc.fonts.emplace(key, f).first;
    }
    *draw_size = line;
    *baseline = line * m.ascent / (m.ascent - m.descent);
    return it->second;
}

class RlFont final : public tex::Font {
public:
    RlFont(std::string file, float size, int style = tex::PLAIN) : file_(std::move(file)), size_(size), style_(style) {}
    float getSize() const override { return size_; }
    tex::sptr<tex::Font> deriveFont(int style) const override {
        // Il grassetto del testo si fa con il font grassetto dell'interfaccia
        bool ui_font = file_ == font_file(false) || file_ == font_file(true);
        std::string f = ui_font ? font_file((style & tex::BOLD) != 0) : file_;
        return std::make_shared<RlFont>(f, size_, style);
    }
    bool operator==(const tex::Font& o) const override {
        auto& f = static_cast<const RlFont&>(o);
        return f.file_ == file_ && f.size_ == size_ && f.style_ == style_;
    }
    bool operator!=(const tex::Font& o) const override { return !(*this == o); }
    const std::string& file() const { return file_; }

private:
    std::string file_;
    float size_;
    int style_;
};

// --- Graphics2D: una trasformazione affine, colore e tratto; i glifi con i font di raylib, il resto con le primitive

class RlGraphics final : public tex::Graphics2D {
public:
    RlGraphics() { reset(); }

    void setColor(tex::color c) override { color_ = c; }
    tex::color getColor() const override { return color_; }
    void setStroke(const tex::Stroke& s) override { stroke_ = s; }
    const tex::Stroke& getStroke() const override { return stroke_; }
    void setStrokeWidth(float w) override { stroke_.lineWidth = w; }
    const tex::Font* getFont() const override { return font_; }
    void setFont(const tex::Font* f) override { font_ = static_cast<const RlFont*>(f); }

    void translate(float dx, float dy) override {
        e_ += a_ * dx + c_ * dy;
        f_ += b_ * dx + d_ * dy;
    }
    void scale(float sx, float sy) override {
        a_ *= sx, b_ *= sx, c_ *= sy, d_ *= sy;
        sx_ *= sx, sy_ *= sy;
    }
    void rotate(float t) override {
        float cs = std::cos(t), sn = std::sin(t);
        float a = a_ * cs + c_ * sn, b = b_ * cs + d_ * sn, c = -a_ * sn + c_ * cs, d = -b_ * sn + d_ * cs;
        a_ = a, b_ = b, c_ = c, d_ = d;
    }
    void rotate(float t, float px, float py) override {
        translate(px, py);
        rotate(t);
        translate(-px, -py);
    }
    void reset() override {
        a_ = d_ = 1, b_ = c_ = e_ = f_ = 0;
        sx_ = sy_ = 1;
    }
    float sx() const override { return sx_; }
    float sy() const override { return sy_; }

    void drawChar(wchar_t ch, float x, float y) override {
        if (!font_) return;
        Vector2 p = at(x, y);
        float em = font_->getSize() * std::hypot(c_, d_), size = 0, base = 0;
        const ::Font& f = font_for(font_->file(), em, &size, &base);
        float angle = std::atan2(b_, a_) * 57.29578f; // in gradi
        if (std::fabs(angle) < 0.01f) {
            DrawTextCodepoint(f, int(ch), {p.x, p.y - base}, size, tint());
        } else {
            int len = 0;
            const char* utf8 = CodepointToUTF8(int(ch), &len);
            std::string s(utf8, size_t(len));
            DrawTextPro(f, s.c_str(), p, {0, base}, angle, size, 0, tint());
        }
    }
    void drawText(const std::wstring& t, float x, float y) override {
        // Raro (MicroTeX usa drawChar e TextLayout): un carattere dopo l'altro con l'avanzamento del font
        for (wchar_t ch : t) {
            drawChar(ch, x, y);
            if (!font_) break;
            float size = 0, base = 0;
            const ::Font& f = font_for(font_->file(), font_->getSize(), &size, &base);
            int gi = GetGlyphIndex(f, int(ch));
            x += float(f.glyphs[gi].advanceX ? f.glyphs[gi].advanceX : int(f.recs[gi].width)) * size / float(f.baseSize);
        }
    }
    void drawLine(float x1, float y1, float x2, float y2) override {
        DrawLineEx(at(x1, y1), at(x2, y2), std::max(1.f, stroke_.lineWidth * std::hypot(c_, d_)), tint());
    }
    void drawRect(float x, float y, float w, float h) override {
        drawLine(x, y, x + w, y);
        drawLine(x + w, y, x + w, y + h);
        drawLine(x + w, y + h, x, y + h);
        drawLine(x, y + h, x, y);
    }
    void fillRect(float x, float y, float w, float h) override {
        Vector2 p = at(x, y), q = at(x + w, y + h);
        Rectangle r{std::min(p.x, q.x), std::min(p.y, q.y), std::fabs(q.x - p.x), std::fabs(q.y - p.y)};
        // Le linee di frazione sottili restano visibili: almeno un pixel fisico
        float min = 1.f / GetWindowScaleDPI().y;
        if (r.height < min) r.height = min;
        if (r.width < min) r.width = min;
        DrawRectangleRec(r, tint());
    }
    void drawRoundRect(float x, float y, float w, float h, float rx, float ry) override {
        Vector2 p = at(x, y), q = at(x + w, y + h);
        Rectangle r{std::min(p.x, q.x), std::min(p.y, q.y), std::fabs(q.x - p.x), std::fabs(q.y - p.y)};
        float rad = std::max(rx, ry) * std::hypot(a_, b_);
        DrawRectangleRoundedLinesEx(r, std::min(1.f, 2 * rad / std::max(1.f, std::min(r.width, r.height))), 8,
                                    std::max(1.f, stroke_.lineWidth * std::hypot(c_, d_)), tint());
    }
    void fillRoundRect(float x, float y, float w, float h, float rx, float ry) override {
        Vector2 p = at(x, y), q = at(x + w, y + h);
        Rectangle r{std::min(p.x, q.x), std::min(p.y, q.y), std::fabs(q.x - p.x), std::fabs(q.y - p.y)};
        float rad = std::max(rx, ry) * std::hypot(a_, b_);
        DrawRectangleRounded(r, std::min(1.f, 2 * rad / std::max(1.f, std::min(r.width, r.height))), 8, tint());
    }

private:
    Vector2 at(float x, float y) const { return {a_ * x + c_ * y + e_, b_ * x + d_ * y + f_}; }
    Color tint() const {
        return Color{(unsigned char)tex::color_r(color_), (unsigned char)tex::color_g(color_), (unsigned char)tex::color_b(color_),
                     (unsigned char)tex::color_a(color_)};
    }

    float a_ = 1, b_ = 0, c_ = 0, d_ = 1, e_ = 0, f_ = 0, sx_ = 1, sy_ = 1;
    tex::color color_ = tex::black;
    tex::Stroke stroke_;
    const RlFont* font_ = nullptr;
};

// --- TextLayout: testo normale dentro le formule (\text{...}), con i font dell'interfaccia

class RlTextLayout final : public tex::TextLayout {
public:
    RlTextLayout(const std::wstring& src, const tex::sptr<tex::Font>& f) : text_(src), font_(std::static_pointer_cast<RlFont>(f)) {}
    void getBounds(tex::Rect& r) override {
        float size = 0, base = 0;
        const ::Font& f = font_for(font_->file(), font_->getSize(), &size, &base);
        std::string s = utf8();
        Vector2 m = MeasureTextEx(f, s.c_str(), size, 0);
        r = tex::Rect(0, -base, m.x, m.y);
    }
    void draw(tex::Graphics2D& g2, float x, float y) override {
        // Un carattere alla volta, con la trasformazione di g2
        auto& g = static_cast<RlGraphics&>(g2);
        const tex::Font* old = g.getFont();
        g.setFont(font_.get());
        float size = 0, base = 0;
        const ::Font& f = font_for(font_->file(), font_->getSize(), &size, &base);
        for (wchar_t ch : text_) {
            g.drawChar(ch, x, y);
            int gi = GetGlyphIndex(f, int(ch));
            x += float(f.glyphs[gi].advanceX ? f.glyphs[gi].advanceX : int(f.recs[gi].width)) * size / float(f.baseSize);
        }
        g.setFont(old);
    }

private:
    std::string utf8() const {
        std::string s;
        for (wchar_t ch : text_) {
            int len = 0;
            const char* u = CodepointToUTF8(int(ch), &len);
            s.append(u, size_t(len));
        }
        return s;
    }
    std::wstring text_;
    tex::sptr<RlFont> font_;
};

// --- Cache delle formule interpretate

struct Entry {
    std::unique_ptr<tex::TeXRender> render; // nullptr: non si interpreta
    std::list<std::string>::iterator lru;
};
constexpr size_t kMaxFormulas = 600;
std::unordered_map<std::string, Entry> formulas;
std::list<std::string> lru; // la più recente in testa
bool ready = false;

std::wstring widen(const std::string& s) {
    std::wstring w;
    for (size_t i = 0; i < s.size();) {
        int len = 0;
        int cp = GetCodepoint(s.c_str() + i, &len);
        w.push_back(wchar_t(cp));
        i += size_t(std::max(1, len));
    }
    return w;
}

// Le macro degli appunti (convenzioni di /convert) che MicroTeX non conosce, e nelle formule a sé i limiti sotto
// \lim, \max... come in TeX (MicroTeX li mette accanto)
std::string expand(const std::string& in, bool display) {
    auto letter = [](char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; };
    auto arg = [&](size_t& i) { // l'argomento in s[i]: {gruppo} o un carattere
        while (i < in.size() && in[i] == ' ') ++i;
        if (i < in.size() && in[i] == '{') {
            int d = 0;
            size_t a = i;
            for (; i < in.size(); ++i) {
                if (in[i] == '{') ++d;
                else if (in[i] == '}' && --d == 0) break;
            }
            ++i;
            return in.substr(a + 1, i - a - 2);
        }
        return i < in.size() ? std::string(1, in[i++]) : std::string();
    };
    std::string out;
    int depth = 0;
    for (size_t i = 0; i < in.size();) {
        char c = in[i];
        if (c == '{') ++depth;
        if (c == '}') --depth;
        if (c != '\\' || i + 1 >= in.size() || !letter(in[i + 1])) {
            out += c;
            if (c == '\\' && i + 1 < in.size()) out += in[++i];
            ++i;
            continue;
        }
        size_t j = i + 1;
        while (j < in.size() && letter(in[j])) ++j;
        std::string cmd = in.substr(i + 1, j - i - 1);
        if (cmd == "R" || cmd == "N" || cmd == "Z" || cmd == "Q" || cmd == "C") {
            out += "\\mathbb{" + cmd + "}";
            i = j;
        } else if (cmd == "norm" || cmd == "abs") {
            std::string a = expand(arg(j), display);
            out += cmd == "norm" ? "\\left\\|" + a + "\\right\\|" : "\\left|" + a + "\\right|";
            i = j;
        } else if (cmd == "vv" || cmd == "bm") {
            std::string a = arg(j);
            bool latin = !a.empty() && a[0] != '\\';
            out += (cmd == "vv" && latin ? "\\mathbf{" : "\\boldsymbol{") + expand(a, display) + "}";
            i = j;
        } else if (cmd == "rot" || cmd == "diver" || cmd == "Erf") {
            out += std::string("\\operatorname{") + (cmd == "diver" ? "div" : cmd) + "}";
            i = j;
        } else {
            out += in.substr(i, j - i);
            i = j;
            static const char* ops[] = {"lim", "max", "min", "sup", "inf", "limsup", "liminf"};
            bool op = std::any_of(std::begin(ops), std::end(ops), [&](const char* o) { return cmd == o; });
            size_t k = i;
            while (k < in.size() && in[k] == ' ') ++k;
            if (display && op && depth == 0 && k < in.size() && in[k] == '_') out += "\\limits";
        }
    }
    return out;
}

tex::TeXRender* get(const std::string& latex, float size, bool display) {
    if (!ready) return nullptr;
    std::string key = std::to_string(int(std::lround(size * 10))) + (display ? "D" : "T") + latex;
    auto it = formulas.find(key);
    if (it != formulas.end()) {
        lru.splice(lru.begin(), lru, it->second.lru);
        return it->second.render.get();
    }
    Entry e;
    try {
        tex::Formula f;
        f.setLaTeX(widen(expand(latex, display)));
        tex::TeXRenderBuilder b;
        e.render.reset(b.setStyle(display ? tex::TexStyle::display : tex::TexStyle::text).setTextSize(size).build(f));
        e.render->setInsets(tex::Insets(), true); // senza il bordo che MicroTeX mette intorno: si allinea al testo
    } catch (const std::exception&) {
        e.render.reset();
    }
    lru.push_front(key);
    e.lru = lru.begin();
    tex::TeXRender* r = e.render.get();
    formulas.emplace(key, std::move(e));
    while (formulas.size() > kMaxFormulas) {
        formulas.erase(lru.back());
        lru.pop_back();
    }
    return r;
}

} // namespace

void math_init(const std::string& res_dir) {
    try {
        tex::LaTeX::init(res_dir);
        ready = true;
    } catch (const std::exception&) {
        ready = false;
    }
}

void math_shutdown() {
    formulas.clear();
    lru.clear();
    for (auto& [k, f] : cache().fonts) UnloadFont(f);
    cache().fonts.clear();
    if (ready) tex::LaTeX::release();
    ready = false;
}

MathSize math_size(const std::string& latex, float size, bool display) {
    MathSize s;
    tex::TeXRender* r = get(latex, size, display);
    if (!r) return s;
    s.ok = true;
    s.width = float(r->getWidth());
    s.height = float(r->getHeight());
    s.ascent = s.height - float(r->getDepth());
    return s;
}

float draw_math(const std::string& latex, float x, float baseline, float size, Color c, bool display) {
    tex::TeXRender* r = get(latex, size, display);
    if (!r) return 0;
    RlGraphics g;
    r->setForeground(tex::argb(int(c.a), int(c.r), int(c.g), int(c.b)));
    float top = baseline - (float(r->getHeight()) - float(r->getDepth()));
    // draw vuole interi: la parte frazionaria va nella trasformazione (sugli schermi ad alta densità conta)
    float ix = std::floor(x), iy = std::floor(top);
    g.translate(x - ix, top - iy);
    r->draw(g, int(ix), int(iy));
    return float(r->getWidth());
}


float text_ascent_fraction() {
    static TtfMetrics fm = read_metrics(font_file(false));
    return fm.ascent / (fm.ascent - fm.descent);
}

bool math_parses(const std::string& latex, bool display) {
    if (!ready) return true;
    try {
        tex::Formula base;
        tex::TeXParser strict(false, L"", &base);
        tex::Formula f(strict, widen(expand(latex, display)));
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

} // namespace ui

// --- Le fabbriche che MicroTeX chiama

namespace tex {

Font* Font::create(const std::string& file, float size) { return new ui::RlFont(file, size); }

sptr<Font> Font::_create(const std::string&, int style, float size) {
    // Serif, SansSerif...: il testo nelle formule usa i font dell'interfaccia
    return std::make_shared<ui::RlFont>(ui::font_file((style & BOLD) != 0), size, style);
}

sptr<TextLayout> TextLayout::create(const std::wstring& src, const sptr<Font>& font) {
    return std::make_shared<ui::RlTextLayout>(src, font);
}

} // namespace tex
