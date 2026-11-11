#pragma once
// La chat con il Demiurgo: le conversazioni salvate in save/chat/ (una per file, con gli screenshot allegati nella
// cartella accanto), i due modelli tra cui si sceglie e la chiamata a Claude Code che porta avanti la conversazione.
// Niente grafica: la finestra è in ui/screens_chat.cpp.
#include <atomic>
#include <string>
#include <vector>

namespace st::ai {

// I modelli della chat: Sonnet 5.5 di default, Opus 5.5 per le domande difficili
inline constexpr const char* kChatModelSonnet = "claude-sonnet-5-5";
inline constexpr const char* kChatModelOpus = "claude-opus-5-5";
std::string chat_model_label(const std::string& model); // "Sonnet 5.5", "Opus 5.5"
std::string chat_other_model(const std::string& model); // l'altro dei due

struct ChatMessage {
    std::string role; // "utente", "demiurgo" o "errore" (una risposta non arrivata: resta nella chat come avviso)
    std::string text;
    std::vector<std::string> images; // gli screenshot allegati (percorsi dei PNG)
    double t = 0;
    bool hint = false; // demiurgo: è un indizio verso una soluzione non data: sotto c'è il tasto Spiegazione completa
};

struct Chat {
    std::string id;    // il nome del file: la data di creazione
    std::string title; // la prima domanda, accorciata (vuoto: "Nuova chat")
    std::string model = kChatModelSonnet;
    std::string session_id; // la sessione di Claude Code che tiene la memoria della conversazione
    double created = 0;
    std::vector<ChatMessage> messages;
};

// La cartella delle chat (save/chat) e quella degli allegati di una chat (save/chat/<id>/)
std::string chat_root(const std::string& save_dir);
std::string chat_dir(const std::string& save_dir, const std::string& chat_id);
// Il percorso del prossimo screenshot da allegare a una chat (img_<n>.png, un numero mai usato in quella chat: un nome
// già visto non torna, così chi tiene l'immagine in memoria non mostra quella vecchia)
std::string chat_image_path(const std::string& save_dir, const std::string& chat_id);

Chat new_chat(double now);
// Le chat salvate, dalla più recente
std::vector<Chat> list_chats(const std::string& save_dir);
void save_chat(const std::string& save_dir, const Chat& chat);
bool delete_chat(const std::string& save_dir, const std::string& chat_id); // il file, gli allegati e la conversazione di Claude Code
// Toglie le cartelle e le conversazioni di Claude Code di chat che non ci sono più (mai mandate o eliminate)
void purge_orphan_chats(const std::string& save_dir);
void purge_orphan_chats(const std::string& save_dir, const std::string& projects_dir);
// Il titolo di una chat: la prima riga della prima domanda, al massimo max_chars caratteri
std::string chat_title(const Chat& chat, size_t max_chars = 60);

// Con chi e dove si parla: serve al prompt della prima domanda
struct ChatContext {
    std::string root;           // la cartella del gioco (per i prompt)
    std::string save_dir;       // dove stanno le chat e gli allegati
    std::string claude_command;
    std::string world_dir;      // il world aperto (vuoto: nessuno)
    std::string world_name;
    std::string situation;      // dove si trova lo studente adesso (schermata, stanza, esercizio aperto, risposte), in italiano
    bool full = false;          // il tasto Spiegazione completa: se no il Demiurgo guida senza dare la soluzione, in breve
};

// La riga con cui il Demiurgo segna un indizio (data/demiurge/chat.md): si toglie dal testo. true se c'era
inline constexpr const char* kChatHintMark = "[[HINT]]";
bool chat_take_hint(std::string& text);
// Ciò che il tasto Spiegazione completa manda come domanda
inline constexpr const char* kChatFullRequest = "Spiegazione completa";

struct ChatReply {
    bool ok = false;
    bool hint = false; // la risposta è un indizio
    std::string text;
    std::string session_id;
    std::string error;
    bool limited = false; // limite di utilizzo raggiunto
    double reset_at = 0;  // quando si azzera (secondi Unix)
    double cost_usd = 0;
};

// Il prompt della chat per Claude: la prima volta l'identità e le regole (data/demiurge/chat.md) davanti alla domanda;
// poi solo la domanda, perché la sessione ricorda. Ogni domanda porta la modalità (guida o spiegazione completa) e dove
// si trova lo studente in quel momento. Gli allegati sono elencati da leggere con Read.
std::string chat_prompt(const ChatContext& ctx, const Chat& chat, const std::string& text, const std::vector<std::string>& images);
// La conversazione finora in testo, per ripartire quando la sessione di Claude Code non si riprende più
std::string chat_transcript(const Chat& chat);
// Manda una domanda (con gli screenshot allegati) e aspetta la risposta. Bloccante: si chiama in un thread.
// La chat passata è quella prima della domanda; chi chiama aggiunge i messaggi.
ChatReply ask_chat(const ChatContext& ctx, const Chat& chat, const std::string& text, const std::vector<std::string>& images,
                   std::atomic<bool>* cancel);

} // namespace st::ai
