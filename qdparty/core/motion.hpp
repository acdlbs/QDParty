// Smooth movement for things another PC controls.
#pragma once
#include "wire.hpp"
#include <algorithm>
#include <deque>
#include <vector>

namespace qdp {
inline float wrapDegrees(float a) { a = std::fmod(a + 180.f, 360.f); return a < 0 ? a + 180.f : a - 180.f; }

// Turns the times another PC put on its messages into a steady moment to show. Packets arrive unevenly; timing
// things by their arrival would pass that on as stutter. This follows the fastest packets to find the other PC's
// clock, and stays just far enough behind it that late packets are usually in time.
class RemoteClock {
public:
    double interval = 1.0 / 15; // how often states are sent
    void heard(double sent, double now) {
        const double lag = now - sent;
        if (known && lag > base + 2.0 && ++strange < 30) return; // left over from a hitch; many in a row: another clock
        if (!known || std::abs(lag - base) > 2.0) { base = lag; jitter = 0; known = true; playing = false; last = now; lags.clear(); }
        strange = 0;
        const double dt = std::max(0.0, now - last);
        last = now;
        base = std::min(base + dt * 0.002, lag);           // creeps up, so a clock that drifts is followed
        lags.push_back(lag);
        if (lags.size() > 150) lags.pop_front();           // some seconds
        // Late enough for 97 of 100. Waiting for the very latest would let one bad moment delay everything after it.
        sorted.assign(lags.begin(), lags.end());
        const auto mark = sorted.begin() + static_cast<std::ptrdiff_t>((sorted.size() - 1) * 97 / 100);
        std::nth_element(sorted.begin(), mark, sorted.end());
        jitter = std::max(0.0, *mark - base);
    }
    double delay() const { return std::clamp(interval * 1.5 + jitter, 0.06, 0.35); }
    // The moment to show, in the other PC's time. Never goes back, and changes pace by at most a tenth.
    double show(double now) {
        if (!known) return 0;
        const double want = now - base - delay();
        if (!playing || std::abs(want - at) > 0.5) { at = want; playing = true; }
        else if (now > shownAt) { const double dt = now - shownAt; at += dt * std::clamp(1.0 + (want - at - dt) * 2.0, 0.9, 1.1); }
        shownAt = now;
        return at;
    }
    void reset() { *this = RemoteClock{interval}; }
    RemoteClock() = default;
    explicit RemoteClock(double every) : interval(every) {}
private:
    bool known = false, playing = false;
    double base = 0, jitter = 0, last = 0, at = 0, shownAt = 0;
    int strange = 0;
    std::deque<double> lags;
    std::vector<double> sorted;
};

// Whether it is time again, for something done at an even pace. Counting from when it was due and not from when it was
// done keeps the pace: at 60 frames a second, "a thirtieth after the last time" is often three frames, not two.
inline bool due(double& next, double now, double every) {
    if (now < next) return false;
    next = now - next > every ? now + every : next + every;
    return true;
}

// Shows something another PC moves between two known positions. Times are the other PC's (see RemoteClock).
class Interpolator {
public:
    struct Sample { double t; Vec3 pos, vel; float yaw; };
    float teleport = 1000.f;      // a jump longer than this (10 m) is made in one step, at its own moment
    float fastest = 4000.f;       // and so is one of over 2 m that would take more speed than this
    // After a gap it was shown where it probably went. When the truth comes and is another, it glides there instead of
    // jumping, unless it is further off than this. 0: always exact.
    float soft = 0;
    // One that arrives after a newer one still tells where it was in between.
    void push(Sample s) {
        auto at = q.end();
        while (at != q.begin() && std::prev(at)->t >= s.t) --at;
        if (at != q.end() && (at->t == s.t || at == q.begin())) return;
        q.insert(at, s);
        while (q.size() > 32) q.pop_front();
    }
    // out.vel is the speed actually shown, so that what is moved can also walk at that speed.
    bool sample(double t, Sample& out) {
        if (!exact(t, out)) return false;
        if (soft <= 0) return true;
        const bool guess = t > q.back().t;
        if (shown && t > last.t && guessed && !guess) {
            const Vec3 miss = last.pos + last.vel * static_cast<float>(std::min(t - last.t, 0.05)) - out.pos;
            const float gap = miss.length();
            off = gap > 3 && gap < soft ? miss : Vec3{};
            offYaw = gap < soft ? wrapDegrees(last.yaw - out.yaw) : 0; offSince = t;
        }
        const float left = static_cast<float>(std::exp((offSince - t) / 0.08));
        if (left > 0.01f && left <= 1.f) { out.pos = out.pos + off * left; out.yaw = wrapDegrees(out.yaw + offYaw * left); }
        if (!shown || t >= last.t) { last = out; last.t = t; guessed = guess; shown = true; }
        return true;
    }
    void clear() { q.clear(); shown = guessed = false; off = {}; offYaw = 0; }
private:
    bool shown = false, guessed = false;
    Sample last{};
    Vec3 off;
    float offYaw = 0;
    double offSince = -1e9;
    bool exact(double t, Sample& out) {
        if (q.empty()) return false;
        while (q.size() > 2 && q[1].t <= t) q.pop_front();
        const Sample& a = q.front();
        if (q.size() == 1 || t <= a.t) { ahead(a, a.vel, t, out); return true; }
        const Sample& b = q[1];
        const float way = (b.pos - a.pos).length();
        if (way > teleport || (way > 200 && way > fastest * static_cast<float>(b.t - a.t))) { // put there, not walked
            if (t >= b.t) ahead(b, b.vel, t, out); else { out = a; out.vel = {}; }
            return true;
        }
        const Vec3 pace = (b.pos - a.pos) * static_cast<float>(1.0 / (b.t - a.t));
        if (t >= b.t) { ahead(b, pace, t, out); return true; }
        const float f = static_cast<float>((t - a.t) / (b.t - a.t));
        out = {t, a.pos + (b.pos - a.pos) * f, pace, wrapDegrees(a.yaw + wrapDegrees(b.yaw - a.yaw) * f)};
        return true;
    }
    // Past the newest state: carry on for a moment, then wait.
    static void ahead(const Sample& s, Vec3 pace, double t, Sample& out) {
        out = s;
        const double over = std::clamp(t - s.t, 0.0, 0.15);
        out.pos = s.pos + pace * static_cast<float>(over);
        out.vel = t - s.t < 0.15 ? pace : Vec3{};
    }
    std::deque<Sample> q;
};
} // namespace qdp
