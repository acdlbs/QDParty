// Small helpers for calling into the game by name.
#pragma once
#include "game.hpp"
#include <Unreal/FProperty.hpp>
#include <Unreal/NameTypes.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <cstring>
#include <vector>

namespace qdp {
using namespace RC;
using namespace RC::Unreal;

inline void log(const StringType& s) { Output::send<LogLevel::Default>(STR("[QDParty] {}\n"), s); }

inline Vec3 toVec(const FVector& v) { return {static_cast<float>(v.X()), static_cast<float>(v.Y()), static_cast<float>(v.Z())}; }
inline FVector toUnreal(Vec3 v) { return FVector(v.x, v.y, v.z); }
inline FRotator facing(float yaw) { return FRotator(0, yaw, 0); }

// UE4SS looks through every setting or function of a class each time it is asked for one by name, which is slow
// at this mod's rate. These remember the answer for each class.
void* settingOf(UObject* o, const TCHAR* name);
UFunction* functionOf(UObject* o, const TCHAR* name);
template <class T> T* valueOf(UObject* o, const TCHAR* name) { return static_cast<T*>(settingOf(o, name)); }

inline UObject* objectProperty(UObject* o, const TCHAR* name) {
    auto** v = o ? valueOf<UObject*>(o, name) : nullptr;
    return v ? *v : nullptr;
}

// A reflected call whose parameters are placed by name, so a changed layout is noticed instead of corrupting memory.
class Call {
public:
    Call(UObject* on, const TCHAR* function) : self(on), fn(on ? functionOf(on, function) : nullptr) {
        if (fn) params.assign(static_cast<size_t>(fn->GetParmsSize()) + 16, 0);
    }
    template <class T> Call& set(const TCHAR* name, const T& v) { if (void* at = find(name, sizeof(T))) std::memcpy(at, &v, sizeof(T)); return *this; }
    bool run() { if (!fn || bad) return false; self->ProcessEvent(fn, params.data()); return true; }
    template <class T> T get(const TCHAR* name) { T v{}; if (void* at = find(name, sizeof(T))) std::memcpy(&v, at, sizeof(T)); return v; }
    void* find(const TCHAR* name, size_t size) {
        if (!fn) return nullptr;
        FProperty* p = fn->FindProperty(FName(name, FNAME_Find));
        if (!p || static_cast<size_t>(p->GetSize()) != size) { bad = true; return nullptr; }
        return params.data() + p->GetOffset_Internal();
    }
    uint8_t* raw(const TCHAR* name) { FProperty* p = fn ? fn->FindProperty(FName(name, FNAME_Find)) : nullptr; return p ? params.data() + p->GetOffset_Internal() : nullptr; }
    UFunction* function() const { return fn; }
private:
    UObject* self;
    UFunction* fn;
    std::vector<uint8_t> params;
    bool bad = false;
};

struct alignas(16) Transform { float rotation[4], position[4], scale[4]; }; // UE 4.27's FTransform; rotation is a quaternion
Transform placed(Vec3 pos, Vec3 rot, Vec3 scale = {1, 1, 1});               // rot: pitch, yaw, roll in degrees
UObject* loadAsset(const TCHAR* path);
UObject* gameplayStatics();
UClass* enemyClass();
UClass* actorClass();
UObject* enemyBehind(UObject* o, bool& shot); // the enemy that a part, controller or attack belongs to
bool flag(UObject* o, const TCHAR* name);
bool isHidden(UObject* actor);
std::string pathOf(UObject* o);               // "/Game/.../Name.Name"
bool setObject(UObject* o, const TCHAR* name, UObject* value);
std::string textOf(UObject* o, const TCHAR* name); // of a setting that is a text for the player
uint32_t nameHash(const StringType& s);
std::vector<Effect> effectsIn(const uint8_t* damage, UStruct* type);  // of one of the game's damage structs
std::vector<Effect> effectsOf(UObject* o, const TCHAR* setting);      // of the damage struct in this property
void addEffects(std::vector<Effect>& to, const std::vector<Effect>& more);
void tryGoOn(AActor* me); // for tests, every frame
bool tryFind(const std::string& word, Vec3 near_, Vec3& at); // for tests: the nearest living enemy with this in its name
void tryHide(AActor* me);                                       // for tests: this player is only a camera
std::string tryOut(const std::string& what, AActor* me, Vec3 at); // for tests
float amountIn(const uint8_t* damage, UStruct* type);
uint8_t flagsIn(const uint8_t* damage, UStruct* type);                // Hurt::Flag; Struck only if armour counts against it
bool strike(UObject* player, UObject* by, const Hurt& hurt, Vec3 from, bool& hit); // by the game's own function for hits; false if it could not
void endFight(UObject* spawner); // of a boss: as when the player leaves the arena
void giveEffects(UObject* player, const std::vector<Effect>& effects);
} // namespace qdp
