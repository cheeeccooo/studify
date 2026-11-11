// La chat con il Demiurgo: file in save/chat/, prompt e chiamata a Claude Code (vedi chat.hpp).
#include "ai/chat.hpp"

#include <algorithm>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>

#include <nlohmann/json.hpp>

#include "ai/agent.hpp"
#include "ai/common.hpp"
#include "save/save.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace st::ai {

std::string chat_model_label(const std::string& model) { return model == kChatModelOpus ? "Opus 5.5" : "Sonnet 5.5"; }
std::string chat_other_model(const std::string& model) { return model == kChatModelOpus ? kChatModelSonnet : kChatModelOpus; }

std::string chat_root(const std::string& save_dir) { return (fs::path(save_dir) / "chat").string(); }
std::string chat_dir(const std::string& save_dir, const std::string& chat_id) {
    return (fs::path(chat_root(save_dir)) / chat_id).string();
}

std::string chat_image_path(const std::string& save_dir, const std::string& chat_id) {
    fs::path dir = chat_dir(save_dir, chat_id);
    fs::create_directories(dir);
    // Il numero dopo il più alto mai usato (anche di screenshot già tolti, segnato in .next)
    int next = 1;
    if (std::ifstream in(dir / ".next"); in) in >> next;
    std::error_code ec;
    for (const auto& f : fs::directory_iterator(dir, ec)) {
        std::string s = f.path().stem().string();
        if (s.rfind("img_", 0) == 0) next = std::max(next, std::atoi(s.c_str() + 4) + 1);
    }
    std::ofstream(dir / ".next") << next + 1;
    return (dir / ("img_" + std::to_string(next) + ".png")).string();
}

Chat new_chat(double now) {
    Chat c;
    std::time_t t = std::time_t(now);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y%m%d_%H%M%S", std::localtime(&t));
    c.id = buf;
    c.created = now;
    return c;
}

static json to_json(const Chat& c) {
    json msgs = json::array();
    for (const auto& m : c.messages) msgs.push_back({{"role", m.role}, {"text", m.text}, {"images", m.images}, {"t", m.t}, {"hint", m.hint}});
    return {{"id", c.id},           {"title", c.title}, {"model", c.model}, {"session_id", c.session_id},
            {"created", c.created}, {"messages", msgs}};
}

static Chat from_json(const json& j) {
    Chat c;
    c.id = j.value("id", std::string());
    c.title = j.value("title", std::string());
    c.model = j.value("model", std::string(kChatModelSonnet));
    if (c.model != kChatModelOpus) c.model = kChatModelSonnet;
    c.session_id = j.value("session_id", std::string());
    c.created = j.value("created", 0.0);
    for (const auto& m : j.value("messages", json::array())) {
        ChatMessage msg;
        msg.role = m.value("role", std::string("utente"));
        msg.text = m.value("text", std::string());
        msg.t = m.value("t", 0.0);
        msg.hint = m.value("hint", false);
        for (const auto& i : m.value("images", json::array()))
            if (i.is_string()) msg.images.push_back(i.get<std::string>());
        c.messages.push_back(std::move(msg));
    }
    return c;
}

std::vector<Chat> list_chats(const std::string& save_dir) {
    std::vector<Chat> out;
    std::error_code ec;
    for (const auto& f : fs::directory_iterator(chat_root(save_dir), ec)) {
        if (f.path().extension() != ".json") continue;
        if (auto j = read_json(f.path())) {
            Chat c = from_json(*j);
            if (c.id.empty()) c.id = f.path().stem().string();
            out.push_back(std::move(c));
        }
    }
    std::sort(out.begin(), out.end(), [](const Chat& a, const Chat& b) { return a.created > b.created; });
    return out;
}

void save_chat(const std::string& save_dir, const Chat& chat) {
    fs::path root = chat_root(save_dir);
    fs::create_directories(root);
    write_json(root / (chat.id + ".json"), to_json(chat));
}

bool delete_chat(const std::string& save_dir, const std::string& chat_id) {
    if (chat_id.empty()) return false;
    std::error_code ec;
    fs::remove_all(chat_dir(save_dir, chat_id), ec);
    bool removed = fs::remove(fs::path(chat_root(save_dir)) / (chat_id + ".json"), ec);
    forget_claude_sessions(claude_projects_dir(), chat_dir(save_dir, chat_id));
    return removed && !ec;
}

void purge_orphan_chats(const std::string& save_dir, const std::string& projects_dir) {
    std::error_code ec;
    fs::path root = chat_root(save_dir);
    std::vector<fs::path> gone;
    for (const auto& e : fs::directory_iterator(root, ec))
        if (e.is_directory(ec) && !fs::exists(root / (e.path().filename().string() + ".json"), ec)) gone.push_back(e.path());
    for (const auto& d : gone) fs::remove_all(d, ec);
    prune_empty_dirs(root, fs::path(save_dir));
    // Le conversazioni di Claude Code di chat che non ci sono più
    std::string prefix = claude_project_name(root.string()) + "-";
    std::vector<std::string> live;
    for (const auto& f : fs::directory_iterator(root, ec))
        if (f.path().extension() == ".json") live.push_back(claude_project_name(chat_dir(save_dir, f.path().stem().string())));
    std::vector<fs::path> sessions;
    if (!projects_dir.empty())
        for (const auto& e : fs::directory_iterator(projects_dir, ec)) {
            std::string s = e.path().filename().string();
            if (s.rfind(prefix, 0) == 0 && std::find(live.begin(), live.end(), s) == live.end()) sessions.push_back(e.path());
        }
    for (const auto& s : sessions) fs::remove_all(s, ec);
}

