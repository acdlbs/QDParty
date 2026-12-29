#include "game.hpp"
#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/FProperty.hpp>
#include <Unreal/Hooks/Hooks.hpp>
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

void Game::hurtLocalPlayer(double now, float amount) {
    if (!Call(pawn(now), STR("AddAmountTOHealth")).set(STR("Amount"), -amount).run()) log(STR("the player could not be hurt"));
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

void Game::moveTo(double now, Vec3 at) {
    if (AActor* p = pawn(now)) { FHitResult hit{}; p->K2_SetActorLocation(toUnreal(at), false, hit, true); }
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
    if (const auto* h = p->GetValuePtrByPropertyNameInChain<float>(STR("Health"))) s.health = *h;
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
float* hpOf(UObject* enemy) { return enemy->GetValuePtrByPropertyNameInChain<float>(STR("HP")); }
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
        found.push_back({d, {id, at, wrapDegrees(static_cast<float>(e->K2_GetActorRotation().GetYaw())), flag(e, STR("bDead")), hpOf(e) ? *hpOf(e) : 0}});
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
        if (e) out.enemies.push_back({it->first, it->second.pos, 0, true, 0});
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
        t.hostHp = e.hp;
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
        // Killed here before the host has said so: the last hit still has to count there.
        if (UObject* was = t.enemy.Get(); was && was != e && t.driven && t.hp > 0 && !t.killed && flag(was, STR("bDead"))) {
            if (onHit) onHit(it->first, t.hp);
            t.hp = 0;
        }
        Interpolator::Sample want;
        if (e && t.motion.sample(now, want)) {
            if (t.enemy.Get() != e) { t.enemy = e; t.killed = false; t.firstGap = -1; t.hp = -1; }
            ++stats.matched;
            const float off = (toVec(e->K2_GetActorLocation()) - want.pos).length();
            if (t.firstGap < 0) t.firstGap = off;
            first += t.firstGap; gap += off;
            if (t.dead && !t.killed) {
                t.killed = true;
                if (!flag(e, STR("bDead"))) { Call(e, STR("Kill")).run(); ++kills; lastKill = it->first; }
            } else if (!t.dead) {
                setAIDisabled(e, true);
                t.driven = true;
                if (float* hp = hpOf(e)) {
                    if (t.hp >= 0 && *hp < t.hp - 0.01f) { // this player hurt it
                        if (const float lost = t.hp - std::max(*hp, 0.f); onHit && lost > 0) onHit(it->first, lost);
                        t.hitAt = now;
                    }
                    // The host's number is the true one, once it has had time to count this player's hits.
                    if (now - t.hitAt > 0.6) *hp = t.hostHp;
                    t.hp = *hp;
                }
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
    return std::to_string(id) + " " + std::string(n.begin(), n.end()) + (flag(e, STR("bDead")) ? " dead" : " alive") + (hpOf(e) ? " hp " + std::to_string(int(*hpOf(e))) : "");
}

std::optional<Vec3> Enemies::nearest(Vec3 to) {
    std::optional<Vec3> best;
    for (auto& [id, s] : spawners) if (AActor* e = managedEnemy(s)) {
        const Vec3 at = toVec(e->K2_GetActorLocation());
        if (at.length() > 1 && (!best || (at - to).length() < (*best - to).length())) best = at;
    }
    return best;
}

std::pair<UObject*, float> Enemies::takeHit(const EnemyHit& hit, Vec3 player) {
    const auto s = spawners.find(hit.id);
    AActor* e = s == spawners.end() ? nullptr : managedEnemy(s->second);
    if (!e || flag(e, STR("bDead")) || (toVec(e->K2_GetActorLocation()) - player).length() > kEnemyRange) return {nullptr, 0.f};
    Call health(e, STR("Enemy_GetHP"));
    const float max = health.run() ? health.get<float>(STR("Max")) : 0;
    Call(e, STR("Force Aggro")).run();
    if (!Call(e, STR("DamageHP")).set(STR("ReceivedHPDamage"), hit.amount).run()) return {nullptr, 0.f};
    // DamageHP only counts down; the game's own hits then kill. Everyone gets a kill's rewards in their own game.
    if (const float* hp = hpOf(e); hp && *hp <= 0 && !flag(e, STR("bDead"))) Call(e, STR("Kill")).run();
    return {e, max > 0 ? hit.amount / max : 0.1f};
}

uint32_t Enemies::hurtNearest(Vec3 to, float amount) {
    uint32_t best = 0; AActor* enemy = nullptr; float d = 1e9f;
    for (auto& [id, s] : spawners) if (AActor* e = managedEnemy(s)) {
        const Vec3 at = toVec(e->K2_GetActorLocation());
        if (at.length() > 1 && !flag(e, STR("bDead")) && (at - to).length() < d) { d = (at - to).length(); best = id; enemy = e; }
    }
    if (enemy) Call(enemy, STR("DamageHP")).set(STR("ReceivedHPDamage"), amount).run();
    return best;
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

namespace {
constexpr float kBodyHealth = 10'000.f;
UClass* enemyClass() { static UClass* c = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/QueensDomain.FS_EnemyCharacterBase")); return c; }
UClass* actorClass() { static UClass* c = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.Actor")); return c; }
UClass* controllerClass() { static UClass* c = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.Controller")); return c; }

// Who called a static function such as GetPlayerPawn. From a Blueprint the frame is the caller's own. Called any
// other way the frame is the function's, its object is only the library, and the caller is the first parameter.
UObject* asker(UnrealScriptFunctionCallableContext& c) {
    UObject* o = c.TheStack.Object();
    if (o != c.Context) return o;
    auto* locals = c.TheStack.Locals();
    return locals ? *reinterpret_cast<UObject**>(locals) : nullptr;
}

// The enemy that an enemy's code, controller, animation, part or projectile belongs to.
UObject* enemyBehind(UObject* o, bool& shot) {
    shot = false;
    for (int hop = 0; o && hop < 5; ++hop) {
        if (o->IsA(enemyClass())) return o;
        if (o->IsA(controllerClass())) { o = objectProperty(o, STR("Pawn")); continue; }
        if (!o->IsA(actorClass())) { o = o->GetOuterPrivate(); continue; } // a component, an animation, ...
        shot = true;
        UObject* next = objectProperty(o, STR("Owner"));
        o = next ? next : objectProperty(o, STR("Instigator"));
    }
    return nullptr;
}
} // namespace

void Targeting::see(UObject* enemy, Choice& c, UObject* body, float distance) {
    // The game's sight component only ever looks for the first player. While an enemy fights a teammate the
    // component rests, and its answer is given here: in range, and nothing solid in between.
    UObject* sight = objectProperty(enemy, STR("EnemyLineOfSight"));
    if (!sight) return;
    if (!body) {
        if (c.sightOurs) Call(sight, STR("SetComponentTickEnabled")).set(STR("bEnabled"), true).run();
        c.sightOurs = false;
        return;
    }
    if (!c.sightOurs) { Call(sight, STR("SetComponentTickEnabled")).set(STR("bEnabled"), false).run(); c.sightOurs = true; }
    // 30 m is a guess. On the enemies tried, SeenPlayerRange and the component's SeenRange are both 1, so neither
    // is the distance; how the game works it out (GetLOSParams?) is still to be found.
    const auto* range = enemy->GetValuePtrByPropertyNameInChain<float>(STR("SeenPlayerRange"));
    const bool close = distance <= (range && *range > 100 ? *range : 3000.f);
    bool clear = false;
    if (close) {
        Call look(objectProperty(enemy, STR("Controller")), STR("LineOfSightTo"));
        look.set(STR("Other"), body);
        clear = look.run() && look.get<bool>(STR("ReturnValue"));
    }
    auto put = [&](const TCHAR* name, bool v) { if (auto* b = sight->GetValuePtrByPropertyNameInChain<bool>(name)) *b = v; };
    put(STR("bTargetIsInRange"), close);
    put(STR("bHasLOS"), clear);
    put(STR("bCanSeeTarget"), close && clear);
}

UObject* Targeting::targetFor(UObject* asking, bool& shot) {
    UObject* enemy = enemyBehind(asking, shot);
    const auto c = choices.find(enemy);
    if (!enemy || c == choices.end() || c->second.player <= 0 || c->second.enemy.Get() != enemy) return nullptr;
    return bodies[static_cast<size_t>(c->second.player)].Get();
}

void Targeting::answer(UObject* asking, void* result) {
    if (choices.empty() || !asking || !result) return;
    auto*& returned = *static_cast<UObject**>(result);
    if (!returned || returned != hostPawn.Get()) return; // another player index, or no player
    bool shot = false;
    if (UObject* t = targetFor(asking, shot)) { returned = t; ++(shot ? answeredForShots : answered); }
}

void Targeting::hook() {
    if (hooked) return;
    hooked = true;
    active = this;
    for (const auto* name : {STR("/Script/Engine.GameplayStatics:GetPlayerPawn"), STR("/Script/Engine.GameplayStatics:GetPlayerCharacter")}) {
        auto* f = UObjectGlobals::StaticFindObject<UFunction*>(nullptr, nullptr, name);
        if (!f) { log(StringType(STR("not found: ")) + name); continue; }
        UObjectGlobals::RegisterHook(f, [](UnrealScriptFunctionCallableContext&, void*) {},
            [](UnrealScriptFunctionCallableContext& c, void*) { if (active) active->answer(asker(c), c.RESULT_DECL); }, nullptr);
    }
    Hook::FCallbackOptions o;
    o.OwnerModName = STR("QDParty");
    o.HookName = STR("GetTargetPlayer");
    static const FName question(STR("GetTargetPlayer"), FNAME_Add);
    Hook::RegisterProcessEventPostCallback([](auto&, UObject* self, UFunction* f, void* params) {
        if (!active || active->choices.empty() || !f || f->GetNamePrivate() != question || !params) return;
        if (FProperty* r = f->FindProperty(FName(STR("ReturnValue"), FNAME_Find))) active->answer(self, static_cast<uint8_t*>(params) + r->GetOffset_Internal());
    }, o);
}

void Targeting::update(Game& game, double now, const std::array<Player, kMaxPlayers>& players, bool choose) {
    AActor* host = game.pawn(now);
    if (!host) return;
    hostPawn = host;
    bool anyone = false;
    for (size_t i = 1; i < players.size(); ++i) {
        auto* body = static_cast<AActor*>(bodies[i].Get());
        if (!players[i].present) { if (body) body->K2_DestroyActor(); bodies[i].Reset(); continue; }
        anyone = true;
        if (!body) {
            if (now < nextSpawn) continue;
            nextSpawn = now + 5;
            hook();
            // Begun but never finished on purpose: the body has its place and collision, but the game's own start-up
            // of a player (HUD, input, save) never runs for it.
            struct alignas(16) Transform { float rotation[4], position[4], scale[4]; };
            const Transform at{{0, 0, 0, 1}, {players[i].pos.x, players[i].pos.y, players[i].pos.z, 0}, {1, 1, 1, 0}};
            Call begin(UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/Engine.Default__GameplayStatics")), STR("BeginDeferredActorSpawnFromClass"));
            begin.set(STR("WorldContextObject"), static_cast<UObject*>(host)).set(STR("ActorClass"), host->GetClassPrivate())
                 .set(STR("SpawnTransform"), at).set(STR("CollisionHandlingOverride"), uint8_t{1});
            body = begin.run() ? begin.get<AActor*>(STR("ReturnValue")) : nullptr;
            if (!body) { log(STR("no body could be made for enemies to fight")); continue; }
            bodies[i] = body;
            given[i] = 0;
            body->SetActorHiddenInGame(true);
            log(STR("enemies can fight player ") + std::to_wstring(i + 1));
        }
        FHitResult hit{};
        if (auto* h = body->GetValuePtrByPropertyNameInChain<float>(STR("Health"))) {
            // Only a gauge of the damage done. It must never run out: the game would take the body's death for the
            // host's own and end the host's game.
            if (given[i] > 0 && *h < given[i] - 0.01f && onHurt) onHurt(static_cast<int>(i), given[i] - *h);
            *h = given[i] = kBodyHealth;
        }
        body->K2_SetActorLocationAndRotation(toUnreal(players[i].pos), facing(players[i].yaw), false, hit, true);
    }
    if (!anyone) { if (!choices.empty()) stop(); return; }
    if (!choose) return;
    std::vector<UObject*> all;
    UObjectGlobals::FindAllOf(STR("FS_EnemyCharacterBase"), all);
    for (UObject* e : all) {
        const Vec3 at = toVec(static_cast<AActor*>(e)->K2_GetActorLocation());
        if (at.length() < 1 || flag(e, STR("bDead"))) continue;
        std::array<Candidate, 4> who;
        float closest = 1e9f;
        for (size_t i = 0; i < players.size(); ++i) if (players[i].present && players[i].health > 0 && (i == 0 || bodies[i].Get())) { who[i] = {true, (players[i].pos - at).length()}; closest = std::min(closest, who[i].distance); }
        if (closest > 10'000) continue;
        auto& c = choices[e];
        if (c.enemy.Get() != e) { c = {}; c.enemy = FWeakObjectPtr(e); }
        c.seen = now;
        c.player = c.threat.pick(who, now);
        const bool attacking = flag(e, STR("bIsAttacking"));
        if (attacking && !c.attacking && c.player >= 0) ++(c.player ? attacks : attacksOnHost);
        c.attacking = attacking;
        if (auto** t = e->GetValuePtrByPropertyNameInChain<UObject*>(STR("TargetPlayer")); t && c.player >= 0) *t = c.player ? bodies[static_cast<size_t>(c.player)].Get() : host;
        see(e, c, c.player > 0 ? bodies[static_cast<size_t>(c.player)].Get() : nullptr, c.player > 0 ? who[static_cast<size_t>(c.player)].distance : 0);
    }
    std::erase_if(choices, [&](const auto& x) { return now - x.second.seen > 5; });
}

void Targeting::hit(UObject* enemy, int player, float share, double now) {
    if (const auto c = choices.find(enemy); c != choices.end()) c->second.threat.hit(player, share, now);
}

void Targeting::stop() {
    UObject* host = hostPawn.Get();
    for (auto& [e, c] : choices) if (UObject* o = c.enemy.Get()) see(o, c, nullptr, 0);
    for (auto& [e, c] : choices) if (UObject* o = c.enemy.Get()) if (auto** t = o->GetValuePtrByPropertyNameInChain<UObject*>(STR("TargetPlayer"))) *t = host;
    choices.clear();
    for (auto& b : bodies) { if (auto* a = static_cast<AActor*>(b.Get())) a->K2_DestroyActor(); b.Reset(); }
}

std::string Targeting::awake() const {
    std::string s;
    for (auto& [e, c] : choices) if (UObject* o = c.enemy.Get(); o && flag(o, STR("bAggrod"))) {
        const auto n = o->GetName();
        s += " [" + std::string(n.begin(), n.end()) + " on player " + std::to_string(c.player + 1);
        for (const auto* i : {STR("CurrentStateIndex"), STR("CurrentSubState")}) if (auto* v = o->GetValuePtrByPropertyNameInChain<int>(i)) s += " " + std::to_string(*v);
        for (const auto* b : {STR("bPlayerIsSeen"), STR("bIsChasing"), STR("bIsAttacking"), STR("bInRecoveryTime"), STR("bIsAIDisabled"), STR("bIsStaggered")}) s += flag(o, b) ? " 1" : " 0";
        Call blocked(o, STR("IsAIBlocked")); if (blocked.run()) s += blocked.get<bool>(STR("ReturnValue")) ? " blocked" : " free";
        Call can(o, STR("Can See Target Player")); if (can.run()) s += can.get<bool>(STR("CanSeePlayer")) ? " sees" : " blind";
        Call dist(o, STR("GetDistanceToPlayerForAI")); if (dist.run()) s += " d3 " + std::to_string(int(dist.get<float>(STR("Dist3D")))) + " d2 " + std::to_string(int(dist.get<float>(STR("Dist2D"))));
        for (int a = 0; a < 4; ++a) { Call u(o, STR("CanUseAttack")); u.set(STR("bIgnoreWeight"), true).set(STR("Index"), a); if (u.run()) s += u.get<bool>(STR("ReturnValue")) ? " can" + std::to_string(a) : " no" + std::to_string(a); }
        if (auto* r = o->GetValuePtrByPropertyNameInChain<float>(STR("SeenPlayerRange"))) s += " range " + std::to_string(int(*r));
        s += "]";
    }
    return s;
}

std::string Targeting::status() const {
    std::array<int, kMaxPlayers> n{}, awake{};
    float closest = 1e9f;
    for (auto& [e, c] : choices) if (UObject* o = c.enemy.Get(); o && c.player >= 0) {
        const auto p = static_cast<size_t>(c.player);
        ++n[p]; awake[p] += flag(o, STR("bAggrod"));
        if (auto* b = static_cast<AActor*>(p ? bodies[p].Get() : nullptr)) closest = std::min(closest, (toVec(b->K2_GetActorLocation()) - toVec(static_cast<AActor*>(o)->K2_GetActorLocation())).length());
    }
    std::string s = "enemies on each player (awake):";
    for (size_t i = 0; i < n.size(); ++i) s += " " + std::to_string(n[i]) + " (" + std::to_string(awake[i]) + ")";
    if (closest < 1e8f) s += ", closest to a teammate " + std::to_string(int(closest)) + " cm";
    return s + ", attacks on teammates " + std::to_string(attacks) + ", on the host " + std::to_string(attacksOnHost) + ", answers " + std::to_string(answered) + " to enemies and " + std::to_string(answeredForShots) + " to shots";
}
} // namespace qdp
