// Which player an enemy fights. Threat = nearness + recent damage, with a margin so targets do not flicker.
#pragma once
#include <array>
#include <cmath>

namespace qdp {
struct Candidate { bool valid = false; float distance = 0; }; // valid: in the level and not down

class Threat {
public:
    float reach = 1500.f;        // distance at which nearness is worth half
    float damageHalfLife = 5.f;  // seconds for the threat of a hit to halve
    float margin = 1.25f;        // a new target needs this much more threat than the current one
    double minHold = 1.0;        // seconds before a living target may be swapped

    void hit(int player, float shareOfHealth, double now) {
        if (player < 0 || player >= 4 || !(shareOfHealth > 0)) return;
        decay(now);
        damage[static_cast<size_t>(player)] += std::fmin(shareOfHealth, 1.f) * 4.f;
    }
    // Returns the player to fight, or -1 when nobody can be fought.
    int pick(const std::array<Candidate, 4>& who, double now) {
        decay(now);
        auto threat = [&](int i) {
            const auto& c = who[static_cast<size_t>(i)];
            return c.valid ? reach / (reach + std::fmax(c.distance, 0.f)) + damage[static_cast<size_t>(i)] : -1.f;
        };
        int best = -1;
        for (int i = 0; i < 4; ++i) if (threat(i) >= 0 && (best < 0 || threat(i) > threat(best))) best = i;
        const bool holds = current >= 0 && threat(current) >= 0;
        if (holds && (now - since < minHold || threat(best) < threat(current) * margin)) return current;
        if (best != current) { current = best; since = now; }
        return current;
    }
private:
    void decay(double now) {
        if (last >= 0 && now > last) { const float k = std::exp2(-static_cast<float>(now - last) / damageHalfLife); for (auto& d : damage) d *= k; }
        last = now;
    }
    std::array<float, 4> damage{};
    int current = -1;
    double since = -1e9, last = -1;
};
} // namespace qdp
