// La chat con il Demiurgo: la finestra laterale (conversazione, allegati, scelta del modello, storico delle chat) e
// il riquadro di cattura dello schermo che si allega alla domanda, come Shift+Cmd+4 su macOS ma trascinabile e
// ridimensionabile finché non si conferma. I file e la chiamata a Claude stanno in ai/chat.hpp.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <map>

#include "ai/common.hpp"
#include "ai/process.hpp"
#include "ui/app_state.hpp"

namespace fs = std::filesystem;

namespace sapp {

namespace {

ChatState& cs() { return app->chat; }

constexpr float kTabW = 26, kTabH = 128;  // la linguetta sul bordo destro
constexpr float kHandle = 10;             // le prese del riquadro
constexpr float kMinBox = 24;             // il riquadro più piccolo che si può catturare
constexpr float kComposerMax = 320;       // il campo della domanda non cresce oltre
float g_composer_h = 64;                  // l'altezza del campo al frame prima
bool g_demo_view = false;                 // STUDIFY_DEMO=chatview: lo screenshot ritagliato si apre in grande
double g_demo_grab_at = 0;                // STUDIFY_DEMO=chatgrab: quando ritagliare (non al primo frame: la finestra si sta ancora sistemando)
std::map<std::string, Texture2D> g_thumbs; // gli screenshot già caricati

float panel_width() { return std::clamp(float(GetScreenWidth()) * 0.36f, 360.f, 460.f); }
Rectangle panel_rect() {
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    return {W - panel_width(), 0, panel_width(), H};
}
Rectangle tab_rect() {
    float H = float(GetScreenHeight());
    float x = cs().open ? panel_rect().x - kTabW : float(GetScreenWidth()) - kTabW;
    return {x, H / 2 - kTabH / 2, kTabW, kTabH};
}

const Texture2D* thumb(const std::string& path) {
    auto it = g_thumbs.find(path);
    if (it == g_thumbs.end()) {
        Texture2D t = LoadTexture(path.c_str());
        if (t.id) SetTextureFilter(t, TEXTURE_FILTER_BILINEAR); // rimpicciolita resta leggibile
        it = g_thumbs.emplace(path, t).first;
    }
    return it->second.id ? &it->second : nullptr;
}

// Uno screenshot tolto o rifatto: la copia in memoria si butta, la prossima volta si rilegge il file
void forget_thumb(const std::string& path) {
    auto it = g_thumbs.find(path);
    if (it == g_thumbs.end()) return;
    if (it->second.id) UnloadTexture(it->second);
    g_thumbs.erase(it);
}

// Una miniatura che si apre in grande dentro l'app con un clic
void thumb_click(Rectangle r, const std::string& path) {
    if (!ui::input_enabled() || !ui::mouse_in_clip() || !CheckCollisionPointRec(GetMousePosition(), r)) return;
    ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
    ui::tooltip("Apri l'immagine", r.x, r.y + r.height + 4);
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) cs().viewing = path;
}

float app_width_reserved() { return kTabW - 5; } // con il margine delle schermate, ~10 px tra il contenuto e la linguetta

std::string when(double t) {
    std::time_t s = std::time_t(t);
    char buf[32];
    std::strftime(buf, sizeof buf, "%d/%m %H:%M", std::localtime(&s));
    return buf;
}

// Il testo di un messaggio con formule, pronto per rich_text: gli a capo fuori dalle formule diventano \\ (uno) e
// \par (una riga vuota), perché rich_text li tratterebbe come spazi; dentro $...$, \[...\] e gli ambienti restano
std::string chat_latex(const std::string& s) {
    std::string out;
    int depth = 0; // dentro una formula
    bool dollar = false;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '$') dollar = !dollar;
        else if (s[i] == '\\' && i + 1 < s.size()) {
            if (s[i + 1] == '[' || s[i + 1] == '(') depth++;
            else if ((s[i + 1] == ']' || s[i + 1] == ')') && depth > 0) depth--;
            else if (s.compare(i, 7, "\\begin{") == 0) depth++;
            else if (s.compare(i, 5, "\\end{") == 0 && depth > 0) depth--;
        }
        if (s[i] == '\n' && !dollar && depth == 0) {
            size_t j = i;
            while (j < s.size() && (s[j] == '\n' || s[j] == ' ')) ++j;
            bool blank = std::count(s.begin() + long(i), s.begin() + long(j), '\n') > 1;
            out += blank ? "\\par " : "\\\\ ";
            i = j - 1;
            continue;
        }
        out += s[i];
    }
    return out;
}

// L'altezza che text_wrapped userebbe, senza disegnare
float wrapped_h(const std::string& s, float width, float size) { return ui::text_wrapped(s, -10000, -10000, width, size, BLANK); }

// Un tasto quadrato con la spunta o la croce disegnate (il font non le ha)
bool icon_button(Rectangle r, bool check, Color accent) {
    bool hover = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), r);
    DrawRectangleRounded(r, 0.25f, 6, hover ? accent : col::panel_hi);
    DrawRectangleRoundedLinesEx(r, 0.25f, 6, 1.5f, accent);
    Color ink = hover ? col::ink : accent;
    if (check) ui::draw_check(r.x + r.width / 2, r.y + r.height / 2, r.height * 0.5f, ink);
    else ui::draw_cross(r.x + r.width / 2, r.y + r.height / 2, r.height * 0.45f, ink);
    if (hover) ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
    if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        PlaySound(app->snd.click);
        return true;
    }
    return false;
}

