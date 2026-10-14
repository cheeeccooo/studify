#include "pdf/pdf.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <list>

#include <fpdf_edit.h>
#include <fpdf_ppo.h>
#include <fpdf_save.h>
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

std::vector<Image> Renderer::take_ready() {
    std::lock_guard lk(mu_);
    std::vector<Image> out;
    out.swap(ready_);
    return out;
}

void Renderer::loop() {
    FPDF_LIBRARY_CONFIG config{};
    config.version = 2;
    FPDF_InitLibraryWithConfig(&config);
    std::list<std::pair<std::string, FPDF_DOCUMENT>> open; // più recente in testa

    auto get_doc = [&](const std::string& path, std::string* err) -> FPDF_DOCUMENT {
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
    };

    while (true) {
        Job job;
        {
            std::unique_lock lk(mu_);
            cv_.wait(lk, [&] { return quit_ || !queue_.empty(); });
            if (quit_) break;
            job = queue_.front();
            queue_.pop_front();
        }
        if (job.page == -2) {
            Composed c;
            FPDF_DOCUMENT dest = FPDF_CreateNewDocument();
            int pages = 0;
            for (const Part& part : job.parts) {
                std::string err;
                FPDF_DOCUMENT src = get_doc(part.path, &err);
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
            continue;
        }

        std::string err;
        FPDF_DOCUMENT doc = get_doc(job.path, &err);

        if (job.page < 0) {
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
            }
            std::lock_guard lk(mu_);
            docs_[job.path] = info;
            continue;
        }
        if (!doc || job.page >= FPDF_GetPageCount(doc)) continue;

        FPDF_PAGE page = FPDF_LoadPage(doc, job.page);
        if (!page) continue;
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
    for (auto& [p, d] : open) FPDF_CloseDocument(d);
    FPDF_DestroyLibrary();
}

} // namespace st::pdf
