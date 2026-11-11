// Test del Demiurgo che non richiedono Claude: l'ora di reset del limite di utilizzo, il nome della cartella di un
// world, i blocchi della plasmatura, le chat salvate.
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>

#include "ai/agent.hpp"
#include "ai/chat.hpp"
#include "ai/demiurge.hpp"

using st::ai::parse_reset_time;

static double local_time(int year, int mon, int day, int hour, int min) {
    std::tm tm{};
    tm.tm_year = year - 1900;
    tm.tm_mon = mon - 1;
    tm.tm_mday = day;
    tm.tm_hour = hour;
    tm.tm_min = min;
    tm.tm_isdst = -1;
    return double(std::mktime(&tm));
}

void test_ai(int& failures) {
    auto check = [&](bool ok, const char* what) {
        if (!ok) std::printf("FAIL test_ai: %s\n", what), failures++;
    };
    double now = local_time(2026, 10, 14, 17, 30);
    check(parse_reset_time("You've hit your session limit · resets 7pm (Europe/Rome)", now) ==
              local_time(2026, 10, 14, 19, 0) + 60, "stesso giorno");
    check(parse_reset_time("You've hit your session limit · resets 3:15am", now) == local_time(2026, 10, 15, 3, 15) + 60,
          "ora già passata: giorno dopo");
    check(parse_reset_time("Weekly limit reached · resets Oct 20, 7pm (Europe/Rome)", now) ==
              local_time(2026, 10, 20, 19, 0) + 60, "con data");
    check(parse_reset_time("Weekly limit reached · resets Oct 20 at 12am", now) == local_time(2026, 10, 20, 0, 0) + 60,
          "mezzanotte");
    check(std::fabs(parse_reset_time("limit reached", now) - (now + 1800)) < 1, "senza orario: mezz'ora");

    // La cartella del world: minuscole, trattini, niente accenti né simboli
    check(st::ai::slugify("Analisi Vettoriale") == "analisi-vettoriale", "slug semplice");
    check(st::ai::slugify("  Fisica II (2024/25)!! ") == "fisica-ii-2024-25", "slug con simboli");
    check(st::ai::slugify("Geometria è bella") == "geometria-bella", "slug senza accenti");
    check(st::ai::slugify("***") == "world", "slug vuoto");

    // Blocchi della plasmatura: argomenti interi finché ci stanno, quelli lunghi spezzati in parti uguali
    using P = std::pair<std::string, std::string>;
    using U = std::vector<std::vector<int>>;
    std::vector<P> pages = {{"f1", "t1"}, {"f1", "t1"}, {"f1", "t2"}, {"f1", "t2"}, {"f1", "t2"}, {"f1", "t3"}};
    check(st::ai::shape_units(pages, 5) == U{{0, 1, 2, 3, 4}, {5}}, "argomenti interi");
    check(st::ai::shape_units(pages, 4) == U{{0, 1}, {2, 3, 4, 5}}, "un argomento non si divide se ci sta");
    std::vector<P> long_topic(8, P{"f1", "t1"});
    check(st::ai::shape_units(long_topic, 5) == U{{0, 1, 2, 3}, {4, 5, 6, 7}}, "argomento lungo in parti uguali");
    check(st::ai::shape_units({{"f1", "t1"}, {"f2", "t1"}}, 5) == U{{0}, {1}}, "il cambio di file chiude il blocco");
    check(st::ai::shape_units({}, 5).empty(), "niente pagine, niente blocchi");

    // Le chat: salvate una per file, rilette dalla più recente, eliminate con gli allegati
    namespace fs = std::filesystem;
    std::string save = (fs::temp_directory_path() / "studify_test_chat").string();
    fs::remove_all(save);
    check(st::ai::list_chats(save).empty(), "nessuna chat all'inizio");
    st::ai::Chat a = st::ai::new_chat(1700000000), b = st::ai::new_chat(1700003600);
    check(a.model == st::ai::kChatModelSonnet, "il modello di default è Sonnet");
    check(st::ai::chat_other_model(a.model) == st::ai::kChatModelOpus && st::ai::chat_model_label(st::ai::kChatModelOpus) == "Opus 5.5",
          "l'altro modello");
    check(st::ai::chat_title(a) == "Nuova chat", "titolo di una chat vuota");
    a.messages.push_back({"utente", "Perché la serie armonica diverge?\nSeconda riga", {"x.png"}, 1700000001});
    a.messages.push_back({"demiurgo", "Confrontala con $\\int_1^\\infty dx/x$.", {}, 1700000030});
    check(st::ai::chat_title(a) == "Perché la serie armonica diverge?", "il titolo è la prima riga della prima domanda");
    std::string shortened = st::ai::chat_title(a, 10);
    check(shortened.rfind("Perché", 0) == 0 && shortened.size() < 20 && shortened.substr(shortened.size() - 3) == "...", "titolo accorciato");
    b.messages.push_back({"utente", "", {"solo.png"}, 1700003601});
    check(st::ai::chat_title(b) == "Uno screenshot", "titolo di una domanda fatta solo di allegati");
    b.model = st::ai::kChatModelOpus;
    b.session_id = "abc";
    st::ai::save_chat(save, a);
    st::ai::save_chat(save, b);
    std::string img = st::ai::chat_image_path(save, b.id);
    check(img.find("img_1.png") != std::string::npos, "il primo allegato è img_1");
    { std::FILE* f = std::fopen(img.c_str(), "wb"); if (f) std::fclose(f); }
    check(st::ai::chat_image_path(save, b.id).find("img_2.png") != std::string::npos, "il secondo allegato è img_2");
    auto chats = st::ai::list_chats(save);
    check(chats.size() == 2 && chats[0].id == b.id && chats[1].id == a.id, "due chat, la più recente prima");
    check(chats.size() == 2 && chats[0].model == st::ai::kChatModelOpus && chats[0].session_id == "abc", "modello e sessione riletti");
    check(chats.size() == 2 && chats[1].messages.size() == 2 && chats[1].messages[0].images == std::vector<std::string>{"x.png"} &&
              chats[1].messages[1].text == a.messages[1].text,
          "messaggi e allegati riletti");
    check(st::ai::delete_chat(save, b.id) && !fs::exists(st::ai::chat_dir(save, b.id)), "eliminata con la cartella degli allegati");
    check(st::ai::list_chats(save).size() == 1, "ne resta una");
    check(!st::ai::delete_chat(save, "non-c-e"), "eliminare una chat che non c'è fallisce");
    // Il prompt: la prima volta identità e contesto, poi solo la domanda; senza sessione la conversazione finora
    st::ai::ChatContext ctx;
    ctx.root = STUDIFY_ROOT;
    ctx.world_name = "Analisi";
    ctx.world_dir = "/w/analisi";
    ctx.situation = "In una stanza di teoria.";
    std::string first = st::ai::chat_prompt(ctx, st::ai::Chat{}, "Ciao", {"/img/1.png"});
    check(first.find("## La domanda") != std::string::npos && first.find("/img/1.png") != std::string::npos, "prima domanda con allegati");
    st::ai::Chat with_session = a;
    with_session.session_id = "s1";
    std::string next = st::ai::chat_prompt(ctx, with_session, "E poi?", {});
    check(next.find("## Chi sei") == std::string::npos && next.find("[Modalità: guida]") == 0 && next.find("In una stanza di teoria.") != std::string::npos &&
              next.rfind("E poi?") == next.size() - 6,
          "con la sessione solo la domanda, con la modalità e dove si trova lo studente");
    ctx.full = true;
    check(st::ai::chat_prompt(ctx, with_session, "Spiegazione completa", {}).find("[Modalità: spiegazione completa]") == 0, "il tasto cambia la modalità");
    ctx.full = false;
    std::string reply = "Guarda il segno del determinante.\n\n[[HINT]]\n";
    check(st::ai::chat_take_hint(reply) && reply == "Guarda il segno del determinante.", "la riga dell'indizio si toglie");
    check(!st::ai::chat_take_hint(reply), "senza la riga non è un indizio");
    std::string restart = st::ai::chat_prompt(ctx, a, "E poi?", {});
    check(restart.find("La conversazione finora") != std::string::npos && restart.find("**Studente:** Perché") != std::string::npos,
          "senza sessione la conversazione va rimessa nel prompt");
    fs::remove_all(save);
}