// Un esercizio per il prompt: da dove viene, il testo, e ciò che lo studente ha risposto finora
std::string exercise_context(const std::string& id) {
    const Exercise* e = app->world.exercise(id);
    if (!e) return "esercizio " + id;
    std::string s = "«" + (e->label.empty() ? id : e->label) + "» (id " + id + ", " + e->source + " p. " + std::to_string(e->page);
    if (e->end_page > e->page) s += "-" + std::to_string(e->end_page);
    s += ", difficoltà " + std::to_string(e->difficulty) + "/5";
    if (!e->requires_.empty()) {
        s += ", argomenti: ";
        for (size_t i = 0; i < e->requires_.size(); ++i) s += (i ? ", " : "") + e->requires_[i];
    }
    s += ").";
    if (!e->statement.empty()) s += " Testo: " + st::ai::clip(e->statement, 1200);
    const QuizState& q = app->quiz;
    std::string given;
    auto part = [](size_t i) { return "parte " + std::to_string(i + 1); };
    if (auto it = q.vf.find(id); it != q.vf.end())
        for (size_t i = 0; i < it->second.size(); ++i)
            if (it->second[i] >= 0) given += " " + part(i) + ": ha risposto " + (it->second[i] ? "Vero" : "Falso") + ";";
    if (auto it = q.know.find(id); it != q.know.end())
        for (size_t i = 0; i < it->second.size(); ++i)
            if (it->second[i] >= 0) given += " " + part(i) + ": dice «" + (it->second[i] ? "la so" : "non la so") + "»;";
    if (auto it = q.open.find(id); it != q.open.end())
        for (size_t i = 0; i < it->second.size(); ++i)
            if (!it->second[i].text.empty()) given += " " + part(i) + ", il suo appunto: «" + st::ai::clip(it->second[i].text, 400) + "»;";
    if (auto it = q.self.find(id); it != q.self.end())
        for (size_t i = 0; i < it->second.size(); ++i)
            if (it->second[i] >= 0) given += " " + part(i) + ": in autocorrezione se l'è segnata " + (it->second[i] ? "giusta" : "sbagliata") + ";";
    if (!given.empty()) s += " Finora:" + given;
    return s;
}

// La stanza aperta: che cos'è, le pagine o gli esercizi, quello che ha davanti in questo momento
std::string room_context(double now) {
    const Run& r = app->game.run;
    const Room& room = r.room;
    std::string s;
    if (room.kind == RoomKind::Theory) {
        s = r.session_review ? "ripasso di teoria" : "stanza di teoria";
        if (room.from_page < room.to_page && room.to_page <= int(app->world.pages.size())) {
            const Page& a = app->world.pages[size_t(room.from_page)];
            const Page& b = app->world.pages[size_t(room.to_page - 1)];
            s += ": deve leggere " + a.source + " da pagina " + std::to_string(a.page) + (a.source == b.source ? "" : " fino a " + b.source) +
                 " a pagina " + std::to_string(b.page) + " (argomento " + a.topic + (a.topic == b.topic ? "" : " e seguenti, fino a " + b.topic) + ")";
        }
        if (!app->room_view.path.empty())
            s += ". Nel lettore ha davanti la pagina " + std::to_string(app->room_view.current + 1) + " del file `" + app->room_view.path + "`";
        s += ".";
    } else {
        s = room.kind == RoomKind::Reading ? "stanza di lettura di esercizi con la soluzione aperta"
          : room.kind == RoomKind::Lives ? "stanza di esercizi a vite (ogni errore costa cuori)" : "stanza di esercizi a tempo";
        s += ", " + std::to_string(room.exercises.size()) + " esercizi";
        size_t cur = size_t(std::clamp(app->quiz.current, 0, std::max(0, int(room.exercises.size()) - 1)));
        for (size_t i = 0; i < room.exercises.size(); ++i) {
            if (i == cur && app->quiz.key == room_id(r)) s += ". \\textbf{Quello aperto adesso} (il numero " + std::to_string(i + 1) + "): " + exercise_context(room.exercises[i]);
            else if (room.exercises.size() <= 12) s += ". Il numero " + std::to_string(i + 1) + ": id " + room.exercises[i];
        }
        s += ".";
    }
    if (room.boss) s += " È il boss di fine piano.";
    if (room.hardcore) s += " È una stanza hardcore.";
    s += " È nella stanza da " + ui::fmt_time(room_elapsed(r, now)) + ".";
    return s;
}

