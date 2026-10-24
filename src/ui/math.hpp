#pragma once
#include <string>
#include <vector>

#include <raylib.h>

// Formule LaTeX disegnate nell'app con MicroTeX: la formula si interpreta una volta (poi resta in cache) e si disegna
// con raylib, nel colore e alla dimensione del testo intorno, con i font Computer Modern di MicroTeX.
namespace ui {

void math_init(const std::string& res_dir);
void math_shutdown();

struct MathSize {
    float width = 0, height = 0;
    float ascent = 0; // dalla cima alla linea di base
    bool ok = false;  // false: la formula non si interpreta (si mostra il sorgente)
};

// Misura una formula. display: stile delle formule a sé (frazioni grandi, limiti sopra e sotto); se no, in linea.
MathSize math_size(const std::string& latex, float size, bool display = false);
// Disegna una formula con il bordo sinistro in x e la linea di base in baseline. Ritorna la larghezza.
float draw_math(const std::string& latex, float x, float baseline, float size, Color c, bool display = false);

// Un foglio: testo LaTeX (rich_text) su una scheda color carta con inchiostro scuro, ben staccata dallo sfondo
// dell'app. Question: testi ed esercizi (crema); Solution: soluzioni (azzurro, con una striscia a sinistra). label: la
// lettera della parte, in un tondo a sinistra; header: un'intestazione in alto ("SOLUZIONE"). Ritorna l'altezza.
enum class Sheet { Question, Solution };
float sheet(const std::string& latex, float x, float y, float w, float size, Sheet kind, const std::string& label = "",
            const std::string& header = "");

// Il foglio di una soluzione, ordinato: la risposta del vero/falso in un riquadro grande in alto (vf_answer 1 vero, 0
// falso; -1: dal testo, "\textbf{Risposta: ...}", se c'è), poi "In breve" (l'idea chiave) in un riquadro a parte, poi
// lo svolgimento.
// orig: lo svolgimento è la trascrizione 1:1 della soluzione del materiale (se pronta), con gli errori del testo in una
// box rossa tenue e in fondo "Vedi fonte" per le pagine del PDF; se la soluzione l'ha scritta l'AI, il flag AI.
struct SolutionOriginal {
    std::string pdf;                    // la fonte: le pagine della soluzione nel PDF del materiale
    int first = 0, last = 0;
    bool generated = false;             // soluzione scritta dall'AI (non c'era): il flag AI, niente fonte
    bool* show_source = nullptr;        // la fonte (le pagine del PDF) aperta
    const std::string* original = nullptr; // la trascrizione 1:1 dell'originale di questa parte, se pronta
    std::string errata;                 // gli errori del testo originale che la trascrizione segnala
    const std::string* brief = nullptr; // l'In breve scritto sulla trascrizione 1:1 (al posto di quello del blocco)
    std::string status;                 // una riga sotto lo svolgimento (trascrizione in corso, errore)
    bool* collapsed = nullptr;          // se c'è, un clic sulla testata chiude e riapre il foglio (chiuso: solo la testata)
};
float solution_sheet(const std::string& latex, float x, float y, float w, float size, const std::string& header, int vf_answer = -1,
                     const SolutionOriginal* orig = nullptr);

// Testo con LaTeX: le parole nel font dell'interfaccia, le formule ($...$, \(...\), \[...\], $$...$$, align*...)
// disegnate da MicroTeX sulla stessa linea di base, e i comandi di testo più comuni (\textbf, \emph, itemize e
// enumerate, \\, paragrafi, \medskip, virgolette e trattini). Va a capo dentro width; una formula che non si
// interpreta resta come sorgente. Ritorna l'altezza; con draw = false misura soltanto. max_lines > 0: poi "…".
float rich_text(const std::string& s, float x, float y, float width, float size, Color c, int max_lines = 0, bool draw = true);
// Il testo ha formule ($...$, \(...\), \[...\])? Solo allora va disegnato con rich_text: le stringhe normali
// dell'interfaccia hanno caratteri che in LaTeX vogliono dire altro (65% sarebbe un commento)
bool has_latex(const std::string& s);
// Una riga sola: con le formule se ne ha, se no il testo normale
float rich_line(const std::string& s, float x, float y, float size, Color c, bool bold = false);
// La larghezza su una riga sola (senza andare a capo)
float rich_width(const std::string& s, float size);
// Le formule di un testo che MicroTeX non interpreta (per i controlli)
std::vector<std::string> math_errors(const std::string& s);

} // namespace ui
