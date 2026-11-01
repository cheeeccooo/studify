#include "world/history.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>

#include "save/save.hpp"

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

std::vector<HistoryEntry> load_history(const std::string& world_dir, const std::string& kind, bool with_deleted) {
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
            if (!with_deleted && e.data.contains("deleted")) continue;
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
    prune_empty_dirs(p.parent_path(), p.parent_path().parent_path().parent_path());
}

std::vector<RunRecord> load_run_records(const std::string& log_path, const std::string& world_dir) {
    std::vector<RunRecord> out;
    std::map<uint64_t, size_t> index;
    std::ifstream in(log_path);
    std::string line;
    while (std::getline(in, line)) {
        try {
            json j = json::parse(line);
            const json& d = j.at("data");
            std::string type = j.value("type", std::string());
            double t = j.value("t", 0.0);
            bool start = type == "run_started" || type == "final_boss_started";
            if (start && d.value("world", std::string()) == world_dir) {
                RunRecord r;
                r.seed = d.value("run", d.value("seed", uint64_t(0)));
                r.started = r.ended = t;
                r.lap = d.value("lap", 0);
                r.quick = d.value("quick", false);
                r.exam = type == "final_boss_started";
                r.deleted = d.value("deleted", false);
                index[r.seed] = out.size();
                out.push_back(r);
                continue;
            }
            if (type == "study_session" && d.value("world", std::string()) == world_dir && !index.count(0)) {
                RunRecord r;
                r.sessions = true;
                r.started = r.ended = t;
                r.state = RunState::Completed;
                index[0] = out.size();
                out.push_back(r);
            }
            auto it = index.find(d.value("run", uint64_t(0)));
            if (it == index.end()) continue;
            RunRecord& r = out[it->second];
            r.ended = t;
            if (type == "run_topic") {
                r.topic_run = true;
            } else if (type == "room_cleared" || type == "room_interrupted" || type == "study_session") {
                RunRoom room;
                room.t = t;
                room.interrupted = type == "room_interrupted";
                room.id = d.value("room", std::string());
                room.deleted = d.value("deleted", false);
                room.kind = d.value("kind", -1);
                room.boss = d.value("boss", false);
                room.from_page = d.value("from_page", 0);
                room.to_page = d.value("to_page", 0);
                room.exercises = d.contains("exercises") ? int(d["exercises"].size()) : 0;
                room.correct = d.value("correct", 0);
                room.master = d.value("master", false);
                room.review = d.value("review", false);
                room.topic = d.value("topic", std::string());
                if (!d.value("review_topic", std::string()).empty()) room.review = true, room.topic = d.value("review_topic", std::string());
                room.grade = d.value("grade", 0.0);
                room.score = d.value("score", 0.0);
                room.seconds = room.interrupted ? d.value("seconds", 0.0)
                                                : d.value("actual_seconds", 0.0) + (d.contains("correction_study_seconds") ? d.value("correction_study_seconds", 0.0) : d.value("correction_seconds", 0.0));
                if (!room.deleted) r.study_seconds += room.seconds;
                r.rooms.push_back(room);
            } else if (type == "run_completed") {
                r.state = RunState::Completed;
                r.score = d.value("score", 0.0);
            } else if (type == "run_lost") {
                r.reason = d.value("reason", std::string());
                r.state = r.reason.find("abbandonata") != std::string::npos ? RunState::Abandoned : RunState::Lost;
                r.score = d.value("score_lost", 0.0);
            } else if (type == "run_left_unstarted") {
                r.state = RunState::Left;
            } else if (type == "final_boss") {
                r.state = RunState::Completed;
                r.grade = d.value("grade", -1.0);
            }
        } catch (const json::exception&) {
        }
    }
    std::reverse(out.begin(), out.end());
    return out;
}

std::string history_attachment(const HistoryEntry& e, const std::string& name) {
    return (fs::path(e.path).parent_path() / (e.stamp + "_" + name)).string();
}

} // namespace st
