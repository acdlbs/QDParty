#include "game.hpp"
#include "looks.hpp"
#include "reflect.hpp"
#include <DynamicOutput/DynamicOutput.hpp>
#include <Unreal/FMemory.hpp>
#include <Unreal/FProperty.hpp>
#include <Unreal/Hooks/Hooks.hpp>
#include <Unreal/NameTypes.hpp>
#include <Unreal/UClass.hpp>
#include <Unreal/UFunction.hpp>
#include <Unreal/UObjectGlobals.hpp>
#include <Unreal/World.hpp>
#include <Unreal/FFrame.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <Unreal/Property/FBoolProperty.hpp>
#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <vector>

using namespace RC;
using namespace RC::Unreal;

namespace qdp {
namespace {
constexpr float kMeshYaw = -90.f; // the game's character meshes face +Y
constexpr float kHalfHeight = 90.f;
} // namespace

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
// "/Game/Folder/Name" is short for "/Game/Folder/Name.Name"
static UObject* loadNamed(const StringType& path) { return loadAsset((path + STR(".") + path.substr(path.rfind(STR('/')) + 1)).c_str()); }
static AActor* spawnPlain(AActor* beside, UClass* cls, const Transform& at) {
    // Not UE4SS's own spawn helpers: their FinishSpawningActor has UE5's layout and never returns the actor on 4.27.
    Call begin(gameplayStatics(), STR("BeginDeferredActorSpawnFromClass"));
    begin.set(STR("WorldContextObject"), static_cast<UObject*>(beside)).set(STR("ActorClass"), cls).set(STR("SpawnTransform"), at)
         .set(STR("CollisionHandlingOverride"), uint8_t{1}); // always spawn
    return begin.run() ? begin.get<AActor*>(STR("ReturnValue")) : nullptr;
}
static bool finishSpawn(AActor* a, const Transform& at) {
    Call finish(gameplayStatics(), STR("FinishSpawningActor"));
    if (!finish.set(STR("Actor"), a).set(STR("SpawnTransform"), at).run()) return false;
    a->SetActorEnableCollision(false);
    return true;
}
static bool attachTo(UObject* part, UObject* parent, FName socket, bool stay = false) { // stay: where it is now
    Call attach(part, STR("K2_AttachToComponent"));
    return attach.set(STR("Parent"), parent).set(STR("SocketName"), socket)
          .set(STR("LocationRule"), uint8_t(stay ? 1 : 2)).set(STR("RotationRule"), uint8_t(stay ? 1 : 2)).set(STR("ScaleRule"), uint8_t(stay ? 1 : 0)).run(); // 0 relative, 1 as in the world, 2 snap
}
UObject* gameplayStatics() { return UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/Engine.Default__GameplayStatics")); }
uint32_t nameHash(const StringType& s) { uint32_t h = 2166136261u; for (auto c : s) h = (h ^ static_cast<uint32_t>(c)) * 16777619u; return h; } // FNV-1a
uint32_t hashOf(UObject* o) { return nameHash(o->GetFullName()); }
bool setObject(UObject* o, const TCHAR* name, UObject* value) { auto** v = o ? valueOf<UObject*>(o, name) : nullptr; if (v) *v = value; return v != nullptr; }
Transform placed(Vec3 pos, Vec3 rot, Vec3 scale) {
    const float r = 3.14159265f / 360.f; // half, in radians
    const float sp = std::sin(rot.x * r), cp = std::cos(rot.x * r), sy = std::sin(rot.y * r), cy = std::cos(rot.y * r), sr = std::sin(rot.z * r), cr = std::cos(rot.z * r);
    return {{cr * sp * sy - sr * cp * cy, -cr * sp * cy - sr * cp * sy, cr * cp * sy - sr * sp * cy, cr * cp * cy + sr * sp * sy}, {pos.x, pos.y, pos.z, 0}, {scale.x, scale.y, scale.z, 0}};
}

#ifdef QDP_DEV
int dissect(const std::filesystem::path&, const std::vector<std::string>&, const std::function<UObject*(const TCHAR*)>&);
int Game::dissect(const std::filesystem::path& to, const std::vector<std::string>& load) { return qdp::dissect(to, load, loadAsset); }
#else
int Game::dissect(const std::filesystem::path&, const std::vector<std::string>&) { return 0; }
#endif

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

Game::Took Game::hurtLocalPlayer(double now, const Hurt& hurt, UObject* by, float& lost) {
    AActor* p = pawn(now);
    lost = 0;
    // As the game does it for its own hits: nothing hurts someone who lies on the ground, fell, or watches a scene.
    if (!p || (flag(p, STR("KnockedDown")) && !(hurt.flags & Hurt::EvenDown)) || (flag(p, STR("HasPitInvincibility")) && !(hurt.flags & Hurt::EvenFallen)) || flag(p, STR("IsDead")) || objectProperty(p, STR("CurrentCutsceneManager"))) return Took::Nothing;
    const auto* h = valueOf<float>(p, STR("Health"));
    const float before = h ? *h : 0;
    bool landed = false;
    if (hurt.flags & Hurt::Struck && hurt.amount > 0) {
        // Struck here by the game's own function, so armour, a parry, rings and the sound and shake of a hit are all this player's.
        // An enemy this game does not have cannot be parried; the game wants somebody to have done it, so it was the player.
        Hurt own = hurt;
        if (!by) own.flags &= ~Hurt::Blockable;
        if (!strike(p, by ? by : p, own, by ? toVec(static_cast<AActor*>(by)->K2_GetActorLocation()) + hurt.from : Vec3{}, landed)) { log(STR("the player could not be struck")); return Took::Nothing; }
        lost = h ? before - *h : 0;
        if (!landed) return Took::Blocked;
        if (!h || *h > 0) giveEffects(p, hurt.effects);
        return Took::Hurt;
    }
    if (hurt.amount > 0 && !Call(p, STR("AddAmountTOHealth")).set(STR("Amount"), -hurt.amount).run()) log(STR("the player could not be hurt"));
    lost = h ? before - *h : 0;
    // That only lowers the number; what the game's own hits do at zero has to follow.
    if (h && *h <= 0) { Call(p, STR("Kill")).run(); return Took::Hurt; }
    giveEffects(p, hurt.effects);
    return Took::Hurt;
}

std::string Game::levelName(double now) {
    AActor* p = pawn(now);
    UWorld* w = p ? p->GetWorld() : nullptr;
    if (!w) return {};
    const auto n = w->GetName();
    return std::string(n.begin(), n.end());
}
Game::Tint Game::tint(int player) {
    static constexpr Tint all[] = {{0.95f, 0.8f, 0.2f}, {0.32f, 0.66f, 1.f}, {0.42f, 0.88f, 0.36f}, {0.86f, 0.46f, 1.f}}; // gold, blue, green, violet
    return all[std::clamp(player, 0, 3)];
}
std::optional<Aim> Game::aim(double now) {
    AActor* p = pawn(now);
    UObject* camera = objectProperty(controller.Get(), STR("PlayerCameraManager"));
    Call from(camera, STR("GetCameraLocation")), way(camera, STR("GetCameraRotation"));
    if (!p || !from.run() || !way.run()) return std::nullopt;
    Aim a; a.from = from.get<Vec3>(STR("ReturnValue"));
    const Vec3 r = way.get<Vec3>(STR("ReturnValue")) * 0.01745329f; // pitch, yaw
    a.way = {std::cos(r.x) * std::cos(r.y), std::cos(r.x) * std::sin(r.y), std::sin(r.x)};
    a.reach = 20'000;
    Call trace(UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/Engine.Default__KismetSystemLibrary")), STR("LineTraceSingle"));
    trace.set(STR("WorldContextObject"), static_cast<UObject*>(p)).set(STR("Start"), a.from).set(STR("End"), a.from + a.way * a.reach).set(STR("TraceChannel"), uint8_t{0}).set(STR("bTraceComplex"), true).set(STR("bIgnoreSelf"), true);
    if (trace.run() && trace.get<bool>(STR("ReturnValue"))) {
        auto* hit = static_cast<FStructProperty*>(trace.function()->FindProperty(FName(STR("OutHit"), FNAME_Find)));
        UStruct* type = hit ? static_cast<UStruct*>(hit->GetStruct()) : nullptr;
        FProperty* place = nullptr;
        if (type) for (FProperty* m : TFieldRange<FProperty>(type, EFieldIterationFlags::None)) if (m->GetName() == STR("ImpactPoint")) place = m;
        if (place && place->GetSize() == sizeof(Vec3)) { Vec3 at; std::memcpy(&at, trace.raw(STR("OutHit")) + place->GetOffset_Internal(), sizeof at); a.reach = (at - a.from).length(); }
    }
    return a;
}
void Game::sound(double now, const TCHAR* path) {
    AActor* p = pawn(now);
    UObject* s = p ? loadAsset(path) : nullptr;
    if (s) Call(gameplayStatics(), STR("PlaySound2D")).set(STR("WorldContextObject"), static_cast<UObject*>(p)).set(STR("Sound"), s).set(STR("VolumeMultiplier"), 1.f).set(STR("PitchMultiplier"), 1.f).run();
}
bool Game::pressed(double now, const wchar_t* key) {
    if (!pawn(now)) return false;
    struct Key { FName name; void* details[2]{}; } k; // FKey
    static_assert(sizeof(Key) == 24);
    k.name = FName(key, FNAME_Add);
    Call c(controller.Get(), STR("WasInputKeyJustPressed"));
    c.set(STR("Key"), k);
    return c.run() && c.get<bool>(STR("ReturnValue"));
}
bool Game::holding(double now, const TCHAR* action, bool& pad) {
    AActor* p = pawn(now);
    static UObject* const input = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/FB_Utils.Default__FB_InputSubsystem"));
    if (!p || !input) return false;
    Call c(input, STR("IsInputActionKeyDown"));
    c.set(STR("WorldContextObject"), static_cast<UObject*>(p)).set(STR("Action"), FName(action, FNAME_Add));
    if (!c.run() || !c.get<bool>(STR("ReturnValue"))) return false;
    pad = c.get<bool>(STR("bIsGamepadKey"));
    return true;
}
std::string Game::keyFor(double now, const TCHAR* action, bool pad) {
    struct Key { FName name; void* details[2]; }; // FKey
    struct List { Key* data; int32 num, max; };
    Call find(gameplayStatics(), STR("GetGameInstance"));
    find.set(STR("WorldContextObject"), static_cast<UObject*>(pawn(now)));
    if (!pawn(now) || !find.run()) return {};
    Call c(find.get<UObject*>(STR("ReturnValue")), STR("Get Current Bindings For Action"));
    c.set(STR("Input"), FName(action, FNAME_Add)).set(STR("Gamepad"), pad);
    if (!c.run()) return {};
    const auto keys = c.get<List>(STR("Bindings"));
    for (int32 i = 0; keys.data && i < std::min(keys.num, 4); ++i) {
        const auto w = keys.data[i].name.ToString();
        std::string n(w.begin(), w.end());
        if (n.empty() || n == "None") continue;
        static const std::map<std::string, std::string> known{{"Gamepad_FaceButton_Bottom", "A"}, {"Gamepad_FaceButton_Right", "B"}, {"Gamepad_FaceButton_Left", "X"}, {"Gamepad_FaceButton_Top", "Y"}, {"Gamepad_LeftShoulder", "LB"}, {"Gamepad_RightShoulder", "RB"},
            {"Gamepad_LeftTrigger", "LT"}, {"Gamepad_RightTrigger", "RT"}, {"Gamepad_LeftThumbstick", "Left stick"}, {"Gamepad_RightThumbstick", "Right stick"}, {"Gamepad_DPad_Up", "D-pad up"}, {"Gamepad_DPad_Down", "D-pad down"}, {"Gamepad_DPad_Left", "D-pad left"}, {"Gamepad_DPad_Right", "D-pad right"},
            {"LeftMouseButton", "Left mouse"}, {"RightMouseButton", "Right mouse"}, {"MiddleMouseButton", "Middle mouse"}, {"ThumbMouseButton", "Mouse 4"}, {"ThumbMouseButton2", "Mouse 5"}, {"SpaceBar", "Space"}, {"LeftShift", "Shift"}, {"LeftControl", "Ctrl"}, {"LeftAlt", "Alt"}};
        const auto k = known.find(n);
        return k != known.end() ? k->second : n;
    }
    return {};
}
void Game::takeInput(double now, bool on) {
    if (AActor* p = pawn(now)) Call(p, on ? STR("DisableInput") : STR("EnableInput")).set(STR("PlayerController"), controller.Get()).run();
}

void Game::refresh(double now) {
    AActor* p = pawn(now);
    Call(p, STR("RefreshChargeCounts")).set(STR("Refill"), true).run();
    Call(p, STR("HealToFull")).run();
    Call(p, STR("CureAllNegativeEffects")).run();
}

void Game::keepRunning(double now) {
    AActor* p = pawn(now);
    if (!p) return;
    Call paused(gameplayStatics(), STR("IsGamePaused"));
    paused.set(STR("WorldContextObject"), static_cast<UObject*>(p));
    if (paused.run() && paused.get<bool>(STR("ReturnValue"))) Call(gameplayStatics(), STR("SetGamePaused")).set(STR("WorldContextObject"), static_cast<UObject*>(p)).set(STR("bPaused"), false).run();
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

namespace {
uint32_t nameHash(UObject* o) { uint32_t h = 2166136261u; for (auto c : o->GetName()) h = (h ^ static_cast<uint32_t>(c)) * 16777619u; return h; }
} // namespace

UObject* Game::areaManager(double now) {
    AActor* p = pawn(now);
    if (!p) return nullptr;
    if (UObject* m = areas.Get()) return m;
    UObject* util = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/QueensDomain.Default__FS_LevelManager"));
    Call get(util, STR("GetLevelManager"));
    if (!util || !get.set(STR("WorldContextObject"), static_cast<UObject*>(p)).run()) return nullptr;
    UObject* m = get.get<UObject*>(STR("ReturnValue"));
    areas = FWeakObjectPtr(m);
    return m;
}
uint32_t Game::area(double now) { UObject* m = areaManager(now); UObject* a = m ? objectProperty(m, STR("ActiveList")) : nullptr; return a ? nameHash(a) : 0; }
bool Game::loadingArea(double now) {
    Call busy(areaManager(now), STR("IsProcessingLevelChanges"));
    return busy.set(STR("WorldContextObject"), static_cast<UObject*>(pawn(now))).run() && busy.get<bool>(STR("ReturnValue"));
}
bool Game::enterArea(double now, uint32_t wanted) {
    UObject* m = areaManager(now);
    if (!m) return false;
    std::vector<UObject*> lists; UObjectGlobals::FindAllOf(STR("FS_LevelList"), lists);
    for (UObject* l : lists) if (nameHash(l) == wanted) { // as the game's own teleport does it
        UObject* me = pawn(now);
        if (!Call(m, STR("RunPriorityLoad")).set(STR("WorldContextObject"), me).set(STR("List"), l).set(STR("bMoveToTriggerListAfterFinished"), true).run()) return false;
        return Call(m, STR("ClearTriggerLevelLists")).set(STR("WorldContextObject"), me).run();
    }
    return false;
}

void Game::walk(double now, Vec3 way) {
    struct F3 { float x, y, z; };
    Call(pawn(now), STR("AddMovementInput")).set(STR("WorldDirection"), F3{way.x, way.y, way.z}).set(STR("ScaleValue"), 1.f).set(STR("bForce"), true).run();
}
void Game::look(double now, Vec3 at) {
    AActor* p = pawn(now);
    if (!p) return;
    const auto eyes = aim(now);
    const Vec3 d = at - (eyes ? eyes->from : toVec(p->K2_GetActorLocation()));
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

void Game::setHealth(double now, float health) { if (AActor* p = pawn(now)) if (auto* h = valueOf<float>(p, STR("Health"))) *h = health; }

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
    if (const auto* h = valueOf<float>(p, STR("Health"))) s.health = *h;
    if (const auto* h = valueOf<float>(p, STR("BaseHealth"))) s.maxHealth = std::max(*h, s.health);
    Call velocity(p, STR("GetVelocity"));
    struct F3 { float x, y, z; };
    if (velocity.run()) { const auto v = velocity.get<F3>(STR("ReturnValue")); s.vel = {v.x, v.y, v.z}; }
    if (const auto* at = valueOf<float>(p, STR("LastAttackTime"))) s.lastAttack = *at;
    Call falling(objectProperty(p, STR("CharacterMovement")), STR("IsFalling"));
    s.watching = objectProperty(p, STR("CurrentCutsceneManager")) != nullptr || flag(p, STR("Grabbed")); // the Queen's orb: a scene of its own
    if (falling.run()) s.falling = falling.get<bool>(STR("ReturnValue"));
    if (UWorld* w = p->GetWorld()) {
        uint32_t h = 2166136261u; // FNV-1a
        for (auto c : w->GetName()) h = (h ^ static_cast<uint32_t>(c)) * 16777619u;
        s.level = h;
    }
    return s;
}

bool TeammateBody::spawn(AActor* beside, Vec3 pos, float yaw) {
    const Look& l = kLooks[look];
    auto* cls = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.SkeletalMeshActor"));
    UObject* mesh = loadNamed(l.mesh);
    if (!cls || !mesh) { log(STR("a teammate's character could not be loaded")); return false; }
    const float half = yaw * 3.14159265f / 360.f;
    const Transform at{{0, 0, std::sin(half), std::cos(half)}, {pos.x, pos.y, pos.z, 0}, {l.scale, l.scale, l.scale, 0}};
    AActor* a = spawnPlain(beside, cls, at);
    if (!a) { log(STR("a teammate's character could not be made")); return false; }
    actor = a;
    if (!finishSpawn(a, at)) { log(STR("the character's spawn could not be finished")); remove(); return false; }
    UObject* body = objectProperty(a, STR("SkeletalMeshComponent"));
    if (!Call(body, STR("SetSkeletalMesh")).set(STR("NewMesh"), mesh).set(STR("bReinitPose"), true).run()) { log(STR("the character's mesh could not be set")); remove(); return false; }
    for (int32 i = 0; i < static_cast<int32>(l.materials.size()); ++i) if (l.materials[i]) if (UObject* m = loadNamed(l.materials[i])) Call(body, STR("SetMaterial")).set(STR("ElementIndex"), i).set(STR("Material"), m).run();
    for (size_t i = 0; i < l.pieces.size(); ++i) if (l.pieces[i].mesh) wear(i, beside, l.pieces[i].mesh, l.pieces[i].socket, l.pieces[i].fitted);
    if (look == 0) {
        static const wchar_t* const helmets[] = {L"Josami_Head_00_SM", L"Josami_Head_01_SM", L"Josami_Head_02_SM", L"Josami_Head_03_SM"};
        wear(0, beside, (STR("/Game/Enemies/JosamiKnight_00/Josami24/Equipment/") + StringType(helmets[std::clamp(player, 0, 3)])).c_str(), L"head_xSocket");
    }
    if (l.skin) dress(beside, l.skin);
    colour(kTint);
    lookShown = look; playerShown = player;
    log(STR("a teammate is in the level"));
    return true;
}

// Shows another mesh that follows this one's bones, and hides this one.
void TeammateBody::dress(AActor* beside, const wchar_t* skin) {
    auto* cls = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.SkeletalMeshActor"));
    UObject* mesh = loadNamed(skin);
    UObject* body = objectProperty(actor.Get(), STR("SkeletalMeshComponent"));
    const Transform at{{0, 0, 0, 1}, {0, 0, 0, 0}, {1, 1, 1, 0}};
    AActor* a = cls && mesh ? spawnPlain(beside, cls, at) : nullptr;
    if (!a) { log(STR("a character could not be dressed")); return; }
    worn[3] = a;
    if (!finishSpawn(a, at)) return;
    UObject* seen = objectProperty(a, STR("SkeletalMeshComponent"));
    Call(seen, STR("SetSkeletalMesh")).set(STR("NewMesh"), mesh).set(STR("bReinitPose"), true).run();
    if (!attachTo(seen, body, FName())) { log(STR("a character's clothes could not be attached")); return; }
    Call follow(seen, STR("SetMasterPoseComponent"));
    if (!follow.set(STR("NewMasterBoneComponent"), body).set(STR("bForceUpdate"), true).run()) { log(STR("a character's clothes do not follow")); return; }
    if (auto* tick = valueOf<uint8_t>(body, STR("VisibilityBasedAnimTickOption"))) *tick = 0; // it has to move while hidden
    Call(body, STR("SetHiddenInGame")).set(STR("NewHidden"), true).set(STR("bPropagateToChildren"), false).run();
}

void TeammateBody::colour(float much) {
    const auto t = Game::tint(player);
    static constexpr float even[] = {1.4f, 2.f, 1.f, 1.6f}; // as strong to the eye
    much *= even[std::clamp(player, 0, 3)] * (look == 0 ? 1.f : 0.22f); // the others are told apart by what they are; their materials take the colour far more strongly
    const Vec3 c = Vec3{t.r * t.r * t.r, t.g * t.g * t.g, t.b * t.b * t.b} * much; // cubed: stronger colours, or blue looks like plain steel
    const auto dye = [&](UObject* part) {
        Call(part, STR("SetVectorParameterValueOnMaterials")).set(STR("ParameterName"), FName(STR("ColorChange"), FNAME_Add)).set(STR("ParameterValue"), c).run();
    };
    dye(objectProperty(actor.Get(), STR("SkeletalMeshComponent")));
    for (size_t i = 0; i < worn.size(); ++i) if (UObject* a = worn[i].Get()) dye(objectProperty(a, i == 3 ? STR("SkeletalMeshComponent") : STR("StaticMeshComponent")));
}

void TeammateBody::play(const wchar_t* name, bool loop, float rate) {
    UObject* mesh = objectProperty(actor.Get(), STR("SkeletalMeshComponent"));
    if (name != clip || !loop) {
        UObject* anim = loadNamed(name[0] == L'/' ? StringType(name) : StringType(kLooks[look].clips) + name);
        if (!anim) return;
        Call(mesh, STR("PlayAnimation")).set(STR("NewAnimToPlay"), anim).set(STR("bLooping"), loop).run();
        clip = name;
    }
    Call(mesh, STR("SetPlayRate")).set(STR("Rate"), rate).run();
}

void TeammateBody::show(Game& game, double now, Vec3 pos, float yaw, const Pose& pose) {
    if (look < 0 || look >= kLookCount) look = 0;
    if (lookShown >= 0 && (look != lookShown || player != playerShown)) { remove(); nextTry = 0; } // chose another
    const Look& l = kLooks[look];
    pos.z -= kHalfHeight; // a pawn's position is its middle, a mesh's its feet
    auto* a = static_cast<AActor*>(actor.Get());
    if (!a) {
        AActor* beside = game.pawn(now);
        if (!beside || now < nextTry) return;
        nextTry = now + 5.0;
        clip = nullptr;
        attacksShown = pose.attacks;
        LARGE_INTEGER a, b, f; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a);
        spawn(beside, pos, yaw + kMeshYaw);
        QueryPerformanceCounter(&b);
        log(STR("a teammate appears as ") + StringType(kLooks[look].key, kLooks[look].key + std::strlen(kLooks[look].key)) + STR(", took ") + std::to_wstring((b.QuadPart - a.QuadPart) * 1000 / f.QuadPart) + STR(" ms"));
        return;
    }
    FHitResult hit{};
    a->K2_SetActorLocationAndRotation(toUnreal(pos), facing(yaw + kMeshYaw), false, hit, true);
    const float speed = std::sqrt(pose.vel.x * pose.vel.x + pose.vel.y * pose.vel.y);
    if (pose.down) {
        if (clip != l.die) play(l.die, false, 1);
    } else if (pose.attacks != attacksShown) {
        attacksShown = pose.attacks;
        play(l.attack, false, l.attackRate);
        clipUntil = now + 0.7;
    } else if (now >= clipUntil) {
        if (pose.falling) play(l.fall, true, 1);
        else if (speed > 40) play(l.walk, true, std::clamp(speed / l.pace, 0.5f, 3.f));
        else play(l.idle, true, 1);
    }
}

void TeammateBody::wear(size_t slot, AActor* beside, const wchar_t* meshName, const wchar_t* bone, bool fitted) {
    auto* cls = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.StaticMeshActor"));
    UObject* mesh = loadNamed(meshName);
    if (!cls || !mesh) { log(STR("not found: ") + StringType(meshName)); return; }
    const Transform at{{0, 0, 0, 1}, {0, 0, 0, 0}, {1, 1, 1, 0}};
    AActor* a = spawnPlain(beside, cls, at);
    if (!a) return;
    UObject* part = objectProperty(a, STR("StaticMeshComponent"));
    Call(part, STR("SetMobility")).set(STR("NewMobility"), uint8_t{2}).run(); // movable
    Call(part, STR("SetStaticMesh")).set(STR("NewMesh"), mesh).run();
    finishSpawn(a, at);
    worn[slot] = a;
    UObject* body = objectProperty(actor.Get(), STR("SkeletalMeshComponent"));
    if (fitted) attachTo(part, body, FName());
    if (!attachTo(part, body, FName(bone, FNAME_Add), fitted)) log(STR("could not attach ") + StringType(meshName));
}

void TeammateBody::remove() {
    for (auto& w : worn) { if (auto* a = static_cast<AActor*>(w.Get())) a->K2_DestroyActor(); w.Reset(); }
    if (auto* a = static_cast<AActor*>(actor.Get())) a->K2_DestroyActor();
    actor.Reset();
    clip = nullptr; clipUntil = 0; lookShown = -1;
}

bool isHidden(UObject* actor) {
    static FBoolProperty* p = nullptr;
    if (!p && actor) p = static_cast<FBoolProperty*>(actor->GetPropertyByNameInChain(STR("bHidden"))); // the engine's own, so it stays
    return p && actor && p->GetPropertyValueInContainer(actor);
}
constexpr float kEnemyRange = 10'000.f; // 100 m around any player
bool flag(UObject* o, const TCHAR* name) { const auto* b = valueOf<bool>(o, name); return b && *b; }
namespace {
void setAIDisabled(UObject* enemy, bool disabled) { if (auto* b = valueOf<bool>(enemy, STR("bIsAIDisabled"))) *b = disabled; }
int touchOf(UObject* part) { Call c(part, STR("GetCollisionEnabled")); return c.run() ? c.get<uint8_t>(STR("ReturnValue")) : -1; } // 0: nothing; -1: unknown
float* hpOf(UObject* enemy) { return valueOf<float>(enemy, STR("HP")); }
UObject* animInstance(UObject* enemy) {
    Call get(objectProperty(enemy, STR("Mesh")), STR("GetAnimInstance"));
    return get.run() ? get.get<UObject*>(STR("ReturnValue")) : nullptr;
}
} // namespace
std::string pathOf(UObject* o) { // "/Game/.../Name.Name"
    const auto full = o->GetFullName();
    const auto space = full.find(STR(' '));
    const auto path = space == StringType::npos ? full : full.substr(space + 1);
    return std::string(path.begin(), path.end());
}
UClass* enemyClass() { static UClass* c = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/QueensDomain.FS_EnemyCharacterBase")); return c; }
namespace {
AActor* managedEnemy(const FWeakObjectPtr& spawner) { // or the enemy itself, if it was placed without a spawner
    UObject* s = spawner.Get();
    if (s && enemyClass() && s->GetClassPrivate()->IsChildOf(enemyClass())) return static_cast<AActor*>(s);
    return static_cast<AActor*>(objectProperty(s, STR("CurrentManagedEnemy")));
}
} // namespace

// Looking through every object at once takes long enough to be felt, so each frame looks at a few thousand.
static double clockNow() { return static_cast<double>(GetTickCount64()) / 1000; }
void Enemies::scan(uint32_t level) {
    if (level != indexedLevel) { release(); shownSince.clear(); spawners.clear(); summoned.clear(); makes.clear(); newcomers.clear(); returning.clear(); indexedLevel = level; cursor = 0; }
    const int32_t count = FUObjectArray::GetNumElements();
    if (cursor >= count) cursor = 0;
    if (cursor == 0) {
        scanTook = clockNow() - scanBegan; scanBegan = clockNow(); objectsSeen = count;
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
            if (tail != StringType::npos && name.size() - tail == 11 && name.compare(tail + 1, 3, STR("214")) == 0) { if (std::none_of(makes.begin(), makes.end(), [&](auto& m) { return m.second.enemy.Get() == o; })) summoned[h] = FWeakObjectPtr(o); continue; }
        }
        spawners[h] = FWeakObjectPtr(o);
        if (!spawner || toVec(static_cast<AActor*>(o)->K2_GetActorLocation()).length() < 1) shownSince.erase(h);
        else shownSince.try_emplace(h, clockNow());
    }
    if (cursor >= count) cursor = 0; // here and not at the next call: the list grows all the time, and the end would never be reached
}

std::vector<UObject*> Enemies::all() {
    std::vector<UObject*> out;
    for (auto& [id, s] : spawners) if (UObject* e = managedEnemy(s)) out.push_back(e);
    for (auto& [id, s] : summoned) if (UObject* e = s.Get()) out.push_back(e);
    return out;
}

std::vector<EnemyBatch> Enemies::report(double now, uint32_t level, const std::vector<Vec3>& players, bool all) {
    std::vector<std::pair<float, EnemyBatch::Enemy>> found;
    auto everyone = spawners;
    everyone.insert(summoned.begin(), summoned.end());
    for (auto& [id, spawner] : everyone) {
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
        // One far away that just stands there is sent five times a second, any other on every turn, and for a moment after
        // it stopped: the message that says where may be lost.
        const float yaw = wrapDegrees(static_cast<float>(e->K2_GetActorRotation().GetYaw())), hp = hpOf(e) ? *hpOf(e) : 0;
        if ((was.sentAt - at).length() > 1 || std::abs(wrapDegrees(was.sentYaw - yaw)) > 1 || was.sentHp != hp || flag(e, STR("bAggrod"))) was.changed = now;
        const bool trap = flag(e, STR("InTrapMode")), hiddenHere = isHidden(e), dead = flag(e, STR("bDead"));
        const bool guarded = (trap || flag(e, STR("bIsAIDisabled"))) && flag(objectProperty(e, STR("OwningSpawner")), STR("DisableDamageTillTrapTriggered"));
        const bool untouchable = d < 6000 && !dead ? touchOf(objectProperty(e, STR("CapsuleComponent"))) == 0 : (was.state & 8) != 0;
        if (const int state = int(hiddenHere) | int(trap) << 1 | int(guarded) << 2 | int(untouchable) << 3; state != was.state) { was.state = state; was.changed = now; }
        const bool still = now - was.changed > 0.3;
        if (all ? still && d > 4000 && now - was.sent < 0.19 : still || d > 4000) continue;
        was.sentAt = at; was.sentYaw = yaw; was.sentHp = hp; was.sent = now;
        found.push_back({d, {id, at, wrapDegrees(static_cast<float>(e->K2_GetActorRotation().GetYaw())), flag(e, STR("bDead")), hpOf(e) ? *hpOf(e) : 0, flag(e, STR("bAggrod")), inBossFight(e), false, hiddenHere, trap, guarded, untouchable}});
    }
    // The nearest first: when there are too many for a few packets, the far ones are left out.
    std::sort(found.begin(), found.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
    if (found.size() > 4 * EnemyBatch::kMax) found.resize(4 * EnemyBatch::kMax);
    std::vector<EnemyBatch> out;
    for (auto& [d, e] : found) {
        if (out.empty() || out.back().enemies.size() == EnemyBatch::kMax) { out.emplace_back(); out.back().level = level; out.back().sent = now; out.back().toughness = toughness; out.back().sturdy = sturdy; out.back().fierce = fierce; out.back().sharing = sharing; out.back().counted = counted; }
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
    if (now - hostHeard > 0.5) resumed = now; // after silence, give the rest of them time to arrive
    hostHeard = now;
    if (batch.level != indexedLevel) return;
    if (batch.sent >= newest) { toughness = batch.toughness; sturdy = batch.sturdy; fierce = batch.fierce; sharing = batch.sharing; newest = batch.sent; }
    for (const auto& e : batch.enemies) {
        if (e.absent) {
            if (const auto t = tracks.find(e.id); t != tracks.end() && now - t->second.diedAt < 15) continue; // it dies here too
            auto& h = hidden[e.id];
            if (now - h.heard > 4) h.since = now;
            h.heard = now;
            continue;
        }
        auto& t = tracks[e.id];
        if (!e.dead && now - t.diedAt < 2) continue; // sent before it died, arrived after
        if (e.dead) t.diedAt = now;
        if (!e.dead) { t.motion.soft = 300; t.motion.push({batch.sent, e.pos, {}, e.yaw}); }
        if (!e.dead && batch.sent < t.sent) continue; // overtaken: only where it was then is of use
        t.sent = std::max(t.sent, batch.sent);
        if (batch.sent > 0) t.counted = batch.counted[static_cast<size_t>(self)];
        t.heard = now;
        t.dead = e.dead;
        t.hostHp = e.hp;
        t.awake = e.awake; t.boss = e.boss; t.at = e.pos;
        if (!e.dead) {
            if (e.hidden && !t.hidden) t.hiddenSince = now;
            t.hidden = e.hidden; t.trap = e.trap; t.guarded = e.guarded; t.untouchable = e.untouchable;
        }
        if (!e.dead) if (const auto h = hidden.find(e.id); h != hidden.end()) { hide(e.id, h->second, false); hidden.erase(h); }
    }
}

// Some enemies depend on what a player has done before: a boss already beaten, a quest not yet begun. The host's game
// decides who is there. One the host does not have is out of sight and out of the fight here.
void Enemies::hide(uint32_t id, Hidden& h, bool on) {
    const auto s = spawners.find(id);
    AActor* e = on && s != spawners.end() ? managedEnemy(s->second) : static_cast<AActor*>(h.enemy.Get());
    if (!e || flag(e, STR("bDead")) || (on && h.enemy.Get() == e)) return;
    if (on && toVec(e->K2_GetActorLocation()).length() < 1) return; // its part of the map is on its way out
    UObject* s_ = s == spawners.end() ? nullptr : s->second.Get();
    const bool boss = s_ && isSpawner(s_) && isBoss(s_), awake = flag(e, STR("bAggrod"));
    if (on && awake) Call(e, STR("ForceUnaggro")).run();
    e->SetActorHiddenInGame(on);
    e->SetActorEnableCollision(!on);
    setAIDisabled(e, on);
    h.enemy = on ? FWeakObjectPtr(e) : FWeakObjectPtr();
    if (on) { h.at = clockNow(); h.boss = boss; h.awake = awake; h.told = false; }
}
bool Enemies::absent(UObject* s) const {
    if (hiddenNow == 0 || !isSpawner(s) || !isBoss(s)) return false;
    const auto h = hidden.find(hashOf(s));
    return h != hidden.end() && h->second.enemy.Get() && clockNow() - h->second.at > 3; // some are only made when their fight begins, in the host's game a moment later
}

void endFight(UObject* spawner) {
    Call(spawner, STR("PlayerTeleportedOutOfBossArena")).run();
    UObject* music = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Game/Blueprints/MusicControl/MusicControlFuncs.Default__MusicControlFuncs_C"));
    if (!music) { std::vector<UObject*> m; UObjectGlobals::FindObjects(1, STR("MusicControlFuncs_C"), nullptr, m, 0, 0, false); if (!m.empty()) music = m[0]; }
    Call(music, STR("Script Override Music Track")).set(STR("Track"), static_cast<UObject*>(nullptr)).set(STR("__WorldContext"), spawner).run();
}

constexpr const TCHAR* kBridge = STR("BndEvt__JosamiLord_Spawner_BridgeCenterTrigger_K2Node_ComponentBoundEvent_0_ActorBeginOverlapSignature__DelegateSignature");
bool Enemies::isSpawner(UObject* o) {
    auto* c = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Game/Enemies/EnemySpawner.EnemySpawner_C"));
    return c && o && o->IsA(c);
}
bool Enemies::isBoss(UObject* s) { UObject* data = objectProperty(s, STR("EnemyData")); return (data && flag(data, STR("Boss"))) || objectProperty(s, STR("Boss Group DA")); }
bool Enemies::wake(const Wake& w, AActor* me) {
    if (w.level != indexedLevel) return false;
    const auto s = spawners.find(w.id);
    UObject* o = s == spawners.end() ? nullptr : s->second.Get();
    if (!o || !isSpawner(o) || toVec(static_cast<AActor*>(o)->K2_GetActorLocation()).length() < 1) return false;
    // Most spawners take a start only once, so not while this part of the map is still arriving and the enemy may be missing.
    if (w.kind != Wake::Enemy && !managedEnemy(s->second)) { const auto i = shownSince.try_emplace(w.id, clockNow()).first; if (clockNow() - i->second < 2) return false; }
    switch (w.kind) {
    case Wake::Enemy: return Call(o, STR("ActivateEnemy")).run();
    case Wake::Spawner: return Call(o, STR("Activate")).run();
    case Wake::Fight: { // some are begun by the player walking in, some by another script
        Call start(o, STR("StartFight"));
        if (UFunction* f = o->GetFunctionByNameInChain(STR("StartFight")); f && f->FindProperty(FName(STR("OtherActor"), FNAME_Add))) start.set(STR("OtherActor"), static_cast<UObject*>(me));
        return start.run();
    }
    case Wake::Bridge: return Call(o, kBridge).set(STR("OtherActor"), static_cast<UObject*>(me)).run();
    case Wake::Book:
        // What reading it does before that: the book is put away, the arena wakes and its door shuts.
        for (const auto* box : {STR("InteractBox"), STR("EaterLoc"), STR("BookBlockerBox")}) Call(objectProperty(o, box), STR("SetCollisionEnabled")).set(STR("NewType"), uint8_t{0}).run();
        if (auto* p = o->GetPropertyByNameInChain(STR("BossFightActivatables")); p && p->GetClass().GetName() == STR("ArrayProperty") && p->GetSize() == 16) {
            struct List { UObject** data; int32 num, max; };
            const auto list = *p->ContainerPtrToValuePtr<List>(o);
            for (int32 i = 0; list.data && i < std::min(list.num, 100); ++i) if (list.data[i]) Call(list.data[i], STR("Activate")).set(STR("ActorThatTriggered"), o).run();
        }
        if (me && (toVec(static_cast<AActor*>(o)->K2_GetActorLocation()) - toVec(me->K2_GetActorLocation())).length() < 3000) Call(objectProperty(o, STR("Door")), STR("EnableDoor")).run(); // never shut someone out
        return Call(o, STR("CustomEvent_0")).run();
    case Wake::Arena: return arenaOf(o) != Arena::None && startArena(o);
    case Wake::Shield: { UObject* e = managedEnemy(s->second); return e && Call(e, STR("SpecialShieldBreak")).run(); }
    }
    return false;
}

Enemies::Arena Enemies::arenaOf(UObject* s) {
    static const FName whale(STR("WhaleKing_Spawner_C"), FNAME_Add), stone(STR("WhaleKing_SZ_Spawner_C"), FNAME_Add), mage(STR("Boner_Black_Mage_Spawner_C"), FNAME_Add);
    const FName n = s ? s->GetClassPrivate()->GetNamePrivate() : FName();
    return n == whale ? Arena::Whale : n == stone ? Arena::StoneWhale : n == mage ? Arena::Mage : Arena::None;
}
bool Enemies::follows(UObject* s) { UObject* e = objectProperty(s, STR("CurrentManagedEnemy")); return e && idOf(e) != 0; }
bool Enemies::startArena(UObject* s) {
    UObject* e = objectProperty(s, STR("CurrentManagedEnemy"));
    if (!e || flag(e, STR("bDead"))) return false;
    auto& w = arenaBosses[hashOf(s)];
    if (w.enemy.Get() != e) w = {FWeakObjectPtr(e)};
    if (w.begun) return true;
    w.begun = true;
    if (arenaOf(s) == Arena::StoneWhale) return Call(e, STR("PlayerEnteredArena")).run();
    return arenaOf(s) != Arena::Whale || Call(e, STR("ActivateEnemyAI")).run(); // does nothing for one that is awake
}
void Enemies::arenas(double now, const std::vector<Vec3>& players, bool joined) {
    if (now < nextArenas) return;
    nextArenas = now + 0.2;
    for (auto& [id, weak] : spawners) {
        UObject* s = weak.Get();
        const Arena kind = arenaOf(s);
        if (kind != Arena::Whale && kind != Arena::StoneWhale) continue;
        UObject* e = objectProperty(s, STR("CurrentManagedEnemy"));
        if (!e || flag(e, STR("bDead")) || toVec(static_cast<AActor*>(s)->K2_GetActorLocation()).length() < 1) { arenaBosses.erase(id); continue; }
        auto& w = arenaBosses[id];
        if (w.enemy.Get() != e) w = {FWeakObjectPtr(e), now};
        auto* inside = valueOf<bool>(e, STR("PlayerIsInArena"));
        if (joined) { // the host's one decides; here it only has to look and sound alike
            const auto t = tracks.find(id);
            if (t == tracks.end() || !t->second.driven) continue; // out of the host's reach: this game's own
            if (t->second.awake && !w.begun) startArena(s);
            if (inside) *inside = t->second.awake;
            continue;
        }
        if (now - w.since < 1.5) continue; // it was only just made
        struct F3 { float x, y, z; };
        Call box(UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/Engine.Default__KismetSystemLibrary")), STR("GetComponentBounds"));
        box.set(STR("Component"), objectProperty(s, kind == Arena::Whale ? STR("Cylinder_0") : STR("ArenaArea")));
        if (!objectProperty(s, kind == Arena::Whale ? STR("Cylinder_0") : STR("ArenaArea")) || !box.run()) continue;
        const F3 mid = box.get<F3>(STR("Origin")), half = box.get<F3>(STR("BoxExtent"));
        const bool anyone = std::any_of(players.begin(), players.end(), [&](Vec3 p) {
            const float x = (p.x - mid.x) / std::max(half.x, 1.f), y = (p.y - mid.y) / std::max(half.y, 1.f);
            return std::abs(p.z - mid.z) < half.z + 90 && (kind == Arena::Whale ? x * x + y * y < 1 : std::abs(x) < 1 && std::abs(y) < 1);
        });
        if (kind == Arena::Whale) { // it sleeps with its AI off until it is started, also after it was made anew
            if (anyone && flag(e, STR("bIsAIDisabled")) && now - w.tried > 5) { w.tried = now; w.begun = false; if (startArena(s)) { ++begunHere; if (onArena) onArena(s); } }
        } else if (inside && anyone && !*inside) { w.begun = false; if (startArena(s)) { ++begunHere; if (onArena) onArena(s); } }
        else if (inside && !anyone) *inside = false;
    }
}
void Enemies::showBars(double now, Vec3 me, AActor* pawn) {
    if (!pawn) return;
    static double next = 0;
    if (now < next) return;
    next = now + 0.5;
    for (auto& [id, weak] : spawners) {
        AActor* e = managedEnemy(weak);
        if (!e || !flag(e, STR("bAggrod")) || flag(e, STR("bDead")) || !inBossFight(e) || (toVec(e->K2_GetActorLocation()) - me).length() > 8000) continue;
        auto& b = bars[id];
        if (b.first.Get() == e && b.second.Get() == pawn) continue;
        UObject* group = objectProperty(objectProperty(e, STR("OwningSpawner")), STR("Boss Group DA"));
        // Does nothing if the bar is there already.
        if (Call(pawn, STR("ActivateBossHPBar")).set(STR("Enemy"), static_cast<UObject*>(e)).set(STR("Group"), group).run()) b = {FWeakObjectPtr(e), FWeakObjectPtr(pawn)};
    }
}
void Enemies::begin(double now, const std::vector<Vec3>& near_, AActor* me, bool joined) {
    if (near_.empty()) return;
    const Vec3 at = near_[0];
    std::erase_if(starts, [&](const auto& x) {
        const auto s = spawners.find(x.first.id);
        UObject* o = s == spawners.end() ? nullptr : s->second.Get();
        const auto t = tracks.find(x.first.id);
        if (now - x.second > 600) return true;
        if (!joined) { // the host: as soon as the boss is here, if somebody is still with it
            const bool with = o && std::any_of(near_.begin(), near_.end(), [&](Vec3 p) { return (toVec(static_cast<AActor*>(o)->K2_GetActorLocation()) - p).length() < 9000; });
            if (!with || !wake(x.first, me)) return false;
            ++begunHere;
            return true;
        }
        if (now - x.second > 8 && (t == tracks.end() || t->second.dead || !t->second.awake)) return true; // over
        if (!o || (toVec(static_cast<AActor*>(o)->K2_GetActorLocation()) - at).length() > 3000) return false;
        if (!wake(x.first, me)) return false;
        ++begunHere;
        return true;
    });
}

void Enemies::tellOfHit(UObject* e, float amount) {
    telling = true;
    Call(e, STR("ReportTookDamage")).set(STR("InputPin"), amount).run();
    telling = false;
}

std::vector<Stage> Enemies::stages() {
    std::vector<Stage> out;
    for (auto& [id, s] : seen) if (UObject* e = s.enemy.Get(); e && inBossFight(e)) {
        Stage n; n.id = id;
        if (const auto* v = valueOf<int32>(e, STR("CurrentStateIndex"))) n.state = std::clamp(*v, 0, 20);
        if (const auto* v = valueOf<int32>(e, STR("CurrentSubState"))) n.part = std::clamp(*v, 0, 20);
        if (const auto* v = valueOf<float>(e, STR("SpecialSwordTriggerHP"))) n.special = *v < 0;
        n.horn = flag(e, STR("HornBroken"));
        auto& was = told[id];
        if (was.state == n.state && was.part == n.part && was.special == n.special && was.horn == n.horn) continue;
        was = n; out.push_back(n);
    }
    return out;
}
std::string Enemies::trial(const std::string& what, AActor* me, Vec3 at) {
    if (what == "summon") { // as a boss would: no spawner
        UObject* cls = loadAsset(STR("/Game/Enemies/NecroZombie/NecroZombie_BossAdd_BP.NecroZombie_BossAdd_BP_C"));
        UObject* like = nearestTo(at);
        if (like) cls = like->GetClassPrivate();
        const Transform t = placed(at + Vec3{300, 0, 60}, {});
        Call begin(gameplayStatics(), STR("BeginDeferredActorSpawnFromClass"));
        begin.set(STR("WorldContextObject"), static_cast<UObject*>(me)).set(STR("ActorClass"), cls).set(STR("SpawnTransform"), t).set(STR("CollisionHandlingOverride"), uint8_t{1});
        AActor* e = begin.run() ? begin.get<AActor*>(STR("ReturnValue")) : nullptr;
        if (!e) return "summon failed";
        if (like) setObject(e, STR("Data"), objectProperty(like, STR("Data")));
        Call(gameplayStatics(), STR("FinishSpawningActor")).set(STR("Actor"), e).set(STR("SpawnTransform"), t).run();
        return "summoned " + pathOf(cls);
    }
    if (what == "lose") { // this game loses an enemy the host has
        uint32_t best = 0; float d = 1e9f; AActor* gone = nullptr;
        for (auto& [id, t] : tracks) if (auto* e = static_cast<AActor*>(t.enemy.Get()); e && t.driven && !t.dead && (t.at - at).length() < d) { d = (t.at - at).length(); best = id; gone = e; }
        if (gone) gone->K2_DestroyActor();
        return "lost " + std::to_string(best);
    }
    if (what == "wound") { // the fight's next stage is one blow away
        for (auto& [id, s] : seen) if (UObject* e = s.enemy.Get(); e && inBossFight(e) && !flag(e, STR("bDead"))) if (float* hp = hpOf(e)) *hp *= 0.35f;
        for (auto& [id, t] : tracks) if (UObject* e = t.enemy.Get(); e && t.boss && t.driven && t.awake) {
            if (auto* last = valueOf<float>(e, STR("LastHitStaggerDamage"))) *last = 1000;
            Call(e, STR("DamageHP")).set(STR("ReceivedHPDamage"), 50.f).run(); return "struck " + describe(id);
        }
        return "wounded the boss";
    }
    if (what == "beat") { // the last blow to the nearest boss
        for (auto& [id, s] : seen) if (UObject* e = s.enemy.Get(); e && !flag(e, STR("bDead")) && (toVec(static_cast<AActor*>(e)->K2_GetActorLocation()) - at).length() < 9000) { if (float* hp = hpOf(e)) *hp = 5; }
        for (auto& [id, t] : tracks) if (UObject* e = t.enemy.Get(); e && t.boss && t.driven && t.awake) { Call(e, STR("DamageHP")).set(STR("ReceivedHPDamage"), 50.f).run(); return "struck " + describe(id); }
        uint32_t best = 0; float d = 5000; UObject* it = nullptr; // its rider, still asleep
        for (auto& [id, t] : tracks) if (UObject* e = t.enemy.Get(); e && t.driven && !t.dead && (t.at - at).length() < d) { d = (t.at - at).length(); best = id; it = e; }
        if (it) { Call(it, STR("DamageHP")).set(STR("ReceivedHPDamage"), 50.f).run(); return "struck " + describe(best); }
        return "weakened the boss";
    }
    if (what == "list") {
        std::string out = "enemies: (all " + std::to_string(objectsSeen) + " objects looked at in " + std::to_string(int(scanTook * 10)) + " tenths, now at " + std::to_string(cursor) + " of " + std::to_string(FUObjectArray::GetNumElements()) + ", begun " + std::to_string(int(clockNow() - scanBegan)) + " s ago)";
        for (auto& [w, since] : starts) { // still waiting
            const auto i = spawners.find(w.id); UObject* o = i == spawners.end() ? nullptr : i->second.Get();
            const auto shown = shownSince.find(w.id);
            out += "\n    waiting to begin " + describe(w.id) + (o ? isSpawner(o) ? " spawner" : " no spawner" : " unknown") + (o ? " " + std::to_string(int((toVec(static_cast<AActor*>(o)->K2_GetActorLocation()) - at).length())) + " away" : "") + (shown == shownSince.end() ? " not shown" : " shown") + " boss";
        }
        std::vector<UObject*> all; UObjectGlobals::FindAllOf(STR("EnemyBase_C"), all);
        for (auto* o : all) if (const Vec3 p = toVec(static_cast<AActor*>(o)->K2_GetActorLocation()); (p - at).length() < 8000) {
            const auto n = o->GetName(); uint32_t id = 0;
            for (auto& [i, t] : seen) if (t.enemy.Get() == o) id = i;
            for (auto& [i, t] : tracks) if (t.enemy.Get() == o) id = i;
            out += "\n    " + std::string(n.begin(), n.end()) + " id " + std::to_string(id) + (flag(o, STR("bDead")) ? " dead" : " alive") + " hp " + std::to_string(hpOf(o) ? int(*hpOf(o)) : -1) + (flag(o, STR("bAggrod")) ? " awake" : " asleep") + (inBossFight(o) ? " boss stage " + std::to_string(valueOf<int32>(o, STR("CurrentStateIndex")) ? *valueOf<int32>(o, STR("CurrentStateIndex")) : -1) : "") + (flag(o, STR("RidingDragon")) ? " riding" : "") + (objectProperty(o, STR("OwningSpawner")) ? "" : " no spawner") + " at " + std::to_string(int((p - at).length()));
        }
        return out;
    }
    if (what == "slay") { // the last blow to the nearest ordinary enemy, by this player
        uint32_t best = 0; float d = 1e9f; UObject* it = nullptr;
        for (auto& [id, t] : tracks) if (UObject* e = t.enemy.Get(); e && t.driven && !t.dead && !t.boss && (t.at - at).length() < d) { d = (t.at - at).length(); best = id; it = e; }
        if (!it) return "nothing to slay";
        Call(it, STR("DamageHP")).set(STR("ReceivedHPDamage"), 9999.f).run();
        return "slew " + describe(best);
    }
    if (what == "checkpoint") {
        std::vector<UObject*> all; UObjectGlobals::FindAllOf(STR("Checkpoint_C"), all);
        UObject* best = nullptr; float d = 1e9f;
        for (auto* o : all) { const Vec3 p = toVec(static_cast<AActor*>(o)->K2_GetActorLocation()); if (p.length() > 1 && (p - at).length() < d) { best = o; d = (p - at).length(); } }
        if (!best) return "no checkpoint";
        setObject(best, STR("Player Interacting"), me);
        return Call(best, STR("Rest")).run() ? "rests at a checkpoint " + std::to_string(int(d / 100)) + " m away" : "could not rest";
    }
    return tryOut(what, me, at);
}
std::string Enemies::wakeNearest(Vec3 to) {
    UObject* best = nullptr; float d = 1e9f;
    for (auto& [id, w] : spawners) if (UObject* o = w.Get(); o && isSpawner(o)) { const Vec3 at = toVec(static_cast<AActor*>(o)->K2_GetActorLocation()); if (at.length() > 1 && (at - to).length() < d) { best = o; d = (at - to).length(); } }
    if (!best) return "nothing";
    Call(best, STR("Activate")).run(); // as the trigger of an arena
    const auto n = best->GetName(); return std::string(n.begin(), n.end());
}
bool Enemies::inBossFight(UObject* e) {
    if (UObject* data = objectProperty(e, STR("Data")); data && flag(data, STR("Boss"))) return true;
    return objectProperty(objectProperty(e, STR("OwningSpawner")), STR("Boss Group DA")) != nullptr;
}

std::optional<Vec3> Enemies::bossFight(uint32_t level) {
    if (level != indexedLevel) return std::nullopt;
    for (auto& [id, t] : tracks) if (t.boss && t.awake && !t.dead) return t.at;
    for (auto& [id, s] : seen) if (UObject* e = s.enemy.Get(); e && flag(e, STR("bAggrod")) && !flag(e, STR("bDead")) && inBossFight(e)) return s.pos;
    return std::nullopt;
}

void Enemies::bringBack() {
    returning.clear();
    // Only in the loaded parts of the map, as the game does it: elsewhere they are at 0,0,0, and there are over a thousand.
    for (auto& [id, w] : spawners) if (UObject* s = w.Get(); s && spawnerClass && s->IsA(spawnerClass) && toVec(static_cast<AActor*>(s)->K2_GetActorLocation()).length() > 1) returning.push_back(w);
}
bool Enemies::bringSome() { // all at once stops the game for half a second
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(3);
    while (!returning.empty() && std::chrono::steady_clock::now() < until) {
        if (UObject* s = returning.back().Get()) { Call(s, STR("PlayerRested")).run(); ++returned; }
        returning.pop_back();
    }
    return !returning.empty();
}

void Enemies::began(UObject* e) { if (!making && !objectProperty(e, STR("OwningSpawner"))) newcomers.push_back(FWeakObjectPtr(e)); }

std::vector<Summon> Enemies::summons(double now, uint32_t level) {
    std::vector<Summon> out;
    auto tell = [&](uint32_t id, UObject* o) {
        const Vec3 at = toVec(static_cast<AActor*>(o)->K2_GetActorLocation());
        UObject* data = objectProperty(o, STR("Data"));
        if (at.length() < 1 || flag(o, STR("bDead"))) return;
        Summon s; s.id = id; s.level = level; s.cls = pathOf(o->GetClassPrivate()); s.data = data ? pathOf(data) : std::string{}; s.pos = at;
        s.yaw = wrapDegrees(static_cast<float>(static_cast<AActor*>(o)->K2_GetActorRotation().GetYaw()));
        if (ShotSpawn::allowedClass(s.cls) && EnemyAnim::allowed(s.data)) out.push_back(s);
    };
    for (auto& w : newcomers) if (UObject* o = w.Get()) {
        const auto name = o->GetFullName(); const auto tail = name.rfind(STR('_'));
        if (tail == StringType::npos || name.size() - tail != 11 || name.compare(tail + 1, 3, STR("214")) != 0) continue; // placed in the level
        const auto id = nameHash(name); summoned[id] = w; tell(id, o);
    }
    newcomers.clear();
    if (now >= nextSummons) { nextSummons = now + 3; for (auto& [id, w] : summoned) if (UObject* o = w.Get()) tell(id, o); } // for those who came later
    return out;
}

void Enemies::receive(const Summon& s, double now) {
    if (s.level != indexedLevel || makes.size() > 60) return;
    auto& m = makes[s.id];
    if (m.heard == 0) m.what = s;
    else if (m.what.id == 0 && !m.enemy.Get()) if (const auto t = tracks.find(s.id); t == tracks.end() || (!t->second.dead && now - t->second.diedAt > 5)) m.what = s; // lost here: once more
    m.heard = now;
}

std::vector<EnemyBatch> Enemies::missing(double now, uint32_t level, Vec3 host) {
    std::vector<EnemyBatch> out;
    if (now < nextMissing) return out;
    nextMissing = now + 1;
    for (auto& [id, w] : spawners) {
        UObject* s = w.Get();
        if (!s || !spawnerClass || !s->IsA(spawnerClass) || managedEnemy(w)) continue;
        // Only near the host: the game also takes enemies away because the host is far from them.
        const Vec3 at = toVec(static_cast<AActor*>(s)->K2_GetActorLocation());
        if (at.length() < 1 || (at - host).length() > 4500) continue;
        if (out.empty() || out.back().enemies.size() == EnemyBatch::kMax) { out.emplace_back(); out.back().level = level; out.back().toughness = toughness; }
        EnemyBatch::Enemy e; e.id = id; e.pos = at; e.absent = true; out.back().enemies.push_back(e);
    }
    return out;
}

// An enemy that lies in wait comes out by its own script, which rests here. What that changes is taken from the host's: without it, it
// would stay out of sight, could not be touched, and would shrug off every hit.
void Enemies::settle(AActor* e, Track& t, double now) {
    if (auto* trap = valueOf<bool>(e, STR("InTrapMode")); trap && *trap && !t.trap) *trap = false; // else every hit would let it come out again
    if (UObject* s = objectProperty(e, STR("OwningSpawner"))) {
        if (auto* guard = valueOf<bool>(s, STR("DisableDamageTillTrapTriggered")); guard && *guard && !t.guarded) { *guard = false; t.unguarded = true; }
        else if (t.guarded) guardAgain(s, t);
    }
    // This player may have set it off here a moment before the host's game hears of it.
    if (const bool is = isHidden(e); is != t.hidden && (!t.hidden || now - t.hiddenSince > 2)) e->SetActorHiddenInGame(t.hidden);
    if (now < t.nextTouch) return;
    t.nextTouch = now + 0.2;
    UObject* capsule = objectProperty(e, STR("CapsuleComponent"));
    const int touch = touchOf(capsule);
    if (touch < 0 || (touch == 0) == t.untouchable || (t.untouchable && now - t.hiddenSince < 2)) return;
    Call(capsule, STR("SetCollisionEnabled")).set(STR("NewType"), uint8_t(t.untouchable ? 0 : 3)).run();
    if (valueOf<bool>(e, STR("SillyFish"))) // the only kind that takes its body out of the way as well
        Call(objectProperty(e, STR("Mesh")), STR("SetCollisionEnabled")).set(STR("NewType"), uint8_t(t.untouchable ? 0 : 3)).run();
}
void Enemies::guardAgain(UObject* spawner, Track& t) {
    if (!t.unguarded) return;
    t.unguarded = false;
    if (auto* guard = valueOf<bool>(spawner, STR("DisableDamageTillTrapTriggered"))) *guard = true;
}

void Enemies::follow(double now, uint32_t level, Vec3 me) {
    stats = {};
    const double show = shownNow = clock.show(now);
    // How long ago something was heard, as far as the connection worked. While nothing at all arrives, the enemies
    // wait where they are; giving them back to this game at every hiccup would send them off and back again.
    const auto silent = [&](double heard) { return now - hostHeard > 10 ? now - heard : hostHeard - std::max(heard, resumed); };
    for (auto it = hidden.begin(); it != hidden.end();) {
        auto& h = it->second;
        if (h.boss && h.enemy.Get() && !h.told && clockNow() - h.at > 3) {
            h.told = true;
            if (const auto s = spawners.find(it->first); s != spawners.end() && s->second.Get() && onGone) onGone(s->second.Get(), h.awake);
        }
        // A boss stays away until the host's game has it: the host is only heard about it while near.
        if (silent(h.heard) > 4 && !(h.boss && h.enemy.Get())) { hide(it->first, it->second, false); it = hidden.erase(it); continue; }
        if (now - it->second.since > 2.5) hide(it->first, it->second, true);
        ++it;
    }
    hiddenNow = static_cast<int>(std::count_if(hidden.begin(), hidden.end(), [](auto& h) { return h.second.enemy.Get() != nullptr; }));
    // Summoned enemies: the host's are made here too, and what a copied boss calls up by itself goes.
    for (auto& w : newcomers) if (auto* e = static_cast<AActor*>(w.Get())) {
        bool part = false;
        const Vec3 at = toVec(e->K2_GetActorLocation());
        UObject* by = objectProperty(e, STR("Owner")); if (!by) by = objectProperty(e, STR("Instigator"));
        bool ours = by && by != e && idOf(enemyBehind(by, part));
        for (auto& [id, t] : tracks) ours |= t.boss && t.awake && (t.at - at).length() < 10'000;
        if (ours) { e->K2_DestroyActor(); ++removed; }
    }
    newcomers.clear();
    for (auto it = makes.begin(); it != makes.end();) {
        auto& m = it->second;
        if (silent(m.heard) > 10) { if (auto* e = static_cast<AActor*>(m.enemy.Get()); e && !flag(e, STR("bDead"))) e->K2_DestroyActor(); it = makes.erase(it); continue; }
        if (m.what.id) {
            UObject* cls = loadAsset(StringType(m.what.cls.begin(), m.what.cls.end()).c_str());
            UObject* data = m.what.data.empty() ? nullptr : loadAsset(StringType(m.what.data.begin(), m.what.data.end()).c_str());
            UObject* near_ = nullptr; for (auto& [id, w] : spawners) if ((near_ = w.Get())) break; // any actor of this level
            if (cls && near_ && cls->IsA(UClass::StaticClass()) && enemyClass() && static_cast<UClass*>(cls)->IsChildOf(enemyClass())) {
                const Transform at = placed(m.what.pos, {0, m.what.yaw, 0});
                making = true;
                Call begin(gameplayStatics(), STR("BeginDeferredActorSpawnFromClass"));
                begin.set(STR("WorldContextObject"), near_).set(STR("ActorClass"), cls).set(STR("SpawnTransform"), at).set(STR("CollisionHandlingOverride"), uint8_t{1});
                AActor* e = begin.run() ? begin.get<AActor*>(STR("ReturnValue")) : nullptr;
                if (e) {
                    if (data && data->GetClassPrivate()->GetName().find(STR("Enemy")) != StringType::npos) setObject(e, STR("Data"), data);
                    setAIDisabled(e, true);
                    Call(gameplayStatics(), STR("FinishSpawningActor")).set(STR("Actor"), e).set(STR("SpawnTransform"), at).run();
                    m.enemy = FWeakObjectPtr(e);
                    spawners[it->first] = m.enemy;
                    ++made;
                }
                making = false;
            }
            m.what.id = 0; // once
        }
        ++it;
    }
    float first = 0, gap = 0;
    for (auto it = tracks.begin(); it != tracks.end();) {
        auto& t = it->second;
        const auto s = spawners.find(it->first);
        AActor* e = s == spawners.end() ? nullptr : managedEnemy(s->second);
        if (silent(t.heard) > 1) { // out of the host's range: this game runs it again
            if (e && t.shownAwake) Call(e, STR("ForceUnaggro")).run();
            if (s != spawners.end()) guardAgain(s->second.Get(), t);
            if (const auto m = makes.find(it->first); m != makes.end()) { if (e && !flag(e, STR("bDead"))) e->K2_DestroyActor(); makes.erase(m); } // the host's is gone
            else if (e && t.driven) setAIDisabled(e, false);
            it = tracks.erase(it);
            continue;
        }
        ++stats.fromHost;
        // Killed here before the host has said so: the last hit still has to count there.
        if (UObject* was = t.enemy.Get(); was && was != e && t.driven && t.hp > 0 && !t.killed && flag(was, STR("bDead"))) {
            if (onHit) { ++hits; onHit({it->first, t.hp}); }
            t.hp = 0;
        }
        // The host has one that this game has not. Not at once: it may be on its way, or just have died here.
        if (!e && s != spawners.end() && !t.dead && now - t.diedAt > 10 && (t.at - me).length() < 9000) {
            if (t.lacking == 0) t.lacking = now;
            UObject* maker = s->second.Get();
            if (now - t.lacking > (t.boss ? 1.0 : 3.0) && now >= t.nextSpawn && t.spawnTries < 5 && maker && spawnerClass && maker->IsA(spawnerClass) && toVec(static_cast<AActor*>(maker)->K2_GetActorLocation()).length() > 1) {
                t.nextSpawn = now + 5; ++t.spawnTries;
                making = true;
                Call(maker, STR("RespawnEnemy")).run();
                making = false;
                ++made;
            }
        } else if (e) { t.lacking = 0; t.spawnTries = 0; }
        // At 0,0,0: in a part of the map this game has not loaded. The game will place it when it does.
        if (e && toVec(e->K2_GetActorLocation()).length() < 1) { ++stats.unplaced; ++it; continue; }
        Interpolator::Sample want;
        if (e && t.motion.sample(show, want)) {
            if (t.enemy.Get() != e) { t.enemy = e; t.health.clear(); t.killed = false; t.killTries = 0; t.nextKill = 0; t.firstGap = -1; t.hp = -1; t.shownAwake = false; }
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
                settle(e, t, now);
                // The boss's health bar and music come with its waking up, which its resting AI does not do here.
                if (const bool awake = t.awake && (t.at - me).length() < 8000; t.boss && awake != t.shownAwake) {
                    if (Call(e, awake ? STR("Aggrod") : STR("ForceUnaggro")).run()) t.shownAwake = awake;
                    if (awake) if (auto* a = valueOf<bool>(e, STR("bAggrod"))) *a = true;
                }
                if (const auto st = stage.find(it->first); st != stage.end() && now >= t.nextStage) {
                    const auto* state = valueOf<int32>(e, STR("CurrentStateIndex"));
                    const auto* part = valueOf<int32>(e, STR("CurrentSubState"));
                    if (state && *state != st->second.state) { // the last boss turns into another; the rest only go on differently
                        if (st->second.state > *state && e->GetFunctionByNameInChain(STR("DoStateTransition"))) { t.nextStage = now + 20; Call(e, STR("DoStateTransition")).run(); }
                        else { t.nextStage = now + 1; Call(e, STR("SetCurrentStateIndex")).set(STR("State"), st->second.state).run(); }
                    }
                    if (part && *part != st->second.part) { t.nextStage = std::max(t.nextStage, now + 1); Call(e, STR("SetCurrentSubState")).set(STR("Phase"), st->second.part).run(); }
                }
                if (const auto st = stage.find(it->first); st != stage.end() && st->second.horn && now >= t.nextStage && e->GetFunctionByNameInChain(STR("DoHornBreak")) && !flag(e, STR("HornBroken"))) {
                    // It also takes the boss's health for that. The host's number has that already.
                    float* hp = hpOf(e); const float had = hp ? *hp : 0;
                    Call(e, STR("DoHornBreak")).run();
                    if (hp) *hp = had;
                    if (auto* last = valueOf<float>(e, STR("LastHitStaggerDamage"))) *last = 0;
                    if (auto* stacks = valueOf<float>(e, STR("StaggerStacks"))) *stacks = 0;
                }
                if (float* hp = hpOf(e)) {
                    float* sword = valueOf<float>(e, STR("SpecialSwordTriggerHP"));
                    // Counters of the Whale King's: only the host's may run out.
                    float* legs = valueOf<float>(e, STR("CurrentLegHealth"));
                    float* horn = valueOf<float>(e, STR("CurrentHornHealth"));
                    float* last = valueOf<float>(e, STR("LastHitStaggerDamage"));
                    if (t.hp >= 0 && *hp >= t.hp - 0.01f && last && *last > 0 && onHit) { // off balance, not hurt: a parry
                        ++hits;
                        onHit({it->first, 0, std::clamp(*last, 0.f, 100'000.f)});
                        *last = 0;
                        if (auto* stacks = valueOf<float>(e, STR("StaggerStacks"))) *stacks = 0;
                    }
                    if (t.hp < 0 && last) *last = 0; // from before
                    if (t.hp >= 0 && *hp < t.hp - 0.01f) { // this player hurt it
                        if (const float lost = t.hp - std::max(*hp, 0.f); onHit && lost > 0) {
                            // The host's game counts everyone's hits towards a stagger; this one alone would decide differently.
                            t.health.hit(++hits, lost);
                            onHit({it->first, lost, last ? std::clamp(*last, 0.f, 100'000.f) : 0.f, sword && t.sword ? std::clamp(*t.sword - *sword, 0.f, 100'000.f) : 0.f,
                                   legs && t.parts ? std::clamp(kParts - *legs, 0.f, kParts) : 0.f, horn && t.parts ? std::clamp(kParts - *horn, 0.f, kParts) : 0.f});
                            if (last) *last = 0;
                            if (auto* stacks = valueOf<float>(e, STR("StaggerStacks"))) *stacks = 0;
                        }
                    }
                    // The host's number is the true one, less this player's hits it does not have yet.
                    if (const float left = t.health.show(t.hostHp, t.counted); *hp > 0 || !t.health.waiting()) {
                        const float lost = *hp - left;
                        *hp = left;
                        if (std::abs(lost) > 0.01f && t.boss) { tellOfHit(e, std::max(lost, 0.f)); hitSteps(e); }
                    }
                    t.hp = *hp;
                    if (legs && horn) { *legs = *horn = kParts; t.parts = true; }
                    if (sword) { // everyone's hits with it count together, in the host's game
                        const auto st = stage.find(it->first);
                        if (st != stage.end() && st->second.special) *sword = -1; else *sword = std::max(*sword, 1.f);
                        t.sword = *sword;
                    }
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
                    if (auto* v = valueOf<F3>(legs, STR("Velocity"))) *v = {want.vel.x, want.vel.y, want.vel.z};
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
        if (const float* hp = hpOf(e)) out << std::format("{:.4f},{},{:.1f}\n", at, id, *hp); // three columns: its health
    };
    for (auto& [id, s] : seen) line(id, s.enemy.Get());
    for (auto& [id, t] : tracks) if (t.driven) line(id, t.enemy.Get());
}

std::optional<Vec3> Enemies::placeOf(uint32_t id) {
    const auto t = tracks.find(id);
    auto* e = t == tracks.end() ? nullptr : static_cast<AActor*>(t->second.enemy.Get());
    return e ? std::optional(toVec(e->K2_GetActorLocation())) : std::nullopt;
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

UObject* Enemies::nearestTo(Vec3 to) {
    UObject* best = nullptr; float d = 1e9f;
    for (auto& [id, s] : seen) if (UObject* e = s.enemy.Get(); e && !flag(e, STR("bDead")) && (s.pos - to).length() < d) { best = e; d = (s.pos - to).length(); }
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

// What the game does after each hit for this kind of enemy: a rider jumps off his weakened dragon.
void Enemies::hitSteps(UObject* e) {
    if (e->GetFunctionByNameInChain(STR("CheckForSplit"))) Call(e, STR("CheckForSplit")).run();
    else if (UObject* dragon = objectProperty(e, STR("DragonRef"))) Call(dragon, STR("CheckForSplit")).run();
}
std::pair<UObject*, float> Enemies::takeHit(const EnemyHit& hit, Vec3 player) {
    AActor* e = nullptr;
    if (const auto s = spawners.find(hit.id); s != spawners.end()) e = managedEnemy(s->second);
    else if (const auto x = summoned.find(hit.id); x != summoned.end()) e = static_cast<AActor*>(x->second.Get());
    if (!e || flag(e, STR("bDead")) || (toVec(e->K2_GetActorLocation()) - player).length() > kEnemyRange) return {nullptr, 0.f};
    Call health(e, STR("Enemy_GetHP"));
    const float max = health.run() ? health.get<float>(STR("Max")) : 0;
    Call(e, STR("Force Aggro")).run();
    if (hit.amount > 0 && !Call(e, STR("DamageHP")).set(STR("ReceivedHPDamage"), hit.amount).run()) return {nullptr, 0.f};
    if (auto* legs = valueOf<float>(e, STR("CurrentLegHealth")); legs && hit.legs > 0) *legs -= hit.legs;
    if (auto* horn = valueOf<float>(e, STR("CurrentHornHealth")); horn && hit.horn > 0) *horn -= hit.horn;
    if (auto* sword = valueOf<float>(e, STR("SpecialSwordTriggerHP"))) *sword -= hit.special;
    if (hit.amount > 0) tellOfHit(e, hit.amount);
    // DamageHP only counts down; the game's own hits then kill. Everyone gets a kill's rewards in their own game.
    if (const float* hp = hpOf(e); hp && *hp <= 0 && !flag(e, STR("bDead"))) Call(e, STR("Kill")).run();
    if (!flag(e, STR("bDead"))) if (auto* stacks = valueOf<float>(e, STR("StaggerStacks")); stacks && hit.stagger > 0) {
        Call(e, STR("ResetStaggerDegen")).run();
        UObject* data = objectProperty(e, STR("Data"));
        const auto* limit = data ? valueOf<float>(data, STR("StaggerStacks")) : nullptr;
        *stacks += hit.stagger;
        if (limit && *stacks >= *limit) { Call(e, STR("StartStagger")).run(); *stacks = 0; ++staggers; }
    }
    if (hit.amount > 0) hitSteps(e);
    // As its own function for hits does it after each one.
    if (!flag(e, STR("bDead"))) {
        const auto* horn = valueOf<float>(e, STR("CurrentHornHealth"));
        const auto* legs = valueOf<float>(e, STR("CurrentLegHealth"));
        if (hit.horn > 0 && horn && *horn < 0 && flag(e, STR("CurrentStaggerIsKnockdown")) && !flag(e, STR("HornBroken"))) Call(e, STR("TryHornBreak")).run();
        if (hit.legs > 0 && legs && *legs < 0 && !flag(e, STR("DoingPhaseAttack")) && !flag(e, STR("SlidingOnBelly"))) Call(e, STR("TryLegStagger")).run();
    }
    return {e, max > 0 ? hit.amount / max : 0.1f};
}

// The middle of what can be touched of it, and half its size.
static std::pair<Vec3, Vec3> boundsOf(AActor* a) {
    Call c(a, STR("GetActorBounds"));
    c.set(STR("bOnlyCollidingComponents"), true);
    if (!c.run()) return {toVec(a->K2_GetActorLocation()), {50, 50, 90}};
    return {c.get<Vec3>(STR("Origin")), c.get<Vec3>(STR("BoxExtent"))};
}
std::optional<std::pair<uint32_t, Vec3>> Enemies::aimedAt(const Aim& aim) {
    std::optional<std::pair<uint32_t, Vec3>> best; float least = 1;
    for (UObject* e : all()) {
        const Vec3 at = toVec(static_cast<AActor*>(e)->K2_GetActorLocation());
        if (at.length() < 1 || (at - aim.from).length() > 15'000 || flag(e, STR("bDead"))) continue;
        const auto [middle, half] = boundsOf(static_cast<AActor*>(e));
        const auto off = qdp::aimedAt(aim, middle, std::clamp((half.x + half.y + half.z) / 3, 60.f, 600.f));
        if (!off || *off >= least) continue;
        if (const uint32_t id = idOf(e)) { best = {id, at}; least = *off; }
    }
    return best;
}
std::optional<Vec3> Enemies::above(uint32_t id) {
    UObject* e = nullptr;
    if (const auto s = spawners.find(id); s != spawners.end()) e = managedEnemy(s->second);
    if (const auto t = tracks.find(id); !e && t != tracks.end()) e = t->second.enemy.Get();
    if (const auto s = summoned.find(id); !e && s != summoned.end()) e = s->second.Get();
    if (!e || flag(e, STR("bDead")) || toVec(static_cast<AActor*>(e)->K2_GetActorLocation()).length() < 1) return std::nullopt;
    const auto [middle, half] = boundsOf(static_cast<AActor*>(e));
    return middle + Vec3{0, 0, std::min(half.z, 1500.f) + 30};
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
    for (auto& [id, t] : tracks) if (const auto s = spawners.find(id); s != spawners.end()) guardAgain(s->second.Get(), t);
    for (auto& [id, t] : tracks) if (auto* e = t.enemy.Get(); e && t.driven) { if (t.shownAwake) Call(e, STR("ForceUnaggro")).run(); setAIDisabled(e, false); }
    for (auto& [id, h] : hidden) hide(id, h, false);
    for (auto& [id, m] : makes) { if (auto* e = static_cast<AActor*>(m.enemy.Get())) e->K2_DestroyActor(); spawners.erase(id); }
    hidden.clear(); makes.clear(); newcomers.clear(); stage.clear(); told.clear(); starts.clear();
    toughness = sturdy = fierce = 1; sharing = false; arenaBosses.clear(); bars.clear();
    tracks.clear();
    seen.clear();
    waiting.clear();
    clock.reset();
    newest = 0; hits = 0; hostHeard = resumed = 0; counted = {};
}

namespace {
constexpr float kBodyHealth = 10'000.f;
} // namespace
UClass* actorClass() { static UClass* c = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.Actor")); return c; }
namespace {
UClass* controllerClass() { static UClass* c = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Script/Engine.Controller")); return c; }

// Who called a static function such as GetPlayerPawn. From a Blueprint the frame is the caller's own. Called any
// other way the frame is the function's, its object is only the library, and the caller is the first parameter.
UObject* asker(UnrealScriptFunctionCallableContext& c) {
    UObject* o = c.TheStack.Object();
    if (o != c.Context) return o;
    auto* locals = c.TheStack.Locals();
    return locals ? *reinterpret_cast<UObject**>(locals) : nullptr;
}

} // namespace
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
    const auto* range = valueOf<float>(enemy, STR("SeenPlayerRange"));
    const bool close = distance <= (range && *range > 100 ? *range : 3000.f);
    bool clear = false;
    if (close) {
        Call look(objectProperty(enemy, STR("Controller")), STR("LineOfSightTo"));
        look.set(STR("Other"), body);
        clear = look.run() && look.get<bool>(STR("ReturnValue"));
    }
    auto put = [&](const TCHAR* name, bool v) { if (auto* b = valueOf<bool>(sight, name)) *b = v; };
    put(STR("bTargetIsInRange"), close);
    put(STR("bHasLOS"), clear);
    put(STR("bCanSeeTarget"), close && clear);
}

UObject* Targeting::targetFor(UObject* asking, bool& shot) {
    UObject* enemy = enemyBehind(asking, shot);
    const auto c = choices.find(enemy);
    // The Queen holds this game's player, whomever she was after; also in the moment she lets go.
    if (enemy && enemy->GetPropertyByNameInChain(STR("DoinAOrb")) && (flag(enemy, STR("DoinAOrb")) || flag(hostPawn.Get(), STR("Grabbed")))) return nullptr;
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
World::Kind World::kindOf(UObject* o) {
    static UClass *item = nullptr, *chest = nullptr;
    if (!item) item = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Game/Blueprints/ItemPickup_Base.ItemPickup_Base_C"));
    if (!chest) chest = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Game/Props/Chest_00/Chest.Chest_C"));
    if (item && o->IsA(item)) return flag(o, STR("IsADrop")) || flag(o, STR("TransientPickup")) ? Kind::Own : Kind::Item;
    if (chest && o->IsA(chest)) return Kind::Chest;
    const auto name = o->GetClassPrivate()->GetName();
    auto has = [&](const TCHAR* word) { return name.find(word) != StringType::npos; };
    for (const auto* way : {STR("Gargoyle_Switch"), STR("DamageTarget"), STR("WebBossWall")}) if (has(way)) return Kind::Way; // fires to light, targets to hit, a web to burn
    for (const auto* never : {STR("Spawner"), STR("Quest"), STR("Boss"), STR("Key"), STR("Pickup"), STR("Item"), STR("Chest"), STR("Shop"), STR("Challenge"), STR("challenge")}) if (has(never)) return Kind::Own;
    for (const auto* way : {STR("Door"), STR("Gate"), STR("SecretWall"), STR("Lever"), STR("Elevator"), STR("Lift"), STR("Barricade"), STR("Breakable"), STR("Bridge")}) if (has(way)) return Kind::Way;
    return Kind::Own;
}

void World::start() {
    made.clear(); // not what was heard: the host's list of what was found before can come together with its welcome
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
        if (!i || !d || i->GetSize() != 4 || d->GetSize() != 4 || !active->shared(self)) return;
        active->made.push_back({FWeakObjectPtr(self), *reinterpret_cast<const int32*>(frame.Locals() + i->GetOffset_Internal()), *reinterpret_cast<const int32*>(frame.Locals() + d->GetOffset_Internal())});
    }, o);
}

void World::stop() { active = nullptr; made.clear(); waiting.clear(); all.clear(); }
void World::found(UObject* o, uint32_t id) { objects[id] = FWeakObjectPtr(o); }

void World::remember(const WorldChange& c) {
    std::erase_if(all, [&](const WorldChange& x) { return x.level == c.level && x.id == c.id && x.index == c.index; });
    if (all.size() < 4000) all.push_back(c);
}

std::vector<WorldChange> World::changes(uint32_t level, int self) {
    std::vector<WorldChange> out;
    for (auto& m : made) if (UObject* o = m.who.Get(); o && m.value != 0) { // zeros are written while loading; nothing opened is ever sent as shut
        WorldChange c; c.by = static_cast<uint8_t>(self); c.level = level; c.index = m.index; c.value = m.value; c.id = 2166136261u;
        for (auto ch : o->GetFullName()) c.id = (c.id ^ static_cast<uint32_t>(ch)) * 16777619u;
        remember(c); out.push_back(c); ++sent; last = c.id;
    }
    made.clear();
    return out;
}

void World::again() {
    for (const auto& c : all) if (std::none_of(waiting.begin(), waiting.end(), [&](const WorldChange& x) { return x.level == c.level && x.id == c.id && x.index == c.index; })) waiting.push_back(c);
}

void World::receive(const WorldChange& c) {
    if (c.value == 0) return;
    remember(c);
    std::erase_if(waiting, [&](const WorldChange& x) { return x.level == c.level && x.id == c.id && x.index == c.index; });
    waiting.push_back(c);
}

// The key went into the chest in the other player's game. It is of no more use in this one either.
static void spend(UObject* chest, UObject* key) {
    if (!key) return;
    Call get(UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Game/Blueprints/ActiveSaveGetter.Default__ActiveSaveGetter_C")), STR("GetCurrentlyActiveSave"));
    get.set(STR("__WorldContext"), chest);
    UObject* save = get.run() ? get.get<UObject*>(STR("Save")) : nullptr;
    FProperty* p = save ? save->GetPropertyByNameInChain(STR("InventoryContents")) : nullptr;
    if (!p || p->GetSize() != 80) return;
    struct Item { UObject* what; int32 count, pad, next, index; };
    struct List { Item* data; int32 num, max; };
    const auto& items = *p->ContainerPtrToValuePtr<List>(save);
    for (int32 i = 0; items.data && i < std::min(items.num, 5000); ++i) if (items.data[i].what == key && items.data[i].count > 0 && items.data[i].count < 1'000'000) {
        items.data[i].count = 0;
        Call(save, STR("FullyRefreshInventoryTagCount")).run();
        return;
    }
}

// Taking a meal also leaves a meal ticket beside it, as a thing of its own. Who gets the meal from a teammate gets that too.
static void giveTicket(UObject* meal) {
    struct Soft { int32 index = -1, serial = 0, tag = 0, pad = 0; FName path; const wchar_t* sub = nullptr; int32 num = 0, max = 0; } ticket;
    static_assert(sizeof(Soft) == 40);
    if (!loadAsset(STR("/Game/Items/KeyItems/Mealticket/mealticket_Item.mealticket_Item"))) return;
    ticket.path = FName(STR("/Game/Items/KeyItems/Mealticket/mealticket_Item.mealticket_Item"), FNAME_Add);
    UObject* saves = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Game/Blueprints/SaveSystem/SaveFunctions.Default__SaveFunctions_C"));
    if (!saves) { std::vector<UObject*> m; UObjectGlobals::FindObjects(1, STR("SaveFunctions_C"), nullptr, m, 0, 0, false); if (!m.empty()) saves = m[0]; }
    if (!Call(saves, STR("AddItemToInventory")).set(STR("Item"), ticket).set(STR("Count"), int32{1}).set(STR("__WorldContext"), meal).run()) log(STR("a meal ticket could not be given"));
}

void World::apply(uint32_t level) {
    if (waiting.empty()) return;
    std::erase_if(waiting, [&](const WorldChange& c) {
        if (c.level != level) return false;
        const auto at = objects.find(c.id);
        UObject* o = at == objects.end() ? nullptr : at->second.Get();
        if (!o || !shared(o)) return false; // not loaded yet: it stays until it is
        if (const Kind kind = kindOf(o); kind != Kind::Way) {
            if (toVec(static_cast<AActor*>(o)->K2_GetActorLocation()).length() < 1) return false;
            // What the save says, not what the object looks like: it may only just have loaded.
            Call had(o, STR("GetSavableActorDataAtIndex"));
            had.set(STR("Index"), int32{0});
            if (c.index != 0) return true;
            if (!had.run()) { ++unread; return true; }
            if (had.get<bool>(STR("ValueAsBool")) || (kind == Kind::Item && flag(o, STR("Acquired")))) { ++owned; return true; } // this player has it
            applying = true;
            if (onShared) { // what it is has to be asked before it is given
                Call what(o, STR("GetPickupConfigData"));
                UObject* data = kind == Kind::Item && what.run() ? what.get<UObject*>(STR("ItemData")) : nullptr;
                const auto name = withoutBlanks(textOf(data, STR("Name")));
                onShared(c, kind == Kind::Chest ? std::string{} : name.empty() ? std::string("an item") : name);
            }
            if (kind == Kind::Chest) { if (flag(o, STR("ConsumeKey"))) spend(o, objectProperty(o, STR("RequiredKey"))); Call(o, STR("Open")).run(); }
            else {
                Call(o, STR("Save Data Index to World Save")).set(STR("Index"), int32{0}).set(STR("Data"), c.value).run();
                Call(o, STR("SetState")).set(STR("AlreadyAcquired"), true).run();
                Call(o, STR("GrantItemsAndActivate")).run();
                if (o->GetPropertyByNameInChain(STR("TicketPos"))) giveTicket(o);
                Call(o, STR("RefreshFullState")).run();
                static_cast<AActor*>(o)->SetActorHiddenInGame(true);
            }
            applying = false;
            ++items; ++applied; last = c.id;
            return true;
        }
        Call is(o, STR("GetSavableActorDataAtIndex"));
        is.set(STR("Index"), c.index);
        if (is.run() && is.get<bool>(STR("IsSet")) && is.get<int32>(STR("Value")) == c.value) return true; // it is so already
        applying = true;
        // These do what they are there for only at that moment, not when their state is put back: a lit fire counts for its door.
        const auto kind = o->GetClassPrivate()->GetName();
        const TCHAR* act = kind.find(STR("Gargoyle_Switch")) != StringType::npos ? STR("Activate") : kind.find(STR("DamageTarget")) != StringType::npos ? STR("Hit") : nullptr;
        if (act && Call(o, act).run()) { applying = false; ++applied; last = c.id; return true; }
        const bool ok = Call(o, STR("Save Data Index to World Save")).set(STR("Index"), c.index).set(STR("Data"), c.value).run();
        if (ok) Call(o, STR("RestoreFromSave")).run();
        applying = false;
        ++applied; last = c.id;
        return true;
    });
}

std::optional<Vec3> World::nearest(Vec3 to) {
    std::optional<Vec3> best;
    for (auto& [id, w] : objects) if (UObject* o = w.Get(); o && (kindOf(o) == Kind::Item || kindOf(o) == Kind::Chest) && !flag(o, STR("Acquired"))) {
        const Vec3 at = toVec(static_cast<AActor*>(o)->K2_GetActorLocation());
        if (at.length() > 1 && (!best || (at - to).length() < (*best - to).length())) best = at;
    }
    return best;
}
std::optional<World::Thing> World::aimedAt(const Aim& aim) {
    std::optional<Thing> best; float least = 1;
    for (auto& [id, w] : objects) {
        UObject* o = w.Get();
        if (!o) continue;
        const Vec3 at = toVec(static_cast<AActor*>(o)->K2_GetActorLocation());
        if (at.length() < 1 || (at - aim.from).length() > 8'000) continue;
        const Kind kind = kindOf(o);
        if (kind != Kind::Item && kind != Kind::Chest) continue;
        const auto off = qdp::aimedAt(aim, at + Vec3{0, 0, 30}, kind == Kind::Chest ? 90.f : 60.f);
        if (!off || *off >= least) continue;
        Call had(o, STR("GetSavableActorDataAtIndex"));
        had.set(STR("Index"), int32{0});
        if (flag(o, STR("Acquired")) || (had.run() && had.get<bool>(STR("ValueAsBool")))) continue;
        best = {id, at, kind == Kind::Chest}; least = *off;
    }
    return best;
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
    copies.clear(); begun.clear(); flying.clear();
    active = nullptr;
}

void Shots::begin(UObject* o) {
    if (!o->IsA(actorClass())) return;
    if (enemyClass() && o->IsA(enemyClass())) { if (onEnemy) onEnemy(o); return; }
    static UClass* base = nullptr; // loaded together with the first enemy that shoots
    if (!base) base = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Game/Enemies/Shared/Enemy_Projectile_Base.Enemy_Projectile_Base_C"));
    if (base && o->GetClassPrivate()->IsChildOf(base)) begun.push_back(FWeakObjectPtr(o));
    else if (onOther) onOther(o);
}

namespace {
struct F3 { float x, y, z; };
Vec3 shotVelocity(UObject* shot) {
    UObject* m = objectProperty(shot, STR("ProjectileMovement"));
    const auto* v = m ? valueOf<F3>(m, STR("Velocity")) : nullptr;
    return v ? Vec3{v->x, v->y, v->z} : Vec3{};
}
FRotator along(Vec3 v) {
    const float deg = 57.29578f;
    return FRotator(std::atan2(v.z, std::sqrt(v.x * v.x + v.y * v.y)) * deg, std::atan2(v.y, v.x) * deg, 0);
}
}

// A shot's damage: the enemy fills it in after making the shot, so copies have to be told.
float* shotDamage(UObject* shot) {
    auto* p = static_cast<FStructProperty*>(shot->GetPropertyByNameInChain(STR("Damage")));
    if (!p) return nullptr;
    for (FProperty* f : TFieldRange<FProperty>(p->GetStruct(), EFieldIterationFlags::None))
        if (f->GetName() == STR("DamageAmount") && f->GetSize() == sizeof(float)) return reinterpret_cast<float*>(p->ContainerPtrToValuePtr<uint8_t>(shot) + f->GetOffset_Internal());
    return nullptr;
}

Shots::Report Shots::report(double now, uint32_t level, Enemies& enemies) {
    Report out;
    for (auto& w : begun) if (UObject* o = w.Get()) {
        Shot s; s.actor = w; s.id = nextId++; s.pos = toVec(static_cast<AActor*>(o)->K2_GetActorLocation()); s.vel = shotVelocity(o);
        ShotSpawn m; m.sent = now; m.id = s.id; m.level = level; m.pos = s.pos; m.vel = s.vel; m.cls = pathOf(o->GetClassPrivate());
        bool shot = false;
        m.enemy = enemies.idOf(enemyBehind(o, shot));
        if (const float* d = shotDamage(o)) m.damage = std::clamp(*d, 0.f, 10'000.f);
        m.effects = qdp::effectsOf(o, STR("Damage"));
        if (!ShotSpawn::allowedClass(m.cls)) continue;
        out.began.push_back(m); flying.push_back(s); ++count;
    }
    begun.clear();
    const bool send = due(nextStates, now, 1.0 / 30);
    std::erase_if(flying, [&](Shot& s) {
        UObject* o = s.actor.Get();
        const bool hit = o && flag(o, STR("AlreadyHit"));
        if (o && !hit) { s.pos = toVec(static_cast<AActor*>(o)->K2_GetActorLocation()); s.vel = shotVelocity(o); }
        if (!o || hit) { out.ended.push_back({now, s.id}); return true; }
        if (send) {
            if (out.states.empty() || out.states.back().shots.size() == ShotStates::kMax) { out.states.emplace_back(); out.states.back().sent = now; }
            out.states.back().shots.push_back({s.id, s.pos, s.vel});
        }
        return false;
    });
    return out;
}

const std::vector<Effect>* Shots::effectsOf(UObject* o) {
    if (active) for (auto& [id, c] : active->copies) if (c.actor.Get() == o) return &c.spawn.effects;
    return nullptr;
}
void Shots::receive(const ShotSpawn& s) { if (copies.size() < 300) { auto& c = copies[s.id]; c.spawn = s; c.motion.push({s.sent, s.pos, s.vel, 0}); } }
void Shots::receive(const ShotStates& b) { for (const auto& s : b.shots) if (const auto c = copies.find(s.id); c != copies.end()) c->second.motion.push({b.sent, s.pos, s.vel, 0}); }
void Shots::receive(const ShotEnd& e) { if (const auto c = copies.find(e.id); c != copies.end()) c->second.end = e.sent; }

// The Queen's orb tells her when it has caught this player. In the host's game she arranges that when she throws it;
// here the orb was made for her, so it has to be done for her too.
static void tellWhenCaught(UObject* orb, UObject* thrower) {
    static const FName caught(STR("OrbProjectileHitPlayer"), FNAME_Add);
    struct Listener { FWeakObjectPtr who; FName what; };
    struct List { Listener* data; int32 num, max; };
    static_assert(sizeof(Listener) == 16);
    FProperty* p = orb->GetPropertyByNameInChain(STR("GrabbedPlayer"));
    if (!p || p->GetSize() != sizeof(List) || !thrower || !thrower->GetFunctionByNameInChain(STR("OrbProjectileHitPlayer"))) return;
    auto& list = *p->ContainerPtrToValuePtr<List>(orb);
    if (list.data || list.num) return;
    auto* one = static_cast<Listener*>(FMemory::Malloc(sizeof(Listener))); // the game frees it with the orb
    if (!one) return;
    new (one) Listener{FWeakObjectPtr(thrower), caught};
    list = {one, 1, 1};
}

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
                    tellWhenCaught(a, enemies.synced(c.spawn.enemy));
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
            if (over && a->GetPropertyByNameInChain(STR("GrabbedPlayer")) && a->GetFunctionByNameInChain(STR("Explode"))) {
                // An orb that hunts a player and bursts. It burst there; left to itself it would now hunt this one.
                Call(a, STR("Explode")).run();
                c.released = now;
            } else if (over) {
                // The host's hit a wall, or another player. Fly on: here it meets that wall itself, or, if it was
                // this player and they were out of its way, goes past.
                if (UObject* m = objectProperty(a, STR("ProjectileMovement"))) {
                    if (auto* v = valueOf<F3>(m, STR("Velocity"))) *v = {way.x, way.y, way.z};
                    if (auto* p = m->GetPropertyByNameInChain(STR("bIsHomingProjectile")); p && p->GetClass().GetName() == STR("BoolProperty")) static_cast<FBoolProperty*>(p)->SetPropertyValueInContainer(m, false); // it had its chance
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

void Targeting::update(Game& game, double now, const std::array<Player, kMaxPlayers>& players, Enemies& choose_, bool chooseNow) {
    Enemies* choose = chooseNow ? &choose_ : nullptr;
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
        if (auto* h = valueOf<float>(body, STR("Health"))) {
            // Only a gauge of the damage done. It must never run out: the game would take the body's death for the
            // host's own and end the host's game.
            // What it lost says that a blow counted; how strong it was before anybody's armour was noted when it was struck.
            const float gone = given[i] > 0 && *h < given[i] - 0.01f ? given[i] - *h : 0.f;
            auto blows = std::exchange(struck[i], {});
            if (gone > 0 && std::none_of(blows.begin(), blows.end(), [](const Blow& b) { return b.amount > 0; })) {
                if (blows.empty()) blows.emplace_back();
                blows.back().amount = gone;
                blows.back().flags = 0;
            }
            for (auto& b : blows) {
                if (b.amount > 0 ? gone <= 0 : b.effects.empty()) continue; // it did nothing
                Hurt hurt{b.amount, std::move(b.effects)};
                hurt.sent = now; hurt.flags = b.flags; hurt.from = b.from;
                hurt.at = toVec(body->K2_GetActorLocation());
                bool part = false;
                if (auto* by = static_cast<AActor*>(enemyBehind(b.by.Get(), part))) { hurt.enemy = choose_.idOf(by); hurt.distance = (toVec(by->K2_GetActorLocation()) - hurt.at).length(); }
                if (onHurt) onHurt(static_cast<int>(i), hurt);
            }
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
        if (auto** t = valueOf<UObject*>(e, STR("TargetPlayer")); t && c.player >= 0) *t = c.player ? bodies[static_cast<size_t>(c.player)].Get() : host;
        see(e, c, c.player > 0 ? bodies[static_cast<size_t>(c.player)].Get() : nullptr, c.player > 0 ? who[static_cast<size_t>(c.player)].distance : 0);
    }
    std::erase_if(choices, [&](const auto& x) { return now - x.second.seen > 5; });
}

void Targeting::hit(UObject* enemy, int player, float share, double now) {
    if (const auto c = choices.find(enemy); c != choices.end()) c->second.threat.hit(player, share, now);
}

void Targeting::strike(UObject* body, UObject* by, float amount, uint8_t flags, Vec3 from) {
    for (size_t i = 1; i < bodies.size(); ++i) if (bodies[i].Get() == body && struck[i].size() < 16) { struck[i].push_back({FWeakObjectPtr(by), amount, flags, from}); return; }
}
void Targeting::affect(UObject* body, const std::vector<Effect>& effects, UObject* by) { // right after the blow, if it was one
    for (size_t i = 1; i < bodies.size(); ++i) if (bodies[i].Get() == body) {
        if (struck[i].empty() || struck[i].back().by.Get() != by) { if (struck[i].size() >= 16) return; struck[i].push_back({FWeakObjectPtr(by)}); }
        addEffects(struck[i].back().effects, effects);
    }
}

// An enemy can stay awake long after everybody ran from it, and come after them through the level without seeing them. A fight is
// one that is beside the player, or that sees them from not too far away.
Targeting::Chase Targeting::chase(int player) const {
    Chase c;
    auto* them = static_cast<AActor*>((player == 0 ? hostPawn : bodies[static_cast<size_t>(player)]).Get());
    if (!them) return c;
    const Vec3 at = toVec(them->K2_GetActorLocation());
    for (auto& [e, x] : choices) {
        UObject* o = x.enemy.Get();
        if (!o || x.player != player || !flag(o, STR("bAggrod")) || flag(o, STR("bDead"))) continue;
        const Vec3 where = toVec(static_cast<AActor*>(o)->K2_GetActorLocation());
        if (where.length() < 1) continue; // its part of the map is not loaded
        const float d = (where - at).length();
        if (d < 1200) c.fight = true;
        else if (d < 3000 && !c.fight) if (Call sees(o, STR("Can See Target Player")); sees.run()) c.fight = sees.get<bool>(STR("CanSeePlayer"));
        if (d < c.distance) { const auto n = o->GetClassPrivate()->GetName(); c.distance = d; c.enemy.assign(n.begin(), n.end()); }
    }
    return c;
}

void Targeting::stop() {
    UObject* host = hostPawn.Get();
    for (auto& [e, c] : choices) if (UObject* o = c.enemy.Get()) see(o, c, nullptr, 0);
    for (auto& [e, c] : choices) if (UObject* o = c.enemy.Get()) if (auto** t = valueOf<UObject*>(o, STR("TargetPlayer"))) *t = host;
    choices.clear();
    for (auto& b : bodies) { if (auto* a = static_cast<AActor*>(b.Get())) a->K2_DestroyActor(); b.Reset(); }
}

std::string Targeting::awake() const {
    std::string s;
    for (auto& [e, c] : choices) if (UObject* o = c.enemy.Get(); o && flag(o, STR("bAggrod"))) {
        const auto n = o->GetName();
        s += " [" + std::string(n.begin(), n.end()) + " on player " + std::to_string(c.player + 1);
        for (const auto* i : {STR("CurrentStateIndex"), STR("CurrentSubState")}) if (auto* v = valueOf<int>(o, i)) s += " " + std::to_string(*v);
        for (const auto* b : {STR("bPlayerIsSeen"), STR("bIsChasing"), STR("bIsAttacking"), STR("bInRecoveryTime"), STR("bIsAIDisabled"), STR("bIsStaggered")}) s += flag(o, b) ? " 1" : " 0";
        Call blocked(o, STR("IsAIBlocked")); if (blocked.run()) s += blocked.get<bool>(STR("ReturnValue")) ? " blocked" : " free";
        Call can(o, STR("Can See Target Player")); if (can.run()) s += can.get<bool>(STR("CanSeePlayer")) ? " sees" : " blind";
        Call dist(o, STR("GetDistanceToPlayerForAI")); if (dist.run()) s += " d3 " + std::to_string(int(dist.get<float>(STR("Dist3D")))) + " d2 " + std::to_string(int(dist.get<float>(STR("Dist2D"))));
        if (auto* r = valueOf<float>(o, STR("SeenPlayerRange"))) s += " range " + std::to_string(int(*r));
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
