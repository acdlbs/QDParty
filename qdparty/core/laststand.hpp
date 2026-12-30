// What happens to a player whose health runs out: they go down, a standing teammate can raise them by holding a key,
// and they die for real when nobody does in time or nobody is left standing.
#pragma once
#include <algorithm>
#include <cmath>

namespace qdp {
class LastStand {
public:
    enum class Event { None, Raised, Died };
    double firstTime = 30, lessEachTime = 10, leastTime = 10; // seconds to be raised; every fall leaves less
    double raiseTime = 3;                                     // seconds a teammate has to hold on, without a break
    double mercy = 2;                                         // seconds nothing can hurt a player just raised
    float raisedHealth = 0.4f;                                // share of full health

    // Health ran out. True: down, not dead.
    bool fall(double now, bool anyoneStanding) {
        if (isDown) return true;
        if (!anyoneStanding) return false;
        isDown = true; at = last = now; done = 0;
        time = std::max(leastTime, firstTime - lessEachTime * falls++);
        return true;
    }
    Event update(double now, int helpers, bool anyoneStanding) {
        if (!isDown) return Event::None;
        const double dt = std::clamp(now - last, 0.0, 0.25);
        last = now;
        if (helpers > 0) { done += dt * (1 + 0.5 * (helpers - 1)); at += dt; } // the clock waits while someone helps
        else done = 0; // let go, or struck: from the start again
        if (done >= raiseTime) { isDown = false; safeUntil = now + mercy; return Event::Raised; }
        if (!anyoneStanding || now - at >= time) { isDown = false; return Event::Died; }
        return Event::None;
    }
    bool down() const { return isDown; }
    bool safe(double now) const { return isDown || now < safeUntil; }
    float progress() const { return static_cast<float>(std::min(1.0, done / raiseTime)); }
    float timeLeft(double now) const { return static_cast<float>(std::max(0.0, time - (now - at))); }
    void rested() { falls = 0; } // after resting or starting again
    void reset() { isDown = false; falls = 0; done = 0; safeUntil = -1e9; } // a new life; the rules stay
private:
    bool isDown = false;
    int falls = 0;
    double at = 0, last = 0, done = 0, time = 0, safeUntil = -1e9;
};
} // namespace qdp
