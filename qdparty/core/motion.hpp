// Smooth movement for things another PC controls.
#pragma once
#include "wire.hpp"
#include <algorithm>
#include <deque>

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
        if (!known || std::abs(lag - base) > 2.0) { base = lag; jitter = 0; known = true; playing = false; last = now; return; }
        const double dt = std::max(0.0, now - last);
        last = now;
        base = std::min(base + dt * 0.002, lag);           // creeps up, so a clock that drifts is followed
        jitter = std::max(jitter * std::exp(-dt / 8.0), lag - base); // a late packet is remembered for some seconds
    }
    double delay() const { return std::clamp(interval * 1.25 + jitter, 0.05, 0.35); }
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
};

// Shows something another PC moves between two known positions. Times are the other PC's (see RemoteClock).
class Interpolator {
public:
    struct Sample { double t; Vec3 pos, vel; float yaw; };
    float teleport = 1000.f;      // a jump longer than this (10 m) is shown at once
    void push(Sample s) {
        if (!q.empty() && s.t <= q.back().t) return;
        if (!q.empty() && (s.pos - q.back().pos).length() > teleport) q.clear();
        q.push_back(s);
        while (q.size() > 32) q.pop_front();
    }
    // out.vel is the speed actually shown, so that what is moved can also walk at that speed.
    bool sample(double t, Sample& out) {
        if (q.empty()) return false;
        while (q.size() > 2 && q[1].t <= t) q.pop_front();
        const Sample& a = q.front();
        if (q.size() == 1 || t <= a.t) { ahead(a, a.vel, t, out); return true; }
        const Sample& b = q[1];
        const Vec3 pace = (b.pos - a.pos) * static_cast<float>(1.0 / (b.t - a.t));
        if (t >= b.t) { ahead(b, pace, t, out); return true; }
        const float f = static_cast<float>((t - a.t) / (b.t - a.t));
        out = {t, a.pos + (b.pos - a.pos) * f, pace, wrapDegrees(a.yaw + wrapDegrees(b.yaw - a.yaw) * f)};
        return true;
    }
    void clear() { q.clear(); }
private:
    // Past the newest state: carry on for a moment, then wait.
    static void ahead(const Sample& s, Vec3 pace, double t, Sample& out) {
        out = s;
        const double over = std::clamp(t - s.t, 0.0, 0.15);
        out.pos = s.pos + pace * static_cast<float>(over);
        out.vel = t - s.t < 0.15 ? pace : Vec3{};
    }
    std::deque<Sample> q;
};

// Keeps a copy of a projectile on the host's path: flies ahead by its velocity, and blends in each correction.
class ProjectileTrack {
public:
    ProjectileTrack() = default;
    ProjectileTrack(Vec3 pos, Vec3 vel, double oneWay) : p(pos + vel * lead(oneWay)), v(vel) {}
    void correct(Vec3 pos, Vec3 vel, double oneWay) {
        const Vec3 truth = pos + vel * lead(oneWay);
        v = vel;
        error = truth - p;
        if (error.length() > 600.f) { p = truth; error = {}; } // 6 m off: smoothing would only look wrong for longer
    }
    Vec3 step(float dt) {
        const Vec3 fix = error * (1.f - std::exp(-12.f * dt));
        p = p + v * dt + fix;
        error = error - fix;
        return p;
    }
    Vec3 position() const { return p; }
    Vec3 velocity() const { return v; }
private:
    static float lead(double oneWay) { return static_cast<float>(std::clamp(oneWay, 0.0, 0.25)); }
    Vec3 p, v, error;
};
} // namespace qdp
