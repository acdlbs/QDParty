// Pointing things out to each other, and the short messages at the side of the screen. No game knowledge in here.
#pragma once
#include "messages.hpp"
#include <cmath>
#include <deque>
#include <string>
#include <vector>

namespace qdp {
struct Aim { Vec3 from, way; float reach = 0; }; // way has length 1; reach: how far until there is a wall

// How well something of this size is aimed at: 0 is through its middle, below 1 counts, and none if it is behind a wall.
inline std::optional<float> aimedAt(const Aim& a, Vec3 middle, float size) {
    const Vec3 to = middle - a.from;
    const float along = to.x * a.way.x + to.y * a.way.y + to.z * a.way.z;
    if (along <= 0 || along > a.reach + size + 100) return std::nullopt;
    const float off = (to - a.way * along).length() / (size + along * 0.02f); // a little easier than exact when it is far away
    return off < 1 ? std::optional(off) : std::nullopt;
}

// A mark every player sees: one for each player, gone after a while.
struct Marks {
    static constexpr double kStays = 12, kPause = 0.4;
    struct Mark { Ping what; int player = 0; double until = 0; bool seen = false; };
    std::vector<Mark> all;
    bool put(int player, const Ping& p, double now) { // false: too soon after the last one
        for (auto& m : all) if (m.player == player) { if (m.until - kStays + kPause > now) return false; m = {p, player, now + kStays}; return true; }
        all.push_back({p, player, now + kStays});
        return true;
    }
    void tidy(double now) { std::erase_if(all, [&](const Mark& m) { return now >= m.until; }); }
    void taken(uint32_t id) { std::erase_if(all, [&](const Mark& m) { return m.what.id == id && (m.what.kind == Ping::Item || m.what.kind == Ping::Chest); }); }
    void left(int player) { std::erase_if(all, [&](const Mark& m) { return m.player == player; }); }
};

// The game's names can have a place for a number: "{Num} Ancient Coins".
inline std::string withoutBlanks(std::string s) {
    for (size_t a; (a = s.find('{')) != std::string::npos;) { const auto b = s.find('}', a); if (b == std::string::npos) break; s.erase(a, b - a + 1); }
    const auto a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? std::string{} : s.substr(a, b - a + 1);
}

// Messages one below the other. Many at once wait their turn, and a flood is only counted.
struct Feed {
    static constexpr size_t kShown = 5, kWaiting = 5;
    static constexpr double kStays = 6;
    struct Line { std::string text; int player = -1; double until = 0; }; // player: whose colour, or -1
    std::vector<Line> shown;
    void add(const std::string& text, int player) { if (waiting.size() < kWaiting) waiting.push_back({text, player, 0}); else ++more; }
    void update(double now) {
        std::erase_if(shown, [&](const Line& l) { return now >= l.until; });
        while (shown.size() < kShown && !waiting.empty()) { shown.push_back(waiting.front()); shown.back().until = now + kStays; waiting.pop_front(); }
        if (shown.size() < kShown && more) { shown.push_back({"and " + std::to_string(more) + " more", -1, now + kStays}); more = 0; }
    }
    void clear() { shown.clear(); waiting.clear(); more = 0; }
private:
    std::deque<Line> waiting;
    int more = 0;
};
} // namespace qdp
