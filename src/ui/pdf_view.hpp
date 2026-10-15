#pragma once
#include <map>
#include <string>

#include <raylib.h>

#include "pdf/pdf.hpp"

// Visualizzatore PDF dentro l'app: pagine in colonna, scorrimento con rotella o tastiera, zoom,
// evidenziazione di un intervallo di pagine (l'obiettivo della stanza).
namespace ui {

struct PdfView {
    std::string path;
    float scroll = 0;   // pixel logici dall'inizio del documento
    float scroll_x = 0;
    float zoom = 1;     // 1 = pagina larga quanto l'area
    int hl_from = -1;   // pagine evidenziate (indice 0, estremi inclusi)
    int hl_to = -1;
    int jump_to = -1;   // salto in attesa che il documento sia caricato
    int current = 0;    // pagina al centro della vista
    bool dragging = false; // si sta trascinando la barra di scorrimento

    struct Tex {
        Texture2D tex{};
        int width = 0;
        double used = 0;
    };
    std::map<int, Tex> textures;
};

void pdf_init();     // crea il thread di rendering (dopo InitWindow)
st::pdf::Renderer* pdf_renderer();
void pdf_shutdown(); // libera texture e thread (prima di CloseWindow)

// Apre un documento alla pagina indicata (indice 0). Riaprire lo stesso documento sposta solo la vista.
void pdf_open(PdfView& v, const std::string& path, int page = 0, int hl_from = -1, int hl_to = -1);
void pdf_close(PdfView& v);
// Disegna e gestisce l'input dentro l'area. Ritorna il numero di pagine (0 se non ancora caricato).
int pdf_draw(PdfView& v, Rectangle area);
// Porta la vista a una pagina (indice 0).
void pdf_goto(PdfView& v, int page);

} // namespace ui
