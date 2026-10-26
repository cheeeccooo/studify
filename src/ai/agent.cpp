// Una chiamata a Claude Code (`claude -p`) con la risposta in JSON: vedi agent.hpp.
#include "ai/agent.hpp"

#include <chrono>
#include <ctime>
#include <filesystem>
#include <regex>
#include <fstream>
#include <sstream>

#include "ai/common.hpp"
#include "ai/process.hpp"

namespace fs = std::filesystem;
using nlohmann::json;

namespace st::ai {

namespace {

std::string read_file(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string tail(const std::string& s, size_t n) {
    if (s.size() <= n) return s;
    size_t from = s.size() - n;
    while (from < s.size() && (static_cast<unsigned char>(s[from]) & 0xC0) == 0x80) ++from; // non a metà di un carattere
    return "..." + s.substr(from);
}

bool is_limit_message(const std::string& s) {
    static const std::regex re(R"((hit your .*limit|usage limit|session limit|weekly limit|rate.?limit|limit reached))",
                               std::regex::icase);
    return std::regex_search(s, re);
}

} // namespace

double parse_reset_time(const std::string& message, double now) {
    static const std::regex re(
        R"(resets?\s+(?:(?:on\s+)?([A-Za-z]{3})[a-z]*\.?\s+(\d{1,2}),?\s+(?:at\s+)?)?(\d{1,2})(?::(\d{2}))?\s*(am|pm))",
        std::regex::icase);
    std::smatch m;
    if (!std::regex_search(message, m, re)) return now + 30 * 60;
    std::time_t t = std::time_t(now);
    std::tm tm = *std::localtime(&t);
    int hour = std::stoi(m[3].str()) % 12;
    std::string ampm = m[5].str();
    if (ampm[0] == 'p' || ampm[0] == 'P') hour += 12;
    tm.tm_hour = hour;
    tm.tm_min = m[4].matched ? std::stoi(m[4].str()) : 0;
    tm.tm_sec = 0;
    tm.tm_isdst = -1;
    bool dated = m[1].matched;
    if (dated) {
        static const char* months[] = {"jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"};
        std::string mon = m[1].str();
        for (auto& c : mon) c = char(std::tolower(static_cast<unsigned char>(c)));
        for (int i = 0; i < 12; ++i)
            if (mon == months[i]) tm.tm_mon = i;
        tm.tm_mday = std::stoi(m[2].str());
    }
    double when = double(std::mktime(&tm));
    if (when <= now) {
        if (dated) tm.tm_year += 1;
        else tm.tm_mday += 1;
        tm.tm_isdst = -1;
        when = double(std::mktime(&tm));
    }
    return when + 60; // un minuto di margine
}

AgentResult run_agent(const std::string& claude_command, const AgentCall& call, std::atomic<bool>* cancel) {
    AgentResult res;
    std::string exe = proc::find_executable(claude_command);
    if (exe.empty()) {
        res.error = "Claude Code non trovato (" + claude_command + "): installalo o indica il percorso nei Settings";
        return res;
    }
    fs::path calls = fs::path(call.work_dir) / "calls";
    fs::create_directories(calls);
    fs::path base = calls / call.tag;
    std::string prompt_path = base.string() + ".prompt.md";
    std::string out_path = base.string() + ".out.json";
    std::string err_path = base.string() + ".err.txt";
    {
        std::ofstream out(prompt_path, std::ios::binary);
        out << call.prompt;
    }

    std::vector<std::string> argv = {exe, "-p", "--output-format", "json", "--tools", "Read,Glob,Grep", "--permission-mode", "dontAsk"};
    if (!call.persist) argv.push_back("--no-session-persistence");
    if (!call.resume_session.empty()) argv.insert(argv.end(), {"--resume", call.resume_session});
    if (call.structured) argv.insert(argv.end(), {"--json-schema", call.schema.dump()});
    if (!call.model.empty()) argv.insert(argv.end(), {"--model", call.model});
    for (const auto& d : call.read_dirs) argv.insert(argv.end(), {"--add-dir", d});
    argv.insert(argv.end(), {"--allowedTools", "Read", "Glob", "Grep"});

    auto start = std::chrono::steady_clock::now();
    proc::Result pr = proc::run(argv, call.work_dir, prompt_path, out_path, err_path, cancel, call.timeout_seconds);
    res.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    if (!pr.started || pr.cancelled) {
        res.error = pr.error.empty() ? "interrotto" : pr.error;
        return res;
    }

    std::string raw = read_file(out_path);
    json j;
    try {
        j = json::parse(raw);
    } catch (const json::exception&) {
        std::string err = read_file(err_path);
        if (is_limit_message(raw) || is_limit_message(err)) {
            res.limited = true;
            res.reset_at = parse_reset_time(raw + "\n" + err, now_s());
            res.error = tail(raw.empty() ? err : raw, 200);
            return res;
        }
        res.error = "risposta non valida (codice " + std::to_string(pr.exit_code) + "): " +
                    tail(raw.empty() ? read_file(err_path) : raw, 400);
        return res;
    }
    res.cost_usd = j.value("total_cost_usd", 0.0);
    std::string result = j.value("result", std::string());
    bool http429 = j.contains("api_error_status") && j["api_error_status"].is_number() && j["api_error_status"].get<int>() == 429;
    if (j.value("is_error", false) && (http429 || is_limit_message(result))) {
        res.limited = true;
        res.reset_at = parse_reset_time(result, now_s());
        res.error = result;
        return res;
    }
    if (j.value("is_error", false)) {
        res.error = "errore di Claude: " + tail(j.value("result", std::string("?")), 400);
        return res;
    }
    res.session_id = j.value("session_id", std::string());
    res.text = result;
    if (!call.structured) {
        res.ok = true;
        return res;
    }
    if (j.contains("structured_output") && j["structured_output"].is_object()) {
        res.output = j["structured_output"];
    } else {
        try {
            res.output = json::parse(j.value("result", std::string()));
        } catch (const json::exception&) {
            res.error = "uscita senza JSON strutturato";
            return res;
        }
    }
    res.ok = true;
    return res;
}

std::string claude_version(const std::string& claude_command) {
    std::string exe = proc::find_executable(claude_command);
    if (exe.empty()) return "";
    fs::path tmp = fs::temp_directory_path() / "studify_claude_version.txt";
    fs::path err = fs::temp_directory_path() / "studify_claude_version.err";
    proc::Result r = proc::run({exe, "--version"}, "", "", tmp.string(), err.string(), nullptr, 30);
    if (!r.started || r.exit_code != 0) return "";
    std::string v = read_file(tmp);
    while (!v.empty() && (v.back() == '\n' || v.back() == '\r')) v.pop_back();
    return v;
}

std::string pdf_render_problem() {
#ifdef _WIN32
    const std::string fix = "Rilancia install.bat: installa Poppler e lo mette nel PATH prima di TeX Live.";
#else
    const std::string fix = "Rilancia ./install.sh: installa Poppler (poppler-utils).";
#endif
    std::string exe = proc::find_executable("pdftoppm");
    if (exe.empty()) return "pdftoppm non trovato: Claude Code non può leggere le pagine dei PDF. " + fix;
    fs::path out = fs::temp_directory_path() / "studify_pdftoppm.txt";
    fs::path err = fs::temp_directory_path() / "studify_pdftoppm.err";
    proc::Result r = proc::run({exe, "-h"}, "", "", out.string(), err.string(), nullptr, 30);
    if (!r.started) return "pdftoppm non si avvia (" + exe + "). " + fix;
    // L'elenco delle opzioni dice se è compilato con il supporto JPEG
    if ((read_file(out) + read_file(err)).find("-jpeg") == std::string::npos)
        return "Il pdftoppm nel PATH (" + exe + ") non produce JPEG: Claude Code crede ogni PDF protetto da password. " + fix;
    return "";
}

} // namespace st::ai
