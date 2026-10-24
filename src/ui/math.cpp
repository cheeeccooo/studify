// Il disegno di MicroTeX con raylib: Font, TextLayout e Graphics2D di MicroTeX implementati sopra i font e le
// primitive di raylib, più una cache delle formule interpretate.
#include "ui/math.hpp"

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

struct LoadedFont {
    ::Font font{};
    TtfMetrics metrics;
};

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
// Le formule un po' più grandi del testo: Computer Modern ha la x più bassa di Fira Sans
constexpr float kMathScale = 1.0f;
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


// --- Testo misto: parole nel font dell'interfaccia, formule di MicroTeX, i comandi di testo più comuni

namespace {

enum class Tk { Word, Space, Math, Display, Break, Para, VSpace, Item, ListBegin, ListEnd };
struct Token {
    Tk kind = Tk::Word;
    std::string text; // parola, formula, etichetta dell'elenco
    bool bold = false, emph = false;
    float amount = 0; // VSpace: frazione della riga; Space: larghezza in em (0: spazio normale)
    std::string tag;  // Display su una riga: il numero dell'equazione (\tag), disegnato a destra
    std::string tags; // Display su più righe: una formula con i soli numeri, riga per riga, da mettere a destra
    // Math seguita da punteggiatura (".", ","...): la stessa formula con la punteggiatura dentro, per quando va su
    // una riga sua (la punteggiatura dopo allora non si scrive)
    std::shared_ptr<Token> spread;
    Token(Tk k, std::string t = {}, bool b = false, bool e = false, float a = 0)
        : kind(k), text(std::move(t)), bold(b), emph(e), amount(a) {}
};

bool starts(const std::string& s, size_t i, const char* w) { return s.compare(i, std::strlen(w), w) == 0; }

// Il contenuto tra le graffe che aprono in s[i] ('{'), con le graffe annidate; i si sposta dopo la chiusa
std::string group(const std::string& s, size_t& i) {
    if (i >= s.size() || s[i] != '{') return "";
    int depth = 0;
    size_t start = i + 1;
    for (; i < s.size(); ++i) {
        if (s[i] == '\\') {
            ++i;
            continue;
        }
        if (s[i] == '{') depth++;
        else if (s[i] == '}' && --depth == 0) return s.substr(start, i++ - start);
    }
    return s.substr(start);
}

const std::set<std::string> kMathEnvs = {"equation", "equation*", "align", "align*", "gather", "gather*", "multline",
                                         "multline*", "eqnarray", "eqnarray*", "displaymath", "flalign", "flalign*"};

void tokenize(const std::string& s, std::vector<Token>& out, bool bold, bool emph, std::vector<int>& lists) {
    std::string word;
    auto flush = [&] {
        if (!word.empty()) out.push_back({Tk::Word, word, bold, emph, 0});
        word.clear();
    };
    auto space = [&](float em = 0) {
        flush();
        if (!out.empty() && out.back().kind == Tk::Space && em == 0) return;
        out.push_back({Tk::Space, "", false, false, em});
    };
    auto math_until = [&](size_t& i, const char* close, Tk kind) {
        size_t end = s.find(close, i);
        if (end == std::string::npos) end = s.size();
        flush();
        out.push_back({kind, s.substr(i, end - i), bold, emph, 0});
        i = std::min(s.size(), end + std::strlen(close));
    };
    for (size_t i = 0; i < s.size();) {
        char ch = s[i];
        if (starts(s, i, "$$")) {
            i += 2;
            math_until(i, "$$", Tk::Display);
        } else if (ch == '$') {
            i += 1;
            math_until(i, "$", Tk::Math);
        } else if (starts(s, i, "\\[")) {
            i += 2;
            math_until(i, "\\]", Tk::Display);
        } else if (starts(s, i, "\\(")) {
            i += 2;
            math_until(i, "\\)", Tk::Math);
        } else if (ch == '\\') {
            size_t j = i + 1;
            while (j < s.size() && std::isalpha(static_cast<unsigned char>(s[j]))) ++j;
            std::string cmd = s.substr(i + 1, j - i - 1);
            if (cmd.empty()) { // \\, \%, \&, \,, ...
                char c = j < s.size() ? s[j] : ' ';
                i = j + 1;
                if (c == '\\') {
                    flush();
                    out.push_back({Tk::Break});
                    if (i < s.size() && s[i] == '[') i = std::min(s.size(), s.find(']', i) + 1);
                } else if (c == ',' || c == ';' || c == ':' || c == ' ') {
                    space(c == ' ' ? 0 : 0.2f);
                } else if (c == '!') {
                } else {
                    word += c;
                }
                continue;
            }
            i = j;
            while (i < s.size() && cmd != "item" && s[i] == ' ' && (i + 1 >= s.size() || s[i + 1] != '{')) break;
            if (cmd == "begin" || cmd == "end") {
                std::string env = group(s, i);
                if (cmd == "begin" && kMathEnvs.count(env)) {
                    std::string close = "\\end{" + env + "}";
                    size_t end = s.find(close, i);
                    if (end == std::string::npos) end = s.size();
                    flush();
                    // Gli ambienti a sé diventano quelli dentro una formula: align* aligned, gather e multline gathered
                    std::string body = s.substr(i, end - i);
                    bool aligned = env.rfind("align", 0) == 0 || env.rfind("flalign", 0) == 0 || env.rfind("eqnarray", 0) == 0;
                    bool gathered = env.rfind("gather", 0) == 0 || env.rfind("multline", 0) == 0;
                    out.push_back({Tk::Display, aligned    ? "\\begin{aligned}" + body + "\\end{aligned}"
                                                : gathered ? "\\begin{gathered}" + body + "\\end{gathered}"
                                                           : body});
                    i = std::min(s.size(), end + close.size());
                } else if (env == "itemize" || env == "enumerate") {
                    flush();
                    if (cmd == "begin") {
                        lists.push_back(env == "enumerate" ? 0 : -1);
                        out.push_back({Tk::ListBegin});
                        if (i < s.size() && s[i] == '[') i = std::min(s.size(), s.find(']', i) + 1); // enumitem: [label=...]
                    } else {
                        if (!lists.empty()) lists.pop_back();
                        out.push_back({Tk::ListEnd});
                    }
                }
                continue; // gli altri ambienti (center, quote...) non cambiano niente
            }
            if (cmd == "item") {
                flush();
                std::string label;
                if (i < s.size() && s[i] == '[') {
                    size_t end = s.find(']', i);
                    label = s.substr(i + 1, end == std::string::npos ? std::string::npos : end - i - 1);
                    i = end == std::string::npos ? s.size() : end + 1;
                } else if (!lists.empty() && lists.back() >= 0) {
                    label = std::to_string(++lists.back()) + ".";
                } else {
                    label = "•";
                }
                out.push_back({Tk::Item, label});
                continue;
            }
            if (cmd == "textbf" || cmd == "textit" || cmd == "emph" || cmd == "text" || cmd == "textrm" || cmd == "textsf" ||
                cmd == "mbox" || cmd == "underline" || cmd == "textsc" || cmd == "texttt" || cmd == "textnormal") {
                flush();
                std::string inner = group(s, i);
                tokenize(inner, out, bold || cmd == "textbf", emph || cmd == "textit" || cmd == "emph", lists);
                continue;
            }
            if (cmd == "par") flush(), out.push_back({Tk::Para});
            else if (cmd == "sentencebreak") flush(), out.push_back({Tk::Break}); // a capo tra le frasi, senza stacco
            else if (cmd == "newline" || cmd == "linebreak") flush(), out.push_back({Tk::Break});
            else if (cmd == "smallskip") flush(), out.push_back({Tk::VSpace, "", false, false, 0.25f});
            else if (cmd == "medskip") flush(), out.push_back({Tk::VSpace, "", false, false, 0.5f});
            else if (cmd == "bigskip") flush(), out.push_back({Tk::VSpace, "", false, false, 1.0f});
            else if (cmd == "quad") space(1);
            else if (cmd == "qquad") space(2);
            else if (cmd == "ldots" || cmd == "dots") word += "…";
            else if (cmd == "S") word += "§";
            else if (cmd == "textendash") word += "–";
            else if (cmd == "textemdash") word += "—";
            else if (cmd == "LaTeX") word += "LaTeX";
            else if (cmd == "TeX") word += "TeX";
            // altri comandi (\noindent, \centering, \hfill, \label...): si tolgono, il contenuto tra graffe resta
            if (cmd == "label" || cmd == "vspace" || cmd == "hspace" || cmd == "setlength") group(s, i);
            if (i < s.size() && s[i] == ' ') ++i; // lo spazio dopo un comando non conta
        } else if (ch == '{' || ch == '}') {
            ++i;
        } else if (ch == '\n') {
            size_t j = i + 1;
            while (j < s.size() && (s[j] == ' ' || s[j] == '\t')) ++j;
            if (j < s.size() && s[j] == '\n') {
                flush();
                out.push_back({Tk::Para});
                while (j < s.size() && std::isspace(static_cast<unsigned char>(s[j]))) ++j;
            } else {
                space();
            }
            i = j;
        } else if (ch == ' ' || ch == '\t') {
            space();
            ++i;
        } else if (ch == '~') {
            word += " ";
            ++i;
        } else if (starts(s, i, "---")) {
            word += "—", i += 3;
        } else if (starts(s, i, "--")) {
            word += "–", i += 2;
        } else if (starts(s, i, "``")) {
            word += "“", i += 2;
        } else if (starts(s, i, "''")) {
            word += "”", i += 2;
        } else if (ch == '%') { // commento fino a fine riga
            while (i < s.size() && s[i] != '\n') ++i;
        } else {
            word += ch;
            ++i;
        }
    }
    flush();
}

// Toglie da una formula \tag{...} e \tag*{...} (\notag e \nonumber anche), che MicroTeX non conosce. Ritorna il
// numero ("(1)"; con \tag* com'è), vuoto se non c'è.
std::string take_tag(std::string& f) {
    std::string tag;
    for (const char* cmd : {"\\tag*", "\\tag"})
        for (size_t p = f.find(cmd); p != std::string::npos; p = f.find(cmd)) {
            size_t i = p + std::strlen(cmd);
            while (i < f.size() && f[i] == ' ') ++i;
            std::string label = group(f, i);
            tag = std::strcmp(cmd, "\\tag") == 0 ? "(" + label + ")" : label;
            f.erase(p, i - p);
        }
    for (const char* cmd : {"\\notag", "\\nonumber"})
        for (size_t p = f.find(cmd); p != std::string::npos; p = f.find(cmd)) f.erase(p, std::strlen(cmd));
    return tag;
}

// Le righe di un ambiente (separate da \\ fuori da graffe e ambienti annidati); in seps il separatore dopo ognuna,
// con l'eventuale spaziatura [..]
std::vector<std::string> split_rows(const std::string& body, std::vector<std::string>* seps) {
    std::vector<std::string> rows;
    int depth = 0, envs = 0;
    size_t start = 0;
    for (size_t i = 0; i < body.size(); ++i) {
        char ch = body[i];
        if (ch == '{') depth++;
        else if (ch == '}') depth--;
        else if (ch == '\\') {
            if (starts(body, i, "\\begin{")) envs++;
            else if (starts(body, i, "\\end{")) envs--;
            else if (starts(body, i, "\\\\") && depth == 0 && envs == 0) {
                rows.push_back(body.substr(start, i - start));
                size_t j = i + 2;
                while (j < body.size() && body[j] == ' ') ++j;
                if (j < body.size() && body[j] == '[') j = std::min(body.size(), body.find(']', j) + 1);
                seps->push_back(body.substr(i, j - i));
                start = j;
                i = j - 1;
                continue;
            }
            ++i; // \{, \}, \\ dentro: il carattere dopo non conta
        }
    }
    rows.push_back(body.substr(start));
    seps->push_back("");
    return rows;
}

// I numeri delle equazioni di una formula. Su una riga: tag, disegnato come testo. In aligned e gathered ogni riga
// ha il suo: si fa una seconda formula con lo stesso ambiente, che in ogni riga ha il numero e un \vphantom della
// riga vera, così ha le stesse altezze e la stessa linea di base, e si disegna a destra.
void extract_tags(Token& t) {
    // MicroTeX non conosce lo spazio dopo un a capo (\\[2mm]): lo scriverebbe come testo. Si tiene l'a capo.
    for (size_t p = t.text.find("\\\\"); p != std::string::npos; p = t.text.find("\\\\", p + 2)) {
        size_t i = p + 2;
        while (i < t.text.size() && t.text[i] == ' ') ++i;
        if (i >= t.text.size() || t.text[i] != '[') continue;
        size_t end = t.text.find(']', i);
        if (end == std::string::npos) continue;
        std::string len = t.text.substr(i + 1, end - i - 1);
        // Solo se è una lunghezza: "\\ [a,b]" è un intervallo all'inizio della riga dopo
        bool length = !len.empty() && std::all_of(len.begin(), len.end(), [](char ch) {
            return std::isdigit(static_cast<unsigned char>(ch)) || std::isalpha(static_cast<unsigned char>(ch)) || ch == '.' || ch == '-' || ch == ' ';
        }) && std::isalpha(static_cast<unsigned char>(len.back()));
        if (length) t.text.erase(p + 2, end + 1 - (p + 2));
    }
    for (const char* env : {"aligned", "gathered"}) {
        std::string open = std::string("\\begin{") + env + "}", close = std::string("\\end{") + env + "}";
        std::string f = t.text;
        size_t a = f.find_first_not_of(" \n\t");
        if (a == std::string::npos || f.compare(a, open.size(), open) != 0) continue;
        size_t b = f.rfind(close);
        if (b == std::string::npos || f.find_first_not_of(" \n\t.,;", b + close.size()) != std::string::npos) continue;
        std::vector<std::string> seps;
        auto rows = split_rows(f.substr(a + open.size(), b - a - open.size()), &seps);
        if (rows.size() < 2) break;
        std::string body, tags;
        bool any = false;
        for (size_t i = 0; i < rows.size(); ++i) {
            std::string tag = take_tag(rows[i]), plain = rows[i];
            any |= !tag.empty();
            body += rows[i] + seps[i];
            for (size_t p = plain.find('&'); p != std::string::npos; p = plain.find('&', p)) plain.erase(p, 1);
            tags += "\\vphantom{" + plain + "}" + (tag.empty() ? "" : "\\text{" + tag + "}") + seps[i];
        }
        t.text = f.substr(0, a) + open + body + close + f.substr(b + close.size());
        if (any) t.tags = open + tags + close;
        return;
    }
    t.tag = take_tag(t.text);
}

const std::vector<Token>& tokens(const std::string& s) {
    static std::unordered_map<std::string, std::vector<Token>> cache;
    auto it = cache.find(s);
    if (it != cache.end()) return it->second;
    if (cache.size() > 2000) cache.clear();
    std::vector<Token> out;
    std::vector<int> lists;
    tokenize(s, out, false, false, lists);
    for (Token& t : out)
        if (t.kind == Tk::Display || t.kind == Tk::Math) extract_tags(t);
    // La punteggiatura che segue una formula a sé va dentro la formula: da sola andrebbe su una riga vuota
    auto punct = [](const Token& t) {
        return t.kind == Tk::Word && !t.text.empty() && t.text.find_first_not_of(".,;:") == std::string::npos;
    };
    auto as_math = [](const std::string& p) { // ":" in una formula è una relazione: tra graffe resta punteggiatura
        std::string m;
        for (char c : p) m += c == ':' ? std::string("{:}") : std::string(1, c);
        return m;
    };
    for (size_t i = 0; i < out.size(); ++i) {
        if (out[i].kind == Tk::Math && i + 1 < out.size() && punct(out[i + 1])) {
            out[i].spread = std::make_shared<Token>(Tk::Math, out[i].text + as_math(out[i + 1].text));
        } else if (out[i].kind == Tk::Display) {
            size_t j = i + 1;
            while (j < out.size() && out[j].kind == Tk::Space) ++j;
            if (j >= out.size() || !punct(out[j])) continue;
            std::string& f = out[i].text;
            // Negli ambienti su più righe, in fondo all'ultima riga
            size_t end = f.size();
            if (f.size() > 5 && f.back() == '}' && f.rfind("\\end{") != std::string::npos) end = f.rfind("\\end{");
            f.insert(end, as_math(out[j].text));
            out.erase(out.begin() + long(i + 1), out.begin() + long(j + 1));
        }
    }
    return cache.emplace(s, std::move(out)).first->second;
}

// Un pezzo già messo su una riga
struct Placed {
    const Token* tok;
    float x, w;
    MathSize m;        // per le formule
    float scale = 1.f; // formula a sé più larga della riga: rimpicciolita fin che ci sta
};
// Stile delle formule a sé dentro un foglio: incorniciate come le eqbox di styles.sty (le imposta solution_sheet)
struct RichStyle {
    bool eqbox = false;
    Color fill{255, 255, 255, 255}, frame{183, 194, 227, 255};
};
RichStyle g_rich;

struct Line {
    std::vector<Placed> items;
    float ascent = 0, descent = 0, gap_before = 0;
    bool display = false;
    bool boxed = false; // formula a sé in una eqbox
    float indent = 0;
    std::string label; // etichetta di un elemento d'elenco
};

} // namespace

