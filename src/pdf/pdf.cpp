#include "pdf/pdf.hpp"

#include <algorithm>
#include <set>
#include <map>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <list>

#include <fpdf_doc.h>
#include <fpdf_edit.h>
#include <fpdf_ppo.h>
#include <fpdf_save.h>
#include <fpdf_text.h>
#include <fpdfview.h>

namespace st::pdf {

namespace {

constexpr size_t kOpenDocs = 4;     // documenti tenuti aperti nel thread di rendering
constexpr size_t kMaxQueue = 24;    // richieste in coda oltre le quali si scartano le più vecchie
constexpr int kMaxPixels = 4096;

std::string error_text(unsigned long code) {
    switch (code) {
    case FPDF_ERR_FILE: return "file non trovato o non leggibile";
    case FPDF_ERR_FORMAT: return "non è un PDF valido";
    case FPDF_ERR_PASSWORD: return "PDF protetto da password";
    case FPDF_ERR_SECURITY: return "PDF con protezione non supportata";
    default: return "errore " + std::to_string(code);
    }
}

struct FileWriter : FPDF_FILEWRITE {
    std::FILE* f = nullptr;
};

int write_block(FPDF_FILEWRITE* self, const void* data, unsigned long size) {
    auto* w = static_cast<FileWriter*>(self);
    return std::fwrite(data, 1, size, w->f) == size ? 1 : 0;
}

std::filesystem::path utf8_path(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

std::FILE* open_utf8(const std::string& path, const char* mode) {
#ifdef _WIN32
    std::wstring wp = utf8_path(path).wstring();
    std::wstring wm(mode, mode + std::char_traits<char>::length(mode));
    return _wfopen(wp.c_str(), wm.c_str());
#else
    return std::fopen(path.c_str(), mode);
#endif
}

// Lo scarto tra il numero stampato e la pagina fisica: in diverse pagine si cercano i numeri all'inizio e
// alla fine del testo (intestazione e piè di pagina); lo scarto giusto è quello che si ripete.
int detect_page_offset(FPDF_DOCUMENT doc) {
    int n = FPDF_GetPageCount(doc);
    if (n < 3) return 0;
    std::map<int, int> votes;
    int sampled = 0;
    for (int k = 0; k < 12; ++k) {
        int i = n <= 12 ? k : int(int64_t(k) * (n - 1) / 11);
        if (i >= n) break;
        FPDF_PAGE page = FPDF_LoadPage(doc, i);
        if (!page) continue;
        FPDF_TEXTPAGE tp = FPDFText_LoadPage(page);
        if (tp) {
            int count = FPDFText_CountChars(tp);
            std::vector<unsigned short> buf(size_t(count) + 1, 0);
            if (count > 0) FPDFText_GetText(tp, 0, count, buf.data());
            std::string text;
            for (int c = 0; c < count; ++c) text += buf[size_t(c)] < 128 ? char(buf[size_t(c)]) : ' ';
            // Solo l'inizio e la fine della pagina, dove stanno i numeri
            std::string zones = text.substr(0, std::min<size_t>(text.size(), 160)) + " " +
                                text.substr(text.size() > 160 ? text.size() - 160 : 0);
            std::set<int> seen;
            for (size_t p = 0; p < zones.size();) {
                if (!std::isdigit(static_cast<unsigned char>(zones[p]))) {
                    ++p;
                    continue;
                }
                size_t q = p;
                while (q < zones.size() && std::isdigit(static_cast<unsigned char>(zones[q]))) ++q;
                bool part_of_decimal = (p > 0 && zones[p - 1] == '.') || (q < zones.size() && zones[q] == '.' &&
                                                                          q + 1 < zones.size() && std::isdigit(static_cast<unsigned char>(zones[q + 1])));
                if (q - p <= 4 && !part_of_decimal) {
                    int offset = std::atoi(zones.substr(p, q - p).c_str()) - (i + 1);
                    if (offset > -10 && offset < 2000 && seen.insert(offset).second) votes[offset]++;
                }
                p = q;
            }
            FPDFText_ClosePage(tp);
            sampled++;
        }
        FPDF_ClosePage(page);
    }
    int best = 0, best_votes = 0;
    for (auto [off, v] : votes)
        if (v > best_votes) best = off, best_votes = v;
    // Deve ripetersi in buona parte delle pagine, se no non è un numero di pagina
    return best_votes >= std::max(3, sampled * 6 / 10) ? best : 0;
}

} // namespace

void Renderer::compose(const std::string& out_path, const std::vector<Part>& parts) {
    std::lock_guard lk(mu_);
    if (composed_.count(out_path)) return;
    composed_[out_path] = Composed{};
    Job j;
    j.path = out_path;
    j.page = -2;
    j.parts = parts;
    queue_.push_front(j);
    cv_.notify_one();
}

Composed Renderer::composed(const std::string& out_path) {
    std::lock_guard lk(mu_);
    auto it = composed_.find(out_path);
    return it == composed_.end() ? Composed{} : it->second;
}

Renderer::Renderer() {
    thread_ = std::thread([this] { loop(); });
}

Renderer::~Renderer() {
    {
        std::lock_guard lk(mu_);
        quit_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();
}

DocInfo Renderer::info(const std::string& path) {
    std::lock_guard lk(mu_);
    auto it = docs_.find(path);
    if (it != docs_.end()) return it->second;
    docs_[path] = DocInfo{};
    Job job;
    job.path = path;
    queue_.push_front(job);
    cv_.notify_one();
    return {};
}

void Renderer::request(const std::string& path, int page, int width) {
    width = std::clamp(width, 16, kMaxPixels);
    std::lock_guard lk(mu_);
    for (auto it = queue_.begin(); it != queue_.end(); ++it)
        if (it->path == path && it->page == page && it->width == width) {
            Job j = *it; // già in coda: la porta davanti
            queue_.erase(it);
            queue_.push_front(j);
            return;
        }
    Job job;
    job.path = path;
    job.page = page;
    job.width = width;
    queue_.push_front(job);
    // Si scartano le richieste di pagine più vecchie, mai informazioni o composizioni
    for (auto it = queue_.end(); queue_.size() > kMaxQueue && it != queue_.begin();) {
        --it;
        if (it->page >= 0) it = queue_.erase(it);
    }
    cv_.notify_one();
}

void Renderer::drop_other_documents(const std::string& path) {
    std::lock_guard lk(mu_);
    std::erase_if(queue_, [&](const Job& j) { return j.page >= 0 && j.path != path; });
}

std::vector<Link> Renderer::links(const std::string& path, int page) {
    std::lock_guard lk(mu_);
    auto& pages = links_[path];
    auto it = pages.find(page);
    if (it != pages.end()) return it->second;
    pages[page] = {};
    Job job;
    job.path = path;
    job.page = -3;
    job.link_page = page;
    queue_.push_front(job);
    cv_.notify_one();
    return {};
}

std::vector<Image> Renderer::take_ready() {
    std::lock_guard lk(mu_);
    std::vector<Image> out;
    out.swap(ready_);
    return out;
}

// I documenti aperti nel thread di rendering, i più recenti (al più kOpenDocs)
struct Renderer::DocCache {
    std::list<std::pair<std::string, FPDF_DOCUMENT>> open; // più recente in testa
    FPDF_DOCUMENT get(const std::string& path, std::string* err) {
        for (auto it = open.begin(); it != open.end(); ++it)
            if (it->first == path) {
                open.splice(open.begin(), open, it);
                return it->second;
            }
        FPDF_DOCUMENT doc = FPDF_LoadDocument(path.c_str(), nullptr);
        if (!doc) {
            *err = error_text(FPDF_GetLastError());
            return nullptr;
        }
        open.emplace_front(path, doc);
        if (open.size() > kOpenDocs) {
            FPDF_CloseDocument(open.back().second);
            open.pop_back();
        }
        return doc;
    }
    ~DocCache() {
        for (auto& [p, d] : open) FPDF_CloseDocument(d);
    }
};

void Renderer::compose_job(const Job& job, DocCache& docs) {
    Composed c;
    FPDF_DOCUMENT dest = FPDF_CreateNewDocument();
    int pages = 0;
    for (const Part& part : job.parts) {
        std::string err;
        FPDF_DOCUMENT src = docs.get(part.path, &err);
        c.starts.push_back(pages);
        if (!src) continue;
        int n = FPDF_GetPageCount(src);
        int a = std::clamp(part.first, 1, n), b = std::clamp(part.last, a, n);
        std::string range = std::to_string(a) + "-" + std::to_string(b);
        if (FPDF_ImportPages(dest, src, range.c_str(), pages)) pages = FPDF_GetPageCount(dest);
    }
    std::string tmp = job.path + ".tmp";
    FileWriter w{};
    w.version = 1;
    w.WriteBlock = write_block;
    w.f = open_utf8(tmp, "wb");
    if (w.f) {
        c.ok = pages > 0 && FPDF_SaveAsCopy(dest, &w, FPDF_NO_INCREMENTAL);
        std::fclose(w.f);
        std::error_code ec;
        if (c.ok) std::filesystem::rename(utf8_path(tmp), utf8_path(job.path), ec);
        c.ok = c.ok && !ec;
    }
    if (!c.ok) c.error = pages == 0 ? "nessuna pagina trovata nei file" : "impossibile salvare il PDF";
    FPDF_CloseDocument(dest);
    c.done = true;
    std::lock_guard lk(mu_);
    composed_[job.path] = c;
}

void Renderer::info_job(const Job& job, DocCache& docs) {
    std::string err;
    FPDF_DOCUMENT doc = docs.get(job.path, &err);
    DocInfo info;
    info.loaded = doc != nullptr;
    info.failed = doc == nullptr;
    info.error = err;
    if (doc) {
        int n = FPDF_GetPageCount(doc);
        for (int i = 0; i < n; ++i) {
            FS_SIZEF size{612, 792};
            FPDF_GetPageSizeByIndexF(doc, i, &size);
            info.page_sizes.emplace_back(size.width, size.height);
        }
        // Un PDF composto mette insieme pagine di file diversi: i loro numeri non dicono niente
        bool composed;
        {
            std::lock_guard lk(mu_);
            composed = composed_.count(job.path) > 0;
        }
        info.page_offset = composed ? 0 : detect_page_offset(doc);
    }
    std::lock_guard lk(mu_);
    docs_[job.path] = info;
}

void Renderer::render_job(const Job& job, DocCache& docs) {
    std::string err;
    FPDF_DOCUMENT doc = docs.get(job.path, &err);
    if (!doc || job.page >= FPDF_GetPageCount(doc)) return;
    FPDF_PAGE page = FPDF_LoadPage(doc, job.page);
    if (!page) return;
    float pw = FPDF_GetPageWidthF(page), ph = FPDF_GetPageHeightF(page);
    int w = job.width;
    int h = std::clamp(int(float(w) * ph / std::max(1.f, pw)), 1, kMaxPixels);
    Image img;
    img.path = job.path;
    img.page = job.page;
    img.width = job.width;
    img.w = w;
    img.h = h;
    img.rgba.resize(size_t(w) * size_t(h) * 4);
    // Il bitmap scrive direttamente nel buffer finale, in ordine RGBA
    FPDF_BITMAP bmp = FPDFBitmap_CreateEx(w, h, FPDFBitmap_BGRA, img.rgba.data(), w * 4);
    FPDFBitmap_FillRect(bmp, 0, 0, w, h, 0xFFFFFFFF);
    FPDF_RenderPageBitmap(bmp, page, 0, 0, w, h, 0, FPDF_ANNOT | FPDF_REVERSE_BYTE_ORDER);
    FPDFBitmap_Destroy(bmp);
    FPDF_ClosePage(page);
    std::lock_guard lk(mu_);
    ready_.push_back(std::move(img));
}

void Renderer::links_job(const Job& job, DocCache& docs) {
    std::string err;
    FPDF_DOCUMENT doc = docs.get(job.path, &err);
    if (!doc || job.link_page < 0 || job.link_page >= FPDF_GetPageCount(doc)) return;
    FPDF_PAGE page = FPDF_LoadPage(doc, job.link_page);
    if (!page) return;
    // Da coordinate del PDF a frazioni della pagina, tenendo conto di rotazione e ritaglio
    constexpr int kUnit = 100000;
    auto fraction = [](FPDF_PAGE pg, double x, double y, float& fx, float& fy) {
        int dx = 0, dy = 0;
        FPDF_PageToDevice(pg, 0, 0, kUnit, kUnit, 0, x, y, &dx, &dy);
        fx = float(dx) / kUnit, fy = float(dy) / kUnit;
    };
    auto set_rect = [&](Link& l, double left, double top, double right, double bottom) {
        float ax, ay, bx, by;
        fraction(page, left, top, ax, ay);
        fraction(page, right, bottom, bx, by);
        l.x0 = std::min(ax, bx), l.x1 = std::max(ax, bx), l.y0 = std::min(ay, by), l.y1 = std::max(ay, by);
    };
    std::vector<Link> out;
    // I collegamenti del documento: a un suo punto o a un indirizzo
    int pos = 0;
    FPDF_LINK link = nullptr;
    while (FPDFLink_Enumerate(page, &pos, &link)) {
        FS_RECTF rect{};
        if (!FPDFLink_GetAnnotRect(link, &rect)) continue;
        Link l;
        set_rect(l, rect.left, rect.top, rect.right, rect.bottom);
        FPDF_ACTION action = FPDFLink_GetAction(link);
        unsigned long type = action ? FPDFAction_GetType(action) : PDFACTION_UNSUPPORTED;
        FPDF_DEST dest = FPDFLink_GetDest(doc, link);
        if (!dest && type == PDFACTION_GOTO) dest = FPDFAction_GetDest(doc, action);
        if (dest) {
            l.page = FPDFDest_GetDestPageIndex(doc, dest);
            FPDF_BOOL has_x = 0, has_y = 0, has_zoom = 0;
            FS_FLOAT x = 0, y = 0, zoom = 0;
            if (l.page >= 0 && FPDFDest_GetLocationInPage(dest, &has_x, &has_y, &has_zoom, &x, &y, &zoom) && has_y) {
                if (FPDF_PAGE target = FPDF_LoadPage(doc, l.page)) {
                    float fx;
                    fraction(target, x, y, fx, l.page_y);
                    FPDF_ClosePage(target);
                }
            }
        } else if (type == PDFACTION_URI) {
            unsigned long size = FPDFAction_GetURIPath(doc, action, nullptr, 0);
            if (size > 1) {
                std::string uri(size, '\0');
                FPDFAction_GetURIPath(doc, action, uri.data(), size);
                uri.resize(size - 1);
                l.uri = uri;
            }
        }
        if (l.page >= 0 || !l.uri.empty()) out.push_back(std::move(l));
    }
    // Gli indirizzi scritti nel testo, senza un collegamento vero
    if (FPDF_TEXTPAGE text = FPDFText_LoadPage(page)) {
        if (FPDF_PAGELINK web = FPDFLink_LoadWebLinks(text)) {
            size_t annotated = out.size();
            for (int i = 0, n = FPDFLink_CountWebLinks(web); i < n; ++i) {
                int size = FPDFLink_GetURL(web, i, nullptr, 0);
                if (size <= 1) continue;
                std::vector<unsigned short> wide(size_t(size), 0);
                FPDFLink_GetURL(web, i, wide.data(), size);
                std::string uri;
                for (int c = 0; c + 1 < size; ++c) uri += wide[size_t(c)] < 128 ? char(wide[size_t(c)]) : '?';
                for (int k = 0, rects = FPDFLink_CountRects(web, i); k < rects; ++k) {
                    double left, top, right, bottom;
                    if (!FPDFLink_GetRect(web, i, k, &left, &top, &right, &bottom)) continue;
                    Link l;
                    set_rect(l, left, top, right, bottom);
                    l.uri = uri;
                    float cx = (l.x0 + l.x1) / 2, cy = (l.y0 + l.y1) / 2;
                    bool taken = std::any_of(out.begin(), out.begin() + std::ptrdiff_t(annotated), [&](const Link& o) {
                        return cx >= o.x0 && cx <= o.x1 && cy >= o.y0 && cy <= o.y1;
                    });
                    if (!taken) out.push_back(std::move(l));
                }
            }
            FPDFLink_CloseWebLinks(web);
        }
        FPDFText_ClosePage(text);
    }
    FPDF_ClosePage(page);
    std::lock_guard lk(mu_);
    links_[job.path][job.link_page] = std::move(out);
}

void Renderer::loop() {
    FPDF_LIBRARY_CONFIG config{};
    config.version = 2;
    FPDF_InitLibraryWithConfig(&config);
    {
        DocCache docs;
        while (true) {
            Job job;
            {
                std::unique_lock lk(mu_);
                cv_.wait(lk, [&] { return quit_ || !queue_.empty(); });
                if (quit_) break;
                job = queue_.front();
                queue_.pop_front();
            }
            if (job.page == -2) compose_job(job, docs);
            else if (job.page == -3) links_job(job, docs);
            else if (job.page < 0) info_job(job, docs);
            else render_job(job, docs);
        }
    }
    FPDF_DestroyLibrary();
}

} // namespace st::pdf
