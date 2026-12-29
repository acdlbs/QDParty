// Smooth movement for things another PC controls.
#pragma once
#include "wire.hpp"
#include <algorithm>
#include <deque>

namespace qdp {
inline float wrapDegrees(float a) { a = std::fmod(a + 180.f, 360.f); return a < 0 ? a + 180.f : a - 180.f; }

// Shows a teammate slightly in the past, between two known positions.
class Interpolator {
public:
    struct Sample { double t; Vec3 pos, vel; float yaw; };
    double delay = 0.1;           // seconds behind the newest state
    float teleport = 1000.f;      // a jump longer than this (10 m) is shown at once
    void push(Sample s) {
        if (!q.empty() && s.t <= q.back().t) return;
        if (!q.empty() && (s.pos - q.back().pos).length() > teleport) q.clear();
        q.push_back(s);
        while (q.size() > 32) q.pop_front();
    }
    bool sample(double now, Sample& out) {
        if (q.empty()) return false;
        const double t = now - delay;
        while (q.size() > 2 && q[1].t <= t) q.pop_front();
        const Sample& a = q.front();
        if (q.size() == 1 || t <= a.t) { out = a; if (t > a.t) out.pos = a.pos + a.vel * static_cast<float>(std::min(t - a.t, 0.2)); return true; }
        const Sample& b = q[1];
        if (t >= b.t) { out = b; out.pos = b.pos + b.vel * static_cast<float>(std::min(t - b.t, 0.2)); return true; }
        const float f = static_cast<float>((t - a.t) / (b.t - a.t));
        out = {t, a.pos + (b.pos - a.pos) * f, a.vel + (b.vel - a.vel) * f, wrapDegrees(a.yaw + wrapDegrees(b.yaw - a.yaw) * f)};
        return true;
    }
    void clear() { q.clear(); }
private:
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