bool has_latex(const std::string& s) {
    return s.find('$') != std::string::npos || s.find("\\(") != std::string::npos || s.find("\\[") != std::string::npos;
}

float rich_line(const std::string& s, float x, float y, float size, Color c, bool bold) {
    if (!has_latex(s)) {
        text(s, x, y, size, c, bold);
        return measure(s, size, bold).x;
    }
    float w = rich_width(bold ? "\\textbf{" + s + "}" : s, size);
    rich_text(bold ? "\\textbf{" + s + "}" : s, x, y, w + 2, size, c, 1);
    return w;
}

float rich_width(const std::string& s, float size) {
    float w = 0, cursor = 0;
    for (const Token& t : tokens(s)) {
        if (t.kind == Tk::Space) cursor += t.amount > 0 ? t.amount * size * kMathScale : measure(" ", size).x;
        else if (t.kind == Tk::Word) cursor += measure(t.text, size, t.bold).x;
        else if (t.kind == Tk::Math || t.kind == Tk::Display) {
            MathSize m = math_size(t.text, size * kMathScale, false);
            cursor += m.ok ? m.width : measure(t.text, size).x;
        } else {
            w = std::max(w, cursor), cursor = 0;
        }
    }
    return std::max(w, cursor);
}

std::vector<std::string> math_errors(const std::string& s) {
    // Per disegnare MicroTeX salta quello che non capisce; qui si interpreta in modo rigoroso, che lo segnala
    std::vector<std::string> bad;
    if (!ready) return bad;
    for (const Token& t : tokens(s)) {
        if (t.kind != Tk::Math && t.kind != Tk::Display) continue;
        for (const std::string& latex : {t.text, t.tags}) {
            if (latex.empty()) continue;
            try {
                tex::Formula base;
                tex::TeXParser strict(false, L"", &base);
                tex::Formula f(strict, widen(expand(latex, t.kind == Tk::Display)));
            } catch (const std::exception&) {
                bad.push_back(latex);
            }
        }
    }
    return bad;
}

