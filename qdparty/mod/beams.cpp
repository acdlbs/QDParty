#include "beams.hpp"
#include "reflect.hpp"
#include <Unreal/Property/FArrayProperty.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <Unreal/FFrame.hpp>
#include <chrono>
#include <format>

namespace qdp {
namespace {
std::string plain(const StringType& s) { return std::string(s.begin(), s.end()); }
UClass* engineClass(const TCHAR* path, UClass*& c) { return c ? c : c = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, path); }
UClass* effectClass() { static UClass* c = nullptr; return engineClass(STR("/Script/Niagara.NiagaraComponent"), c); }
bool isEffect(UObject* o) { return o && effectClass() && o->IsA(effectClass()); }

struct Part { StringType name; int32 at; bool steady; }; // steady: a beam that is a part of the enemy and only shown or hidden
// The settings of this class that can hold an effect it made.
const std::vector<Part>& partsOf(UClass* c) {
    struct Kind { FName name; UObject* outer = nullptr; std::vector<Part> parts; };
    static std::unordered_map<UClass*, Kind> known; // the name too: a class can be unloaded and its place reused
    if (const auto k = known.find(c); k != known.end() && k->second.name == c->GetNamePrivate() && k->second.outer == c->GetOuterPrivate()) return k->second.parts;
    std::vector<Part> out;
    for (UStruct* u = c; u; u = u->GetSuperStruct()) {
        if (u->GetFullName().find(STR("/Script/")) != StringType::npos) break;
        for (FProperty* p : TFieldRange<FProperty>(u, EFieldIterationFlags::None)) {
            if (p->GetClass().GetName() != STR("ObjectProperty")) continue;
            const auto n = p->GetName();
            const bool steady = n == STR("GunLaser") || n == STR("Laser_C") || n == STR("Laser_L") || n == STR("Laser_R");
            const bool glow = n.find(STR("Laser")) != StringType::npos || n.find(STR("FX")) != StringType::npos || n.find(STR("Beam")) != StringType::npos;
            if (steady || glow) out.push_back({n, p->GetOffset_Internal(), steady});
        }
    }
    return (known[c] = {c->GetNamePrivate(), c->GetOuterPrivate(), std::move(out)}).parts;
}
bool shows(UObject* part, bool steady) {
    Call c(part, steady ? STR("IsVisible") : STR("IsActive"));
    return c.run() && c.get<bool>(STR("ReturnValue"));
}
struct Known { const TCHAR* name; uint8_t bit; };
constexpr Known kValues[] = {{STR("Start"), BeamLook::Start}, {STR("End"), BeamLook::End}, {STR("Length"), BeamLook::Length}, {STR("Fade"), BeamLook::Fade}, {STR("laserHeightMul"), BeamLook::Height}};

struct RawArray { const uint8_t* data; int32 num, max; };
FProperty* member(UStruct* s, const TCHAR* name) {
    for (; s; s = s->GetSuperStruct()) for (FProperty* p : TFieldRange<FProperty>(s, EFieldIterationFlags::None)) if (p->GetName() == name) return p;
    return nullptr;
}
// The values set on an effect, from the list the engine keeps of them.
void readValues(UObject* fx, BeamLook& l) {
    struct Layout { int32 store = -1, list = 0, data = 0, size = 0, name = 0, offset = 0; };
    static const Layout at = [&] {
        Layout o;
        auto* store = static_cast<FStructProperty*>(fx->GetPropertyByNameInChain(STR("OverrideParameters")));
        if (!store) return o;
        FProperty *list = member(store->GetStruct(), STR("SortedParameterOffsets")), *data = member(store->GetStruct(), STR("ParameterData"));
        if (!list || !data || list->GetSize() != 16 || data->GetSize() != 16) return o;
        auto* inner = static_cast<FStructProperty*>(static_cast<FArrayProperty*>(list)->GetInner());
        FProperty *name = member(inner->GetStruct(), STR("Name")), *offset = member(inner->GetStruct(), STR("Offset"));
        if (!name || !offset || name->GetSize() != 8 || offset->GetSize() != 4) return o;
        return Layout{store->GetOffset_Internal(), list->GetOffset_Internal(), data->GetOffset_Internal(), inner->GetSize(), name->GetOffset_Internal(), offset->GetOffset_Internal()};
    }();
    if (at.store < 0) return;
    const auto* store = reinterpret_cast<const uint8_t*>(fx) + at.store;
    const auto& list = *reinterpret_cast<const RawArray*>(store + at.list);
    const auto& data = *reinterpret_cast<const RawArray*>(store + at.data);
    if (!list.data || !data.data || list.num < 0 || list.num > 200) return;
    static const auto names = [] { std::vector<std::pair<FName, FName>> v; for (const auto& k : kValues) v.push_back({FName(k.name, FNAME_Add), FName((StringType(STR("User.")) + k.name).c_str(), FNAME_Add)}); return v; }();
    for (int32 i = 0; i < list.num; ++i) {
        const auto* e = list.data + i * at.size;
        const FName& n = *reinterpret_cast<const FName*>(e + at.name);
        const int32 off = *reinterpret_cast<const int32*>(e + at.offset);
        for (size_t k = 0; k < std::size(kValues); ++k) {
            if (n != names[k].first && n != names[k].second) continue;
            const int32 size = kValues[k].bit <= BeamLook::End ? 12 : 4;
            if (off < 0 || off + size > data.num) continue;
            const void* v = data.data + off;
            switch (kValues[k].bit) {
            case BeamLook::Start: std::memcpy(&l.start, v, 12); break;
            case BeamLook::End: std::memcpy(&l.end, v, 12); break;
            case BeamLook::Length: std::memcpy(&l.length, v, 4); break;
            case BeamLook::Fade: std::memcpy(&l.fade, v, 4); break;
            case BeamLook::Height: std::memcpy(&l.height, v, 4); break;
            }
            l.has |= kValues[k].bit;
        }
    }
}
BeamLook lookOf(UObject* part, bool steady) {
    BeamLook l;
    const auto ask = [&](const TCHAR* fn) { Call c(part, fn); return c.run() ? c.get<Vec3>(STR("ReturnValue")) : Vec3{}; };
    l.pos = ask(STR("K2_GetComponentLocation")); l.rot = ask(STR("K2_GetComponentRotation")); l.scale = ask(STR("K2_GetComponentScale"));
    if (!steady) readValues(part, l);
    return l;
}
void give(UObject* part, const BeamLook& l) {
    Call(part, STR("K2_SetWorldLocationAndRotation")).set(STR("NewLocation"), l.pos).set(STR("NewRotation"), l.rot).set(STR("bTeleport"), true).run();
    Call(part, STR("SetWorldScale3D")).set(STR("NewScale"), l.scale).run();
    const auto set = [&](const TCHAR* name, auto v) {
        Call(part, sizeof(v) == 12 ? STR("SetVariableVec3") : STR("SetVariableFloat")).set(STR("InVariableName"), FName(name, FNAME_Add)).set(STR("InValue"), v).run();
    };
    if (l.has & BeamLook::Start) set(STR("Start"), l.start);
    if (l.has & BeamLook::End) set(STR("End"), l.end);
    if (l.has & BeamLook::Length) set(STR("Length"), l.length);
    if (l.has & BeamLook::Fade) set(STR("Fade"), l.fade);
    if (l.has & BeamLook::Height) set(STR("laserHeightMul"), l.height);
}
} // namespace

