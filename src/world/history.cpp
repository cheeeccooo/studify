#include "world/history.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace st {

namespace fs = std::filesystem;
using nlohmann::json;

namespace {
fs::path dir_of(const std::string& world_dir, const std::string& kind) { return fs::path(world_dir) / "history" / kind; }
} // namespace

std::string save_history(const std::string& world_dir, const std::string& kind, json record) {
    double t = record.value("t", 0.0);
    std::time_t secs = std::time_t(t);
    char stamp[48];
    std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", std::localtime(&secs));
    char full[64];
    std::snprintf(full, sizeof full, "%s-%03d", stamp, int(std::fmod(t, 1.0) * 1000));
    fs::path dir = dir_of(world_dir, kind);
    std::error_code ec;
    fs::create_directories(dir, ec);
    // Due schede nello stesso millisecondo non capitano, ma un nome già preso non si sovrascrive
    std::string name = full;
    for (int k = 2; fs::exists(dir / (name + ".json")); ++k) name = std::string(full) + "-" + std::to_string(k);
    fs::path tmp = dir / (name + ".json.tmp");
    {
        std::ofstream out(tmp, std::ios::binary);
        out << record.dump(1, ' ', false, json::error_handler_t::replace);
    }
    fs::rename(tmp, dir / (name + ".json"), ec);
    return name;
}

std::vector<HistoryEntry> load_history(const std::string& world_dir, const std::string& kind) {
    std::vector<HistoryEntry> out;
    std::error_code ec;
    fs::path dir = dir_of(world_dir, kind);
    if (!fs::exists(dir, ec)) return out;
    for (const auto& f : fs::directory_iterator(dir, ec)) {
        if (f.path().extension() != ".json") continue;
        try {
            std::ifstream in(f.path());
            HistoryEntry e;
            e.data = json::parse(in);
            e.path = f.path().string();
            e.stamp = f.path().stem().string();
            e.t = e.data.value("t", 0.0);
            out.push_back(std::move(e));
        } catch (const json::exception&) {
        }
    }
    std::sort(out.begin(), out.end(), [](const HistoryEntry& a, const HistoryEntry& b) { return a.t > b.t; });
    return out;
}

void delete_history(const HistoryEntry& e) {
    std::error_code ec;
    fs::path p(e.path);
    for (const auto& f : fs::directory_iterator(p.parent_path(), ec))
        if (f.path().filename().string().rfind(e.stamp + "_", 0) == 0) fs::remove(f.path(), ec);
    fs::remove(p, ec);
}

std::string history_attachment(const HistoryEntry& e, const std::string& name) {
    return (fs::path(e.path).parent_path() / (e.stamp + "_" + name)).string();
}

} // namespace st