namespace {

// --- A capo nelle formule a sé: solo sulle relazioni (=, <, \le, \Rightarrow...), mai in mezzo a un termine, con le
// righe allineate sulla relazione come in align*

// Le posizioni delle relazioni al livello più esterno (fuori da graffe, parentesi, \left...\right e ambienti); "&" se c'è
struct Cuts {
    std::vector<size_t> at;
    size_t amp = std::string::npos;
};
Cuts top_relations(const std::string& f) {
    static const std::set<std::string> rels = {"le", "leq", "ge", "geq", "ne", "neq", "approx", "equiv", "sim", "simeq",
                                               "cong", "Rightarrow", "Longrightarrow", "implies", "iff", "Leftrightarrow",
                                               "Longleftrightarrow", "leqslant", "geqslant", "ll", "gg", "propto"};
    Cuts c;
    int depth = 0;
    for (size_t i = 0; i < f.size();) {
        char ch = f[i];
        if (ch == '\\' && i + 1 < f.size() && !std::isalpha(static_cast<unsigned char>(f[i + 1]))) { // \{, \|, \, ...
            i += 2;
            continue;
        }
        if (ch == '\\') {
            size_t j = i + 1;
            while (j < f.size() && std::isalpha(static_cast<unsigned char>(f[j]))) ++j;
            std::string cmd = f.substr(i + 1, j - i - 1);
            if (cmd == "left" || cmd == "begin") {
                ++depth;
                if (cmd == "left" && j < f.size() && f[j] != '\\') ++j; // il delimitatore
            } else if (cmd == "right" || cmd == "end") {
                depth = std::max(0, depth - 1);
                if (cmd == "right" && j < f.size() && f[j] != '\\') ++j;
            } else if (depth == 0 && i > 0 && rels.count(cmd)) {
                c.at.push_back(i);
            }
            i = j;
            continue;
        }
        if (ch == '{' || ch == '(' || ch == '[') ++depth;
        else if (ch == '}' || ch == ')' || ch == ']') depth = std::max(0, depth - 1);
        else if (depth == 0 && ch == '&' && c.amp == std::string::npos) c.amp = i;
        else if (depth == 0 && i > 0 && (ch == '=' || ch == '<' || ch == '>')) {
            size_t k = f[i - 1] == ':' ? i - 1 : i; // :=
            if (c.at.empty() || c.at.back() + 1 < k) c.at.push_back(k);
        }
        ++i;
    }
    return c;
}

std::vector<std::string> split_at(const std::string& f, const std::vector<size_t>& at) {
    std::vector<std::string> out;
    size_t from = 0;
    for (size_t a : at) {
        if (a > from) out.push_back(f.substr(from, a - from));
        from = a;
    }
    out.push_back(f.substr(from));
    return out;
}

// La formula con gli a capo che servono perché ogni riga stia in maxw; "" se non c'è dove spezzare
std::string break_formula(const std::string& f, float maxw, float msize, bool display) {
    auto w = [&](const std::string& t) {
        MathSize m = math_size(t, msize, display);
        return m.ok ? m.width : 1e9f;
    };
    // Le righe che ci sono già: aligned (dagli align*) o una sola
    std::vector<std::string> rows;
    const std::string open = "\\begin{aligned}", close = "\\end{aligned}";
    std::string tail; // la punteggiatura dopo \end{aligned}, se c'è
    if (f.rfind(open, 0) == 0 && f.find(close) != std::string::npos) {
        size_t e = f.rfind(close);
        tail = f.substr(e + close.size());
        std::string body = f.substr(open.size(), e - open.size());
        int depth = 0;
        size_t from = 0;
        for (size_t i = 0; i + 1 < body.size(); ++i) {
            if (body[i] == '{') {
                ++depth;
            } else if (body[i] == '}') {
                --depth;
            } else if (body[i] == '\\' && body[i + 1] == '\\' && depth == 0) {
                rows.push_back(body.substr(from, i - from));
                size_t k = i + 2;
                if (k < body.size() && body[k] == '[') k = std::min(body.size(), body.find(']', k) + 1);
                from = k;
                i = k - 1;
            } else if (body[i] == '\\') {
                ++i;
            }
        }
        rows.push_back(body.substr(from));
    } else if (f.find("\\begin{") == std::string::npos) {
        rows.push_back(f);
    } else {
        return ""; // cases, matrici...: non si spezzano
    }
    // Ogni riga: la parte a sinistra (prima di & o della prima relazione) e i pezzi che cominciano con una relazione
    struct Row {
        std::string lhs;
        std::vector<std::string> pieces;
    };
    std::vector<Row> parsed;
    float col1 = 0;
    for (const std::string& r : rows) {
        Row R;
        Cuts c = top_relations(r);
        std::string rest = r;
        if (c.amp != std::string::npos) R.lhs = r.substr(0, c.amp), rest = r.substr(c.amp + 1);
        else if (!c.at.empty()) R.lhs = r.substr(0, c.at[0]), rest = r.substr(c.at[0]);
        R.pieces = split_at(rest, top_relations(rest).at);
        if (R.lhs.find_first_not_of(' ') != std::string::npos) col1 = std::max(col1, w(R.lhs));
        parsed.push_back(std::move(R));
    }
    // A capo prima della relazione che non ci sta più
    bool changed = false;
    std::string out = open;
    for (size_t r = 0; r < parsed.size(); ++r) {
        const Row& R = parsed[r];
        std::vector<std::string> lines; // a destra di &
        std::string cur;
        for (const std::string& piece : R.pieces) {
            if (cur.empty() || col1 + w("{}" + cur + piece) <= maxw) {
                cur += piece;
            } else {
                lines.push_back(cur);
                cur = piece;
                changed = true;
            }
        }
        lines.push_back(cur);
        if (r > 0) out += "\\\\";
        for (size_t k = 0; k < lines.size(); ++k) out += (k ? "\\\\&" : R.lhs + "&") + lines[k];
    }
    out += close + tail;
    return changed ? out : "";
}

} // namespace

