#include "game.hpp"
#include "reflect.hpp"
#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/FProperty.hpp>
#include <Unreal/Hooks/Hooks.hpp>
#include <Unreal/NameTypes.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/World.hpp>
#include <Unreal/FFrame.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <algorithm>
#include <chrono>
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
    AActor* p = pawn(now);
    if (!Call(p, STR("AddAmountTOHealth")).set(STR("Amount"), -amount).run()) return log(STR("the player could not be hurt"));
    // That only lowers the number; what the game's own hits do at zero has to follow.
    if (const auto* h = p->GetValuePtrByPropertyNameInChain<float>(STR("Health")); h && *h <= 0) Call(p, STR("Kill")).run();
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
    auto dumpClass = [&](UStruct* first) {
        for (UStruct* c = first; c; c = c->GetSuperStruct()) {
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
    auto dump = [&](UObject* o) { if (o) { out << L"#### " << o->GetFullName() << L"\n"; dumpClass(o->GetClassPrivate()); } };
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
    out << L"-- where enemies are\n";
    all.clear(); UObjectGlobals::FindAllOf(STR("EnemySpawner_C"), all);
    for (auto* s : all) {
        const auto v = toVec(static_cast<AActor*>(s)->K2_GetActorLocation());
        UObject* data = objectProperty(s, STR("EnemyData"));
        UObject* boss = objectProperty(s, STR("Boss Group DA"));
        out << L"spawner " << (data ? data->GetName() : STR("none")) << L" " << int(v.x) << L" " << int(v.y) << L" " << int(v.z) << L" boss " << (boss ? boss->GetName() : STR("-")) << L"\n";
    }
    out << L"-- shot classes\n";
    for (const auto* n : {STR("Shared/Enemy_Projectile_Base"), STR("Boner_00/Skeletons24/Mossy/Mossy_Arrow_Projectile"), STR("Boner_00/Skeletons24/Black/Mage/WitchBoner_Projectile"), STR("Crawler/Crawler_Fireball"), STR("Boner_00/Skeletons24/Black/Boner_Gun_LargeProjectile")}) {
        const StringType name(n);
        dumpClass(static_cast<UStruct*>(loadAsset((STR("/Game/Enemies/") + name + STR(".") + name.substr(name.rfind(STR('/')) + 1) + STR("_C")).c_str())));
    }
    log(STR("test: classes written"));
}

void Game::moveTo(double now, Vec3 at) {
    if (AActor* p = pawn(now)) { FHitResult hit{}; p->K2_SetActorLocation(toUnreal(at), false, hit, true); }
}

void Game::walk(double now, Vec3 way) {
    struct F3 { float x, y, z; };
    Call(pawn(now), STR("AddMovementInput")).set(STR("WorldDirection"), F3{way.x, way.y, way.z}).set(STR("ScaleValue"), 1.f).set(STR("bForce"), true).run();
}
void Game::look(double now, Vec3 at) {
    AActor* p = pawn(now);
    if (!p) return;
    const Vec3 d = at - toVec(p->K2_GetActorLocation());
    struct F3 { float pitch, yaw, roll; };
    Call(controller.Get(), STR("SetControlRotation")).set(STR("NewRotation"), F3{std::atan2(d.z, std::sqrt(d.x * d.x + d.y * d.y)) * 57.29578f, std::atan2(d.y, d.x) * 57.29578f, 0}).run();
}
std::optional<std::filesystem::path> Game::backUpSaves() {
    namespace fs = std::filesystem;
    struct Text { const wchar_t* data; int32 num, max; };
    Call where(UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/Engine.Default__KismetSystemLibrary")), STR("GetProjectSavedDirectory"));
    if (!where.run()) return std::nullopt;
    const auto t = where.get<Text>(STR("ReturnValue"));
    if (!t.data || t.num < 2) return std::nullopt;
    std::error_code e;
    const fs::path saved = fs::absolute(fs::path(t.data), e), from = saved / "SaveGames", all = saved / "QDPartyBackups";
    if (e || !fs::is_directory(from, e) || fs::is_empty(from, e)) return std::nullopt;
    const fs::path to = all / std::format("{:%Y-%m-%d_%H-%M-%S}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
    fs::create_directories(to, e);
    if (e) return std::nullopt;
    fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::overwrite_existing, e);
    return e ? std::nullopt : std::optional(to);
}

void Game::setHealth(double now, float health) { if (AActor* p = pawn(now)) if (auto* h = p->GetValuePtrByPropertyNameInChain<float>(STR("Health"))) *h = health; }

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
    if (const auto* h = p->GetValuePtrByPropertyNameInChain<float>(STR("BaseHealth"))) s.maxHealth = std::max(*h, s.health);
    Call velocity(p, STR("GetVelocity"));
    struct F3 { float x, y, z; };
    if (velocity.run()) { const auto v = velocity.get<F3>(STR("ReturnValue")); s.vel = {v.x, v.y, v.z}; }
    if (const auto* at = p->GetValuePtrByPropertyNameInChain<float>(STR("LastAttackTime"))) s.lastAttack = *at;
    Call falling(objectProperty(p, STR("CharacterMovement")), STR("IsFalling"));
    if (falling.run()) s.falling = falling.get<bool>(STR("ReturnValue"));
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
    wear(0, beside, L"Josami_Head_00_SM", L"head_xSocket");
    wear(1, beside, L"Josami_Axe_SM", L"Weapon_R");
    log(STR("a teammate's knight is in the level"));
    return true;
}

void TeammateBody::play(const wchar_t* name, bool loop, float rate) {
    UObject* mesh = objectProperty(actor.Get(), STR("SkeletalMeshComponent"));
    if (name != clip || !loop) {
        UObject* anim = loadAsset((STR("/Game/Enemies/JosamiKnight_00/Josami24/Animations/Axe/") + StringType(name) + STR(".") + name).c_str());
        if (!anim) return;
        Call(mesh, STR("PlayAnimation")).set(STR("NewAnimToPlay"), anim).set(STR("bLooping"), loop).run();
        clip = name;
    }
    Call(mesh, STR("SetPlayRate")).set(STR("Rate"), rate).run();
}

void TeammateBody::show(Game& game, double now, Vec3 pos, float yaw, const Pose& pose) {
    pos.z -= kHalfHeight; // a pawn's position is its middle, a mesh's its feet
    auto* a = static_cast<AActor*>(actor.Get());
    if (!a) {
        AActor* beside = game.pawn(now);
        if (!beside || now < nextTry) return;
        nextTry = now + 5.0;
        clip = nullptr;
        attacksShown = pose.attacks;
        spawn(beside, pos, yaw + kMeshYaw);
        return;
    }
    FHitResult hit{};
    a->K2_SetActorLocationAndRotation(toUnreal(pos), facing(yaw + kMeshYaw), false, hit, true);
    const float speed = std::sqrt(pose.vel.x * pose.vel.x + pose.vel.y * pose.vel.y);
    if (pose.down) {
        if (clip != std::wstring_view(L"JosamiKnight_Axe_Die")) play(L"JosamiKnight_Axe_Die", false, 1);
    } else if (pose.attacks != attacksShown) {
        attacksShown = pose.attacks;
        play(L"JosamiKnight_Axe_Attack1", false, 1.6f);
        clipUntil = now + 0.7;
    } else if (now >= clipUntil) {
        static const wchar_t* const idle = L"JosamiKnight_Axe_Idle", * const walk = L"JosamiKnight_Axe_Walk", * const fall = L"JosamiKnight_Axe_Falling";
        if (pose.falling) play(fall, true, 1);
        else if (speed > 40) play(walk, true, std::clamp(speed / 200.f, 0.5f, 3.f));
        else play(idle, true, 1);
    }
}

void TeammateBody::wear(size_t slot, AActor* beside, const wchar_t* meshName, const wchar_t* bone) {
    auto* cls = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.StaticMeshActor"));
    UObject* mesh = loadAsset((STR("/Game/Enemies/JosamiKnight_00/Josami24/Equipment/") + StringType(meshName) + STR(".") + meshName).c_str());
    if (!cls || !mesh) return;
    struct alignas(16) Transform { float rotation[4], position[4], scale[4]; };
    const Transform at{{0, 0, 0, 1}, {0, 0, 0, 0}, {1, 1, 1, 0}};
    auto* statics = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/Engine.Default__GameplayStatics"));
    Call begin(statics, STR("BeginDeferredActorSpawnFromClass"));
    begin.set(STR("WorldContextObject"), static_cast<UObject*>(beside)).set(STR("ActorClass"), cls).set(STR("SpawnTransform"), at).set(STR("CollisionHandlingOverride"), uint8_t{1});
    AActor* a = begin.run() ? begin.get<AActor*>(STR("ReturnValue")) : nullptr;
    if (!a) return;
    UObject* part = objectProperty(a, STR("StaticMeshComponent"));
    Call(part, STR("SetMobility")).set(STR("NewMobility"), uint8_t{2}).run(); // movable
    Call(part, STR("SetStaticMesh")).set(STR("NewMesh"), mesh).run();
    Call(statics, STR("FinishSpawningActor")).set(STR("Actor"), a).set(STR("SpawnTransform"), at).run();
    a->SetActorEnableCollision(false);
    worn[slot] = a;
    Call attach(part, STR("K2_AttachToComponent"));
    attach.set(STR("Parent"), objectProperty(actor.Get(), STR("SkeletalMeshComponent"))).set(STR("SocketName"), FName(bone, FNAME_Add))
          .set(STR("LocationRule"), uint8_t{2}).set(STR("RotationRule"), uint8_t{2}).set(STR("ScaleRule"), uint8_t{0}); // snap, snap, keep
    if (!attach.run()) log(STR("could not attach ") + StringType(meshName));
}

void TeammateBody::remove() {
    for (auto& w : worn) { if (auto* a = static_cast<AActor*>(w.Get())) a->K2_DestroyActor(); w.Reset(); }
    if (auto* a = static_cast<AActor*>(actor.Get())) a->K2_DestroyActor();
    actor.Reset();
}

namespace {
constexpr float kEnemyRange = 10'000.f; // 100 m around any player

bool flag(UObject* o, const TCHAR* name) { const auto* b = o->GetValuePtrByPropertyNameInChain<bool>(name); return b && *b; }
void setAIDisabled(UObject* enemy, bool disabled) { if (auto* b = enemy->GetValuePtrByPropertyNameInChain<bool>(STR("bIsAIDisabled"))) *b = disabled; }
float* hpOf(UObject* enemy) { return enemy->GetValuePtrByPropertyNameInChain<float>(STR("HP")); }
UObject* animInstance(UObject* enemy) {
    Call get(objectProperty(enemy, STR("Mesh")), STR("GetAnimInstance"));
    return get.run() ? get.get<UObject*>(STR("ReturnValue")) : nullptr;
}
std::string pathOf(UObject* o) { // "/Game/.../Name.Name"
    const auto full = o->GetFullName();
    const auto space = full.find(STR(' '));
    const auto path = space == StringType::npos ? full : full.substr(space + 1);
    return std::string(path.begin(), path.end());
}
UClass* enemyClass() { static UClass* c = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/QueensDomain.FS_EnemyCharacterBase")); return c; }
AActor* managedEnemy(const FWeakObjectPtr& spawner) { // or the enemy itself, if it was placed without a spawner
    UObject* s = spawner.Get();
    if (s && enemyClass() && s->GetClassPrivate()->IsChildOf(enemyClass())) return static_cast<AActor*>(s);
    return static_cast<AActor*>(objectProperty(s, STR("CurrentManagedEnemy")));
}
} // namespace

// Looking through every object at once takes long enough to be felt, so each frame looks at a few thousand.
void Enemies::scan(uint32_t level) {
    if (level != indexedLevel) { release(); spawners.clear(); summoned.clear(); indexedLevel = level; cursor = 0; }
    const int32_t count = FUObjectArray::GetNumElements();
    if (cursor >= count) cursor = 0;
    if (cursor == 0) {
        savableClass = World::base();
        spawnerClass = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Game/Enemies/EnemySpawner.EnemySpawner_C"));
        std::erase_if(spawners, [](auto& s) { return !s.second.Get(); });
        std::erase_if(summoned, [](auto& s) { return !s.second.Get(); });
    }
    for (const int32_t end = std::min(count, cursor + 4000); cursor < end; ++cursor) {
        auto* item = FUObjectArray::IndexToObject(cursor);
        if (!item || item->IsUnreachable() || item->IsPendingKill()) continue;
        auto* o = static_cast<UObject*>(item->GetUObject());
        if (!o || !o->GetClassPrivate()) continue;
        const bool spawner = spawnerClass && o->GetClassPrivate()->IsChildOf(spawnerClass);
        if (onSavable && savableClass && o->GetClassPrivate()->IsChildOf(savableClass) && !o->HasAnyFlags(static_cast<EObjectFlags>(RF_ClassDefaultObject | RF_ArchetypeObject))) {
            uint32_t h = 2166136261u;
            for (auto c : o->GetFullName()) h = (h ^ static_cast<uint32_t>(c)) * 16777619u;
            onSavable(o, h);
            if (!spawner) continue;
        }
        if (!spawner && !(enemyClass() && o->GetClassPrivate()->IsChildOf(enemyClass()))) continue;
        if (o->HasAnyFlags(static_cast<EObjectFlags>(RF_ClassDefaultObject | RF_ArchetypeObject))) continue;
        const auto name = o->GetFullName();
        uint32_t h = 2166136261u;
        for (auto c : name) h = (h ^ static_cast<uint32_t>(c)) * 16777619u;
        if (!spawner) {
            if (objectProperty(o, STR("OwningSpawner"))) continue;
            // Names given while playing end in a number counting down from 2^31, and differ between the games.
            const auto tail = name.rfind(STR('_'));
            if (tail != StringType::npos && name.size() - tail == 11 && name.compare(tail + 1, 3, STR("214")) == 0) { summoned[h] = FWeakObjectPtr(o); continue; }
        }
        spawners[h] = FWeakObjectPtr(o);
    }
}

std::vector<UObject*> Enemies::all() {
    std::vector<UObject*> out;
    for (auto& [id, s] : spawners) if (UObject* e = managedEnemy(s)) out.push_back(e);
    for (auto& [id, s] : summoned) if (UObject* e = s.Get()) out.push_back(e);
    return out;
}

std::vector<EnemyBatch> Enemies::report(double now, uint32_t level, const std::vector<Vec3>& players) {
    std::vector<std::pair<float, EnemyBatch::Enemy>> found;
    for (auto& [id, spawner] : spawners) {
        AActor* e = managedEnemy(spawner);
        if (!e) continue;
        const Vec3 at = toVec(e->K2_GetActorLocation());
        if (at.length() < 1) continue; // made, but not placed in the level yet
        float d = 1e9f;
        for (const auto& p : players) d = std::min(d, (p - at).length());
        // One already being sent is kept a little longer, so that it does not come and go at the edge.
        if (d >= (seen.count(id) ? kEnemyRange * 1.25f : kEnemyRange)) { seen.erase(id); continue; }
        auto& was = seen[id];
        if (was.enemy.Get() != e) was = {FWeakObjectPtr(e), at, {}, 0};
        was.pos = at;
        found.push_back({d, {id, at, wrapDegrees(static_cast<float>(e->K2_GetActorRotation().GetYaw())), flag(e, STR("bDead")), hpOf(e) ? *hpOf(e) : 0}});
    }
    // The nearest first: when there are too many for a few packets, the far ones are left out.
    std::sort(found.begin(), found.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    if (found.size() > 4 * EnemyBatch::kMax) found.resize(4 * EnemyBatch::kMax);
    std::vector<EnemyBatch> out;
    for (auto& [d, e] : found) {
        if (out.empty() || out.back().enemies.size() == EnemyBatch::kMax) { out.emplace_back(); out.back().level = level; out.back().sent = now; }
        out.back().enemies.push_back(e);
    }
    return out;
}

std::vector<EnemyAnim> Enemies::animations(double now) {
    std::vector<EnemyAnim> out;
    for (auto& [id, s] : seen) {
        UObject* e = s.enemy.Get();
        UObject* anim = e ? animInstance(e) : nullptr;
        if (!anim) continue;
        Call current(anim, STR("GetCurrentActiveMontage"));
        UObject* montage = current.run() ? current.get<UObject*>(STR("ReturnValue")) : nullptr;
        float position = 0;
        if (montage) { Call where(anim, STR("Montage_GetPosition")); where.set(STR("Montage"), montage); if (where.run()) position = where.get<float>(STR("ReturnValue")); }
        const std::string name = montage ? pathOf(montage) : std::string{};
        const bool again = name == s.montage && position + 0.05f < s.position; // the same one, from the start
        s.position = position;
        // A short animation played over and over is a pose being held. Say so once, and again now and then for
        // players who came later, rather than at every turn of it.
        if (again) { s.repeats = now - s.began < 2 ? s.repeats + 1 : 0; s.began = now; }
        const bool hold = s.repeats >= 3 && name == s.montage && !name.empty();
        if (name != s.montage) { s.repeats = 0; s.began = now; }
        if (hold ? s.holding && now - s.told < 4 : name == s.montage && !again) continue;
        s.holding = hold;
        s.told = now;
        s.montage = name;
        float rate = 1;
        if (montage) { Call pace(anim, STR("Montage_GetPlayRate")); pace.set(STR("Montage"), montage); if (pace.run()) rate = pace.get<float>(STR("ReturnValue")); }
        if (!EnemyAnim::allowed(name)) continue;
        out.push_back({now, id, name, std::max(position, 0.f), std::clamp(rate, 0.05f, 10.f), hold});
        ++animsSent;
    }
    return out;
}

void Enemies::receive(const EnemyAnim& anim) { if (waiting.size() < 500) waiting.push_back(anim); }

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
    if (batch.sent > 0) clock.heard(batch.sent, now);
    if (batch.level != indexedLevel) return;
    for (const auto& e : batch.enemies) {
        auto& t = tracks[e.id];
        if (!e.dead && now - t.diedAt < 2) continue; // sent before it died, arrived after
        if (e.dead) t.diedAt = now;
        if (!e.dead) t.motion.push({batch.sent, e.pos, {}, e.yaw});
        t.heard = now;
        t.dead = e.dead;
        t.hostHp = e.hp;
    }
}

void Enemies::follow(double now, uint32_t level) {
    stats = {};
    const double show = shownNow = clock.show(now);
    float first = 0, gap = 0;
    for (auto it = tracks.begin(); it != tracks.end();) {
        auto& t = it->second;
        const auto s = spawners.find(it->first);
        AActor* e = s == spawners.end() ? nullptr : managedEnemy(s->second);
        if (now - t.heard > 1) { // out of the host's range: this game runs it again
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
        // At 0,0,0: in a part of the map this game has not loaded. The game will place it when it does.
        if (e && toVec(e->K2_GetActorLocation()).length() < 1) { ++stats.unplaced; ++it; continue; }
        Interpolator::Sample want;
        if (e && t.motion.sample(show, want)) {
            if (t.enemy.Get() != e) { t.enemy = e; t.killed = false; t.killTries = 0; t.nextKill = 0; t.firstGap = -1; t.hp = -1; }
            ++stats.matched;
            const float off = (toVec(e->K2_GetActorLocation()) - want.pos).length();
            if (t.firstGap < 0) t.firstGap = off;
            first += t.firstGap; gap += off;
            if (off > stats.farthest && !t.dead) { stats.farthest = off; stats.which = it->first; }
            if (t.dead && !flag(e, STR("bDead")) && now >= t.nextKill && t.killTries < 4) {
                t.killed = true;
                t.nextKill = now + 1;
                if (t.killTries++ == 0) { ++kills; lastKill = it->first; }
                // Some, far from any player, do not die when told to. They must not stay as ghosts.
                if (t.killTries < 4) Call(e, STR("Kill")).run();
                else { e->SetActorHiddenInGame(true); e->SetActorEnableCollision(false); setAIDisabled(e, true); ++ghosts; }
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
                if (!t.hold.empty()) {
                    UObject* anim = animInstance(e);
                    Call current(anim, STR("GetCurrentActiveMontage"));
                    if (anim && current.run() && !current.get<UObject*>(STR("ReturnValue")))
                        if (UObject* pose = loadAsset(StringType(t.hold.begin(), t.hold.end()).c_str())) Call(anim, STR("Montage_Play")).set(STR("MontageToPlay"), pose).set(STR("InPlayRate"), t.holdRate).set(STR("bStopAllMontages"), true).run();
                }
                // Its legs move by its own speed, which nothing else sets while its AI rests.
                if (UObject* legs = objectProperty(e, STR("CharacterMovement"))) {
                    struct F3 { float x, y, z; };
                    if (auto* v = legs->GetValuePtrByPropertyNameInChain<F3>(STR("Velocity"))) *v = {want.vel.x, want.vel.y, want.vel.z};
                }
            }
        }
        ++it;
    }
    // Animations start at their own moment of the host's time, together with the movement shown.
    std::erase_if(waiting, [&](const EnemyAnim& a) {
        if (a.sent > show) return false;
        const auto t = tracks.find(a.id);
        UObject* e = t == tracks.end() ? nullptr : t->second.enemy.Get();
        if (!e || !t->second.driven || show - a.sent > 3) return true;
        UObject* anim = animInstance(e);
        t->second.hold = a.hold ? a.montage : std::string{};
        t->second.holdRate = a.rate;
        if (a.hold) return true;
        if (a.montage.empty()) { Call(anim, STR("Montage_Stop")).set(STR("InBlendOutTime"), 0.2f).run(); return true; }
        UObject* montage = loadAsset(StringType(a.montage.begin(), a.montage.end()).c_str());
        if (!montage || montage->GetClassPrivate()->GetName() != STR("AnimMontage")) { ++animsFailed; return true; }
        Call play(anim, STR("Montage_Play"));
        play.set(STR("MontageToPlay"), montage).set(STR("InPlayRate"), a.rate).set(STR("InTimeToStartMontageAt"), a.position + static_cast<float>(show - a.sent) * a.rate).set(STR("bStopAllMontages"), true);
        play.run() && play.get<float>(STR("ReturnValue")) > 0 ? ++animsPlayed : ++animsFailed;
        return true;
    });
    if (stats.matched) { stats.firstGap = first / stats.matched; stats.gap = gap / stats.matched; }
}

void Enemies::record(std::ostream& out, double at) {
    auto line = [&](uint32_t id, UObject* e) {
        if (!e || flag(e, STR("bDead"))) return;
        const Vec3 v = toVec(static_cast<AActor*>(e)->K2_GetActorLocation());
        out << std::format("{:.4f},{},{:.1f},{:.1f},{:.1f}\n", at, id, v.x, v.y, v.z);
    };
    for (auto& [id, s] : seen) line(id, s.enemy.Get());
    for (auto& [id, t] : tracks) if (t.driven) line(id, t.enemy.Get());
}

uint32_t Enemies::idOf(UObject* enemy) {
    if (!enemy) return 0;
    for (auto& [id, s] : seen) if (s.enemy.Get() == enemy) return id;
    for (auto& [id, t] : tracks) if (t.driven && t.enemy.Get() == enemy) return id;
    return 0;
}
UObject* Enemies::synced(uint32_t id) { const auto t = tracks.find(id); return t != tracks.end() && t->second.driven ? t->second.enemy.Get() : nullptr; }

std::string Enemies::describe(uint32_t id) {
    const auto s = spawners.find(id);
    AActor* e = s == spawners.end() ? nullptr : managedEnemy(s->second);
    if (!e) return std::to_string(id) + " is gone";
    const auto n = e->GetName();
    return std::to_string(id) + " " + std::string(n.begin(), n.end()) + (flag(e, STR("bDead")) ? " dead" : " alive") + (hpOf(e) ? " hp " + std::to_string(int(*hpOf(e))) : "") + " at " + std::to_string(int(toVec(static_cast<AActor*>(e)->K2_GetActorLocation()).x)) + " " + std::to_string(int(toVec(static_cast<AActor*>(e)->K2_GetActorLocation()).y)) + " " + std::to_string(int(toVec(static_cast<AActor*>(e)->K2_GetActorLocation()).z)) + (objectProperty(e, STR("RootComponent")) ? "" : " no root") + (tracks.count(id) ? " track " + std::string(tracks[id].driven ? "driven" : "not driven") + (tracks[id].dead ? " dead" : "") : "");
}

std::optional<Vec3> Enemies::home(Vec3 near_, const std::string& kind) {
    std::optional<Vec3> best;
    for (auto& [id, w] : spawners) {
        UObject* s = w.Get();
        UObject* data = s ? objectProperty(s, STR("EnemyData")) : nullptr;
        if (!data || data->GetName().find(StringType(kind.begin(), kind.end())) == StringType::npos) continue;
        const Vec3 at = toVec(static_cast<AActor*>(s)->K2_GetActorLocation());
        if (at.length() > 1 && (!best || (at - near_).length() < (*best - near_).length())) best = at;
    }
    return best;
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
    waiting.clear();
    clock.reset();
}

namespace {
constexpr float kBodyHealth = 10'000.f;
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

UClass* World::base() { return UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Game/Blueprints/SaveSystem/SavableActor.SavableActor_C")); }

// Only ways through the level. The same base class also keeps quests, keys, runes, bosses and enemy spawners, and one
// player's record of those must never overwrite another's.
bool World::shared(UObject* o) {
    const auto name = o->GetClassPrivate()->GetName();
    auto has = [&](const TCHAR* word) { return name.find(word) != StringType::npos; };
    for (const auto* never : {STR("Spawner"), STR("Quest"), STR("Boss"), STR("Key"), STR("Pickup"), STR("Item"), STR("Chest"), STR("Shop"), STR("Challenge"), STR("challenge")}) if (has(never)) return false;
    for (const auto* way : {STR("Door"), STR("Gate"), STR("SecretWall"), STR("Lever"), STR("Elevator"), STR("Lift"), STR("Barricade"), STR("Breakable"), STR("Bridge")}) if (has(way)) return true;
    return false;
}

void World::start() {
    stop();
    active = this;
    if (hooked) return;
    hooked = true;
    Hook::FCallbackOptions o;
    o.OwnerModName = STR("QDParty");
    o.HookName = STR("World");
    static const FName record(STR("Save Data Index to World Save"), FNAME_Add);
    Hook::RegisterProcessLocalScriptFunctionPreCallback([](auto&, UObject* self, FFrame& frame, void*) {
        UFunction* f = frame.Node();
        if (!active || active->applying || !f || f->GetNamePrivate() != record || !frame.Locals()) return;
        FProperty* i = f->FindProperty(FName(STR("Index"), FNAME_Find));
        FProperty* d = f->FindProperty(FName(STR("Data"), FNAME_Find));
        if (!i || !d || i->GetSize() != 4 || d->GetSize() != 4 || !shared(self)) return;
        active->made.push_back({FWeakObjectPtr(self), *reinterpret_cast<const int32*>(frame.Locals() + i->GetOffset_Internal()), *reinterpret_cast<const int32*>(frame.Locals() + d->GetOffset_Internal())});
    }, o);
}

void World::stop() { active = nullptr; made.clear(); waiting.clear(); all.clear(); }
void World::found(UObject* o, uint32_t id) { objects[id] = FWeakObjectPtr(o); }

void World::remember(const WorldChange& c) {
    std::erase_if(all, [&](const WorldChange& x) { return x.level == c.level && x.id == c.id && x.index == c.index; });
    if (all.size() < 4000) all.push_back(c);
}

std::vector<WorldChange> World::changes(uint32_t level) {
    std::vector<WorldChange> out;
    for (auto& m : made) if (UObject* o = m.who.Get(); o && m.value != 0) { // zeros are written while loading; nothing opened is ever sent as shut
        WorldChange c; c.level = level; c.index = m.index; c.value = m.value; c.id = 2166136261u;
        for (auto ch : o->GetFullName()) c.id = (c.id ^ static_cast<uint32_t>(ch)) * 16777619u;
        remember(c); out.push_back(c); ++sent; last = c.id;
    }
    made.clear();
    return out;
}

void World::receive(const WorldChange& c) {
    if (c.value == 0) return;
    remember(c);
    std::erase_if(waiting, [&](const WorldChange& x) { return x.level == c.level && x.id == c.id && x.index == c.index; });
    waiting.push_back(c);
}

void World::apply(uint32_t level) {
    if (waiting.empty()) return;
    std::erase_if(waiting, [&](const WorldChange& c) {
        if (c.level != level) return false;
        const auto at = objects.find(c.id);
        UObject* o = at == objects.end() ? nullptr : at->second.Get();
        if (!o || !shared(o)) return false; // not loaded yet: it stays until it is
        applying = true;
        const bool ok = Call(o, STR("Save Data Index to World Save")).set(STR("Index"), c.index).set(STR("Data"), c.value).run();
        if (ok) Call(o, STR("RestoreFromSave")).run();
        applying = false;
        ++applied; last = c.id;
        return true;
    });
}

std::string World::test(Vec3 near_) {
    UObject* best = nullptr; float d = 1e9f;
    for (auto& [id, w] : objects) if (UObject* o = w.Get(); o && shared(o)) {
        const Vec3 at = toVec(static_cast<AActor*>(o)->K2_GetActorLocation());
        if (at.length() > 1 && (at - near_).length() < d) { best = o; d = (at - near_).length(); }
    }
    if (!best) return "nothing";
    Call(best, STR("Save Data Index to World Save")).set(STR("Index"), int32{0}).set(STR("Data"), int32{1}).run();
    const auto n = best->GetName();
    return std::string(n.begin(), n.end());
}

std::string World::look(uint32_t id) {
    const auto at = objects.find(id);
    UObject* o = at == objects.end() ? nullptr : at->second.Get();
    if (!o) return std::to_string(id) + " not loaded";
    Call get(o, STR("GetSavableActorDataAtIndex"));
    get.set(STR("Index"), int32{0});
    const bool ok = get.run();
    const auto n = o->GetName();
    return std::string(n.begin(), n.end()) + (ok ? " set " + std::to_string(get.get<bool>(STR("IsSet"))) + " value " + std::to_string(get.get<int32>(STR("Value"))) : " unreadable");
}

std::string World::census() {
    std::map<std::string, int> kinds;
    for (auto& [id, w] : objects) if (UObject* o = w.Get()) { const auto n = o->GetClassPrivate()->GetName(); ++kinds[(shared(o) ? "" : "(not shared) ") + std::string(n.begin(), n.end())]; }
    std::string s;
    for (auto& [n, k] : kinds) s += "\n  " + std::to_string(k) + " " + n;
    return s;
}

void Shots::start(bool host) {
    stop();
    hosting = host;
    active = this;
    if (hooked) return;
    hooked = true;
    Hook::FCallbackOptions o;
    o.OwnerModName = STR("QDParty");
    o.HookName = STR("ShotBegan");
    static const FName began(STR("ReceiveBeginPlay"), FNAME_Add);
    Hook::RegisterProcessEventPostCallback([](auto&, UObject* self, UFunction* f, void*) {
        if (active && !active->making && f && f->GetNamePrivate() == began) active->begin(self);
    }, o);
}

void Shots::stop() {
    for (auto& [id, c] : copies) if (auto* a = static_cast<AActor*>(c.actor.Get())) a->K2_DestroyActor();
    copies.clear(); begun.clear(); flying.clear(); struck.clear();
    active = nullptr;
}

void Shots::begin(UObject* o) {
    if (!o->IsA(actorClass())) return;
    static UClass* base = nullptr; // loaded together with the first enemy that shoots
    if (!base) base = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Game/Enemies/Shared/Enemy_Projectile_Base.Enemy_Projectile_Base_C"));
    if (base && o->GetClassPrivate()->IsChildOf(base)) begun.push_back(FWeakObjectPtr(o));
}

namespace {
struct F3 { float x, y, z; };
Vec3 shotVelocity(UObject* shot) {
    UObject* m = objectProperty(shot, STR("ProjectileMovement"));
    const auto* v = m ? m->GetValuePtrByPropertyNameInChain<F3>(STR("Velocity")) : nullptr;
    return v ? Vec3{v->x, v->y, v->z} : Vec3{};
}
FRotator along(Vec3 v) {
    const float deg = 57.29578f;
    return FRotator(std::atan2(v.z, std::sqrt(v.x * v.x + v.y * v.y)) * deg, std::atan2(v.y, v.x) * deg, 0);
}
}

// A shot's damage: the enemy fills it in after making the shot, so copies have to be told. Only the amount is copied,
// not its kind (fire, poison, ...).
float* shotDamage(UObject* shot) {
    auto* p = static_cast<FStructProperty*>(shot->GetPropertyByNameInChain(STR("Damage")));
    if (!p) return nullptr;
    for (FProperty* f : TFieldRange<FProperty>(p->GetStruct(), EFieldIterationFlags::None))
        if (f->GetName() == STR("DamageAmount") && f->GetSize() == sizeof(float)) return reinterpret_cast<float*>(p->ContainerPtrToValuePtr<uint8_t>(shot) + f->GetOffset_Internal());
    return nullptr;
}

Shots::Report Shots::report(double now, uint32_t level, Enemies& enemies) {
    Report out;
    std::erase_if(struck, [&](auto& s) { return now - s.second > 0.1; });
    for (auto& w : begun) if (UObject* o = w.Get()) {
        Shot s; s.actor = w; s.id = nextId++; s.pos = toVec(static_cast<AActor*>(o)->K2_GetActorLocation()); s.vel = shotVelocity(o);
        ShotSpawn m; m.sent = now; m.id = s.id; m.level = level; m.pos = s.pos; m.vel = s.vel; m.cls = pathOf(o->GetClassPrivate());
        bool shot = false;
        m.enemy = enemies.idOf(enemyBehind(o, shot));
        if (const float* d = shotDamage(o)) m.damage = std::clamp(*d, 0.f, 10'000.f);
        if (!ShotSpawn::allowedClass(m.cls)) continue;
        out.began.push_back(m); flying.push_back(s); ++count;
    }
    begun.clear();
    const bool send = now >= nextStates;
    if (send) nextStates = now + 1.0 / 30;
    std::erase_if(flying, [&](Shot& s) {
        UObject* o = s.actor.Get();
        const bool hit = o && flag(o, STR("AlreadyHit"));
        if (o && !hit) { s.pos = toVec(static_cast<AActor*>(o)->K2_GetActorLocation()); s.vel = shotVelocity(o); }
        if (!o || hit) { struck.push_back({s.pos, now}); out.ended.push_back({now, s.id}); return true; }
        if (send) {
            if (out.states.empty() || out.states.back().shots.size() == ShotStates::kMax) { out.states.emplace_back(); out.states.back().sent = now; }
            out.states.back().shots.push_back({s.id, s.pos, s.vel});
        }
        return false;
    });
    return out;
}

bool Shots::struckNear(Vec3 body) const { return std::any_of(struck.begin(), struck.end(), [&](auto& s) { return (s.first - body).length() < 300; }); }
void Shots::receive(const ShotSpawn& s) { if (copies.size() < 300) { auto& c = copies[s.id]; c.spawn = s; c.motion.push({s.sent, s.pos, s.vel, 0}); } }
void Shots::receive(const ShotStates& b) { for (const auto& s : b.shots) if (const auto c = copies.find(s.id); c != copies.end()) c->second.motion.push({b.sent, s.pos, s.vel, 0}); }
void Shots::receive(const ShotEnd& e) { if (const auto c = copies.find(e.id); c != copies.end()) c->second.end = e.sent; }

void Shots::follow(Game& game, double now, double show, uint32_t level, Enemies& enemies) {
    // What this game's own copy of a synced enemy fires on its own would be a second shot.
    for (auto& w : begun) if (UObject* o = w.Get()) { bool shot = false; if (enemies.idOf(enemyBehind(o, shot))) { static_cast<AActor*>(o)->K2_DestroyActor(); ++removed; } }
    begun.clear();
    for (auto it = copies.begin(); it != copies.end();) {
        Copy& c = it->second;
        if (c.spawn.level != level || show - c.spawn.sent > 60) { if (auto* a = static_cast<AActor*>(c.actor.Get())) a->K2_DestroyActor(); it = copies.erase(it); continue; }
        if (c.spawn.sent > show) { ++it; continue; }
        if (!c.made) {
            c.made = true;
            UObject* cls = show - c.spawn.sent < 1 ? loadAsset(StringType(c.spawn.cls.begin(), c.spawn.cls.end()).c_str()) : nullptr;
            AActor* world = game.pawn(now);
            static UClass* base = nullptr;
            if (!base) base = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Game/Enemies/Shared/Enemy_Projectile_Base.Enemy_Projectile_Base_C"));
            if (cls && world && base && cls->IsA(UClass::StaticClass()) && static_cast<UClass*>(cls)->IsChildOf(base)) {
                struct alignas(16) Transform { float rotation[4], position[4], scale[4]; };
                const float half = std::atan2(c.spawn.vel.y, c.spawn.vel.x) / 2;
                const Transform at{{0, 0, std::sin(half), std::cos(half)}, {c.spawn.pos.x, c.spawn.pos.y, c.spawn.pos.z, 0}, {1, 1, 1, 0}};
                UObject* statics = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/Engine.Default__GameplayStatics"));
                making = true;
                Call begin(statics, STR("BeginDeferredActorSpawnFromClass"));
                begin.set(STR("WorldContextObject"), static_cast<UObject*>(world)).set(STR("ActorClass"), cls).set(STR("SpawnTransform"), at).set(STR("CollisionHandlingOverride"), uint8_t{1}).set(STR("Owner"), enemies.synced(c.spawn.enemy));
                AActor* a = begin.run() ? begin.get<AActor*>(STR("ReturnValue")) : nullptr;
                if (a) {
                    Call(statics, STR("FinishSpawningActor")).set(STR("Actor"), a).set(STR("SpawnTransform"), at).run();
                    Call(objectProperty(a, STR("ProjectileMovement")), STR("SetComponentTickEnabled")).set(STR("bEnabled"), false).run();
                    if (float* d = shotDamage(a)) *d = c.spawn.damage;
                    c.actor = FWeakObjectPtr(a); ++count;
                }
                making = false;
            }
            if (!c.actor.Get()) ++failed;
        }
        auto* a = static_cast<AActor*>(c.actor.Get());
        const float gap = a && game.pawn(now) ? (toVec(a->K2_GetActorLocation()) - toVec(game.pawn(now)->K2_GetActorLocation())).length() : 1e9f;
        c.nearest = std::min(c.nearest, gap);
        if (!a || flag(a, STR("AlreadyHit")) || (c.released > 0 && now - c.released > 3)) { // hit something here, or is on its own
            if (trace) log(std::format(STR("test: shot {} ended: {}, released {:.2f} s ago, nearest to me {:.0f} cm"), it->first, a ? (flag(a, STR("AlreadyHit")) ? STR("hit") : STR("still flying")) : STR("gone"), c.released > 0 ? now - c.released : -1., c.nearest));
            it = copies.erase(it); continue;
        }
        if (c.released > 0) { ++it; continue; }
        Interpolator::Sample s;
        const bool over = c.end > 0 && show >= c.end;
        if (c.motion.sample(over ? c.end : show, s)) {
            FHitResult hit{};
            const Vec3 way = s.vel.length() > 1 ? s.vel : c.spawn.vel;
            a->K2_SetActorLocationAndRotation(toUnreal(s.pos), along(way), false, hit, true);
            if (over) {
                // The host's hit a wall, or another player. Fly on: here it meets that wall itself, or, if it was
                // this player and they were out of its way, goes past.
                if (UObject* m = objectProperty(a, STR("ProjectileMovement"))) {
                    if (auto* v = m->GetValuePtrByPropertyNameInChain<F3>(STR("Velocity"))) *v = {way.x, way.y, way.z};
                    Call(m, STR("SetComponentTickEnabled")).set(STR("bEnabled"), true).run();
                }
                c.released = now;
            }
        }
        ++it;
    }
}

void Shots::record(std::ostream& out, double at) const {
    auto line = [&](uint32_t id, UObject* o) { if (o) { const Vec3 v = toVec(static_cast<AActor*>(o)->K2_GetActorLocation()); out << std::format("{:.4f},{},{:.1f},{:.1f},{:.1f}\n", at, id, v.x, v.y, v.z); } };
    for (auto& s : flying) line(s.id, s.actor.Get());
    for (auto& [id, c] : copies) line(id, c.actor.Get());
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

void Targeting::update(Game& game, double now, const std::array<Player, kMaxPlayers>& players, Enemies* choose) {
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
            if (given[i] > 0 && *h < given[i] - 0.01f && onHurt && !(byShot && byShot(players[i].pos))) onHurt(static_cast<int>(i), given[i] - *h);
            *h = given[i] = kBodyHealth;
        }
        body->K2_SetActorLocationAndRotation(toUnreal(players[i].pos), facing(players[i].yaw), false, hit, true);
    }
    if (!anyone) { if (!choices.empty()) stop(); return; }
    if (!choose) return;
    for (UObject* e : choose->all()) {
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
