#include "game.hpp"
#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/FProperty.hpp>
#include <Unreal/NameTypes.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/World.hpp>
#include <algorithm>
#include <format>
#include <fstream>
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

void Game::skipIntro(double now) {
    AActor* p = pawn(now);
    for (UObject* o : {static_cast<UObject*>(p), controller.Get()}) if (Call(o, STR("SkipIntroCutscene")).run()) { log(STR("test: intro skipped by ") + o->GetClassPrivate()->GetName()); return; }
    log(STR("test: nothing here can skip the intro"));
}

void Game::describe(double now, const std::filesystem::path& to) {
    std::wofstream out(to);
    std::vector<UStruct*> done;
    auto dump = [&](UObject* o) {
        if (!o) return;
        out << L"#### " << o->GetFullName() << L"\n";
        for (UStruct* c = o->GetClassPrivate(); c; c = c->GetSuperStruct()) {
            const auto name = c->GetFullName();
            if (name.find(STR("/Script/Engine")) != StringType::npos || name.find(STR("/Script/CoreUObject")) != StringType::npos) break;
            if (std::find(done.begin(), done.end(), c) != done.end()) continue;
            done.push_back(c);
            out << L"== " << name << L"\n";
            for (FProperty* f : TFieldRange<FProperty>(c, EFieldIterationFlags::None)) out << L"  ." << f->GetName() << L" : " << f->GetClass().GetName() << L" @" << f->GetOffset_Internal() << L"\n";
            for (UFunction* f : TFieldRange<UFunction>(c, EFieldIterationFlags::None)) {
                out << L"  " << f->GetName() << L"(";
                for (FProperty* a : TFieldRange<FProperty>(f, EFieldIterationFlags::None)) if (a->HasAnyPropertyFlags(CPF_Parm)) out << a->GetName() << L":" << a->GetClass().GetName() << L" ";
                out << L")\n";
            }
        }
    };
    dump(pawn(now));
    dump(controller.Get());
    std::vector<UObject*> all;
    UObjectGlobals::FindAllOf(STR("FS_EnemyCharacterBase"), all);
    out << L"enemies: " << all.size() << L"\n";
    for (auto* e : all) { const auto v = toVec(static_cast<AActor*>(e)->K2_GetActorLocation()); out << L"  " << e->GetName() << L" " << v.x << L" " << v.y << L" " << v.z << L"\n"; }
    if (!all.empty()) dump(all.front());
    all.clear(); UObjectGlobals::FindAllOf(STR("EnemySpawner_C"), all);
    out << L"spawners: " << all.size() << L"\n";
    if (!all.empty()) dump(all.front());
    all.clear(); UObjectGlobals::FindAllOf(STR("Enemy_Projectile_Base_C"), all);
    if (!all.empty()) dump(all.front());
    log(STR("test: classes written"));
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

namespace {
constexpr float kEnemyRange = 10'000.f; // 100 m around any player

bool flag(UObject* o, const TCHAR* name) { const auto* b = o->GetValuePtrByPropertyNameInChain<bool>(name); return b && *b; }
void setAIDisabled(UObject* enemy, bool disabled) { if (auto* b = enemy->GetValuePtrByPropertyNameInChain<bool>(STR("bIsAIDisabled"))) *b = disabled; }
AActor* managedEnemy(const FWeakObjectPtr& spawner) { return static_cast<AActor*>(objectProperty(spawner.Get(), STR("CurrentManagedEnemy"))); }
} // namespace

void Enemies::index(double now, uint32_t level, bool missing) {
    if (level == indexedLevel && (!missing || now < nextIndex)) return;
    if (now < nextIndex && level == indexedLevel) return;
    if (level != indexedLevel) { release(); indexedLevel = level; }
    nextIndex = now + 10; // looking through every object takes a moment: not often
    spawners.clear();
    std::vector<UObject*> all;
    UObjectGlobals::FindAllOf(STR("EnemySpawner_C"), all);
    int doubled = 0;
    for (auto* o : all) {
        uint32_t h = 2166136261u;
        for (auto c : o->GetFullName()) h = (h ^ static_cast<uint32_t>(c)) * 16777619u;
        if (!spawners.emplace(h, FWeakObjectPtr(o)).second) ++doubled;
    }
    log(std::format(STR("{} enemy spawners known{}"), spawners.size(), doubled ? STR(" (some share an id)") : STR("")));
}

std::vector<EnemyBatch> Enemies::report(double now, uint32_t level, const std::vector<Vec3>& players) {
    index(now, level, spawners.empty());
    std::vector<std::pair<float, EnemyBatch::Enemy>> found;
    for (auto& [id, spawner] : spawners) {
        AActor* e = managedEnemy(spawner);
        if (!e) continue;
        const Vec3 at = toVec(e->K2_GetActorLocation());
        if (at.length() < 1) continue; // made, but not placed in the level yet
        float d = kEnemyRange;
        for (const auto& p : players) d = std::min(d, (p - at).length());
        if (d >= kEnemyRange) continue;
        seen[id] = {FWeakObjectPtr(e), at};
        found.push_back({d, {id, at, wrapDegrees(static_cast<float>(e->K2_GetActorRotation().GetYaw())), flag(e, STR("bDead"))}});
    }
    // The nearest first: when there are too many for a few packets, the far ones are left out.
    std::sort(found.begin(), found.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    if (found.size() > 4 * EnemyBatch::kMax) found.resize(4 * EnemyBatch::kMax);
    std::vector<EnemyBatch> out;
    for (auto& [d, e] : found) {
        if (out.empty() || out.back().enemies.size() == EnemyBatch::kMax) { out.emplace_back(); out.back().level = level; }
        out.back().enemies.push_back(e);
    }
    return out;
}

EnemyBatch Enemies::deaths(uint32_t level) {
    // The game parts a dead enemy from its spawner at once, so look at the enemy itself. One that only went
    // away (too far from the player) is gone or not marked dead, and is no death.
    EnemyBatch out;
    out.level = level;
    for (auto it = seen.begin(); it != seen.end() && out.enemies.size() < EnemyBatch::kMax;) {
        UObject* e = it->second.enemy.Get();
        if (e && !flag(e, STR("bDead"))) { ++it; continue; }
        if (e) out.enemies.push_back({it->first, it->second.pos, 0, true});
        it = seen.erase(it);
    }
    return out;
}

void Enemies::receive(const EnemyBatch& batch, double now) {
    if (batch.level != indexedLevel) return;
    for (const auto& e : batch.enemies) {
        auto& t = tracks[e.id];
        if (!e.dead && now - t.diedAt < 2) continue; // sent before it died, arrived after
        if (e.dead) t.diedAt = now;
        t.motion.push({now, e.pos, {}, e.yaw});
        t.heard = now;
        t.dead = e.dead;
    }
}

void Enemies::follow(double now, uint32_t level) {
    bool missing = spawners.empty();
    for (auto& [id, t] : tracks) missing |= !spawners.count(id);
    index(now, level, missing);
    stats = {};
    float first = 0, gap = 0;
    for (auto it = tracks.begin(); it != tracks.end();) {
        auto& t = it->second;
        const auto s = spawners.find(it->first);
        AActor* e = s == spawners.end() ? nullptr : managedEnemy(s->second);
        if (now - t.heard > 3) { // out of the host's range: this game runs it again
            if (e && t.driven) setAIDisabled(e, false);
            it = tracks.erase(it);
            continue;
        }
        ++stats.fromHost;
        Interpolator::Sample want;
        if (e && t.motion.sample(now, want)) {
            if (t.enemy.Get() != e) { t.enemy = e; t.killed = false; t.firstGap = -1; }
            ++stats.matched;
            const float off = (toVec(e->K2_GetActorLocation()) - want.pos).length();
            if (t.firstGap < 0) t.firstGap = off;
            first += t.firstGap; gap += off;
            if (t.dead && !t.killed) {
                t.killed = true;
                if (!flag(e, STR("bDead"))) { Call(e, STR("Kill")).set(STR("NoRewards"), true).run(); ++kills; lastKill = it->first; }
            } else if (!t.dead) {
                setAIDisabled(e, true);
                t.driven = true;
                FHitResult hit{};
                e->K2_SetActorLocationAndRotation(toUnreal(want.pos), facing(want.yaw), false, hit, true);
            }
        }
        ++it;
    }
    if (stats.matched) { stats.firstGap = first / stats.matched; stats.gap = gap / stats.matched; }
}

std::string Enemies::describe(uint32_t id) {
    const auto s = spawners.find(id);
    AActor* e = s == spawners.end() ? nullptr : managedEnemy(s->second);
    if (!e) return std::to_string(id) + " is gone";
    const auto n = e->GetName();
    return std::to_string(id) + " " + std::string(n.begin(), n.end()) + (flag(e, STR("bDead")) ? " dead" : " alive");
}

uint32_t Enemies::killNearest(Vec3 to) {
    uint32_t best = 0; AActor* enemy = nullptr; float d = 1e9f;
    for (auto& [id, s] : spawners) if (AActor* e = managedEnemy(s)) {
        const Vec3 at = toVec(e->K2_GetActorLocation());
        if (at.length() > 1 && !flag(e, STR("bDead")) && (at - to).length() < d) { d = (at - to).length(); best = id; enemy = e; }
    }
    if (enemy) Call(enemy, STR("Kill")).set(STR("NoRewards"), true).run();
    return best;
}

void Enemies::release() {
    for (auto& [id, t] : tracks) if (auto* e = t.enemy.Get(); e && t.driven) setAIDisabled(e, false);
    tracks.clear();
    seen.clear();
}
} // namespace qdp