float rich_text(const std::string& s, float x, float y, float width, float size, Color c, int max_lines, bool draw) {
    // Corsivo evidenziato e formule che non si interpretano: chiari sul fondo scuro, scuri sulla carta dei fogli
    bool dark_ink = 0.299f * c.r + 0.587f * c.g + 0.114f * c.b < 128;
    const Color emph = dark_ink ? Color{150, 88, 10, c.a} : Color{245, 205, 120, c.a};
    const Color broken = dark_ink ? Color{170, 50, 40, c.a} : Color{230, 140, 120, c.a};
    static TtfMetrics fm = read_metrics(font_file(false));
    const float text_base = size * fm.ascent / (fm.ascent - fm.descent), text_desc = size - text_base;
    const float msize = size * kMathScale, line_gap = size * 0.28f;
    std::vector<Line> lines(1);
    float indent = 0, cursor = 0;
    auto new_line = [&](float gap = 0) {
        if (!lines.back().items.empty() || !lines.back().label.empty() || lines.back().display) lines.push_back(Line{});
        lines.back().gap_before = std::max(lines.back().gap_before, gap);
        lines.back().indent = indent;
        cursor = 0;
    };
    lines.back().indent = 0;
    cursor = 0;
    // I pezzi senza spazio in mezzo (una formula e la virgola dopo) vanno a capo insieme: unit è il primo della riga
    // che appartiene alla parola in corso
    size_t unit = 0;
    auto place = [&](const Token& t, float w, MathSize m) {
        Line& L = lines.back();
        if (cursor > 0 && cursor + w > width - L.indent) {
            std::vector<Placed> carry(L.items.begin() + long(std::min(unit, L.items.size())), L.items.end());
            if (unit == 0) carry.clear(); // la parola occupa già tutta la riga: si spezza qui
            else L.items.resize(unit);
            new_line();
            float shift = carry.empty() ? 0 : carry.front().x;
            for (auto& p : carry) p.x -= shift, lines.back().items.push_back(p);
            cursor = carry.empty() ? 0 : carry.back().x + carry.back().w;
            unit = 0;
        }
        lines.back().items.push_back({&t, cursor, w, m});
        cursor += w;
    };
    bool skip_punct = false;
    // Una formula a sé più larga dello spazio (meno il margine dell'eqbox e il numero, se c'è) va a capo sulle
    // relazioni; m diventa la sua misura. Un filo d'aria ai lati
    auto fit = [&](const Token& t, MathSize& m, bool display, float side) -> std::pair<const Token*, float> {
        std::string tags = !t.tags.empty() ? t.tags : !t.tag.empty() ? "\\text{" + t.tag + "}" : "";
        float tw = tags.empty() ? 0 : math_size(tags, msize, true).width;
        float avail = width - indent - 2 * side - size * 0.6f - (tw > 0 ? 2 * (tw + size) : 0);
        if (m.width <= avail || avail <= 0) return {&t, 1.f};
        const Token* use = &t;
        if (t.tags.empty()) {
            // Le formule spezzate restano in una cache: le righe tengono puntatori ai loro token
            static std::unordered_map<std::string, std::unique_ptr<Token>> broken;
            if (broken.size() > 400) broken.clear();
            std::string key = std::to_string(int(avail)) + "|" + std::to_string(int(msize * 10)) + "|" + t.text;
            auto it = broken.find(key);
            if (it == broken.end()) {
                std::string b = break_formula(t.text, avail, msize, display);
                std::unique_ptr<Token> nt;
                if (!b.empty()) nt = std::make_unique<Token>(t), nt->text = b, nt->spread.reset();
                it = broken.emplace(key, std::move(nt)).first;
            }
            if (it->second) {
                MathSize bm = math_size(it->second->text, msize, display);
                if (bm.ok) use = it->second.get(), m = bm;
            }
        }
        // Un pezzo tra due relazioni da solo più largo della riga: solo allora si rimpicciolisce
        if (m.width <= avail) return {use, 1.f};
        float k = std::max(0.5f, avail / m.width);
        MathSize sm = math_size(use->text, msize * k, display);
        if (sm.ok) m = sm;
        return {use, k};
    };
    for (const Token& t : tokens(s)) {
        if (t.kind != Tk::Word) skip_punct = false;
        switch (t.kind) {
        case Tk::Space:
            if (cursor > 0) cursor += t.amount > 0 ? t.amount * msize : measure(" ", size).x;
            break;
        case Tk::Word: {
            if (skip_punct) { // già dentro la formula andata su una riga sua
                skip_punct = false;
                break;
            }
            // Punteggiatura attaccata a una formula: un filo di spazio, se no la virgola tocca l'indice ("\|x\|_2,")
            const Line& L = lines.back();
            if (!L.items.empty() && L.items.back().tok->kind == Tk::Math && std::fabs(cursor - (L.items.back().x + L.items.back().w)) < 0.01f &&
                !t.text.empty() && std::strchr(",.;:!?)", t.text[0]))
                cursor += size * 0.1f;
            place(t, measure(t.text, size, t.bold).x, {});
            break;
        }
        case Tk::Math: {
            MathSize m = math_size(t.text, msize, false);
            // In una soluzione una formula in linea molto lunga va su una riga sua, centrata (senza eqbox)
            if (g_rich.eqbox && m.ok && m.width > width * 0.5f) {
                const Token& d = t.spread ? *t.spread : t;
                MathSize dm = t.spread ? math_size(d.text, msize, false) : m;
                if (!dm.ok) dm = m;
                new_line(size * 0.6f);
                lines.back().display = true;
                auto [u, k] = fit(d, dm, false, 0);
                lines.back().items.push_back({u, 0, dm.width, dm, k});
                new_line(size * 0.6f);
                skip_punct = t.spread != nullptr;
                break;
            }
            place(t, m.ok ? m.width : measure("$" + t.text + "$", size).x, m);
            break;
        }
        case Tk::Display: {
            // Come in styles.sty: le formule a sé staccate dal testo (le eqbox un po' meno, hanno il loro margine)
            new_line(size * (g_rich.eqbox ? 0.55f : 0.75f));
            MathSize m = math_size(t.text, msize, true);
            auto [u, k] = m.ok ? fit(t, m, true, g_rich.eqbox ? size * 0.64f : 0) : std::pair<const Token*, float>{&t, 1.f};
            float w = m.ok ? m.width : measure(t.text, size).x;
            lines.back().display = true;
            lines.back().boxed = g_rich.eqbox;
            lines.back().items.push_back({u, 0, w, m, k});
            new_line(size * (g_rich.eqbox ? 0.55f : 0.75f));
            break;
        }
        case Tk::Break: new_line(); break;
        case Tk::Para: new_line(size * 0.65f); break;
        case Tk::VSpace: new_line(size * t.amount * 1.2f); break;
        case Tk::ListBegin:
            indent += size * 1.4f;
            new_line(size * 0.15f);
            break;
        case Tk::ListEnd:
            indent = std::max(0.f, indent - size * 1.4f);
            new_line(size * 0.15f);
            break;
        case Tk::Item:
            new_line(size * 0.1f);
            lines.back().label = t.text;
            break;
        }
        if (t.kind != Tk::Word && t.kind != Tk::Math) unit = lines.back().items.size(); // dopo uno spazio: parola nuova
    }
    // Altezze delle righe: le formule possono essere più alte del testo
    std::vector<Line*> used;
    for (auto& L : lines)
        if (!L.items.empty() || !L.label.empty()) used.push_back(&L);
    bool cut = max_lines > 0 && int(used.size()) > max_lines;
    if (cut) {
        // L'ultima riga che si vede finisce con "…": si tolgono i pezzi che non lasciano posto
        used.resize(size_t(max_lines));
        Line& last = *used.back();
        float ell = measure("…", size).x, right = width - last.indent - ell;
        while (!last.items.empty() && (last.display || last.items.back().x + last.items.back().w > right)) {
            last.items.pop_back();
            last.display = false;
        }
        static const Token dots(Tk::Word, "…");
        float end = last.items.empty() ? 0 : last.items.back().x + last.items.back().w;
        last.items.push_back({&dots, end + (last.items.empty() ? 0 : size * 0.15f), ell, {}});
    }
    float h = 0;
    int shown = 0;
    for (Line* lp : used) {
        Line& L = *lp;
        L.ascent = text_base, L.descent = text_desc;
        for (const auto& p : L.items)
            if (p.tok->kind == Tk::Math || p.tok->kind == Tk::Display) {
                if (!p.m.ok) continue;
                L.ascent = std::max(L.ascent, p.m.ascent);
                L.descent = std::max(L.descent, p.m.height - p.m.ascent);
            }
        const float eqpad = size * 0.64f; // il margine interno delle box di styles.sty (7pt a 11pt)
        if (L.boxed) L.ascent += eqpad, L.descent += eqpad;
        if (shown > 0) h += L.gap_before + line_gap;
        float base = y + h + L.ascent;
        if (draw) {
            float lx = x + L.indent;
            if (L.boxed) { // eqbox: fondo bianco, cornice sottile, angoli appena arrotondati
                Rectangle b{lx, base - L.ascent, width - L.indent, L.ascent + L.descent};
                float rr = std::min(1.f, 2 * 5 / std::max(1.f, std::min(b.width, b.height)));
                DrawRectangleRounded(b, rr, 8, g_rich.fill);
                DrawRectangleRoundedLinesEx(b, rr, 8, 1.2f, g_rich.frame);
            }
            if (!L.label.empty()) text(L.label, lx - measure(L.label, size).x - size * 0.4f, base - text_base, size, c);
            for (const auto& p : L.items) {
                const Token& t = *p.tok;
                // Una formula con il numero si centra nello spazio che il numero lascia libero
                std::string tags = !t.tags.empty() ? t.tags : !t.tag.empty() ? "\\text{" + t.tag + "}" : "";
                float tw = tags.empty() ? 0 : math_size(tags, msize, true).width;
                float avail = width - L.indent - (tw > 0 ? 2 * (tw + size) : 0);
                float px = L.display ? lx + (avail >= p.w ? (avail - p.w) / 2 + (tw > 0 ? tw + size : 0) : 0) : lx + p.x;
                if (!tags.empty()) draw_math(tags, x + width - tw, base, msize, c, true);
                if (t.kind == Tk::Word) {
                    text(t.text, px, base - text_base, size, t.emph ? emph : c, t.bold);
                } else if (p.m.ok) {
                    draw_math(t.text, px, base, msize * p.scale, c, t.kind == Tk::Display);
                } else { // non si interpreta: il sorgente, così com'è
                    text((t.kind == Tk::Math ? "$" + t.text + "$" : t.text), px, base - text_base, size, broken);
                }
            }
        }
        h += L.ascent + L.descent;
        shown++;
    }
    return h;
}