// Dove si trova lo studente, per il prompt: va con ogni domanda, quindi dice ciò che ha davanti adesso
std::string situation(double now) {
    const Run& r = app->game.run;
    auto floor = [&] { return r.rapid ? std::string("in una run rapida") : "al piano " + std::to_string(r.floor + 1); };
    auto topic = [&](const std::string& t) { return t.empty() ? std::string() : " L'argomento aperto è «" + t + "»."; };
    switch (app->screen) {
    case Screen::Title:
    case Screen::Slots: return "Nel menu principale dell'app, prima di scegliere il file di salvataggio.";
    case Screen::Start: return "Nella home dell'app.";
    case Screen::Worlds: return "Nell'elenco dei world.";
    case Screen::QuickPlay: return "Nell'elenco delle partite rapide.";
    case Screen::NewWorld: return "Sta creando un world nuovo.";
    case Screen::WorldDetail: return "Nella scheda del world, fuori dalla run." + topic(app->topic_panel);
    case Screen::WorldEdit: return "Sta modificando le impostazioni del world.";
    case Screen::Settings: return "Nelle impostazioni dell'app.";
    case Screen::Shop: return "Nel supermarket, dove spende lo score in svago.";
    case Screen::Library:
        return "Nella libreria del world (il materiale ordinato)" +
               (app->lib_view.path.empty() ? std::string(".") : ": ha aperto `" + app->lib_view.path + "` a pagina " + std::to_string(app->lib_view.current + 1) + ".");
    case Screen::Stats: return "Nelle statistiche del world: progressi e velocità.";
    case Screen::History: return "Nello storico del world (stanze, esami).";
    case Screen::Summary: return "Nel riepilogo dello studio (giornata, settimana, mese, anno, da sempre).";
    case Screen::Master:
        return "In Completa ora" + (app->master_topic.empty() ? std::string() : " sull'argomento «" + app->master_topic + "»") + ": " +
               (app->master_view == 0 ? "sta leggendo il sunto." : app->master_view == 1 ? "sta guardando gli esercizi svolti." : "è al Test del Padrone.");
    case Screen::Debug: return "Nel menu di debug.";
    case Screen::DebugRooms: return "Nel menu di debug, tra i test delle stanze.";
    case Screen::Monitor: return "Nel monitoraggio (rates, gestione delle run, progressi).";
    case Screen::DebugRates: return "Nel monitoraggio, tra i rates del world.";
    case Screen::DebugRuns: return "Nel monitoraggio, tra le run del world.";
    case Screen::DebugProgress: return "Nel monitoraggio, tra i progressi del world.";
    case Screen::Run: break;
    }
    if (!app->has_run) return "Nella run.";
    std::string s;
    bool exam = r.master || r.final_boss || r.room.exam;
    if (r.master) s = "Sta affrontando il Test del Padrone sull'argomento «" + r.session_topic + "»: una prova d'esame.";
    else if (r.final_boss) s = "Sta affrontando la prova finale (la sfida al Demiurgo): una prova d'esame.";
    else if (r.session) s = "In una sessione di studio fuori dalle run, sull'argomento «" + r.session_topic + "».";
    else if (!r.run_topic.empty()) s = "In una run sull'argomento «" + r.run_topic + "», " + floor() + ".";
    else s = "In una run, " + floor() + ", con " + ui::fmt_num(r.hearts / 2.0, 1) + " cuori su " + ui::fmt_num(r.max_hearts / 2.0, 1) + ".";
    if (r.room.exam && !r.master && !r.final_boss) s += " È davanti all'Enigmista: una simulazione d'esame.";
    switch (r.phase) {
    case Phase::Room: s += " Adesso: " + room_context(now); break;
    case Phase::Correction: {
        s += " Adesso sta correggendo da sé gli esercizi della stanza appena finita, con le soluzioni davanti" +
             std::string(exam ? "" : " (qui la stanza è chiusa: delle soluzioni si può parlare liberamente)") + ".";
        size_t cur = size_t(std::clamp(app->quiz.current, 0, std::max(0, int(r.room.exercises.size()) - 1)));
        if (cur < r.room.exercises.size()) s += " Quello aperto adesso: " + exercise_context(r.room.exercises[cur]);
        break;
    }
    case Phase::Intermezzo: s += " Adesso è sulla mappa del piano e sceglie la prossima stanza."; break;
    case Phase::Break: s += " Adesso è in break."; break;
    case Phase::Emergency: s += " Adesso è in un'uscita di emergenza: tutto è in pausa."; break;
    case Phase::Checkpoint: s += " Adesso è a un checkpoint, tra un piano e l'altro."; break;
    case Phase::SessionEnd: s += " La sessione è appena finita: guarda il riepilogo."; break;
    case Phase::Completed: s += " La run è appena finita."; break;
    case Phase::Lost: s += " La run è appena stata persa: " + r.end_reason + "."; break;
    }
    if (app->overlay == Overlay::Clear) s += " Ha davanti il riepilogo della stanza appena finita.";
    if (!app->theory_topic.empty()) s += " Accanto ha aperto la teoria dell'argomento «" + app->theory_topic + "».";
    return s;
}

ai::ChatContext context(double now, bool full) {
    ai::ChatContext ctx;
    ctx.root = app->root;
    ctx.save_dir = app->save_dir;
    ctx.claude_command = app->settings.claude_command;
    if (app->has_world) ctx.world_dir = app->world.dir, ctx.world_name = app->world.name;
    ctx.situation = situation(now);
    ctx.full = full;
    return ctx;
}

void ensure_chats_loaded() {
    if (cs().chats_loaded) return;
    cs().chats = ai::list_chats(app->save_dir);
    cs().chats_loaded = true;
}

void ensure_current(double now) {
    if (cs().current.id.empty()) cs().current = ai::new_chat(now);
}

bool job_running() { return cs().job.valid(); }

void open_chat(const ai::Chat& c) {
    cs().current = c;
    cs().history = false;
    cs().attachments.clear();
    cs().composer.text.clear();
    cs().scroll = 0;
    cs().follow = true;
}

void start_new_chat(double now) {
    ChatState& c = cs();
    if (!c.current.messages.empty() || c.current.id.empty()) c.current = ai::new_chat(now);
    c.history = false;
    c.attachments.clear();
    c.composer.text.clear();
    c.scroll = 0;
    c.follow = true;
}

// full: il tasto Spiegazione completa sotto un indizio; la domanda è il tasto stesso, ciò che c'è nel campo resta lì
void send(double now, bool full = false) {
    ChatState& c = cs();
    std::string text = full ? ai::kChatFullRequest : c.composer.text;
    while (!text.empty() && (text.back() == '\n' || text.back() == ' ' || text.back() == '\r')) text.pop_back();
    if (text.empty() && (full || c.attachments.empty())) return;
    if (job_running()) return;
    ensure_current(now);
    ai::Chat before = c.current; // la conversazione prima della domanda: serve se la sessione va ricominciata
    ai::ChatMessage m;
    m.role = "utente";
    m.text = text;
    if (!full) m.images = c.attachments;
    m.t = now;
    c.current.messages.push_back(m);
    if (c.current.title.empty()) c.current.title = ai::chat_title(c.current);
    ai::save_chat(app->save_dir, c.current);
    c.chats_loaded = false;
    if (!full) c.composer.text.clear(), c.attachments.clear();
    c.follow = true;
    c.cancel = std::make_shared<std::atomic<bool>>(false);
    auto cancel = c.cancel;
    c.job = std::async(std::launch::async, [ctx = context(now, full), before, text, images = m.images, cancel] {
        return ai::ask_chat(ctx, before, text, images, cancel.get());
    });
}

