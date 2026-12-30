// What players throw and shoot, shown to their teammates: knives, axes, fireballs, bolts, the waves of some swords.
// Each game sends where its own player's fly. The others make the same object, move it along the same path and let it burst or
// stick where it did. That one is only for show: whatever would hurt, heal, aim or be caught is not carried out for it.
#pragma once
#include "game.hpp"

namespace qdp {
class Throws {
public:
    ~Throws() { if (active == this) active = nullptr; }
    void start();
    void stop();
    void forget(int player);
    void began(RC::Unreal::UObject* o); // something was made in this game: is it this player's?
    struct Report { std::vector<Thrown> began; std::vector<ThrownStates> states; std::vector<ThrownEnd> ended; };
    Report report(double now, uint32_t level, Vec3 me);
    void receive(int player, const Thrown& t);
    void receive(int player, const ShotStates& s);
    void receive(int player, const ThrownEnd& e);
    void follow(RC::Unreal::AActor* beside, double now, uint32_t level, const std::array<double, 4>& show); // show: the time each player is shown at
    // Must this script not run, because it belongs to something that is only for show?
    static bool refuses(RC::Unreal::UObject* self, RC::Unreal::FFrame& frame);
    bool trace = false; // for tests
    int count = 0, failed = 0, refused = 0;
    double longest = 0; // seconds it took to make one
    size_t shown() const { return copies.size(); }
private:
    struct Own { RC::Unreal::FWeakObjectPtr actor; uint32_t id = 0; Vec3 pos, vel; int still = 0; bool flew = false; };
    struct Copy { Copy() { motion.fastest = 1e6f; } Thrown spawn; Interpolator motion; std::optional<ThrownEnd> end; bool made = false; double landed = 0; float off = 0; RC::Unreal::FWeakObjectPtr actor; };
    static inline Throws* active = nullptr;
    std::vector<RC::Unreal::FWeakObjectPtr> fresh;
    std::vector<Own> flying;
    std::map<std::pair<int, uint32_t>, Copy> copies;
    std::vector<RC::Unreal::UObject*> dummies; // the copies' objects that exist now
    uint32_t nextId = 1;
    double nextStates = 0;
    bool making = false;
    void make(Copy& c, RC::Unreal::AActor* beside);
    void land(Copy& c, double now);
};
} // namespace qdp
