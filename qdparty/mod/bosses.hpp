// What makes shared fights fair: who decides a hit, how tough bosses are, what bosses make, and when enemies return.
#pragma once
#include "game.hpp"

namespace qdp {
// Things enemies make that hurt by themselves and are no projectiles: lightning, ground waves, lasers, puddles.
// As with shots, the other games make the same one, and each game decides whether its own player was hit.
class Hazards {
public:
    ~Hazards() { if (active == this) active = nullptr; }
    void start(bool host);
    void stop();
    struct Report { std::vector<HazardSpawn> began; std::vector<HazardStates> states; std::vector<HazardEnd> ended; };
    Report report(double now, uint32_t level, Enemies& enemies);                        // host, every frame
    void receive(const HazardSpawn& s);                                                // joined
    void receive(const HazardStates& s);
    void receive(const HazardEnd& e);
    void follow(Game& game, double now, double show, uint32_t level, Enemies& enemies); // joined, every frame
    static bool covers(RC::Unreal::UClass* c);
    static const std::vector<Effect>* effectsOf(RC::Unreal::UObject* copy);
    int count = 0, failed = 0, removed = 0;
    std::string test(Game& game, double now, RC::Unreal::UObject* enemy, const std::string& cls, Vec3 at); // for tests: makes one
private:
    struct Made { RC::Unreal::FWeakObjectPtr actor; std::vector<HazardSpawn::Prop> props; };
    struct Going { RC::Unreal::FWeakObjectPtr actor; uint32_t id = 0; Vec3 pos, rot; bool moved = false; };
    struct Copy { HazardSpawn spawn; Interpolator place, turn; double end = 0; bool made = false; RC::Unreal::FWeakObjectPtr actor; };
    static inline Hazards* active = nullptr;
    bool hosting = false, making = false, hooked = false;
    std::vector<Made> begun;
    std::vector<Going> going;
    std::map<uint32_t, Copy> copies;
    uint32_t nextId = 1;
    double nextStates = 0;
    Enemies* known = nullptr;
    void begin(RC::Unreal::UObject* o);
};

// The game's own functions that have to work differently while playing together.
class Rules {
public:
    ~Rules() { if (active == this) active = nullptr; }
    void start(bool host);
    void stop();
    void update(Game& game, double now) { player = game.pawn(now); }
    bool together = false;                                        // someone else is playing now
    float toughness = 1, sturdy = 1;                              // bosses, and all other enemies, take this many times fewer damage
    float fierce = 1;                                             // what enemies do to a player counts this many times
    bool landing = false;                                         // set while a blow the host decided is dealt here
    int struck = 0, fiercer = 0;                                  // struck: blows that met this player
    std::function<bool(RC::Unreal::UObject* spawner)> arenaFollows; // joined: is the boss of this arena the host's?
    std::function<bool(RC::Unreal::UObject* spawner)> absent;     // joined: a boss the host's game does not have
    bool someAbsent = false; int fightsRefused = 0;
    bool exact = false;                                           // set while passing on damage already divided
    std::function<bool(RC::Unreal::UObject* enemy)> followsHost;  // joined: is it the host's enemy?
    std::function<bool(Vec3 boss)> stillFought;                   // host: is a teammate still fighting there?
    std::function<void(RC::Unreal::UObject* spawner, Wake::Kind kind)> onWake; // this player set off a trap or a boss
    std::function<void(Scene::Kind)> onScene;                     // a cutscene of the story began here
    std::function<void(RC::Unreal::UObject* body, const std::vector<Effect>&, RC::Unreal::UObject* by)> onEffects; // host: a hit on a teammate's body
    std::function<void(RC::Unreal::UObject* body, RC::Unreal::UObject* by, float amount, uint8_t flags, Vec3 from)> onStrike; // host: an enemy strikes at it
    std::function<void(RC::Unreal::UObject* action)> onAction;    // host: an attack that is an object of its own begins
    bool passingOn = false;                                       // set while doing what another game began
    bool show(Scene::Kind kind);                                  // begins such a cutscene
    bool restAsked = false;                                       // the game wanted every enemy back
    void bringSome(Enemies& enemies);                             // every frame
    void rest(Enemies& enemies);                                  // brings every enemy back
    int effectsSent = 0, effectsAdded = 0, killsHeld = 0, hitsLeftToPlayers = 0, hitsLeftToHost = 0, softened = 0, restsHeld = 0, resetsHeld = 0, rewards = 0, rewardsLost = 0;
private:
    static inline Rules* active = nullptr;
    bool hosting = false, hooked = false, resting = false;
    RC::Unreal::FWeakObjectPtr player;
};
} // namespace qdp
