#include "game.hpp"
#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/FProperty.hpp>
#include <Unreal/NameTypes.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/World.hpp>
#include <format>
#include <vector>

using namespace RC;
using namespace RC::Unreal;

namespace qdp {
namespace {
constexpr auto kKnightMesh = STR("/Game/Enemies/JosamiKnight_00/Josami24/JosamiKnight.JosamiKnight");
constexpr float kMeshYaw = -90.f; // the game's character meshes face +Y
constexpr float kHalfHeight = 90.f;

void log(const StringType& s) { Output::send<LogLevel::Default>(STR("[QDParty] {}\n"), s); }

Vec3 toVec(const FVector& v) { return {static_cast<float>(v.X()), static_cast<float>(v.Y()), static_cast<float>(v.Z())}; }
FVector toUnreal(Vec3 v) { return FVector(v.x, v.y, v.z); }
FRotator facing(float yaw) { return FRotator(0, yaw, 0); }

UObject* objectProperty(UObject* o, const TCHAR* name) {
    auto** v = o ? o->GetValuePtrByPropertyNameInChain<UObject*>(name) : nullptr;
    return v ? *v : nullptr;
}

// A reflected call whose parameters are placed by name, so a changed layout is noticed instead of corrupting memory.
class Call {
public:
    Call(UObject* on, const TCHAR* function) : self(on), fn(on ? on->GetFunctionByNameInChain(function) : nullptr) {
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
private:
    UObject* self;
    UFunction* fn;
    std::vector<uint8_t> params;
    bool bad = false;
};

UObject* loadAsset(const TCHAR* path) {
    if (auto* o = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, path)) return o;
    auto* library = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/Engine.Default__KismetSystemLibrary"));
    Call load(library, STR("LoadAsset_Blocking"));
    // UE 4.27's TSoftObjectPtr: weak pointer, tag, then the path (a name and an empty sub-path)
    struct SoftObject { int32 index = -1, serial = 0, tag = 0, pad = 0; FName name; void* sub = nullptr; int32 num = 0, max = 0; } soft;
    static_assert(sizeof(FName) == 8 && sizeof(SoftObject) == 0x28);
    soft.name = FName(path, FNAME_Add);
    load.set(STR("Asset"), soft);
    return load.run() ? load.get<UObject*>(STR("ReturnValue")) : nullptr;
}
} // namespace

std::string Game::build() {
    const auto* base = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    return std::format("{:08X}-{:X}", nt->FileHeader.TimeDateStamp, nt->OptionalHeader.SizeOfImage);
}

AActor* Game::pawn(double now) {
    UObject* pc = controller.Get();
    if (!pc) {
        if (now < nextSearch) return nullptr;
        nextSearch = now + 1.0;
        std::vector<UObject*> all;
        UObjectGlobals::FindAllOf(STR("PlayerController"), all);
        for (auto* o : all) if (objectProperty(o, STR("Player"))) { pc = o; break; } // the one with a person behind it
        if (!pc) return nullptr;
        controller = pc;
    }
    return static_cast<AActor*>(objectProperty(pc, STR("Pawn")));
}

void Game::openLevel(double now, const std::string& name) {
    auto* statics = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/Engine.Default__GameplayStatics"));
    const StringType w(name.begin(), name.end());
    Call open(statics, STR("OpenLevel"));
    open.set(STR("WorldContextObject"), static_cast<UObject*>(pawn(now))).set(STR("LevelName"), FName(w.c_str(), FNAME_Add)).set(STR("bAbsolute"), true);
    if (!open.run()) log(STR("the test level could not be opened"));
}

void Game::stepForward(double now, float distance) {
    AActor* p = pawn(now);
    if (!p) return;
    const auto f = toVec(p->GetActorForwardVector());
    FHitResult hit{};
    p->K2_SetActorLocation(toUnreal(toVec(p->K2_GetActorLocation()) + f * distance), false, hit, true);
}

std::optional<LocalPlayer> Game::localPlayer(double now) {
    AActor* p = pawn(now);
    if (!p) return std::nullopt;
    LocalPlayer s;
    s.pos = toVec(p->K2_GetActorLocation());
    s.yaw = static_cast<float>(p->K2_GetActorRotation().GetYaw());
    Call velocity(p, STR("GetVelocity"));
    struct F3 { float x, y, z; };
    if (velocity.run()) { const auto v = velocity.get<F3>(STR("ReturnValue")); s.vel = {v.x, v.y, v.z}; }
    if (UWorld* w = p->GetWorld()) {
        uint32_t h = 2166136261u; // FNV-1a
        for (auto c : w->GetName()) h = (h ^ static_cast<uint32_t>(c)) * 16777619u;
        s.level = h;
    }
    return s;
}

bool TeammateBody::spawn(AActor* beside, Vec3 pos, float yaw) {
    auto* cls = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.SkeletalMeshActor"));
    UObject* mesh = loadAsset(kKnightMesh);
    if (!cls || !mesh) { log(STR("the teammate's knight could not be loaded")); return false; }
    // Not UE4SS's own spawn helpers: their FinishSpawningActor has UE5's layout and never returns the actor on 4.27.
    struct alignas(16) Transform { float rotation[4], position[4], scale[4]; }; // UE 4.27's FTransform
    const float half = yaw * 3.14159265f / 360.f;
    const Transform at{{0, 0, std::sin(half), std::cos(half)}, {pos.x, pos.y, pos.z, 0}, {1, 1, 1, 0}};
    auto* statics = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/Engine.Default__GameplayStatics"));
    Call begin(statics, STR("BeginDeferredActorSpawnFromClass"));
    begin.set(STR("WorldContextObject"), static_cast<UObject*>(beside)).set(STR("ActorClass"), cls).set(STR("SpawnTransform"), at)
         .set(STR("CollisionHandlingOverride"), uint8_t{1}); // always spawn
    AActor* a = begin.run() ? begin.get<AActor*>(STR("ReturnValue")) : nullptr;
    if (!a) { log(STR("the teammate's knight could not be made")); return false; }
    actor = a;
    Call finish(statics, STR("FinishSpawningActor"));
    finish.set(STR("Actor"), a).set(STR("SpawnTransform"), at);
    if (!finish.run()) { log(STR("the knight's spawn could not be finished")); remove(); return false; }
    a->SetActorEnableCollision(false);
    Call set(objectProperty(a, STR("SkeletalMeshComponent")), STR("SetSkeletalMesh"));
    set.set(STR("NewMesh"), mesh).set(STR("bReinitPose"), true);
    if (!set.run()) { log(STR("the knight's mesh could not be set")); remove(); return false; }
    log(STR("a teammate's knight is in the level"));
    return true;
}

void TeammateBody::show(Game& game, double now, Vec3 pos, float yaw) {
    pos.z -= kHalfHeight; // a pawn's position is its middle, a mesh's its feet
    auto* a = static_cast<AActor*>(actor.Get());
    if (!a) {
        AActor* beside = game.pawn(now);
        if (!beside || now < nextTry) return;
        nextTry = now + 5.0;
        spawn(beside, pos, yaw + kMeshYaw);
        return;
    }
    FHitResult hit{};
    a->K2_SetActorLocationAndRotation(toUnreal(pos), facing(yaw + kMeshYaw), false, hit, true);
}

void TeammateBody::remove() {
    if (auto* a = static_cast<AActor*>(actor.Get())) a->K2_DestroyActor();
    actor.Reset();
}
} // namespace qdp
