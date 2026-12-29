// Everything that touches the game. All of it must run on the game thread.
#pragma once
#include <windows.h>
#include <DynamicOutput/DynamicOutput.hpp>
#include "../core/wire.hpp"
#include <Unreal/AActor.hpp>
#include <Unreal/FWeakObjectPtr.hpp>
#include <optional>

namespace qdp {
struct LocalPlayer { Vec3 pos, vel; float yaw = 0; uint32_t level = 0; };

class Game {
public:
    std::optional<LocalPlayer> localPlayer(double now); // nothing while there is no pawn (loading)
    void openLevel(double now, const std::string& name); // for tests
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
} // namespace qdp