// --- Fogli: il testo di esercizi e soluzioni su carta chiara, staccato dallo sfondo scuro dell'app

namespace {
struct SheetLook {
    Color paper, edge, ink, accent;
};
SheetLook look(Sheet kind) {
    if (kind == Sheet::Solution) return {{232, 239, 249, 255}, {178, 196, 224, 255}, {26, 32, 44, 255}, {38, 92, 178, 255}};
    return {{247, 242, 232, 255}, {216, 205, 186, 255}, {36, 31, 29, 255}, {150, 98, 24, 255}};
}
} // namespace

float sheet(const std::string& latex, float x, float y, float w, float size, Sheet kind, const std::string& label,
            const std::string& header) {
    const SheetLook L = look(kind);
    const float padx = 20, pady = 16, badge = label.empty() ? 0 : size * 1.5f + 12;
    float tx = x + padx + badge, tw = w - 2 * padx - badge;
    float head_h = header.empty() ? 0 : size * 0.8f + 12;
    float text_h = rich_text(latex, tx, 0, tw, size, L.ink, 0, false);
    float h = pady + head_h + text_h + pady;
    // Ombra, carta, bordo; la soluzione ha una striscia del suo colore a sinistra
    float r = std::min(1.f, 2 * 10 / std::max(1.f, std::min(w, h)));
    DrawRectangleRounded({x + 1, y + 4, w, h}, r, 8, Color{0, 0, 0, 90});
    DrawRectangleRounded({x, y, w, h}, r, 8, L.paper);
    DrawRectangleRoundedLinesEx({x, y, w, h}, r, 8, 1.5f, L.edge);
    if (kind == Sheet::Solution) DrawRectangleRounded({x + 6, y + 10, 4, h - 20}, 1, 4, L.accent);
    if (!label.empty()) { // la lettera della parte, in un tondo
        float d = size * 1.5f, cx = x + padx + d / 2, cy = y + pady + head_h + d / 2 - 2;
        DrawCircleV({cx, cy}, d / 2, Fade(L.accent, 0.16f));
        text_center(label, cx, cy - size * 0.45f, size * 0.85f, L.accent, true);
    }
    if (!header.empty()) text(header, x + padx + (kind == Sheet::Solution ? 4 : 0), y + pady - 2, size * 0.8f, L.accent, true);
    rich_text(latex, tx + (kind == Sheet::Solution && label.empty() ? 4 : 0), y + pady + head_h, tw, size, L.ink);
    return h;
}