void purge_orphan_chats(const std::string& save_dir) { purge_orphan_chats(save_dir, claude_projects_dir()); }

std::string chat_title(const Chat& chat, size_t max_chars) {
    if (!chat.title.empty()) return chat.title;
    for (const auto& m : chat.messages) {
        if (m.role != "utente") continue;
        std::string line = m.text.substr(0, m.text.find('\n'));
        while (!line.empty() && line.back() == ' ') line.pop_back();
        if (line.empty()) line = m.images.empty() ? "" : "Uno screenshot";
        if (!line.empty()) return clip(line, max_chars);
    }
    return "Nuova chat";
}

bool chat_take_hint(std::string& text) {
    size_t at = text.rfind(kChatHintMark);
    if (at == std::string::npos) return false;
    text.erase(at, std::string(kChatHintMark).size());
    while (!text.empty() && (text.back() == '\n' || text.back() == ' ' || text.back() == '\r')) text.pop_back();
    return true;
}

static std::string attachments_text(const std::vector<std::string>& images) {
    if (images.empty()) return "";
    std::string s = "\n\nAllegati (screenshot dell'app, da leggere con Read prima di rispondere):\n";
    for (const auto& p : images) s += "- " + p + "\n";
    return s;
}

std::string chat_prompt(const ChatContext& ctx, const Chat& chat, const std::string& text, const std::vector<std::string>& images) {
    std::string question = std::string("[Modalità: ") + (ctx.full ? "spiegazione completa" : "guida") + "]\n[Dove si trova lo studente adesso: " +
                           ctx.situation + "]\n\n" + text + attachments_text(images);
    bool first = chat.messages.empty() || chat.session_id.empty();
    if (!first) return question;
    std::string world = ctx.world_dir.empty()
                            ? "Non c'è un world aperto: lo studente è nei menu dell'app."
                            : "Il world aperto è **" + ctx.world_name + "**, nella cartella `" + ctx.world_dir +
                                  "`: `world.json` (esame, argomenti, pagine, esercizi), `library/` (il materiale ordinato), "
                                  "`items/` (le trascrizioni degli esercizi in LaTeX), `progress.json` (il progresso dello "
                                  "studente), `history/` (lo storico). Leggili se servono per rispondere.";
    std::string head = prompt_text(ctx.root, "chat", {{"WORLD", world}});
    // La sessione non si riprende più: la conversazione finora va rimessa davanti alla domanda
    std::string before = chat.messages.empty() ? "" : "\n\n## La conversazione finora\n\n" + chat_transcript(chat) + "\n";
    return head + before + "\n\n## La domanda\n\n" + question;
}

std::string chat_transcript(const Chat& chat) {
    std::string s;
    for (const auto& m : chat.messages) {
        if (m.role == "errore") continue;
        s += (m.role == "utente" ? "**Studente:** " : "**Demiurgo:** ") + m.text + attachments_text(m.images) + "\n\n";
    }
    return s;
}

ChatReply ask_chat(const ChatContext& ctx, const Chat& chat, const std::string& text, const std::vector<std::string>& images,
                   std::atomic<bool>* cancel) {
    auto attempt = [&](const Chat& c) {
        AgentCall call;
        call.tag = "chat_" + std::to_string(static_cast<long long>(now_s()));
        call.prompt = chat_prompt(ctx, c, text, images);
        call.model = c.model;
        call.structured = false;
        call.persist = true;
        call.resume_session = c.session_id;
        call.timeout_seconds = 10 * 60;
        call.work_dir = chat_dir(ctx.save_dir, c.id); // dove stanno gli allegati: Claude li legge da qui
        fs::create_directories(call.work_dir);
        if (!ctx.world_dir.empty()) call.read_dirs.push_back(ctx.world_dir);
        return run_agent(ctx.claude_command, call, cancel);
    };
    AgentResult r = attempt(chat);
    // La sessione non si riprende (scaduta, cancellata, cartella spostata): si riparte con la conversazione nel prompt
    if (!r.ok && !r.limited && !chat.session_id.empty() && !(cancel && cancel->load())) {
        Chat fresh = chat;
        fresh.session_id.clear();
        r = attempt(fresh);
    }
    ChatReply reply;
    reply.ok = r.ok;
    reply.text = r.text;
    reply.session_id = r.session_id;
    reply.error = r.error;
    reply.limited = r.limited;
    reply.reset_at = r.reset_at;
    reply.cost_usd = r.cost_usd;
    reply.hint = chat_take_hint(reply.text) && !ctx.full;
    while (!reply.text.empty() && (reply.text.back() == '\n' || reply.text.back() == ' ')) reply.text.pop_back();
    return reply;
}

} // namespace st::ai
