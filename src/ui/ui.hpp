#pragma once
#include <string>

#include <raylib.h>

// I mattoni dell'interfaccia sopra raylib: colori, font, testo, cronometri, tasti, campi, ritagli, barre di
// scorrimento, suggerimenti e le piccole forme (cuori, spunte, triangoli). Niente stato di gioco: le schermate (sapp)
// compongono questi pezzi. Disegno immediato: ogni frame ridisegna tutto e un tasto "ritorna true" quando è cliccato.
namespace ui {

namespace col {
inline constexpr Color bg{24, 18, 20, 255};
inline constexpr Color panel{40, 31, 33, 255};
inline constexpr Color panel_hi{56, 44, 46, 255};
inline constexpr Color line{78, 62, 62, 255};
inline constexpr Color text{238, 228, 212, 255};
inline constexpr Color dim{150, 136, 126, 255};
inline constexpr Color red{208, 52, 52, 255};
inline constexpr Color dark_red{110, 30, 32, 255};
inline constexpr Color gold{244, 192, 64, 255};
inline constexpr Color green{96, 196, 112, 255};
inline constexpr Color orange{236, 140, 50, 255};
inline constexpr Color blue{84, 150, 220, 255};
inline constexpr Color purple{168, 104, 220, 255};
// Esiti (giusto, sbagliato) in tinte pastello, come le box di styles.sty: testo scuro sopra
inline constexpr Color ok{164, 225, 174, 255};
inline constexpr Color bad{240, 167, 171, 255};
inline constexpr Color ink{30, 28, 32, 255};
} // namespace col

// Usa il font incluso in assets/fonts; se manca, un font di sistema.
void init_fonts(const std::string& root);
void unload_fonts();

// Disattiva i click (per esempio sotto un overlay).
void set_input_enabled(bool enabled);
bool input_enabled();

Vector2 measure(const std::string& s, float size, bool bold = false);
void text(const std::string& s, float x, float y, float size, Color c, bool bold = false);
// Cronometri: le cifre in celle di larghezza fissa, così le altre non si spostano mentre i secondi avanzano
float measure_clock(const std::string& s, float size, bool bold = true);
void clock(const std::string& s, float x, float y, float size, Color c, bool bold = true);
void clock_right(const std::string& s, float rx, float y, float size, Color c, bool bold = true);
void clock_center(const std::string& s, float cx, float y, float size, Color c, bool bold = true);
// Sostituisce i simboli matematici che il font non ha (ℝ, ∀, ⇒, ...) con testo semplice
std::string plain_math(std::string s);
void text_center(const std::string& s, float cx, float y, float size, Color c, bool bold = false);
void text_right(const std::string& s, float rx, float y, float size, Color c, bool bold = false);

// Ritaglio del disegno, annidabile: quello interno si interseca con l'esterno e alla chiusura torna l'esterno.
// I widget non reagiscono al mouse fuori dal ritaglio (righe scorse fuori da un riquadro).
void clip_begin(int x, int y, int w, int h);
void clip_end();
bool mouse_in_clip();
// Riquadro che scorre con la rotella: ritaglia il contenuto e, se non ci sta, disegna la barra sul bordo destro.
// content_h è l'altezza del contenuto (di solito misurata al frame prima); tra begin ed end si disegna a y - scroll.
void scroll_begin(Rectangle area, float& scroll, float content_h);
void scroll_end(Rectangle area, float& scroll, float content_h);
// I file dei font dell'interfaccia (regolare e grassetto)
const std::string& font_file(bool bold);
// Accorcia il testo con "..." finché sta nella larghezza
std::string ellipsize(const std::string& s, float width, float size, bool bold = false);

void panel(Rectangle r, Color c = col::panel);
bool button(Rectangle r, const std::string& label, bool enabled = true, Color base = col::red, float size = 22);
void progress_bar(Rectangle r, float t, Color fill, Color back = col::panel_hi);

// I cuori della run, in mezzi cuori
void hearts_row(float x, float y, float size, int halves, int max_halves);
// Triangolo pieno, visibile qualunque sia l'ordine dei vertici (raylib scarta quelli orari)
void triangle(Vector2 a, Vector2 b, Vector2 c, Color col);

// Campo di testo: clic per attivarlo, digitazione, Backspace, incolla con Ctrl/Cmd+V.
struct TextField {
    std::string text;
    bool active = false;
};
bool text_field(Rectangle r, TextField& f, const std::string& placeholder, float size = 20);
// Campo su più righe: Invio va a capo, il testo si adatta alla larghezza. Ritorna l'altezza usata (cresce col testo).
// Con submit: Invio da solo non va a capo ma lo mette a true (si manda), Shift+Invio va a capo.
float text_area(Rectangle r, TextField& f, const std::string& placeholder, float size = 18, bool* submit = nullptr);
// Vero se in questo frame si sta scrivendo in un campo (allora Invio non conferma)
bool typing();
void begin_frame();
// Il cursore si decide durante il frame e si applica una volta sola alla fine: chiamarlo più volte nello
// stesso frame (normale, poi dito) lo faceva sfarfallare.
void set_cursor(int cursor);
void end_frame();
// Suggerimento disegnato sopra tutto il resto, a fine frame (se no le scritte dopo ci finiscono sopra)
// Barra di scorrimento verticale nella guida track: si trascina il cursore, o si clicca la guida per saltare lì (la
// presa è più larga del tratto disegnato). content: altezza del contenuto; view: quanta se ne vede (scroll va da 0 a
// content - view). Niente se tutto si vede.
void scrollbar(Rectangle track, float& scroll, float content, float view);
// Una pillola d'esito: fondo pastello (col::ok, col::bad o altro), testo scuro. Ritorna la larghezza.
float verdict_pill(const std::string& s, float x, float y, float size, Color fill);
// "La tua risposta:" e sulla stessa riga la risposta in una pillola neutra, alta quanto i tasti per rispondere
// (40); vuota: "Assente", tenue e tratteggiata. Accanto l'esito, se c'è (1: spunta, 0: croce). Restituisce l'altezza
float answer_row(const std::string& answer, float x, float y, int outcome = -1);
// Il contorno tratteggiato di un rettangolo arrotondato (raggio in pixel)
void dashed_rounded(Rectangle r, float radius, float dash, float gap, float thick, Color c);
// La nota scritta durante la stanza, in un riquadro sotto la risposta; restituisce l'altezza
float note_box(const std::string& note, float x, float y, float w);
// Spunta e croce disegnate (il font non ha ✓ e ✗), centrate in (cx, cy), alte size
void draw_check(float cx, float cy, float size, Color c);
void draw_cross(float cx, float cy, float size, Color c);
void tooltip(const std::string& s, float x, float y, Color c = col::text, float size = 16);
// Navigazione da tastiera (frecce o WASD, con ripetizione tenendo premuto); mai mentre si scrive in un campo
bool key_prev();  // sinistra, A
bool key_next();  // destra, D
bool key_up();    // su, W
bool key_down();  // giù, S
bool slider(Rectangle r, float& value); // 0..1, true se cambiato
bool toggle(Rectangle r, bool& value);
// Testo a capo dentro una larghezza; ritorna l'altezza usata. max_lines 0 = senza limite.
float text_wrapped(const std::string& s, float x, float y, float width, float size, Color c, int max_lines = 0);

std::string fmt_time(double seconds); // m:ss o h:mm:ss, secondi interi trascorsi (per difetto)
// Un conto alla rovescia: secondi per eccesso, così scatta insieme al cronometro che cresce accanto
std::string fmt_left(double seconds);
std::string fmt_num(double v, int decimals = 0);
std::string fmt_duration(double minutes); // "40 min", "1 h 20 min", "12 h": a passi di 5 e poi di 10 minuti

} // namespace ui