// The effects that enemies let off without keeping hold of them can only be noticed as they are made.
void Beams::start() {
    active = this;
    static bool hooked = false;
    if (hooked) return;
    hooked = true;
    for (const auto* name : {STR("/Script/Niagara.NiagaraFunctionLibrary:SpawnSystemAtLocation"), STR("/Script/Niagara.NiagaraFunctionLibrary:SpawnSystemAttached")}) {
        auto* f = UObjectGlobals::StaticFindObject<UFunction*>(nullptr, nullptr, name);
        if (!f) { log(StringType(STR("not found: ")) + name); continue; }
        UObjectGlobals::RegisterHook(f, [](UnrealScriptFunctionCallableContext&, void*) {}, [](UnrealScriptFunctionCallableContext& c, void*) {
            auto* from = c.TheStack.Object() == c.Context ? c.TheStack.PreviousFrame() : &c.TheStack; // the frame can be the function's own
            if (active && from && from->Object() && c.RESULT_DECL) active->letOff(from->Object(), from->Node(), *static_cast<UObject**>(c.RESULT_DECL)); // only from scripts
        }, nullptr);
    }
}
static double secondsNow() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
void Beams::letOff(UObject* by, UFunction* in, UObject* effect) {
    if (!effect || !in || fresh.size() >= 60) return;
    bool part = false;
    UObject* enemy = enemyBehind(by, part);
    if (!enemy || part) return; // shots and puddles have their own copies
    // Blood, deaths and ailments follow from what every game does by itself.
    static const FName base(STR("EnemyBase_C"), FNAME_Add), struck(STR("TryApplyDamage"), FNAME_Add), horn(STR("DoHornBreak"), FNAME_Add);
    if (const FName n = in->GetNamePrivate(); n == struck || n == horn || !in->GetOuterPrivate() || in->GetOuterPrivate()->GetNamePrivate() == base) return;
    fresh.push_back({FWeakObjectPtr(effect), FWeakObjectPtr(enemy), secondsNow()});
}
void Beams::tellBursts(Enemies& enemies) {
    for (const auto& f : fresh) {
        UObject *fx = f.effect.Get(), *enemy = f.enemy.Get();
        if (!fx || !enemy || std::any_of(going.begin(), going.end(), [&](const auto& g) { return g.first.second == fx; })) continue; // a beam: followed as one
        Burst b; b.sent = f.at; b.enemy = enemies.idOf(enemy);
        UObject* asset = objectProperty(fx, STR("Asset"));
        if (!b.enemy || !asset) continue;
        b.asset = pathOf(asset);
        const auto* bound = valueOf<Vec3>(fx, STR("RelativeLocation")); const auto* turned = valueOf<Vec3>(fx, STR("RelativeRotation")); const auto* size = valueOf<Vec3>(fx, STR("RelativeScale3D"));
        b.attached = objectProperty(fx, STR("AttachParent")) && objectProperty(fx, STR("AttachParent")) == objectProperty(enemy, STR("Mesh"));
        if (b.attached && bound && turned && size) {
            b.pos = *bound; b.rot = *turned; b.scale = *size;
            if (const auto* s = valueOf<FName>(fx, STR("AttachSocketName"))) b.socket = plain(s->ToString());
        } else { const BeamLook l = lookOf(fx, true); b.attached = false; b.pos = l.pos; b.rot = l.rot; b.scale = l.scale; }
        if (const auto* order = valueOf<int32>(fx, STR("TranslucencySortPriority"))) b.order = static_cast<int8_t>(std::clamp(*order, -100, 100));
        if (b.asset.starts_with("/Game/") && let.size() < 100) let.push_back(std::move(b));
    }
    fresh.clear();
}
void Beams::showBursts(double show, AActor* me, Enemies& enemies) {
    const double now = secondsNow();
    for (const auto& f : fresh) if (UObject *fx = f.effect.Get(), *enemy = f.enemy.Get(); fx && enemy) if (const uint32_t id = enemies.idOf(enemy)) if (UObject* asset = objectProperty(fx, STR("Asset"))) own.push_back({id, pathOf(asset), f.at});
    fresh.clear();
    std::erase_if(own, [&](const Own& o) { return now - o.at > 2.5; });
    std::erase_if(playing, [&](const LetOff& p) { // none may stay on for good
        UObject* fx = p.effect.Get();
        if (fx && now - p.at < 8) return false;
        if (fx) Call(fx, STR("Deactivate")).run();
        return true;
    });
    std::erase_if(bursts, [&](const Burst& b) {
        if (b.sent > show) return false;
        UObject* enemy = enemies.synced(b.enemy);
        if (!enemy || !me || show - b.sent > 1.5) return true;
        if (const auto o = std::find_if(own.begin(), own.end(), [&](const Own& x) { return x.enemy == b.enemy && x.asset == b.asset; }); o != own.end()) { own.erase(o); ++burstsOwn; return true; }
        UObject* asset = loadAsset(StringType(b.asset.begin(), b.asset.end()).c_str());
        if (!asset || asset->GetClassPrivate()->GetName() != STR("NiagaraSystem")) { ++failed; return true; }
        Call spawn(UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/Niagara.Default__NiagaraFunctionLibrary")), b.attached ? STR("SpawnSystemAttached") : STR("SpawnSystemAtLocation"));
        spawn.set(STR("SystemTemplate"), asset).set(STR("Location"), b.pos).set(STR("Rotation"), b.rot).set(STR("bAutoDestroy"), true).set(STR("bAutoActivate"), true);
        if (b.attached) spawn.set(STR("AttachToComponent"), objectProperty(enemy, STR("Mesh"))).set(STR("AttachPointName"), FName(StringType(b.socket.begin(), b.socket.end()).c_str(), FNAME_Add)).set(STR("LocationType"), uint8_t{0});
        else spawn.set(STR("WorldContextObject"), static_cast<UObject*>(me)).set(STR("Scale"), b.scale);
        UObject* fx = spawn.run() ? spawn.get<UObject*>(STR("ReturnValue")) : nullptr;
        if (!fx) { ++failed; return true; }
        if (b.attached && (b.scale - Vec3{1, 1, 1}).length() > 0.01f) Call(fx, STR("SetRelativeScale3D")).set(STR("NewScale3D"), b.scale).run();
        if (b.order) Call(fx, STR("SetTranslucentSortPriority")).set(STR("NewTranslucentSortPriority"), static_cast<int32>(b.order)).run();
        ++burstsShown;
        playing.push_back({FWeakObjectPtr(fx), FWeakObjectPtr(enemy), now});
        return true;
    });
}

void Beams::acting(UObject* action) { if (actions.size() < 100) actions.push_back(FWeakObjectPtr(action)); }

Beams::Report Beams::report(double now, const std::vector<Vec3>& players, Enemies& enemies) {
    Report out;
    if (!due(next, now, 1.0 / 30)) return out;
    for (auto& [k, g] : going) g.found = false;
    const auto look = [&](UObject* holder, UObject* enemy) {
        for (const auto& p : partsOf(holder->GetClassPrivate())) {
            UObject* part = *reinterpret_cast<UObject* const*>(reinterpret_cast<const uint8_t*>(holder) + p.at);
            if (!part || (!p.steady && !isEffect(part)) || !shows(part, p.steady)) continue;
            // An effect that belongs to the enemy for good glows in every game by itself.
            if (!p.steady) if (const auto* how = valueOf<uint8_t>(part, STR("CreationMethod")); how && *how) continue;
            const uint32_t id = enemies.idOf(enemy);
            if (!id) return;
            auto& g = going[{enemy, part}];
            g.found = true;
            const BeamLook l = lookOf(part, p.steady);
            if (!g.told) {
                BeamBegin b; b.sent = now; b.enemy = id; b.part = plain(p.name); b.look = l;
                if (!p.steady) b.asset = pathOf(objectProperty(part, STR("Asset")));
                if (!g.id) { g.id = nextId++; ++count; }
                b.id = g.id; g.told = true; g.look = l;
                if (p.steady || b.asset.starts_with("/Game/")) out.began.push_back(std::move(b));
            } else if (const bool moves = !(l == g.look); moves || g.moved) {
                g.moved = moves; g.look = l; // and once more after it stops
                if (out.states.empty() || out.states.back().beams.size() == BeamStates::kMax) { out.states.emplace_back(); out.states.back().sent = now; }
                out.states.back().beams.push_back({g.id, l});
            }
        }
    };
    const auto close = [&](UObject* e) { const Vec3 at = toVec(static_cast<AActor*>(e)->K2_GetActorLocation()); return std::any_of(players.begin(), players.end(), [&](Vec3 p) { return (p - at).length() < 10'000; }); };
    for (UObject* e : enemies.all()) if (close(e) && !flag(e, STR("bDead"))) look(e, e);
    std::erase_if(actions, [&](FWeakObjectPtr& w) {
        UObject* a = w.Get();
        bool part = false;
        UObject* e = a ? enemyBehind(a, part) : nullptr;
        if (!e || flag(e, STR("bDead"))) return true;
        if (close(e)) look(a, e);
        return false;
    });
    std::erase_if(going, [&](const auto& x) { if (!x.second.found) out.ended.push_back({now, x.second.id}); return !x.second.found; });
    tellBursts(enemies);
    return out;
}

void Beams::receive(const BeamBegin& b) {
    if (copies.size() >= 200 || copies.contains(b.id)) return;
    auto& c = copies[b.id]; c.what = b; c.path.push(b.sent, b.look); c.heard = b.sent;
}
void Beams::receive(const BeamStates& s) { for (const auto& b : s.beams) if (const auto c = copies.find(b.id); c != copies.end()) { c->second.path.push(s.sent, b.look); c->second.heard = std::max(c->second.heard, s.sent); } }
void Beams::receive(const BeamEnd& e) { if (const auto c = copies.find(e.id); c != copies.end()) c->second.end = e.sent; }

void Beams::follow(double show, AActor* me, Enemies& enemies) {
    showBursts(show, me, enemies);
    for (auto it = copies.begin(); it != copies.end();) {
        Copy& c = it->second;
        if (c.what.sent > show) { ++it; continue; }
        const bool steady = c.what.asset.empty();
        UObject* enemy = enemies.synced(c.what.enemy);
        const bool over = c.end > 0 && show >= c.end;
        if (over || !enemy || (c.made && !c.part.Get())) {
            if (UObject* p = c.part.Get()) { if (steady) Call(p, STR("SetVisibility")).set(STR("bNewVisibility"), false).run(); else Call(p, STR("Deactivate")).run(); }
            c.part.Reset();
            if (!over && !enemy) { c.made = false; ++it; continue; } // its part of the map may still be loading here
            if (!over && steady) { c.made = false; ++it; continue; }
            if (over) it = copies.erase(it); else ++it; // one that has run out here stays gone until the host's ends
            continue;
        }
        if (!c.made) {
            c.made = true;
            const StringType name(c.what.part.begin(), c.what.part.end());
            UObject* own = objectProperty(enemy, name.c_str());
            const auto look = c.path.at(show);
            UObject* p = nullptr;
            if (steady) {
                static UClass* scene = nullptr;
                const auto known = partsOf(enemy->GetClassPrivate());
                if (std::any_of(known.begin(), known.end(), [&](const Part& x) { return x.steady && x.name == name; }) && own && engineClass(STR("/Script/Engine.SceneComponent"), scene) && own->IsA(scene)) p = own;
                Call(p, STR("SetVisibility")).set(STR("bNewVisibility"), true).run();
            } else if (!isEffect(own) || !shows(own, false)) { // or this game made it as well
                UObject* asset = loadAsset(StringType(c.what.asset.begin(), c.what.asset.end()).c_str());
                Call spawn(UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/Niagara.Default__NiagaraFunctionLibrary")), STR("SpawnSystemAtLocation"));
                if (asset && asset->GetClassPrivate()->GetName() == STR("NiagaraSystem") && look && me) {
                    spawn.set(STR("WorldContextObject"), static_cast<UObject*>(me)).set(STR("SystemTemplate"), asset).set(STR("Location"), look->pos).set(STR("Rotation"), look->rot).set(STR("Scale"), look->scale).set(STR("bAutoDestroy"), true).set(STR("bAutoActivate"), true);
                    p = spawn.run() ? spawn.get<UObject*>(STR("ReturnValue")) : nullptr;
                }
            }
            if (p) { c.part = FWeakObjectPtr(p); ++count; } else ++failed;
        }
        if (UObject* p = c.part.Get()) if (const auto l = c.path.at(show)) give(p, *l);
        ++it;
    }
}

void Beams::stop() {
    for (auto& [id, c] : copies) if (UObject* p = c.part.Get()) { if (c.what.asset.empty()) Call(p, STR("SetVisibility")).set(STR("bNewVisibility"), false).run(); else Call(p, STR("Deactivate")).run(); }
    copies.clear(); going.clear(); actions.clear(); fresh.clear(); own.clear(); bursts.clear(); playing.clear(); let.clear(); active = nullptr;
}

std::string Beams::status() const {
    std::string s = std::to_string(going.size() + copies.size()) + " now";
    auto say = [&](uint32_t id, const BeamLook& l) { s += "\n    beam " + std::to_string(id) + std::format(" has {} at {:.0f} {:.0f} {:.0f} from {:.0f} {:.0f} {:.0f} to {:.0f} {:.0f} {:.0f} length {:.0f} fade {:.2f}", l.has, l.pos.x, l.pos.y, l.pos.z, l.start.x, l.start.y, l.start.z, l.end.x, l.end.y, l.end.z, l.length, l.fade); };
    for (const auto& [k, g] : going) say(g.id, g.look);
    for (const auto& [id, c] : copies) if (UObject* p = c.part.Get()) say(id, lookOf(p, c.what.asset.empty()));
    return s;
}
} // namespace qdp
