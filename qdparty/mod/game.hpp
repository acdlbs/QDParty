// Everything that touches the game. All of it must run on the game thread.
#pragma once
#include <windows.h>
#include <DynamicOutput/DynamicOutput.hpp>
#include "../core/messages.hpp"
#include "../core/motion.hpp"
#include <Unreal/AActor.hpp>
#include <Unreal/FWeakObjectPtr.hpp>
#include <filesystem>
#include <map>
#include <optional>

namespace qdp {
struct LocalPlayer { Vec3 pos, vel; float yaw = 0; uint32_t level = 0; };

class Game {
public:
    std::optional<LocalPlayer> localPlayer(double now); // nothing while there is no pawn (loading)
    void openLevel(double now, const std::string& name); // for tests
    void skipIntro(double now);                              // for tests
    void describe(double now, const std::filesystem::path& to); // for tests: the game classes the mod works with
    void stepForward(double now, float distance);            // for tests
    static std::string build();                         // identifies the game version
private:
    RC::Unreal::FWeakObjectPtr controller;
    double nextSearch = 0;
    friend class TeammateBody;
    RC::Unreal::AActor* pawn(double now);
};

// The knight that stands for a teammate. Only a picture: no collision, and enemies do not see it.
class TeammateBody {
public:
    void show(Game& game, double now, Vec3 pos, float yaw);
    void remove();
    bool shown() const { return actor.Get() != nullptr; }
private:
    RC::Unreal::FWeakObjectPtr actor;
    double nextTry = 0;
    bool spawn(RC::Unreal::AActor* beside, Vec3 pos, float yaw);
};

// Enemies follow the host: the host reports its own, a joined game moves its copies of the same ones.
class Enemies {
public:
    std::vector<EnemyBatch> report(double now, uint32_t level, const std::vector<Vec3>& players); // host
    // Host: enemies that died since the last call. Send these reliably; report() no longer lists them.
    EnemyBatch deaths(uint32_t level);
    void receive(const EnemyBatch& batch, double now);                                            // joined
    void follow(double now, uint32_t level);                                                      // joined, every frame
    void release();                                                                               // gives the enemies back to this game's AI
    std::string describe(uint32_t id);  // for tests
    uint32_t killNearest(Vec3 to);      // for tests
    int kills = 0; uint32_t lastKill = 0; // enemies that died here because they died in the host's game
    struct Stats { int fromHost = 0, matched = 0; float firstGap = 0, gap = 0; } stats;           // gaps in cm, averages
private:
    struct Track { Interpolator motion; double heard = 0; double diedAt = -1e9; bool dead = false, killed = false, driven = false; float firstGap = -1; RC::Unreal::FWeakObjectPtr enemy; };
    std::map<uint32_t, RC::Unreal::FWeakObjectPtr> spawners;
    std::map<uint32_t, Track> tracks;
    struct Seen { RC::Unreal::FWeakObjectPtr enemy; Vec3 pos; };
    std::map<uint32_t, Seen> seen; // host: the enemies reported last
    uint32_t indexedLevel = 0;
    double nextIndex = 0;
    void index(double now, uint32_t level, bool missing);
};
} // namespace qdp
