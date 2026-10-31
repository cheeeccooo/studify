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
    {"Lezioni", "Le pagine di teoria lette, in una stanza, in una sessione o con una valutazione superata. Nel platino solo quelle degli argomenti nelle run, nel Dead God tutte.",
     "Fanno salire le barre Teoria e Tutto dei loro argomenti."},
    {"Set essenziale", "Gli esercizi scelti dal Demiurgo, completati dall'app con almeno uno per tipo e uno per capacità, che sono giusti l'ultima volta che li si è fatti.",
     "Fanno salire la barra Esercizi del loro argomento e il platino."},
    {"Capacità allenate", "Nei world senza set essenziale: le capacità con almeno un esercizio giusto; senza esercizi, basta aver letto tutta la teoria.",
     "Prendono il posto del set essenziale nel platino."},
    {"Diamanti", "Gli argomenti con la barra Tutto al 100%: teoria letta e set essenziale giusto. La stella è teoria o esercizi al 100%.",
     "Tutti i diamanti sono il platino, tranne la sfida al Demiurgo."},
    {"Dead God", "(tutte le pagine + tutti gli esercizi e quesiti del materiale giusti + sfida vinta) / (tutti + 1). Gli esercizi scritti dall'AI non contano.",
     "Il traguardo finale: anche i non essenziali e gli argomenti tolti dalle run."},
    {"Esercizi e prove d'esame", "Gli esercizi e i quesiti d'esame originali del materiale, giusti l'ultima volta.", "Contano solo per il Dead God, se non sono nel set essenziale."},
    {"Quanto manca", "Teoria non letta × velocità di lettura dell'argomento + set essenziale non giusto × velocità sugli esercizi × tentativi attesi + la sua autocorrezione + la durata della prova finale.",
     "È il tempo al platino; diviso i giorni all'esame dà il ritmo necessario."},
    {"Piani che mancano", "(teoria + esercizi che mancano) / 170 minuti, i minuti di stanza di un piano; con l'autocorrezione un piano dura di più.", "Dice quante run servono, circa."},
    {"Tentativi attesi", "1 / padronanza media delle capacità dell'esercizio, tra 0,35 e 1 (da 1 a quasi 3 tentativi). Senza dati, la padronanza media di tutte.",
     "Moltiplica il tempo degli esercizi che mancano."},
    {"Padronanza", "Per ogni capacità parte da 0,5; a ogni esito: valore + 0,4 × (esito - valore), con esito 1 se giusto e 0 se sbagliato.",
     "Sceglie gli esercizi delle stanze (prima le capacità deboli), decide i ripassi e i tentativi attesi."},
    {"Velocità di lettura", "Media geometrica di reale / stimato delle stanze e sessioni di teoria; ogni stanza pesa il 75% della successiva, quelle sotto i 20 minuti meno, e per quanto conta: CONTA 1, POCO 0,15, NO 0.",
     "Moltiplica le stime della teoria: lunghezza delle stanze, tempo al platino, minuti a pagina."},
    {"Fattore di un argomento", "Quanto ci si mette su un argomento rispetto alla velocità di lettura, dalle sole stanze che l'hanno letto; con poche stanze resta vicino a 1.",
     "Corregge la velocità di lettura su quell'argomento."},
    {"Velocità sugli esercizi", "Parte da 1; ogni stanza di esercizi la sposta verso reale / stimato del 60% nelle prime 3 stanze e poi del 30%, per quanto conta la stanza.",
     "Quanti esercizi entrano in una stanza, minuti a esercizio, tempo al platino."},
    {"Velocità di autocorrezione", "Parte da 0,5; ogni autocorrezione la sposta verso tempo usato / tempo concesso, come la velocità sugli esercizi.",
     "Il tempo di autocorrezione che conta come studio e la sua parte del tempo al platino."},
    {"Quanto conta una stanza", "CONTA, POCO (15%) o NO: si sceglie nella stanza, nel riepilogo, nei Rates e nello Storico. I ripassi partono da NO.",
     "Quanto quella stanza sposta le velocità; il tempo studiato conta sempre."},
    {"Tempo studiato", "La somma, dal registro, di stanze, autocorrezioni, sessioni di studio, Test del Padrone, valutazioni e stanze interrotte da una morte.",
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

// Quando ci si arriva al ritmo di adesso e quanto studiare per arrivarci prima dell'esame
float draw_eta_details(const World& w, double now, float x, float y, float cw) {
    StudyRate rate = world_study_rate(app->log_path, w.dir, now);
    PlatinumEta eta = platinum_eta(w, app->progress, rate);
    ui::text("QUANTO MANCA", x, y, 20, col::purple, true);
    if (eta.minutes <= 0) {
        ui::text_right("niente", x + cw, y, 20, col::green, true);
        return y + 40;
    }
    ui::text_right("~" + ui::fmt_duration(eta.minutes), x + cw, y - 2, 24, col::purple, true);
    y += 34;
    ui::text("teoria " + ui::fmt_duration(eta.theory) + "  ·  esercizi " + ui::fmt_duration(eta.exercises) + "  ·  autocorrezione " +
                 ui::fmt_duration(eta.correction) + "  ·  prova " + ui::fmt_duration(eta.boss),
             x, y, 16, col::dim);
    y += 28;
    int left = days_until_date(w.exam.date, now);
    std::string when = "Studia qualche giorno e si vedrà quando ci arrivi al tuo ritmo.";
    Color wc = col::dim;
    if (eta.days >= 0) {
        int days = int(std::ceil(eta.days));
        std::time_t t = std::time_t(now + days * 86400.0);
        char date[16];
        std::strftime(date, sizeof date, "%d/%m", std::localtime(&t));
        when = "Al tuo ritmo (" + ui::fmt_duration(eta.rate.per_day) + " al giorno) " +
               (days <= 1 ? std::string("ci arrivi entro domani") : "ci arrivi in ~" + std::to_string(days) + " giorni, il " + date);
        wc = col::text;
        if (left > 0) {
            when += days <= left ? ", prima dell'esame" : ", " + std::to_string(days - left) + " giorni dopo l'esame";
            wc = days <= left ? col::green : col::red;
        }
        when += ".";
    }
    y += ui::text_wrapped(when, x, y, cw, 17, wc) + 8;
    std::string floors = eta.floors >= 0.5 ? "Mancano circa " + fmt_floors(eta.floors) + (eta.floors < 1.5 ? " piano" : " piani") + " (un piano è ~" +
                                                 ui::fmt_duration(eta.floor_minutes) + " con l'autocorrezione)"
                                           : "Manca meno di un piano";
    std::string advice = ".";
    if (left > 0) {
        double per_day = eta.minutes / left, floors_day = eta.floor_minutes > 0 ? per_day / eta.floor_minutes : 0;
        advice = ". Per arrivarci prima dell'esame: ~" + ui::fmt_duration(per_day) + " al giorno, circa " + fmt_floors(floors_day) + (floors_day < 1.05 ? " piano" : " piani") + " al giorno.";
    } else if (eta.days >= 0 && eta.floor_minutes > 0) {
        double floors_day = eta.rate.per_day / eta.floor_minutes;
        advice = ". Al tuo ritmo fai circa " + fmt_floors(floors_day) + (floors_day < 1.05 ? " piano" : " piani") + " al giorno.";
    }
    y += ui::text_wrapped(floors + advice, x, y, cw, 17, col::text) + 8;
    if (!eta.calibrated) y += ui::text_wrapped("Stima ancora grezza: la tua velocità si misura nelle prime stanze.", x, y, cw, 15, col::orange) + 4;
    return y + 16;
}

} // namespace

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
    int next = next_theory_page(w, app->progress), total = int(w.pages.size());
    if (next < total) {
        const Page& pg = w.pages[size_t(next)];
        std::string where = pg.source.rfind("cartaceo:", 0) == 0 ? "«" + pg.source.substr(9) + "» (sul libro)" : std::filesystem::path(pg.source).stem().string();
        ui::text(ui::ellipsize("Prossima pagina: p. " + std::to_string(pg.page) + " di " + where, cw, 16), x, y, 16, col::dim);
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