void poll_job(double now) {
    ChatState& c = cs();
    if (!c.job.valid() || c.job.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    ai::ChatReply r = c.job.get();
    ai::ChatMessage m;
    m.t = now;
    if (r.ok) {
        m.role = "demiurgo";
        m.text = r.text.empty() ? "(nessuna risposta)" : r.text;
        m.hint = r.hint;
        c.current.session_id = r.session_id;
    } else {
        m.role = "errore";
        if (c.cancel && c.cancel->load()) m.text = "Risposta annullata.";
        else if (r.limited) {
            std::string at = fmt_when(r.reset_at);
            m.text = "Limite di utilizzo di Claude raggiunto." + (at.empty() ? std::string() : " Si azzera " + at + ".");
        }
        else m.text = r.error.empty() ? "Il Demiurgo non ha risposto." : r.error;
    }
    c.current.messages.push_back(m);
    ai::save_chat(app->save_dir, c.current);
    c.chats_loaded = false;
    c.follow = true;
}

void cancel_job() {
    if (cs().cancel) cs().cancel->store(true);
}

// ---------------------------------------------------------------- la conversazione

float draw_images(const std::vector<std::string>& images, float x, float y, float maxw) {
    float h = 0;
    for (const auto& p : images) {
        const Texture2D* t = thumb(p);
        float th = 110, tw = t ? th * float(t->width) / float(t->height) : 160;
        if (tw > maxw) th *= maxw / tw, tw = maxw;
        Rectangle r{x, y + h, tw, th};
        if (t) DrawTexturePro(*t, {0, 0, float(t->width), float(t->height)}, r, {0, 0}, 0, WHITE);
        else {
            DrawRectangleRec(r, col::panel_hi);
            ui::text_center("immagine mancante", r.x + r.width / 2, r.y + th / 2 - 8, 14, col::dim);
        }
        DrawRectangleLinesEx(r, 1, col::line);
        thumb_click(r, p);
        h += th + 6;
    }
    return h;
}

// last: l'ultimo messaggio della chat. Se è un indizio del Demiurgo ha sotto il tasto Spiegazione completa (*full)
float draw_message(const ai::ChatMessage& m, float x, float w, float y, bool last = false, bool* full = nullptr) {
    float pad = 12, size = 17;
    if (m.role == "errore") {
        float h = ui::text_wrapped(m.text, x + pad, y, w - 2 * pad, 15, col::red);
        return h + 10;
    }
    bool mine = m.role == "utente";
    float maxw = mine ? w * 0.82f : w * 0.92f;
    float inner_w = maxw - 2 * pad;
    bool latex = ui::has_latex(m.text);
    std::string shown = latex ? chat_latex(m.text) : m.text;
    float text_h = m.text.empty() ? 0 : (latex ? ui::rich_text(shown, 0, 0, inner_w, size, col::text, 0, false) : wrapped_h(shown, inner_w, size));
    float imgs_h = 0;
    for (const auto& p : m.images) {
        const Texture2D* t = thumb(p);
        float th = 110, tw = t ? th * float(t->width) / float(t->height) : 160;
        if (tw > inner_w) th *= inner_w / tw;
        imgs_h += th + 6;
    }
    float bw = maxw;
    if (mine && m.images.empty() && m.text.find('\n') == std::string::npos) bw = std::min(maxw, ui::measure(m.text, size).x + 2 * pad + 2);
    float bh = text_h + imgs_h + 2 * pad - (m.text.empty() || m.images.empty() ? 0 : -6);
    Rectangle b{mine ? x + w - bw : x, y, bw, bh};
    DrawRectangleRounded(b, 0.12f, 8, mine ? col::panel_hi : col::panel);
    if (!mine) DrawRectangleRoundedLinesEx(b, 0.12f, 8, 1, col::line);
    float ty = b.y + pad;
    if (!m.text.empty()) {
        if (latex) ui::rich_text(shown, b.x + pad, ty, inner_w, size, col::text);
        else ui::text_wrapped(shown, b.x + pad, ty, inner_w, size, col::text);
        ty += text_h + (m.images.empty() ? 0 : 6);
    }
    draw_images(m.images, b.x + pad, ty, inner_w);
    if (last && full && m.hint && m.role == "demiurgo") {
        if (btn({b.x, b.y + bh + 6, 220, 34}, "SPIEGAZIONE COMPLETA", true, col::panel_hi, 14)) *full = true;
        return bh + 6 + 34 + 12;
    }
    return bh + 10;
}

void draw_conversation(Rectangle area, double now) {
    ChatState& c = cs();
    float maxs = std::max(0.f, c.content_h - area.height);
    if (c.follow) c.scroll = maxs;
    bool followed = c.follow;
    float set = c.scroll;
    ui::scroll_begin(area, c.scroll, c.content_h);
    float x = area.x, w = area.width - 10, y = area.y - c.scroll;
    bool full = false;
    for (size_t i = 0; i < c.current.messages.size(); ++i)
        y += draw_message(c.current.messages[i], x, w, y, i + 1 == c.current.messages.size() && !job_running(), &full);
    if (job_running()) {
        int dots = 1 + int(std::fmod(now * 2, 3.0));
        ui::text("Il Demiurgo scrive" + std::string(size_t(dots), '.'), x + 12, y + 6, 16, col::dim);
        y += 34;
    }
    c.content_h = y + c.scroll - area.y;
    ui::scroll_end(area, c.scroll, c.content_h);
    // Resta in fondo finché non si scorre a mano: un messaggio appena mandato allunga la conversazione, e misurare qui
    // "sono in fondo?" con l'altezza nuova lo sganciava proprio in quel momento
    bool bottom = c.scroll >= std::max(0.f, c.content_h - area.height) - 1;
    c.follow = c.scroll != set ? bottom : (followed || bottom);
    if (full) send(now, true);
}

// Gli screenshot pronti per la prossima domanda, con la croce per toglierli. Ritorna l'altezza
float draw_attachments(float x, float y, float w) {
    ChatState& c = cs();
    if (c.attachments.empty()) return 0;
    float th = 64, ax = x;
    for (size_t i = 0; i < c.attachments.size(); ++i) {
        const Texture2D* t = thumb(c.attachments[i]);
        float tw = t ? std::min(140.f, th * float(t->width) / float(t->height)) : 90;
        if (ax + tw > x + w) break; // oltre non ci stanno: si vedono i primi
        Rectangle r{ax, y, tw, th};
        if (t) DrawTexturePro(*t, {0, 0, float(t->width), float(t->height)}, r, {0, 0}, 0, WHITE);
        else DrawRectangleRec(r, col::panel_hi);
        DrawRectangleLinesEx(r, 1, col::gold);
        Rectangle x_box{r.x + r.width - 20, r.y + 2, 18, 18};
        if (!CheckCollisionPointRec(GetMousePosition(), x_box)) thumb_click(r, c.attachments[i]);
        if (icon_button(x_box, false, col::red)) {
            std::error_code ec;
            forget_thumb(c.attachments[i]);
            fs::remove(c.attachments[i], ec);
            c.attachments.erase(c.attachments.begin() + long(i));
            return th + 10;
        }
        ax += tw + 8;
    }
    ui::text(std::to_string(c.attachments.size()) + (c.attachments.size() == 1 ? " allegato" : " allegati"), ax + 4, y + th - 18, 13, col::dim);
    return th + 10;
}

// Il campo della domanda, gli allegati e i tasti, dal fondo della finestra in su. Ritorna la y da cui parte
float draw_composer(Rectangle p, double now) {
    ChatState& c = cs();
    float x = p.x + 16, w = p.width - 32;
    float bottom = p.y + p.height - 14, bh = 38;
    // Finché la chat è vuota il campo sta al centro della finestra; con il primo messaggio scende in fondo
    if (c.current.messages.empty() && !job_running()) {
        float block = std::clamp(g_composer_h, 64.f, kComposerMax) + 10 + bh;
        bottom = std::min(bottom, p.y + 110 + (p.height - 110) / 2 + block / 2);
    }
    Rectangle shot{x, bottom - bh, 150, bh}, send_b{x + w - 110, bottom - bh, 110, bh};
    if (job_running()) {
        if (btn(send_b, "ANNULLA", true, col::panel_hi, 16)) cancel_job();
    } else {
        if (btn(shot, "SCREENSHOT", true, col::panel_hi, 16)) {
            ensure_current(now);
            c.capture = ChatCapture::Selecting;
            c.drag_mode = -1;
        }
        bool can_send = !c.composer.text.empty() || !c.attachments.empty();
        if (btn(send_b, "INVIA", can_send, col::red, 16)) send(now);
    }
    float area_h = std::clamp(g_composer_h, 64.f, kComposerMax);
    Rectangle field{x, bottom - bh - 10 - area_h, w, 64};
    bool submit = false;
    g_composer_h = ui::text_area(field, c.composer, "Scrivi al Demiurgo...", 17, &submit);
    if (submit && !job_running()) send(now);
    float top = field.y;
    float ah = draw_attachments(x, top - 10 - (c.attachments.empty() ? 0 : 64), w);
    top -= ah ? ah + 4 : 0;
    return top - 12;
}

// ---------------------------------------------------------------- lo storico

void draw_history(Rectangle area, double now) {
    ChatState& c = cs();
    ensure_chats_loaded();
    if (c.chats.empty()) {
        ui::text_wrapped("Nessuna chat salvata: la prima domanda crea la chat.", area.x + 8, area.y + 8, area.width - 16, 16, col::dim);
        return;
    }
    float row_h = 70;
    c.history_h = row_h * float(c.chats.size());
    ui::scroll_begin(area, c.history_scroll, c.history_h);
    float x = area.x, w = area.width - 10, y = area.y - c.history_scroll;
    for (size_t i = 0; i < c.chats.size(); ++i) {
        const ai::Chat& ch = c.chats[i];
        Rectangle row{x, y, w, row_h - 6};
        bool current = ch.id == c.current.id;
        bool hover = ui::input_enabled() && ui::mouse_in_clip() && CheckCollisionPointRec(GetMousePosition(), row);
        DrawRectangleRounded(row, 0.1f, 6, current ? col::panel_hi : hover ? Fade(col::panel_hi, 0.6f) : col::panel);
        if (current) DrawRectangleRoundedLinesEx(row, 0.1f, 6, 1.5f, col::gold);
        bool confirming = c.confirm == ch.id && now < c.confirm_until;
        float del_w = confirming ? 110.f : 90.f;
        Rectangle del{row.x + row.width - del_w - 10, row.y + row.height / 2 - 16, del_w, 32};
        ui::text(ui::ellipsize(ai::chat_title(ch), row.width - del_w - 36, 17, true), row.x + 12, row.y + 10, 17, col::text, true);
        int n = 0;
        for (const auto& m : ch.messages) n += m.role != "errore";
        ui::text(when(ch.created) + " · " + std::to_string(n) + (n == 1 ? " messaggio" : " messaggi") + " · " + ai::chat_model_label(ch.model),
                 row.x + 12, row.y + 36, 14, col::dim);
        if (btn(del, confirming ? "SICURO?" : "ELIMINA", true, confirming ? col::red : col::panel_hi, 14)) {
            if (confirming) {
                ai::delete_chat(app->save_dir, ch.id);
                if (current) c.current = ai::new_chat(now), c.attachments.clear();
                c.chats_loaded = false;
                c.confirm.clear();
                ui::scroll_end(area, c.history_scroll, c.history_h);
                return;
            }
            c.confirm = ch.id;
            c.confirm_until = now + 4;
        } else if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && !CheckCollisionPointRec(GetMousePosition(), del)) {
            if (!job_running() || current) open_chat(ch);
            else show_toast("Aspetta la risposta del Demiurgo prima di cambiare chat");
        }
        y += row_h;
    }
    ui::scroll_end(area, c.history_scroll, c.history_h);
}

