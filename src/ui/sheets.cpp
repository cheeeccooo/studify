// I fogli: il testo di esercizi e soluzioni su carta chiara, staccato dallo sfondo scuro dell'app. Il foglio di una
// soluzione è ordinato: la risposta del vero/falso, l'In breve, lo svolgimento (la trascrizione 1:1 dell'originale,
// se c'è, con l'errata corrige), la fonte a richiesta; si chiude e si riapre con un clic sulla testata.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <raylib.h>

#include "ui/math.hpp"
#include "ui/math_internal.hpp"
#include "ui/pdf_view.hpp"
#include "ui/ui.hpp"

namespace ui {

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
static std::string sentence_breaks(const std::string& in) {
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
        out = brace_group(t, i);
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
    RichStyle saved = rich_style;
    rich_style.eqbox = true;
    rich_style.fill = Color{255, 255, 255, 255};
    rich_style.frame = L.edge;
    // Box con l'etichetta a pillola a cavallo del bordo in alto a sinistra, come le testate di styles.sty
    // (riempimento della palette, bordo e testo nel tono più scuro); il testo comincia sotto
    const float bpad = 9, bsize = size * 0.9f, bl = lsize * 0.8f, bph = bl + 8;
    const float box_top = bph / 2; // quanto l'etichetta sporge sopra la box
    auto inline_box_h = [&](const std::string& t) {
        RichStyle keep = rich_style;
        rich_style.eqbox = false;
        float th = rich_text(t, 0, 0, inner - 2 * bpad, bsize, ink, 0, false);
        rich_style = keep;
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
        RichStyle keep = rich_style;
        rich_style.eqbox = false;
        rich_text(t, b.x + bpad, b.y + bph / 2 + 4, inner - 2 * bpad, bsize, ink);
        rich_style = keep;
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
            rich_style = saved;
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
    rich_style = saved;
    return h;
}

} // namespace ui
