#pragma once
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// Rendering dei PDF con PDFium su un thread dedicato: PDFium non è thread-safe, quindi tutte le sue
// chiamate passano da qui. Il thread grafico chiede pagine e raccoglie immagini RGBA pronte.
namespace st::pdf {

struct DocInfo {
    bool loaded = false;
    bool failed = false;
    std::string error;
    std::vector<std::pair<float, float>> page_sizes; // in punti, per pagina (indice 0)
    // Numero stampato sulla pagina = indice fisico (da 1) + page_offset. Ricavato dal testo delle
    // intestazioni e dei piè di pagina; 0 se non si riconosce (per esempio un capitolo estratto da un libro).
    int page_offset = 0;
};

// Un intervallo di pagine (1 = prima, estremi inclusi; vengono limitati alla lunghezza del file)
struct Part {
    std::string path;
    int first = 1, last = 1;
};

struct Composed {
    bool done = false;
    bool ok = false;
    std::string error;
    std::vector<int> starts; // pagina (indice 0) del nuovo PDF dove inizia ogni parte
};

// Un collegamento su una pagina: il rettangolo in frazioni della pagina (0-1, dall'alto a sinistra) e dove porta
struct Link {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    int page = -1;      // un'altra pagina del documento (indice 0); -1: non è interno
    float page_y = -1;  // il punto sulla pagina, in frazione dell'altezza; < 0: l'inizio della pagina
    std::string uri;    // un indirizzo esterno
};

struct Image {
    std::string path;
    int page = 0;  // indice 0
    int width = 0; // larghezza richiesta in pixel
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;
};

class Renderer {
public:
    Renderer();
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // Informazioni sul documento: la prima chiamata ne avvia il caricamento.
    DocInfo info(const std::string& path);
    // Chiede una pagina a una data larghezza in pixel. Le richieste più recenti hanno la precedenza;
    // ripetere una richiesta già in coda non la duplica.
    void request(const std::string& path, int page, int width);
    // Dimentica le richieste in coda che non riguardano questo documento (cambio di documento).
    void drop_other_documents(const std::string& path);
    std::vector<Image> take_ready();
    // I collegamenti di una pagina: la prima chiamata ne avvia la lettura, fino ad allora nessuno.
    std::vector<Link> links(const std::string& path, int page);

    // Crea un nuovo PDF con le parti indicate, in ordine (es. gli esercizi di una stanza presi da più file).
    void compose(const std::string& out_path, const std::vector<Part>& parts);
    Composed composed(const std::string& out_path);

private:
    struct Job {
        std::string path;
        int page = -1; // -1: solo informazioni sul documento; -2: composizione in path; -3: i collegamenti di link_page
        int link_page = 0;
        int width = 0;
        std::vector<Part> parts;
    };
    struct DocCache; // i documenti aperti nel thread di rendering (i più recenti)
    void loop();     // il thread: un lavoro alla volta dalla coda
    void compose_job(const Job& job, DocCache& docs); // page -2: il PDF composto con le parti, in job.path
    void info_job(const Job& job, DocCache& docs);    // page -1: dimensioni delle pagine e numerazione stampata
    void render_job(const Job& job, DocCache& docs);  // una pagina in RGBA alla larghezza chiesta
    void links_job(const Job& job, DocCache& docs);   // page -3: i collegamenti di una pagina

    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<Job> queue_;
    std::vector<Image> ready_;
    std::map<std::string, DocInfo> docs_;
    std::map<std::string, Composed> composed_;
    std::map<std::string, std::map<int, std::vector<Link>>> links_;
    bool quit_ = false;
    std::thread thread_;
};

} // namespace st::pdf