// ---------------------------------------------------------------- la finestra

void draw_panel(double now) {
    ChatState& c = cs();
    Rectangle p = panel_rect();
    DrawRectangleRec(p, col::bg);
    DrawRectangle(int(p.x), 0, 2, int(p.height), col::line);
    float x = p.x + 16, w = p.width - 32;
    ui::text("Il Demiurgo", x, 16, 24, col::gold, true);
    if (icon_button({p.x + p.width - 48, 14, 32, 32}, false, col::dim)) c.open = false;
    // Il modello: un clic passa all'altro
    bool opus = c.current.model == ai::kChatModelOpus;
    Rectangle model{p.x + p.width - 48 - 10 - 120, 12, 120, 36};
    if (btn(model, ai::chat_model_label(c.current.model), true, opus ? col::purple : col::blue, 15)) {
        c.current.model = ai::chat_other_model(c.current.model);
        if (!c.current.messages.empty()) ai::save_chat(app->save_dir, c.current), c.chats_loaded = false;
    }
    if (ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), model))
        ui::tooltip(opus ? "Opus 5.5: più forte, più lento. Clic per Sonnet 5.5" : "Sonnet 5.5: veloce. Clic per Opus 5.5", model.x - 120, model.y + 40);
    float ry = 60;
    if (btn({x, ry, 130, 36}, "NUOVA CHAT", !job_running(), col::panel_hi, 15)) start_new_chat(now);
    if (btn({x + 140, ry, 110, 36}, c.history ? "INDIETRO" : "STORICO", true, col::panel_hi, 15)) {
        c.history = !c.history;
        c.chats_loaded = false;
        c.confirm.clear();
    }
    if (!app->claude_version.empty()) ui::text_right("Claude Code " + app->claude_version, x + w, ry + 12, 12, col::dim);
    else ui::text_right("Claude Code non trovato", x + w, ry + 12, 12, col::red);
    DrawLine(int(p.x), 108, int(p.x + p.width), 108, col::line);
    float top = 120;
    if (c.history) {
        draw_history({x, top, w, p.y + p.height - top - 14}, now);
        return;
    }
    float conv_bottom = draw_composer(p, now);
    draw_conversation({x, top, w, std::max(40.f, conv_bottom - top)}, now);
}

