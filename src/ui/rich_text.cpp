// Testo con formule (rich_text): le parole nel font dell'interfaccia, le formule disegnate da MicroTeX sulla stessa
// linea di base, i comandi di testo più comuni (grassetto, corsivo, elenchi, a capo), le formule lunghe spezzate dove
// si può. Prima si tokenizza (in cache), poi si impaginano le righe dentro la larghezza, poi si disegnano.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include <raylib.h>

#include "ui/math.hpp"
#include "ui/math_internal.hpp"
#include "ui/ui.hpp"

namespace ui {

// Il contenuto tra le graffe che aprono in s[i] ('{'), con le graffe annidate; i si sposta dopo la chiusa
std::string brace_group(const std::string& s, size_t& i) {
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

namespace {

enum class Tk { Word, Space, Math, Display, Break, Para, VSpace, Item, ListBegin, ListEnd };
struct Token;
void tokenize(const std::string& s, std::vector<Token>& out, bool bold, bool emph, std::vector<int>& lists);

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


const std::set<std::string> kMathEnvs = {"equation", "equation*", "align", "align*", "gather", "gather*", "multline",
                                         "multline*", "eqnarray", "eqnarray*", "displaymath", "flalign", "flalign*"};

// Spezza un testo in token: parole, spazi, formule, a capo, elenchi; ricorsivo sui comandi di stile (\textbf...)
struct Tokenizer {
    const std::string& s;
    std::vector<Token>& out;
    bool bold, emph;
    std::vector<int>& lists; // gli elenchi aperti: -1 puntato, se no il contatore
    std::string word;        // la parola in corso
    size_t i = 0;

    void flush() {
        if (!word.empty()) out.push_back({Tk::Word, word, bold, emph, 0});
        word.clear();
    }
    void space(float em = 0) {
        flush();
        if (!out.empty() && out.back().kind == Tk::Space && em == 0) return;
        out.push_back({Tk::Space, "", false, false, em});
    }
    // La formula da i fino a close (escluso), poi i va oltre close
    void math_until(const char* close, Tk kind) {
        size_t end = s.find(close, i);
        if (end == std::string::npos) end = s.size();
        flush();
        out.push_back({kind, s.substr(i, end - i), bold, emph, 0});
        i = std::min(s.size(), end + std::strlen(close));
    }
    // Salta un argomento tra quadre ([label=...], [2mm]) se c'è
    void skip_bracket() {
        if (i < s.size() && s[i] == '[') {
            size_t e = s.find(']', i);
            i = e == std::string::npos ? s.size() : e + 1;
        }
    }
    // \begin{...} e \end{...}: gli ambienti matematici diventano una formula a sé, gli elenchi i loro token; gli altri
    // (center, quote...) non cambiano niente
    void environment(const std::string& cmd) {
        std::string env = brace_group(s, i);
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
                skip_bracket(); // enumitem: [label=...]
            } else {
                if (!lists.empty()) lists.pop_back();
                out.push_back({Tk::ListEnd});
            }
        }
    }
    void item() {
        flush();
        std::string label;
        if (i < s.size() && s[i] == '[') {
            size_t end = s.find(']', i);
            std::string raw = s.substr(i + 1, end == std::string::npos ? std::string::npos : end - i - 1);
            i = end == std::string::npos ? s.size() : end + 1;
            // L'etichetta si scrive così com'è: via comandi di stile e graffe ("\\textbf{i)}" -> "i)")
            for (size_t k = 0; k < raw.size(); ++k) {
                if (raw[k] == '\\') {
                    while (k + 1 < raw.size() && std::isalpha(static_cast<unsigned char>(raw[k + 1]))) ++k;
                } else if (raw[k] != '{' && raw[k] != '}' && raw[k] != '$') {
                    label += raw[k];
                }
            }
        } else if (!lists.empty() && lists.back() >= 0) {
            label = std::to_string(++lists.back()) + ".";
        } else {
            label = "•";
        }
        out.push_back({Tk::Item, label});
    }
    // Un comando (s[i] è il backslash): a capo, spazi, ambienti, elenchi, stile, simboli; gli altri (\noindent,
    // \centering, \hfill, \label...) si tolgono e il contenuto tra graffe resta
    void command() {
        size_t j = i + 1;
        while (j < s.size() && std::isalpha(static_cast<unsigned char>(s[j]))) ++j;
        std::string cmd = s.substr(i + 1, j - i - 1);
        if (cmd.empty()) { // \\, \%, \&, \,, ...
            char c = j < s.size() ? s[j] : ' ';
            i = j + 1;
            if (c == '\\') {
                flush();
                out.push_back({Tk::Break});
                skip_bracket(); // \\[2mm]
            } else if (c == ',' || c == ';' || c == ':' || c == ' ') {
                space(c == ' ' ? 0 : 0.2f);
            } else if (c != '!') {
                word += c;
            }
            return;
        }
        i = j;
        if (cmd == "begin" || cmd == "end") return environment(cmd);
        if (cmd == "item") return item();
        if (cmd == "textbf" || cmd == "textit" || cmd == "emph" || cmd == "text" || cmd == "textrm" || cmd == "textsf" ||
            cmd == "mbox" || cmd == "underline" || cmd == "textsc" || cmd == "texttt" || cmd == "textnormal") {
            flush();
            std::string inner = brace_group(s, i);
            tokenize(inner, out, bold || cmd == "textbf", emph || cmd == "textit" || cmd == "emph", lists);
            return;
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
        if (cmd == "label" || cmd == "vspace" || cmd == "hspace" || cmd == "setlength") brace_group(s, i);
        if (i < s.size() && s[i] == ' ') ++i; // lo spazio dopo un comando non conta
    }
    // Un a capo solo è uno spazio; una riga vuota un paragrafo
    void newline() {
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
    }
    void run() {
        while (i < s.size()) {
            char ch = s[i];
            if (starts(s, i, "$$")) i += 2, math_until("$$", Tk::Display);
            else if (ch == '$') i += 1, math_until("$", Tk::Math);
            else if (starts(s, i, "\\[")) i += 2, math_until("\\]", Tk::Display);
            else if (starts(s, i, "\\(")) i += 2, math_until("\\)", Tk::Math);
            else if (ch == '\\') command();
            else if (ch == '{' || ch == '}') ++i;
            else if (ch == '\n') newline();
            else if (ch == ' ' || ch == '\t') space(), ++i;
            else if (ch == '~') word += " ", ++i;
            else if (starts(s, i, "---")) word += "—", i += 3;
            else if (starts(s, i, "--")) word += "–", i += 2;
            else if (starts(s, i, "``")) word += "“", i += 2;
            else if (starts(s, i, "''")) word += "”", i += 2;
            else if (ch == '%') { // commento fino a fine riga
                while (i < s.size() && s[i] != '\n') ++i;
            } else {
                word += ch, ++i;
            }
        }
        flush();
    }
};

void tokenize(const std::string& s, std::vector<Token>& out, bool bold, bool emph, std::vector<int>& lists) {
    Tokenizer t{s, out, bold, emph, lists, std::string(), 0};
    t.run();
}

// Toglie da una formula \tag{...} e \tag*{...} (\notag e \nonumber anche), che MicroTeX non conosce. Ritorna il
// numero ("(1)"; con \tag* com'è), vuoto se non c'è.
std::string take_tag(std::string& f) {
    std::string tag;
    for (const char* cmd : {"\\tag*", "\\tag"})
        for (size_t p = f.find(cmd); p != std::string::npos; p = f.find(cmd)) {
            size_t i = p + std::strlen(cmd);
            while (i < f.size() && f[i] == ' ') ++i;
            std::string label = brace_group(f, i);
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
struct Line {
    std::vector<Placed> items;
    float ascent = 0, descent = 0, gap_before = 0;
    bool display = false;
    bool boxed = false; // formula a sé in una eqbox
    float indent = 0;
    std::string label; // etichetta di un elemento d'elenco
};

} // namespace

RichStyle rich_style;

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
        if (t.kind == Tk::Space) cursor += t.amount > 0 ? t.amount * size : measure(" ", size).x;
        else if (t.kind == Tk::Word) cursor += measure(t.text, size, t.bold).x;
        else if (t.kind == Tk::Math || t.kind == Tk::Display) {
            MathSize m = math_size(t.text, size, false);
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
    for (const Token& t : tokens(s)) {
        if (t.kind != Tk::Math && t.kind != Tk::Display) continue;
        for (const std::string& latex : {t.text, t.tags})
            if (!latex.empty() && !math_parses(latex, t.kind == Tk::Display)) bad.push_back(latex);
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

// Una formula a sé più larga dello spazio (room, meno un filo d'aria e il numero se c'è) va a capo sulle relazioni:
// m diventa la sua misura. Ritorna il token da disegnare (quello spezzato resta in cache: le righe tengono puntatori
// ai loro token) e la scala, se un pezzo tra due relazioni è da solo più largo della riga
std::pair<const Token*, float> fit_formula(const Token& t, MathSize& m, bool display, float room, float size) {
    std::string tags = !t.tags.empty() ? t.tags : !t.tag.empty() ? "\\text{" + t.tag + "}" : "";
    float tw = tags.empty() ? 0 : math_size(tags, size, true).width;
    float avail = room - size * 0.6f - (tw > 0 ? 2 * (tw + size) : 0);
    if (m.width <= avail || avail <= 0) return {&t, 1.f};
    const Token* use = &t;
    if (t.tags.empty()) {
        static std::unordered_map<std::string, std::unique_ptr<Token>> broken;
        if (broken.size() > 400) broken.clear();
        std::string key = std::to_string(int(avail)) + "|" + std::to_string(int(size * 10)) + "|" + t.text;
        auto it = broken.find(key);
        if (it == broken.end()) {
            std::string b = break_formula(t.text, avail, size, display);
            std::unique_ptr<Token> nt;
            if (!b.empty()) nt = std::make_unique<Token>(t), nt->text = b, nt->spread.reset();
            it = broken.emplace(key, std::move(nt)).first;
        }
        if (it->second) {
            MathSize bm = math_size(it->second->text, size, display);
            if (bm.ok) use = it->second.get(), m = bm;
        }
    }
    if (m.width <= avail) return {use, 1.f};
    float k = std::max(0.5f, avail / m.width);
    MathSize sm = math_size(use->text, size * k, display);
    if (sm.ok) m = sm;
    return {use, k};
}

// L'ultima riga che si vede finisce con "…": si tolgono i pezzi che non lasciano posto
void end_with_ellipsis(Line& last, float width, float size) {
    float ell = measure("…", size).x, right = width - last.indent - ell;
    while (!last.items.empty() && (last.display || last.items.back().x + last.items.back().w > right)) {
        last.items.pop_back();
        last.display = false;
    }
    static const Token dots(Tk::Word, "…");
    float end = last.items.empty() ? 0 : last.items.back().x + last.items.back().w;
    last.items.push_back({&dots, end + (last.items.empty() ? 0 : size * 0.15f), ell, {}});
}

// Le colonne di stile di una riga: il colore del testo, del corsivo evidenziato e delle formule che non si
// interpretano (chiari sul fondo scuro, scuri sulla carta dei fogli)
struct Ink {
    Color text, emph, broken;
    explicit Ink(Color c) {
        bool dark = 0.299f * c.r + 0.587f * c.g + 0.114f * c.b < 128;
        text = c;
        emph = dark ? Color{150, 88, 10, c.a} : Color{245, 205, 120, c.a};
        broken = dark ? Color{170, 50, 40, c.a} : Color{230, 140, 120, c.a};
    }
};

// Una riga con la linea di base in base: l'eqbox se c'è, l'etichetta dell'elenco, poi parole e formule
void draw_line(const Line& L, float x, float base, float width, float size, const Ink& ink, float text_base) {
    float lx = x + L.indent;
    if (L.boxed) { // eqbox: fondo bianco, cornice sottile, angoli appena arrotondati
        Rectangle b{lx, base - L.ascent, width - L.indent, L.ascent + L.descent};
        float rr = std::min(1.f, 2 * 5 / std::max(1.f, std::min(b.width, b.height)));
        DrawRectangleRounded(b, rr, 8, rich_style.fill);
        DrawRectangleRoundedLinesEx(b, rr, 8, 1.2f, rich_style.frame);
    }
    if (!L.label.empty()) text(L.label, lx - measure(L.label, size).x - size * 0.4f, base - text_base, size, ink.text);
    for (const auto& p : L.items) {
        const Token& t = *p.tok;
        // Una formula con il numero si centra nello spazio che il numero lascia libero
        std::string tags = !t.tags.empty() ? t.tags : !t.tag.empty() ? "\\text{" + t.tag + "}" : "";
        float tw = tags.empty() ? 0 : math_size(tags, size, true).width;
        float avail = width - L.indent - (tw > 0 ? 2 * (tw + size) : 0);
        float px = L.display ? lx + (avail >= p.w ? (avail - p.w) / 2 + (tw > 0 ? tw + size : 0) : 0) : lx + p.x;
        if (!tags.empty()) draw_math(tags, x + width - tw, base, size, ink.text, true);
        if (t.kind == Tk::Word) {
            text(t.text, px, base - text_base, size, t.emph ? ink.emph : ink.text, t.bold);
        } else if (p.m.ok) {
            draw_math(t.text, px, base, size * p.scale, ink.text, t.kind == Tk::Display);
        } else { // non si interpreta: il sorgente, così com'è
            text((t.kind == Tk::Math ? "$" + t.text + "$" : t.text), px, base - text_base, size, ink.broken);
        }
    }
}

} // namespace

float rich_text(const std::string& s, float x, float y, float width, float size, Color c, int max_lines, bool draw) {
    const Ink ink(c);
    const float text_base = size * text_ascent_fraction(), text_desc = size - text_base;
    const float line_gap = size * 0.28f;
    std::vector<Line> lines(1);
    float indent = 0, cursor = 0;
    auto new_line = [&](float gap = 0) {
        if (!lines.back().items.empty() || !lines.back().label.empty() || lines.back().display) lines.push_back(Line{});
        lines.back().gap_before = std::max(lines.back().gap_before, gap);
        lines.back().indent = indent;
        cursor = 0;
    };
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
    for (const Token& t : tokens(s)) {
        if (t.kind != Tk::Word) skip_punct = false;
        switch (t.kind) {
        case Tk::Space:
            if (cursor > 0) cursor += t.amount > 0 ? t.amount * size : measure(" ", size).x;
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
            MathSize m = math_size(t.text, size, false);
            // In una soluzione una formula in linea molto lunga va su una riga sua, centrata (senza eqbox)
            if (rich_style.eqbox && m.ok && m.width > width * 0.5f) {
                const Token& d = t.spread ? *t.spread : t;
                MathSize dm = t.spread ? math_size(d.text, size, false) : m;
                if (!dm.ok) dm = m;
                new_line(size * 0.6f);
                lines.back().display = true;
                auto [u, k] = fit_formula(d, dm, false, width - indent, size);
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
            float side = rich_style.eqbox ? size * 0.64f : 0;
            new_line(size * (rich_style.eqbox ? 0.55f : 0.75f));
            MathSize m = math_size(t.text, size, true);
            auto [u, k] = m.ok ? fit_formula(t, m, true, width - indent - 2 * side, size) : std::pair<const Token*, float>{&t, 1.f};
            float w = m.ok ? m.width : measure(t.text, size).x;
            lines.back().display = true;
            lines.back().boxed = rich_style.eqbox;
            lines.back().items.push_back({u, 0, w, m, k});
            new_line(size * (rich_style.eqbox ? 0.55f : 0.75f));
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
    // Le righe con qualcosa dentro; con max_lines, le prime e poi "…"
    std::vector<Line*> used;
    for (auto& L : lines)
        if (!L.items.empty() || !L.label.empty()) used.push_back(&L);
    if (max_lines > 0 && int(used.size()) > max_lines) {
        used.resize(size_t(max_lines));
        end_with_ellipsis(*used.back(), width, size);
    }
    // Altezze delle righe: le formule possono essere più alte del testo
    const float eqpad = size * 0.64f; // il margine interno delle box di styles.sty (7pt a 11pt)
    float h = 0;
    int shown = 0;
    for (Line* lp : used) {
        Line& L = *lp;
        L.ascent = text_base, L.descent = text_desc;
        for (const auto& p : L.items)
            if ((p.tok->kind == Tk::Math || p.tok->kind == Tk::Display) && p.m.ok) {
                L.ascent = std::max(L.ascent, p.m.ascent);
                L.descent = std::max(L.descent, p.m.height - p.m.ascent);
            }
        if (L.boxed) L.ascent += eqpad, L.descent += eqpad;
        if (shown > 0) h += L.gap_before + line_gap;
        if (draw) draw_line(L, x, y + h + L.ascent, width, size, ink, text_base);
        h += L.ascent + L.descent;
        shown++;
    }
    return h;
}

} // namespace ui
