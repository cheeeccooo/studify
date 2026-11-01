#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

#include <raylib.h>

#include "pdf/pdf.hpp"

// Visualizzatore PDF dentro l'app: pagine in colonna (una o due per riga), scorrimento con rotella o tastiera, zoom,
// evidenziazione di un intervallo di pagine (l'obiettivo della stanza).
namespace ui {

struct PdfView {
    std::string path;
    float scroll = 0;   // pixel logici dall'inizio del documento
    float scroll_x = 0;
    float zoom = 1;     // 1 = pagina (o coppia di pagine) larga quanto l'area
    int hl_from = -1;   // pagine evidenziate (indice 0, estremi inclusi)
    int hl_to = -1;
    int jump_to = -1;   // salto in attesa che il documento sia caricato
    bool jump_end = false; // il salto porta il fondo della pagina (la fine dell'obiettivo) a metà della vista
    int current = 0;    // pagina al centro della vista
    bool dragging = false; // si sta trascinando la barra di scorrimento
    float wheel_zoom = 0;  // rotella con Ctrl/Cmd accumulata: uno scatto di zoom per tacca, anche dal trackpad
    bool link_down = false;    // il clic è cominciato su un collegamento
    std::vector<float> back;   // da dove si è seguito un collegamento, in frazione del documento: TORNA ci riporta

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
// Porta il fondo di una pagina a metà della vista (la fine di un obiettivo, con la sua bandierina, al centro)
void pdf_goto_end(PdfView& v, int page);
// Vista doppia (due pagine affiancate) per tutti i PDF; on_change viene chiamata quando il tasto la cambia.
void pdf_set_spread(bool on, std::function<void(bool)> on_change);

// Una singola pagina come immagine (per i testi e le soluzioni trascritti): nullptr finché non è pronta.
const Texture2D* pdf_page_image(const std::string& path, int page, int width_px);
// Dimensioni della pagina in punti; {0, 0} finché il documento non è caricato.
Vector2 pdf_page_size(const std::string& path, int page);
// Numero stampato sulla pagina fisica `physical` (da 1); se il documento non è ancora caricato, la fisica.
int pdf_printed_page(const std::string& path, int physical);
// Disegna la pagina a una scala fissa (scala 1 = 1 punto per pixel), al massimo larga max_w. Ritorna l'altezza usata.
float draw_pdf_page(const std::string& path, int page, float x, float y, float scale, float max_w);

} // namespace ui