void draw_tab() {
    Rectangle t = tab_rect();
    bool hover = ui::input_enabled() && CheckCollisionPointRec(GetMousePosition(), t);
    DrawRectangleRounded({t.x, t.y, t.width + 8, t.height}, 0.3f, 6, hover ? col::gold : col::panel_hi);
    DrawRectangleRoundedLinesEx({t.x, t.y, t.width + 8, t.height}, 0.3f, 6, 1.5f, cs().open ? col::gold : col::line);
    Color ink = hover ? col::ink : col::text;
    // La scritta in verticale, una lettera per riga
    const char* label = cs().open ? ">" : "CHAT";
    std::string s = label;
    float lh = 18, y = t.y + t.height / 2 - lh * float(s.size()) / 2;
    for (char ch : s) ui::text_center(std::string(1, ch), t.x + t.width / 2, y, 16, ink, true), y += lh;
    if (hover) ui::set_cursor(MOUSE_CURSOR_POINTING_HAND);
    if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        PlaySound(app->snd.click);
        cs().open = !cs().open;
    }
}

// ---------------------------------------------------------------- il riquadro da catturare

Rectangle normalized(Vector2 a, Vector2 b) {
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::fabs(a.x - b.x), std::fabs(a.y - b.y)};
}

void dim_outside(Rectangle r) {
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    Color d = Fade(BLACK, 0.45f);
    DrawRectangle(0, 0, int(W), int(r.y), d);
    DrawRectangle(0, int(r.y + r.height), int(W), int(H - r.y - r.height) + 1, d);
    DrawRectangle(0, int(r.y), int(r.x), int(r.height) + 1, d);
    DrawRectangle(int(r.x + r.width), int(r.y), int(W - r.x - r.width) + 1, int(r.height) + 1, d);
}

// Le otto prese: 1 alto-sinistra, 2 alto, 3 alto-destra, 4 destra, 5 basso-destra, 6 basso, 7 basso-sinistra, 8 sinistra
Rectangle handle_rect(Rectangle r, int i) {
    float cx[9] = {0, r.x, r.x + r.width / 2, r.x + r.width, r.x + r.width, r.x + r.width, r.x + r.width / 2, r.x, r.x};
    float cy[9] = {0, r.y, r.y, r.y, r.y + r.height / 2, r.y + r.height, r.y + r.height, r.y + r.height, r.y + r.height / 2};
    return {cx[i] - kHandle / 2, cy[i] - kHandle / 2, kHandle, kHandle};
}

int handle_at(Rectangle r, Vector2 m) {
    for (int i = 1; i <= 8; ++i) {
        Rectangle h = handle_rect(r, i);
        if (CheckCollisionPointRec(m, {h.x - 4, h.y - 4, h.width + 8, h.height + 8})) return i;
    }
    return CheckCollisionPointRec(m, r) ? 0 : -1;
}

