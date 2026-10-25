#include "ai/common.hpp"

#include <cctype>
#include <chrono>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;
using nlohmann::json;

namespace st::ai {

double now_s() {
    return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

std::optional<json> read_json(const fs::path& p) {
    std::ifstream in(p);
    if (!in) return std::nullopt;
    try {
        return json::parse(in);
    } catch (const json::exception&) {
        return std::nullopt;
    }
}

void write_json(const fs::path& p, const json& j) {
    fs::create_directories(p.parent_path());
    fs::path tmp = p;
    tmp += ".tmp";
    {
        std::ofstream out(tmp);
        out << j.dump(1, ' ', false, json::error_handler_t::replace);
    }
    fs::rename(tmp, p);
}

std::string read_text_or_empty(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return "";
    std::stringstream ss;
    ss << in.rdbuf();
    std::string text = ss.str();
    if (size_t k = text.find("{{NOTATION}}"); k != std::string::npos && p.filename() != "notation.md")
        text.replace(k, 12, read_text_or_empty(p.parent_path() / "notation.md"));
    return text;
}

std::string read_text(const fs::path& p) {
    if (!fs::exists(p)) throw std::runtime_error("file mancante: " + p.string());
    return read_text_or_empty(p);
}

void write_text(const fs::path& p, const std::string& s) {
    std::ofstream out(p, std::ios::binary);
    out << s;
}

std::string fill(std::string text, const PromptVars& vars) {
    for (const auto& [k, v] : vars) {
        std::string key = "{{" + k + "}}";
        for (size_t pos = text.find(key); pos != std::string::npos; pos = text.find(key, pos + v.size()))
            text.replace(pos, key.size(), v);
    }
    return text;
}

std::string prompt_text(const std::string& root, const std::string& name, const PromptVars& vars) {
    return fill(read_text(fs::path(root) / "data" / "demiurge" / (name + ".md")), vars);
}

json load_schemas(const std::string& root) { return json::parse(read_text(fs::path(root) / "data" / "demiurge" / "schemas.json")); }

std::string clip(const std::string& s, size_t n) {
    if (s.size() <= n) return s;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    return s.substr(0, n) + "...";
}

std::string last_lines(const std::string& s, int n) {
    size_t pos = s.size();
    for (int i = 0; i < n && pos > 0; ++i) {
        pos = s.rfind('\n', pos - 1);
        if (pos == std::string::npos) return s;
    }
    return s.substr(pos);
}

std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string str(const json& j, const char* key) { return j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : ""; }
int num(const json& j, const char* key) { return j.contains(key) && j[key].is_number() ? j[key].get<int>() : 0; }

} // namespace st::ai
