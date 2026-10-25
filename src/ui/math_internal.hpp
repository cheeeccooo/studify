#pragma once
// Ciò che i tre file delle formule si scambiano: math.cpp (MicroTeX sopra raylib), rich_text.cpp (il testo con
// formule) e sheets.cpp (i fogli di esercizi e soluzioni). Il resto dell'app usa solo math.hpp.
#include <string>

#include <raylib.h>

namespace ui {

// math.cpp
float text_ascent_fraction(); // quanta parte dell'altezza del testo dell'interfaccia sta sopra la linea di base (dal TTF)
bool math_parses(const std::string& latex, bool display); // la formula si interpreta in modo rigoroso (per i controlli)

// rich_text.cpp
// Il contenuto tra le graffe che aprono in s[i] ('{'), con le graffe annidate; i si sposta dopo la chiusa
std::string brace_group(const std::string& s, size_t& i);
// Lo stile delle formule a sé dentro un foglio, incorniciate come le eqbox di styles.sty. Lo cambia
// solution_sheet mentre disegna un foglio
struct RichStyle {
    bool eqbox = false;
    Color fill{255, 255, 255, 255}, frame{183, 194, 227, 255};
};
extern RichStyle rich_style;

} // namespace ui