namespace {
void trim(std::string& s) {
    auto sp = [](unsigned char c) { return std::isspace(c) != 0; };
    while (!s.empty() && sp(s.back())) s.pop_back();
    size_t i = 0;
    while (i < s.size() && sp(s[i])) ++i;
    s.erase(0, i);
    // \par, \smallskip, \medskip rimasti in coda dopo il taglio
    for (bool again = true; again;) {
        again = false;
        for (const char* tail : {"\\par", "\\smallskip", "\\medskip", "\\bigskip"})
            if (s.size() >= std::strlen(tail) && s.compare(s.size() - std::strlen(tail), std::strlen(tail), tail) == 0) {
                s.erase(s.size() - std::strlen(tail));
                while (!s.empty() && sp(static_cast<unsigned char>(s.back()))) s.pop_back();
                again = true;
            }
    }
}
} // namespace

// Paragrafi e frasi in una soluzione. Un paragrafo nuovo (con lo stacco) comincia dove il testo apre un titoletto in
// grassetto ("$[a,b]$ \\textbf{è compatto.}", "\\textbf{Frontiera}"), dopo un punto o a capo; le altre frasi vanno
// solo a capo, attaccate al loro paragrafo. Fuori dalle formule e dagli ambienti.
std::string sentence_breaks(const std::string& in) {
    // Il testo che segue in i comincia con un titoletto in grassetto? (al più una formula breve prima)
    auto bold_lead = [&](size_t i) {
        while (i < in.size() && (in[i] == ' ' || in[i] == '\n')) ++i;
        if (in.compare(i, 8, "\\textbf{") == 0) return true;
        if (i < in.size() && in[i] == '$') {
            size_t e = in.find('$', i + 1);
            if (e == std::string::npos || e - i > 40) return false;
            size_t j = e + 1;
            while (j < in.size() && in[j] == ' ') ++j;
            return in.compare(j, 8, "\\textbf{") == 0;
        }
        return false;
    };
    std::string out;
    int math = 0, env = 0;
    for (size_t i = 0; i < in.size(); ++i) {
        char c = in[i];
        // "\\\\" (con l'eventuale [2pt]) prima di un titoletto: paragrafo nuovo
        if (c == '\\' && !math && !env && in.compare(i, 2, "\\\\") == 0) {
            size_t j = i + 2;
            if (j < in.size() && in[j] == '[') j = std::min(in.size(), in.find(']', j) + 1);
            if (bold_lead(j)) {
                out += "\\par ";
                i = j - 1;
                continue;
            }
        }
        if (c == '\\' && i + 1 < in.size()) {
            if (in.compare(i, 7, "\\begin{") == 0) env++;
            else if (in.compare(i, 5, "\\end{") == 0) env = std::max(0, env - 1);
            else if (in[i + 1] == '[' || in[i + 1] == '(') math++;
            else if (in[i + 1] == ']' || in[i + 1] == ')') math = std::max(0, math - 1);
            out += c;
            out += in[++i];
            continue;
        }
        if (c == '$') math = math ? 0 : 1;
        bool text = !math && !env;
        // A capo nel sorgente prima di un titoletto: paragrafo nuovo
        if (c == '\n' && text && bold_lead(i + 1)) {
            out += "\\par ";
            continue;
        }
        out += c;
        if (c == '.' && text && i + 2 < in.size() && in[i + 1] == ' ') {
            if (bold_lead(i + 1)) {
                out += "\\par";
            } else {
                unsigned char n = static_cast<unsigned char>(in[i + 2]);
                if (std::isupper(n) || n == 0xC3) out += "\\sentencebreak"; // anche È, À... (UTF-8)
            }
        }
    }
    return out;
}