Rectangle resized(Rectangle from, int mode, Vector2 d) {
    float l = from.x, t = from.y, r = from.x + from.width, b = from.y + from.height;
    if (mode == 0) l += d.x, r += d.x, t += d.y, b += d.y;
    if (mode == 1 || mode == 7 || mode == 8) l = std::min(l + d.x, r - kMinBox);
    if (mode == 3 || mode == 4 || mode == 5) r = std::max(r + d.x, l + kMinBox);
    if (mode == 1 || mode == 2 || mode == 3) t = std::min(t + d.y, b - kMinBox);
    if (mode == 5 || mode == 6 || mode == 7) b = std::max(b + d.y, t + kMinBox);
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    if (mode == 0) { // spostando non si esce dallo schermo
        float w = r - l, h = b - t;
        l = std::clamp(l, 0.f, std::max(0.f, W - w)), t = std::clamp(t, 0.f, std::max(0.f, H - h));
        r = l + w, b = t + h;
    } else {
        l = std::clamp(l, 0.f, W), r = std::clamp(r, 0.f, W), t = std::clamp(t, 0.f, H), b = std::clamp(b, 0.f, H);
    }
    return {l, t, r - l, b - t};
}

void draw_capture_selecting() {
    ChatState& c = cs();
    Vector2 m = GetMousePosition();
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    ui::set_cursor(MOUSE_CURSOR_CROSSHAIR);
    if (c.drag_mode == -1 && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) c.drag_start = m, c.drag_mode = 0;
    if (c.drag_mode == 0) {
        Rectangle r = normalized(c.drag_start, m);
        dim_outside(r);
        DrawRectangleLinesEx(r, 2, col::gold);
        ui::text(std::to_string(int(r.width)) + " × " + std::to_string(int(r.height)), r.x + 4, r.y + r.height + 6, 13, col::gold);
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
            c.drag_mode = -1;
            if (r.width >= kMinBox && r.height >= kMinBox) c.capture = ChatCapture::Placed, c.capture_rect = r;
        }
    } else {
        DrawRectangle(0, 0, int(W), int(H), Fade(BLACK, 0.45f));
        DrawLine(int(m.x), 0, int(m.x), int(H), Fade(col::gold, 0.6f));
        DrawLine(0, int(m.y), int(W), int(m.y), Fade(col::gold, 0.6f));
    }
    ui::text_center("Trascina il riquadro · Esc annulla", W / 2, 16, 18, col::text, true);
    if (IsKeyPressed(KEY_ESCAPE)) c.capture = ChatCapture::None, c.drag_mode = -1, c.open = true;
}

void draw_capture_placed() {
    ChatState& c = cs();
    Vector2 m = GetMousePosition();
    Rectangle& r = c.capture_rect;
    dim_outside(r);
    DrawRectangleLinesEx(r, 2, col::gold);
    for (int i = 1; i <= 8; ++i) {
        Rectangle h = handle_rect(r, i);
        DrawRectangleRec(h, col::gold);
        DrawRectangleLinesEx(h, 1, col::ink);
    }
    // I tasti all'angolo in alto a destra: sopra il riquadro, o dentro se non c'è spazio
    float by = r.y >= 40 ? r.y - 38 : r.y + 6;
    float bx = r.x + r.width - 32;
    if (bx < 40) bx = r.x + 6;
    Rectangle ok_b{bx, by, 32, 32}, no_b{bx - 38, by, 32, 32};
    bool on_buttons = CheckCollisionPointRec(m, ok_b) || CheckCollisionPointRec(m, no_b);
    if (icon_button(ok_b, true, col::green) || (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER))) {
        c.grab_pending = true;
        c.drag_mode = -1;
        return;
    }
    if (icon_button(no_b, false, col::red) || IsKeyPressed(KEY_ESCAPE)) {
        c.capture = ChatCapture::None;
        c.drag_mode = -1;
        c.open = true;
        return;
    }
    // Spostare e ridimensionare
    int over = c.drag_mode >= 0 ? c.drag_mode : (on_buttons ? -1 : handle_at(r, m));
    if (over == 0) ui::set_cursor(MOUSE_CURSOR_RESIZE_ALL);
    else if (over == 2 || over == 6) ui::set_cursor(MOUSE_CURSOR_RESIZE_NS);
    else if (over == 4 || over == 8) ui::set_cursor(MOUSE_CURSOR_RESIZE_EW);
    else if (over == 1 || over == 5) ui::set_cursor(MOUSE_CURSOR_RESIZE_NWSE);
    else if (over == 3 || over == 7) ui::set_cursor(MOUSE_CURSOR_RESIZE_NESW);
    if (c.drag_mode == -1 && over >= 0 && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) c.drag_mode = over, c.drag_start = m, c.drag_from = r;
    if (c.drag_mode >= 0) {
        r = resized(c.drag_from, c.drag_mode, {m.x - c.drag_start.x, m.y - c.drag_start.y});
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) c.drag_mode = -1;
    }
    ui::text(std::to_string(int(r.width)) + " × " + std::to_string(int(r.height)), r.x + 4, r.y + r.height + 6, 13, col::gold);
    ui::text_center("Invio allega · Esc annulla",
                    float(GetScreenWidth()) / 2, r.y > 60 ? 16.f : float(GetScreenHeight()) - 34, 17, col::text, true);
}

} // namespace

// ---------------------------------------------------------------- le funzioni per app.cpp

bool chat_blocks_app() {
    const ChatState& c = cs();
    if (c.capture != ChatCapture::None || c.grab_pending || !c.viewing.empty()) return true;
    Vector2 m = GetMousePosition();
    if (CheckCollisionPointRec(m, tab_rect())) return true;
    return c.open && CheckCollisionPointRec(m, panel_rect());
}

