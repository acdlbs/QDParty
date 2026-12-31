// The beams, aiming lines and charging glows of the host's enemies. The enemies of a joined game only follow and
// never fire by themselves, so without this a player would be hit by a laser that is nowhere to be seen.
#pragma once
#include "game.hpp"

namespace qdp {
class Beams {
public:
    struct Report { std::vector<BeamBegin> began; std::vector<BeamStates> states; std::vector<BeamEnd> ended; };
    Report report(double now, const std::vector<Vec3>& players, Enemies& enemies); // host, every frame
    void again() { for (auto& [part, g] : going) g.told = false; }                 // host: someone new has to hear of them
    void acting(RC::Unreal::UObject* action);                                      // host: an attack with its own object began
    void receive(const BeamBegin& b);                                              // joined
    void receive(const BeamStates& s);
    void receive(const BeamEnd& e);
    void receive(const Burst& b) { if (bursts.size() < 200) bursts.push_back(b); }
    void start(); // both
    std::vector<Burst> let; // host: effects let off since the last report that nobody else would see. Take them.
    int burstsShown = 0, burstsOwn = 0; // joined; own: this game made it as well
    ~Beams() { if (active == this) active = nullptr; }
    void follow(double show, RC::Unreal::AActor* me, Enemies& enemies);            // joined, every frame
    void stop();
    std::string status() const;
    int count = 0, failed = 0;
private:
    struct Going { uint32_t id = 0; double sent = 0; BeamLook look; bool told = false, found = false, moved = false; };
    struct Copy { BeamBegin what; BeamPath path; double heard = 0, end = 0; bool made = false; RC::Unreal::FWeakObjectPtr part; };
    std::map<std::pair<RC::Unreal::UObject*, RC::Unreal::UObject*>, Going> going; // by enemy and part
    std::vector<RC::Unreal::FWeakObjectPtr> actions;
    std::map<uint32_t, Copy> copies;
    uint32_t nextId = 1;
    static inline Beams* active = nullptr;
    struct LetOff { RC::Unreal::FWeakObjectPtr effect, enemy; double at = 0; };
    std::vector<LetOff> fresh;                             // host
    struct Own { uint32_t enemy = 0; std::string asset; double at = 0; };
    std::vector<Own> own;                                  // joined: made here by the enemies themselves
    std::vector<LetOff> playing;                           // joined: made for the host's enemies
    std::vector<Burst> bursts;                             // joined: their moment has not come yet
    void letOff(RC::Unreal::UObject* by, RC::Unreal::UFunction* in, RC::Unreal::UObject* effect);
    void tellBursts(Enemies& enemies);
    void showBursts(double show, RC::Unreal::AActor* me, Enemies& enemies);
    double next = 0;
};
} // namespace qdp