float solution_sheet(const std::string& latex_in, float x, float y, float w, float size, const std::string& header, int vf_answer,
                     const SolutionOriginal* orig) {
    std::string s = latex_in;
    // "Soluzione scritta dal Demiurgo (AGGIUNTO)": lo dice già l'intestazione
    if (size_t a = s.find("\\textit{Soluzione scritta"); a != std::string::npos && a < 8) {
        size_t b = s.find('}', a);
        if (b != std::string::npos) s.erase(0, b + 1);
    }
    trim(s);
    while (s.rfind("\\par", 0) == 0 || s.rfind("\\medskip", 0) == 0 || s.rfind("\\smallskip", 0) == 0) {
        s.erase(0, s.rfind("\\par", 0) == 0 ? 4 : s.rfind("\\medskip", 0) == 0 ? 8 : 10);
        trim(s);
    }
    // "\textbf{Risposta: vero.}" in testa: diventa il riquadro della risposta
    if (s.rfind("\\textbf{Risposta:", 0) == 0) {
        size_t b = s.find('}');
        std::string ans = s.substr(18, b == std::string::npos ? std::string::npos : b - 18);
        if (vf_answer < 0) vf_answer = ans.find("vero") != std::string::npos || ans.find("Vero") != std::string::npos ? 1 : 0;
        s.erase(0, b == std::string::npos ? s.size() : b + 1);
        trim(s);
        for (const char* lead : {"\\par", "\\smallskip", "\\medskip"})
            while (s.rfind(lead, 0) == 0) s.erase(0, std::strlen(lead)), trim(s);
    }
    // "\textit{In breve:} ...": l'idea chiave, in un riquadro a parte in alto
    std::string brief;
    if (size_t k = s.find("\\textit{In breve:}"); k != std::string::npos) {
        brief = s.substr(k + 18);
        s.erase(k);
        trim(s);
        trim(brief);
    } else if (vf_answer >= 0) {
        // Vero/falso trascritti: prima la spiegazione breve, poi (dopo \par\medskip) la dimostrazione
        if (size_t k = s.find("\\par\\medskip"); k != std::string::npos) {
            brief = s.substr(0, k);
            s.erase(0, k + 12);
            trim(s);
            trim(brief);
        }
    }
    // Ogni frase su una riga sua: più facile da seguire e da ritrovare
    s = sentence_breaks(s);
    brief = sentence_breaks(brief);
    // La box di prima (carta azzurra, barra a sinistra) con le etichette a pillola di styles.sty: in palette con la
    // box, l'idea chiave in una box gialla tenue, le formule a sé in eqbox bianche
    (void)header; // l'etichetta è sempre "Soluzione": chi l'ha scritta lo dice il flag AI accanto a Svolgimento
    // Lo svolgimento: la trascrizione 1:1 dell'originale (se c'è), se no quella del blocco; gli errori del testo
    // segnalati a parte ("\\errata{...}" in fondo al blocco, o dalla trascrizione dell'originale)
    std::string body = s, errata, note;
    auto take_errata = [](std::string& t) {
        std::string out;
        size_t k = t.find("\\errata{");
        if (k == std::string::npos) return out;
        size_t i = k + 7;
        out = group(t, i);
        t.erase(k, i - k);
        trim(t);
        return out;
    };
    errata = take_errata(body);
    if (orig && orig->original) {
        body = *orig->original;
        errata = orig->errata;
        if (orig->brief) brief = sentence_breaks(*orig->brief);
    }
    if (orig && !orig->status.empty()) note = orig->status;
    body = sentence_breaks(body);
    errata = sentence_breaks(errata);
    const SheetLook L = look(Sheet::Solution);
    const Color ans_bg{232, 222, 250, 255}, ans_frame{190, 169, 231, 255};
    const Color rem_bg{255, 253, 236, 255}, rem_frame{206, 178, 52, 255}, rem_pill{241, 225, 137, 255};
    const Color err_bg{255, 239, 240, 255}, err_frame{214, 120, 128, 255}, err_pill{243, 174, 180, 255};
    const Color ink{30, 32, 40, 255}, soft{96, 104, 124, 255};
    const float pad = 20, inner = w - 2 * pad - 6, lsize = size * 0.78f;
    auto pill_w = [&](const std::string& t, float fs, bool bold) { return measure(t, fs, bold).x + fs * 1.2f; };
    auto pill = [&](const std::string& t, float px, float py, float fs, Color fill, Color frame, bool bold) {
        Rectangle b{px, py, pill_w(t, fs, bold), fs + 12};
        DrawRectangleRounded(b, 0.45f, 8, fill);
        DrawRectangleRoundedLinesEx(b, 0.45f, 8, 1.f, frame);
        text(t, b.x + fs * 0.6f, b.y + 6, fs, ink, bold);
        return b.width;
    };
    const float pill_h = lsize + 12;
    bool have_src = orig && !orig->generated && !orig->pdf.empty() && orig->first > 0;
    bool source = have_src && orig->show_source && *orig->show_source;
    auto src_h = [&] {
        float hsum = 0;
        for (int pg = orig->first; pg <= std::max(orig->first, orig->last); ++pg) {
            Vector2 ps = pdf_page_size(orig->pdf, pg - 1);
            if (ps.x > 0) hsum += ps.y * std::min(1.6f, inner / ps.x) + 8;
        }
        return hsum;
    };
    RichStyle saved = g_rich;
    g_rich.eqbox = true;
    g_rich.fill = Color{255, 255, 255, 255};
    g_rich.frame = L.edge;
    // Box con l'etichetta a pillola a cavallo del bordo in alto a sinistra, come le testate di styles.sty
    // (riempimento della palette, bordo e testo nel tono più scuro); il testo comincia sotto
    const float bpad = 9, bsize = size * 0.9f, bl = lsize * 0.8f, bph = bl + 8;
    const float box_top = bph / 2; // quanto l'etichetta sporge sopra la box
    auto inline_box_h = [&](const std::string& t) {
        RichStyle keep = g_rich;
        g_rich.eqbox = false;
        float th = rich_text(t, 0, 0, inner - 2 * bpad, bsize, ink, 0, false);
        g_rich = keep;
        return bph / 2 + 4 + th + bpad;
    };
    auto inline_box = [&](const std::string& label, const std::string& t, float bx, float by, float bh, Color bg, Color frame,
                          Color pfill, Color dark) {
        Rectangle b{bx, by, inner, bh};
        float rb = std::min(1.f, 2 * 6 / std::max(1.f, std::min(b.width, b.height)));
        DrawRectangleRounded(b, rb, 8, bg);
        DrawRectangleRoundedLinesEx(b, rb, 8, 1.6f, frame);
        Rectangle p{b.x + 12, b.y - bph / 2, measure(label, bl, true).x + bl * 1.1f, bph};
        DrawRectangleRounded(p, 0.5f, 8, pfill);
        DrawRectangleRoundedLinesEx(p, 0.5f, 8, 1.2f, dark);
        text(label, p.x + bl * 0.55f, p.y + 4, bl, dark, true);
        RichStyle keep = g_rich;
        g_rich.eqbox = false;
        rich_text(t, b.x + bpad, b.y + bph / 2 + 4, inner - 2 * bpad, bsize, ink);
        g_rich = keep;
    };
    // "Soluzione" e "Svolgimento": titoli senza pillola, nel colore della barra a sinistra
    const float title = size * 1.05f, stitle = size * 0.95f;
    const float vf_fs = lsize * 1.15f, vf_h = vf_fs + 12;
    float head_h = (vf_answer >= 0 ? std::max(title, vf_h) : title) + 8;
    float brief_h = brief.empty() ? 0 : inline_box_h(brief);
    float label_h = stitle + 10;
    float body_h = body.empty() ? 0 : rich_text(body, 0, 0, inner, size, ink, 0, false);
    float note_h = note.empty() ? 0 : size + 12;
    float err_h = errata.empty() ? 0 : box_top + inline_box_h(errata) + 12;
    float src_btn = have_src ? pill_h + 14 : 0;
    bool folded = orig && orig->collapsed && *orig->collapsed; // chiuso: solo la testata
    float h = folded ? pad + head_h - 8 + pad - 4
                     : pad + head_h + (brief.empty() ? 0 : box_top + brief_h + 14) + label_h + body_h + note_h + err_h + src_btn +
                           (source ? src_h() : 0) + pad;
    float r = std::min(1.f, 2 * 10 / std::max(1.f, std::min(w, h)));
    DrawRectangleRounded({x + 1, y + 4, w, h}, r, 8, Color{0, 0, 0, 90});
    DrawRectangleRounded({x, y, w, h}, r, 8, L.paper);
    DrawRectangleRoundedLinesEx({x, y, w, h}, r, 8, 1.5f, L.edge);
    DrawRectangleRounded({x + 6, y + 10, 4, h - 20}, 1, 4, L.accent);
    float tx = x + pad + 6, ty = y + pad;
    // Testata: Soluzione e, nei vero/falso, la risposta accanto (lilla: non è il verde o il rosso degli esiti)
    float hy = ty - 4, hrow = vf_answer >= 0 ? std::max(title, vf_h) : title;
    text("Soluzione", tx, hy + (hrow - title) / 2, title, L.accent, true);
    if (vf_answer >= 0)
        pill(vf_answer ? "Vero" : "Falso", tx + measure("Soluzione", title, true).x + 14, hy + (hrow - vf_h) / 2, vf_fs, ans_bg, ans_frame, true);
    if (orig && orig->collapsed) { // la freccia a destra: un clic sulla testata chiude o riapre il foglio
        float cx = x + w - 34, cy = hy + hrow / 2, a = 7;
        if (folded) DrawLineEx({cx - a, cy - a / 2}, {cx, cy + a / 2}, 2.5f, L.accent), DrawLineEx({cx, cy + a / 2}, {cx + a, cy - a / 2}, 2.5f, L.accent);
        else DrawLineEx({cx - a, cy + a / 2}, {cx, cy - a / 2}, 2.5f, L.accent), DrawLineEx({cx, cy - a / 2}, {cx + a, cy + a / 2}, 2.5f, L.accent);
        if (folded) text_right("mostra la soluzione", cx - 18, cy - lsize * 0.45f, lsize * 0.9f, soft);
        Rectangle head{x, y, w, pad + hrow + 4};
        if (input_enabled() && mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), head)) {
            set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) *orig->collapsed = !*orig->collapsed;
        }
        if (folded) {
            g_rich = saved;
            return h;
        }
    }
    ty += head_h;
    if (!brief.empty()) {
        ty += box_top;
        inline_box("In breve", brief, tx, ty, brief_h, rem_bg, rem_frame, rem_pill, Color{128, 100, 14, 255});
        ty += brief_h + 14;
    }
    // Svolgimento e il flag AI se la soluzione l'ha scritta l'AI (nel materiale non c'era)
    text("Svolgimento", tx, ty, stitle, L.accent, true);
    if (orig && orig->generated) { // il flag AI: piccolo, tenue
        float fs = lsize * 0.7f, qx = tx + measure("Svolgimento", stitle, true).x + 10;
        Rectangle b{qx, ty + (stitle - (fs + 6)) / 2 + 1, measure("AI", fs, true).x + fs * 1.1f, fs + 6};
        DrawRectangleRounded(b, 0.45f, 8, Color{206, 213, 230, 255});
        text("AI", b.x + fs * 0.55f, b.y + 3, fs, Color{92, 102, 128, 255}, true);
    }
    ty += label_h;
    if (!body.empty()) ty += rich_text(body, tx, ty, inner, size, ink);
    if (!note.empty()) {
        text(note, tx, ty + 4, size * 0.85f, soft);
        ty += note_h;
    }
    if (!errata.empty()) { // errori del testo originale, segnalati e non corretti nello svolgimento
        ty += 12 + box_top;
        inline_box("Errata corrige", errata, tx, ty, err_h - 12 - box_top, err_bg, err_frame, err_pill, Color{150, 52, 62, 255});
        ty += err_h - 12 - box_top;
    }
    if (have_src) { // in fondo: la fonte, le pagine del PDF del materiale, a richiesta
        ty += 8;
        float bw = measure(source ? "Nascondi fonte" : "Vedi fonte", lsize * 0.9f, true).x + 22;
        Rectangle b{tx, ty, bw, pill_h - 2};
        bool hover = input_enabled() && mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), b);
        DrawRectangleRounded(b, 0.45f, 8, source ? Color{110, 128, 170, 255} : hover ? Color{255, 255, 255, 255} : Color{246, 248, 253, 255});
        DrawRectangleRoundedLinesEx(b, 0.45f, 8, 1.f, L.edge);
        text(source ? "Nascondi fonte" : "Vedi fonte", b.x + 11, b.y + (b.height - lsize * 0.9f) / 2, lsize * 0.9f,
             source ? Color{255, 255, 255, 255} : ink, true);
        if (hover) {
            set_cursor(MOUSE_CURSOR_POINTING_HAND);
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && orig->show_source) *orig->show_source = !*orig->show_source;
        }
        ty += src_btn - 8;
        if (source)
            for (int pg = orig->first; pg <= std::max(orig->first, orig->last); ++pg) ty += draw_pdf_page(orig->pdf, pg - 1, tx, ty, 1.6f, inner) + 8;
    }
    g_rich = saved;
    return h;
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
