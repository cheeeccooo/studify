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

private:
    struct Job {
        std::string path;
        int page = -1; // -1: solo informazioni sul documento
        int width = 0;
    };
    void loop();

    std::mutex mu_;
    std::condition_variable cv_;
    std::deque<Job> queue_;
    std::vector<Image> ready_;
    std::map<std::string, DocInfo> docs_;
    bool quit_ = false;
    std::thread thread_;
};

} // namespace st::pdf
