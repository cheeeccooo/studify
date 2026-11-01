// Le statistiche di un world: platino e Dead God con le loro voci, quanto manca e cosa serve per arrivarci, le velocità,
// e il glossario: per ogni numero il nome, come si calcola e cosa cambia.
#include <cmath>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <tuple>

#include "ui/app_state.hpp"

namespace sapp {

namespace {

struct GlossaryEntry {
    const char* name;
    const char* formula;
    const char* effect;
};

// Una voce per ogni numero di Stats (e dei rates del supermarket)
const GlossaryEntry kGlossary[] = {
    {"Platino", "(pagine lette + esercizi essenziali giusti + sfida vinta) / (pagine + esercizi essenziali + 1), contando solo gli argomenti che escono nelle run.",
     "All'80% si sblocca la sfida al Demiurgo; vincerla dà il platino."},
    {"Lezioni", "Le pagine di teoria lette, in una stanza o in una sessione. Nel platino solo quelle degli argomenti nelle run, nel Dead God tutte.",
     "Fanno salire le barre Teoria e Tutto dei loro argomenti."},
    {"Set essenziale", "Gli esercizi scelti dal Demiurgo, completati dall'app con almeno uno per tipo e uno per capacità, fatti giusti almeno una volta: sbagliarli dopo non toglie niente.",
     "Fanno salire la barra Esercizi del loro argomento e il platino."},
    {"Capacità allenate", "Nei world senza set essenziale: le capacità con almeno un esercizio giusto; senza esercizi, basta aver letto tutta la teoria.",
     "Prendono il posto del set essenziale nel platino."},
    {"Distrazione", "I pallini scelti alla fine di ogni stanza: ogni mezzo pallino è il 9% del tempo. La media è pesata sui minuti degli ultimi 5 giorni.",
     "Le velocità sono al netto della distrazione. Ogni previsione mostra il tempo effettivo e quello mantenendo la media. A 0 pallini +20% di score, a mezzo +10%; nessuna penalità."},
    {"Lettura esercizi", "Con lo switch sulla mappa le stanze di esercizi si leggono con la soluzione, e i boss sono di teoria. La stima è un quarto dei minuti dell'esercizio per la velocità di lettura esercizi: reale / stimato, come le altre.",
     "Non cambia lo stato degli esercizi, né barre o platino; il tempo conta come studio. Non tocca le altre velocità."},
    {"Stelline", "Una per barra al 100% (teoria o esercizi), due con Tutto al 100%; la terza, passate 24 ore dalla seconda, completando un ripasso di teoria (RIPASSATA su ogni pagina) e superando un ripasso di esercizi.",
     "Con tre stelline si sblocca Sfida il Padrone. Al supermarket 3 stelline valgono un token."},
    {"Diamanti", "Gli argomenti in cui si è superato il Test del Padrone da Sfida il Padrone, con tre stelline. Superarlo da Completa ora dà la corona.",
     "Il diamante prende il posto delle stelline e della corona. Al supermarket 3 diamanti valgono un megatoken."},
    {"Dead God", "(tutte le pagine + tutti gli esercizi e quesiti del materiale giusti + sfida vinta) / (tutti + 1). Gli esercizi scritti dall'AI non contano.",
     "Il traguardo finale: anche i non essenziali e gli argomenti tolti dalle run."},
    {"Esercizi e prove d'esame", "Gli esercizi e i quesiti d'esame originali del materiale, fatti giusti almeno una volta.", "Contano solo per il Dead God, se non sono nel set essenziale."},
    {"Quanto manca (al platino)", "Teoria non letta × velocità di lettura dell'argomento + set essenziale non giusto × velocità sugli esercizi × tentativi attesi + la sua autocorrezione + la durata della prova finale.",
     "Diviso i giorni all'esame dà il ritmo necessario; al tuo studio al giorno dice quando ci arrivi."},
    {"Piani che mancano", "(teoria + esercizi che mancano) / 170 minuti, i minuti di stanza di un piano; con l'autocorrezione un piano dura di più.", "Dice quante run servono, circa."},
    {"Tentativi attesi", "1 / padronanza media delle capacità dell'esercizio, tra 0,35 e 1 (da 1 a quasi 3 tentativi). Senza dati, la padronanza media di tutte.",
     "Moltiplica il tempo degli esercizi che mancano."},
    {"Padronanza", "Per ogni capacità parte da 0,5; a ogni esito: valore + 0,4 × (esito - valore), con esito 1 se giusto e 0 se sbagliato.",
     "Sceglie gli esercizi delle stanze (prima le capacità deboli), decide i ripassi e i tentativi attesi."},
    {"Velocità di lettura", "Media geometrica di reale / stimato delle stanze e sessioni di teoria; ogni stanza pesa il 75% della successiva, quelle sotto i 20 minuti meno, e per quanto conta: CONTA 1, POCO 0,15, NO 0.",
     "Moltiplica le stime della teoria: lunghezza delle stanze, quanto manca, minuti a pagina."},
    {"Fattore di un argomento", "Quanto ci si mette su un argomento rispetto alla velocità di lettura, dalle sole stanze che l'hanno letto; con poche stanze resta vicino a 1.",
     "Corregge la velocità di lettura su quell'argomento."},
    {"Velocità sugli esercizi", "Parte da 1; ogni stanza di esercizi la sposta verso reale / stimato del 60% nelle prime 3 stanze e poi del 30%, per quanto conta la stanza.",
     "Quanti esercizi entrano in una stanza, minuti a esercizio, quanto manca."},
    {"Velocità di autocorrezione", "Parte da 0,5; ogni autocorrezione la sposta verso tempo usato / tempo concesso, come la velocità sugli esercizi.",
     "Il tempo di autocorrezione che conta come studio e la sua parte di quanto manca."},
    {"Quanto conta una stanza", "CONTA, POCO (15%) o NO: si sceglie nella stanza, nel riepilogo, nei Rates e nello Storico. I ripassi partono da NO.",
     "Quanto quella stanza sposta le velocità; il tempo studiato conta sempre."},
    {"Tempo studiato", "La somma, dal registro, di stanze, autocorrezioni, sessioni di studio, Test del Padrone e stanze interrotte da una morte.",
     "Il riquadro Progressi del world."},
    {"Studio al giorno", "I minuti di studio sul world negli ultimi 5 giorni, ognuno pesato da 5 (adesso) a 0 (5 giorni fa), divisi 12,5 (meno, se si è iniziato da poco).",
     "Il ritardo e la data a cui si arriva al platino."},
    {"Ritmo necessario", "Quanto manca al platino / giorni all'esame.", "Il ritardo, il programma e il peso sull'inflazione."},
    {"Ritardo", "(ritmo necessario / studio al giorno)^0,7; lo studio conta almeno 20 minuti. Sopra 1 si è indietro.", "Il tasso di cambio e le coins delle run (fino a ×1,5)."},
    {"Peso sull'inflazione", "Il ritmo necessario del world / quello di tutti i world con una data d'esame.", "Quanto il suo ritardo pesa sul ritardo di tutti i world."},
    {"Ritardo di tutti i world", "La media dei ritardi dei world, pesata sul loro peso.", "Il tasso di cambio."},
    {"Programma", "Ritmo necessario di tutti i world / (ore da sveglio - ritmo necessario), con almeno un'ora libera.", "Il tasso di cambio: con più da studiare lo svago costa di più."},
    {"Tasso di cambio", "Programma × ritardo di tutti i world, tra 0,5 e 10 (1 senza date d'esame). Si può fissare a mano nei Settings.",
     "Il prezzo dello svago nel supermarket: minuti di studio per un minuto di svago."},
};

// Il glossario, al posto delle velocità
void draw_glossary(Rectangle r) {
    ui::panel(r);
    static float content_h = 0;
    Rectangle area{r.x + 12, r.y + 10, r.width - 24, r.height - 20};
    ui::scroll_begin(area, app->detail_scroll[2], content_h);
    float x = r.x + 24, y = r.y + 20 - app->detail_scroll[2], y0 = y, w = r.width - 58;
    for (const auto& g : kGlossary) {
        ui::text(g.name, x, y, 19, col::gold, true);
        y += 28;
        y += ui::text_wrapped(g.formula, x, y, w, 16, col::text) + 4;
        y += ui::text_wrapped(g.effect, x, y, w, 15, col::dim) + 18;
    }
    content_h = y - y0 + 10;
    ui::scroll_end(area, app->detail_scroll[2], content_h);
}

// "2,3"
std::string fmt_floors(double f) { return f < 9.95 ? ui::fmt_num(std::round(f * 10) / 10, 1) : std::to_string(int(std::lround(f))); }

// Il traguardo: nome, percentuale, barra e una riga per voce
float draw_goal(const char* name, double progress, bool done, Color c, std::initializer_list<std::tuple<const char*, int, int>> lines, float x, float y, float w) {
    ui::text(name, x, y + 2, 20, c, true);
    ui::text_right(done ? "ottenuto" : ui::fmt_num(progress * 100, 1) + "%", x + w, y, 22, done ? col::green : c, true);
    y += 32;
    ui::progress_bar({x, y, w, 13}, float(progress), done ? col::green : c);
    y += 24;
    for (const auto& [label, d, t] : lines) {
        if (t == 0) continue;
        float f = float(d) / float(t);
        ui::text(label, x + 4, y, 16, col::dim);
        ui::progress_bar({x + 190, y + 5, w - 310, 8}, f, f >= 1 ? col::green : c);
        ui::text_right(std::to_string(d) + " / " + std::to_string(t), x + w, y, 16, col::dim);
        y += 24;
    }
    return y + 14;
}

// Quanto manca: la barra con le parti, poi quando ci si arriva, cosa serve per l'esame e quanti piani
float draw_eta_details(const World& w, double now, float x, float y, float cw) {
    StudyRate rate = world_study_rate(app->log_path, w.dir, now);
    PlatinumEta eta = platinum_eta(w, app->progress, rate, now);
    ui::text("QUANTO MANCA", x, y + 2, 20, col::purple, true);
    if (eta.minutes <= 0) {
        ui::text_right("niente", x + cw, y, 22, col::green, true);
        return y + 44;
    }
    std::string big = "~" + ui::fmt_duration(eta.minutes), diluted = with_distraction(eta.diluted, now);
    ui::text_right(big, x + cw, y, 22, col::purple, true);
    if (!diluted.empty()) ui::text_right(diluted, x + cw - ui::measure(big, 22, true).x - 12, y + 5, 15, col::dim);
    y += 32;
    struct Part { const char* name; double minutes; Color color; };
    const Part parts[] = {{"teoria", eta.theory, col::purple}, {"esercizi", eta.exercises, col::blue}, {"autocorrezione", eta.correction, Color{90, 160, 230, 255}}, {"prova", eta.boss, col::gold}};
    float bx = x;
    DrawRectangleRounded({x, y, cw, 13}, 0.5f, 6, col::panel_hi);
    for (const auto& p : parts) {
        float pw = cw * float(p.minutes / eta.minutes);
        if (pw > 0.5f) DrawRectangleRec({bx, y, pw, 13}, p.color);
        bx += pw;
    }
    y += 22;
    float lx = x;
    for (const auto& p : parts) {
        if (p.minutes <= 0) continue;
        std::string t = p.name + std::string(" ") + ui::fmt_duration(p.minutes);
        float tw = 18 + ui::measure(t, 15).x + 22;
        if (lx + tw > x + cw) lx = x, y += 24;
        DrawRectangleRounded({lx, y + 3, 11, 11}, 0.3f, 4, p.color);
        ui::text(t, lx + 17, y, 15, col::dim);
        lx += tw;
    }
    y += 34;
    auto row = [&](const std::string& k, const std::string& v, Color c) {
        ui::text(k, x + 4, y, 16, col::dim);
        ui::text_right(v, x + cw, y, 16, c, true);
        y += 26;
    };
    int left = days_until_date(w.exam.date, now);
    if (eta.days >= 0) {
        int days = int(std::ceil(eta.days));
        std::time_t t = std::time_t(now + days * 86400.0);
        char date[16];
        std::strftime(date, sizeof date, "%d/%m", std::localtime(&t));
        std::string v = "tra " + std::to_string(days) + (days == 1 ? " giorno, il " : " giorni, il ") + date;
        if (left > 0) v += days <= left ? ", prima dell'esame" : ", " + std::to_string(days - left) + " giorni dopo l'esame";
        row("Al tuo ritmo (" + ui::fmt_duration(eta.rate.per_day) + " al giorno)", v, left > 0 ? (days <= left ? col::green : col::red) : col::text);
    } else {
        row("Al tuo ritmo", "studia qualche giorno per saperlo", col::dim);
    }
    if (left > 0) {
        double per_day = eta.minutes / left, floors_day = eta.floor_minutes > 0 ? per_day / eta.floor_minutes : 0;
        row("Per arrivarci prima dell'esame", "~" + ui::fmt_duration(per_day) + " al giorno, " + fmt_floors(floors_day) + (floors_day < 1.05 ? " piano" : " piani"), col::text);
        if (eta.diluted > eta.minutes + 0.5) row("Mantenendo la distrazione media", "~" + ui::fmt_duration(eta.diluted / left) + " al giorno", col::dim);
    }
    row("Piani che mancano", eta.floors >= 0.5 ? "~" + fmt_floors(eta.floors) + " da " + ui::fmt_duration(eta.floor_minutes) : "meno di uno", col::text);
    if (!eta.calibrated) y += ui::text_wrapped("Stima ancora grezza: la tua velocità si misura nelle prime stanze.", x, y, cw, 15, col::orange) + 4;
    return y + 16;
}

// Il tempo nel world: quanto se n'è passato, quanto è studio e quanto è andato in distrazioni, stanza per stanza
float draw_time_split(const World& w, double now, float x, float y, float cw) {
    double total = world_studied_seconds(app->log_path, w.dir), lost = std::min(total, world_distracted_seconds(app->progress));
    ui::text("TEMPO NEL WORLD", x, y + 2, 20, col::purple, true);
    ui::text_right(ui::fmt_duration(total / 60), x + cw, y, 22, col::purple, true);
    y += 32;
    float studied_w = total > 0 ? cw * float((total - lost) / total) : 0;
    DrawRectangleRounded({x, y, cw, 13}, 0.5f, 6, col::panel_hi);
    if (studied_w > 0.5f) DrawRectangleRec({x, y, studied_w, 13}, col::green);
    if (cw - studied_w > 0.5f && total > 0) DrawRectangleRec({x + studied_w, y, cw - studied_w, 13}, col::orange);
    y += 22;
    float lx = x;
    auto part = [&](const std::string& t, Color c) {
        DrawRectangleRounded({lx, y + 3, 11, 11}, 0.3f, 4, c);
        ui::text(t, lx + 17, y, 15, col::dim);
        lx += 17 + ui::measure(t, 15).x + 22;
    };
    part("studio effettivo " + ui::fmt_duration((total - lost) / 60), col::green);
    part("a distrarsi " + ui::fmt_duration(lost / 60), col::orange);
    y += 28;
    // L'andamento: la media di adesso rispetto a quella di 5 giorni fa
    double average = distraction_average(app->progress, now), before = distraction_average(app->progress, now - kPaceDays * 86400.0);
    std::string trend = average > before + 0.01 ? "  ·  in aumento" : average < before - 0.01 ? "  ·  in calo" : "";
    ui::text("Distrazione media", x + 4, y, 16, col::dim);
    ui::text_right(distraction_dots(average) + trend, x + cw, y, 16, col::text, true);
    return y + 42;
}

} // namespace

std::string with_distraction(double minutes, double now) {
    double dilation = distraction_dilation(app->progress, now);
    return dilation > 1.001 ? "~" + ui::fmt_duration(minutes * dilation) + " con distrazione" : "";
}

std::string distraction_dots(double share) { return ui::fmt_num(share / kDistractionPerHalf / 2, 1) + "/5"; }

std::string next_page_text(const World& w, const WorldProgress& p) {
    int next = next_theory_page(w, p);
    if (next >= int(w.pages.size())) return "";
    const Page& pg = w.pages[size_t(next)];
    std::string where = pg.source.rfind("cartaceo:", 0) == 0 ? "«" + pg.source.substr(9) + "» (sul libro)" : std::filesystem::path(pg.source).stem().string();
    return "Prossima pagina: p. " + std::to_string(pg.page) + " di " + where;
}

void draw_stats(double now) {
    float W = app_width(), H = float(GetScreenHeight());
    if (!app->has_world) {
        go(Screen::Worlds);
        return;
    }
    const World& w = app->world;
    draw_title("STATS", w.name);
    if (btn({W - 200, 36, 160, 50}, "INDIETRO", true, col::panel_hi) || back_pressed()) {
        app->detail_dir = w.dir;
        go(Screen::WorldDetail);
        return;
    }
    float top = 124, ph = H - top - 30;
    Rectangle left{40, top, W * 0.5f - 52, ph};
    ui::panel(left);
    static float content_h = 0;
    Rectangle area{left.x + 12, left.y + 10, left.width - 24, left.height - 20};
    ui::scroll_begin(area, app->detail_scroll[1], content_h);
    float x = left.x + 24, y = left.y + 20 - app->detail_scroll[1], y0 = y, cw = left.width - 56;
    Platinum pl = platinum(w, app->progress);
    y = draw_goal("PLATINO", pl.platinum_progress(), pl.platinum, col::purple,
                  {{"Lezioni", pl.plat_pages_done, pl.plat_pages_total},
                   {pl.core_total ? "Set essenziale" : "Capacità allenate", pl.core_total ? pl.core_done : pl.caps_trained, pl.core_total ? pl.core_total : pl.caps_total},
                   {"Diamanti", pl.diamonds, pl.topics_total}},
                  x, y, cw);
    y = draw_goal("DEAD GOD", pl.total(), pl.dead_god, col::gold,
                  {{"Lezioni", pl.pages_done, pl.pages_total}, {"Esercizi", pl.exercises_done, pl.exercises_total}, {"Prove d'esame", pl.exams_done, pl.exams_total}},
                  x, y, cw);
    y = draw_eta_details(w, now, x, y, cw);
    y = draw_time_split(w, now, x, y, cw);
    if (std::string next = next_page_text(w, app->progress); !next.empty()) {
        ui::text(ui::ellipsize(next, cw, 16), x, y, 16, col::dim);
        y += 26;
    }
    content_h = y - y0 + 26;
    ui::scroll_end(area, app->detail_scroll[1], content_h);
    static bool glossary = std::getenv("STUDIFY_GLOSSARY") != nullptr;
    if (btn({W - 400, 36, 180, 50}, glossary ? "VELOCITÀ" : "GLOSSARIO", true, col::blue, 18)) glossary = !glossary, app->detail_scroll[2] = 0;
    if (glossary) draw_glossary({W * 0.5f + 12, top, W * 0.5f - 52, ph});
    else draw_rates_panel({W * 0.5f + 12, top, W * 0.5f - 52, ph}, w, now, false);
}

} // namespace sapp