void chat_grab_if_pending() {
    ChatState& c = cs();
    if (!c.grab_pending) return;
    c.grab_pending = false;
    c.capture = ChatCapture::None;
    c.open = true;
    Image img = LoadImageFromScreen();
    if (img.data) {
        // Su schermi ad alta densità l'immagine è più grande della finestra: il riquadro si scala
        float sx = float(img.width) / float(GetScreenWidth()), sy = float(img.height) / float(GetScreenHeight());
        Rectangle crop{std::floor(c.capture_rect.x * sx), std::floor(c.capture_rect.y * sy), std::ceil(c.capture_rect.width * sx),
                       std::ceil(c.capture_rect.height * sy)};
        crop.width = std::min(crop.width, float(img.width) - crop.x);
        crop.height = std::min(crop.height, float(img.height) - crop.y);
        ImageCrop(&img, crop);
        if (c.current.id.empty()) c.current = ai::new_chat(now_s());
        std::string path = ai::chat_image_path(app->save_dir, c.current.id);
        forget_thumb(path);
        if (ExportImage(img, path.c_str())) {
            c.attachments.push_back(path);
            if (g_demo_view) c.viewing = path, g_demo_view = false;
            show_toast("Riquadro allegato", 3);
        } else show_toast("Non sono riuscito a salvare lo screenshot");
        UnloadImage(img);
    } else show_toast("Non sono riuscito a leggere lo schermo");
}

float app_width() { return float(GetScreenWidth()) - app_width_reserved(); }

// Lo screenshot in grande, sopra tutto: un clic (fuori dal tasto) o Esc lo chiude
void draw_viewer() {
    ChatState& c = cs();
    float W = float(GetScreenWidth()), H = float(GetScreenHeight());
    DrawRectangle(0, 0, int(W), int(H), Fade(BLACK, 0.82f));
    const Texture2D* t = thumb(c.viewing);
    if (t) {
        float k = std::min({(W - 80) / float(t->width), (H - 120) / float(t->height), 2.f});
        float tw = float(t->width) * k, th = float(t->height) * k;
        Rectangle r{(W - tw) / 2, (H - th) / 2 + 10, tw, th};
        DrawTexturePro(*t, {0, 0, float(t->width), float(t->height)}, r, {0, 0}, 0, WHITE);
        DrawRectangleLinesEx(r, 1, col::line);
    } else {
        ui::text_center("Immagine mancante", W / 2, H / 2 - 10, 20, col::dim);
    }
    ui::text_center("clic o Esc per chiudere", W / 2, 22, 15, col::dim);
    bool close = icon_button({W - 52, 16, 36, 36}, false, col::red);
    if (close || IsKeyPressed(KEY_ESCAPE) || IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) c.viewing.clear();
}

void draw_chat(double now) {
    ChatState& c = cs();
    if (!c.viewing.empty()) { // lo screenshot aperto in grande: sopra tutto, il resto aspetta
        draw_viewer();
        return;
    }
    poll_job(now);
    if (g_demo_grab_at && now > g_demo_grab_at) c.grab_pending = true, g_demo_grab_at = 0;
    if (c.capture == ChatCapture::Selecting) {
        draw_capture_selecting();
        return;
    }
    if (c.capture == ChatCapture::Placed) {
        draw_capture_placed();
        return;
    }
    if (c.open) draw_panel(now);
    draw_tab();
}

void chat_shutdown() {
    ChatState& c = cs();
    cancel_job();
    if (c.job.valid()) c.job.wait(); // il processo è già stato fermato da proc::request_quit
    for (auto& [p, t] : g_thumbs)
        if (t.id) UnloadTexture(t);
    g_thumbs.clear();
}

void chat_demo(const std::string& what) {
    ChatState& c = cs();
    double now = now_s();
    c.current = ai::new_chat(now);
    c.current.messages = {
        {"utente", "Non capisco perché la serie $\\sum_{n\\ge 1} \\frac{1}{n^2}$ converge e la serie armonica no.", {}, now - 120},
        {"demiurgo",
         "Confrontale con un integrale: $\\int_1^\\infty \\frac{dx}{x^p}$ converge se e solo se $p > 1$.\n- Per $p = 2$ "
         "l'integrale vale 1, e i termini $\\frac{1}{n^2}$ stanno sotto la curva: la somma è finita.\n- Per $p = 1$ "
         "l'integrale è $\\ln x$, che cresce senza limite: la serie armonica lo segue.\nProva a disegnare i rettangoli "
         "sotto $1/x$ e sopra $1/x^2$: si vede subito.",
         {}, now - 100},
        {"utente", "E la serie $\\sum \\frac{1}{n \\ln n}$?", {}, now - 30},
        {"demiurgo", "Stesso confronto: che primitiva ha $\\frac{1}{x \\ln x}$? Prova a derivare $\\ln(\\ln x)$.", {}, now - 10, true}, // un indizio
    };
    c.current.title = ai::chat_title(c.current);
    c.open = true;
    if (what == "chatempty") c.current = ai::new_chat(now); // una chat vuota: il campo al centro
    if (what == "chathistory") {
        c.history = true;
        c.chats_loaded = true;
        ai::Chat a = ai::new_chat(now - 86400), b = ai::new_chat(now - 3 * 86400);
        a.messages = {{"utente", "Quali esercizi mi conviene rifare prima del boss?", {}, now - 86400}, {"demiurgo", "I tre a vite del piano 2.", {}, now - 86300}};
        a.title = ai::chat_title(a);
        b.messages = {{"utente", "Spiegami il teorema di Lagrange con un esempio", {}, now - 3 * 86400}};
        b.title = ai::chat_title(b);
        b.model = ai::kChatModelOpus;
        c.chats = {c.current, a, b};
    } else if (what == "chatcapture" || what == "chatgrab" || what == "chatview") {
        // chatgrab: il riquadro viene ritagliato e allegato al primo frame, come dopo la spunta
        float W = float(GetScreenWidth()), H = float(GetScreenHeight());
        c.capture = ChatCapture::Placed;
        c.capture_rect = {W * 0.12f, H * 0.22f, W * 0.42f, H * 0.4f};
        if (what != "chatcapture") g_demo_grab_at = now + 1;
        g_demo_view = what == "chatview";
    } else {
        c.composer.text = "E se il logaritmo è al quadrato?";
        if (what == "chatsend") send(now); // la domanda parte subito (con un `claude` finto nei Settings per le prove)
    }
}

} // namespace sapp
