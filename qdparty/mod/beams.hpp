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
    double next = 0;
};
} // namespace qdp
