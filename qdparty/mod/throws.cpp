#include "throws.hpp"
#include "reflect.hpp"
#include <Unreal/FFrame.hpp>
#include <Unreal/FHitResult.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <chrono>
#include <format>
#include <unordered_map>

namespace qdp {
namespace {
struct F3 { float x, y, z; };
uint32_t nameOf(UFunction* f) { return static_cast<uint32_t>(f->GetNamePrivate().GetComparisonIndex().ToUnstableInt()); }

// One of the game's weapons in flight: anything from the folder of weapons that has a movement of its own.
bool flies(UClass* c) {
    static std::unordered_map<UClass*, bool> known;
    const auto [at, isNew] = known.try_emplace(c, false);
    if (isNew) at->second = c->IsChildOf(actorClass()) && Thrown::allowedClass(pathOf(c)) && c->GetPropertyByNameInChain(STR("ProjectileMovement"));
    return at->second;
}
Vec3 velocityOf(UObject* o) {
    UObject* m = objectProperty(o, STR("ProjectileMovement"));
    const auto* v = m ? valueOf<F3>(m, STR("Velocity")) : nullptr;
    return v ? Vec3{v->x, v->y, v->z} : Vec3{};
}
FRotator along(Vec3 v) {
    const float deg = 57.29578f;
    return FRotator(std::atan2(v.z, std::sqrt(v.x * v.x + v.y * v.y)) * deg, std::atan2(v.y, v.x) * deg, 0);
}
UClass* knifeClass() { static UClass* c = nullptr; if (!c) c = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Game/Items/Weapons/Daggers/Dagger_Projectile_Base.Dagger_Projectile_Base_C")); return c; }
UClass* spearClass() { static UClass* c = nullptr; if (!c) c = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Game/Items/Weapons/Spear/Spear_Projectile.Spear_Projectile_C")); return c; } // and hammers
// What an object that is only for show may do: begin, move its own parts, dissolve, burst. Everything else is refused, so that
// something the game adds later is harmless too.
bool harmless(UFunction* f) {
    static std::unordered_map<uint32_t, bool> known;
    const auto [at, isNew] = known.try_emplace(nameOf(f), false);
    if (!isNew) return at->second;
    const auto n = f->GetName();
    for (const auto* ok : {STR("ReceiveBeginPlay"), STR("UserConstructionScript"), STR("ReceiveTick"), STR("InstantlyDissolve"), STR("ImpactFX"), STR("ScaleThing"), STR("DestroySelf"), STR("Pre-Destruction"), STR("TickLast"),
             STR("ProjectileStopped"), STR("HandleStopHit"), STR("AdjustHitLocation"), STR("AlignToNormalOnEnd"), STR("GetCustomStat"), STR("GetDamage"), STR("Dissolve"), STR("BeginSlowDissolve")}) if (n == ok) return at->second = true;
    return at->second = n.rfind(STR("ExecuteUbergraph_"), 0) == 0 || n.ends_with(STR("__UpdateFunc")) || n.ends_with(STR("__FinishedFunc")) || n.find(STR("OnProjectileStopDelegate")) != StringType::npos;
}
void place(AActor* a, Vec3 pos, const FRotator& rot) { FHitResult hit{}; a->K2_SetActorLocationAndRotation(toUnreal(pos), rot, false, hit, true); }
}

void Throws::start() { stop(); active = this; }
void Throws::stop() {
    for (auto& [id, c] : copies) if (auto* a = static_cast<AActor*>(c.actor.Get())) a->K2_DestroyActor();
    copies.clear(); dummies.clear(); fresh.clear(); flying.clear();
    active = nullptr;
}
void Throws::forget(int player) {
    std::erase_if(copies, [&](auto& x) {
        if (x.first.first != player) return false;
        if (auto* a = static_cast<AActor*>(x.second.actor.Get())) a->K2_DestroyActor();
        return true;
    });
}

bool Throws::refuses(UObject* self, FFrame& frame) {
    if (!active || active->dummies.empty()) return false;
    const auto dummy = [](UObject* o) { return std::find(active->dummies.begin(), active->dummies.end(), o) != active->dummies.end(); };
    if (dummy(self)) {
        static const FName tick(STR("ReceiveTick"), FNAME_Add);
        // What the shots of weapons do each frame is about their damage, with settings that only the weapon gives them.
        const bool ok = harmless(frame.Node()) && (frame.Node()->GetNamePrivate() != tick || (knifeClass() && self->IsA(knifeClass())) || (spearClass() && self->IsA(spearClass())));
        if (!ok) ++active->refused;
        return !ok;
    }
    static const FName hit(STR("TryApplyDamage"), FNAME_Add);
    if (frame.Node()->GetNamePrivate() != hit) return false;
    int hop = 0; // a blow by one of them, perhaps by way of the game's helpers for explosions
    for (FFrame* f = frame.PreviousFrame(); f && hop < 8; f = f->PreviousFrame(), ++hop) if (dummy(f->Object())) { ++active->refused; return true; }
    return false;
}

void Throws::began(UObject* o) {
    if (!active || making || !flies(o->GetClassPrivate())) return;
    bool shot = false;
    if (!enemyBehind(o, shot)) fresh.push_back(FWeakObjectPtr(o));
}

Throws::Report Throws::report(double now, uint32_t level, Vec3 me) {
    Report out;
    for (auto& w : fresh) if (UObject* o = w.Get(); o && flying.size() < 60) {
        Own s; s.actor = w; s.id = nextId++; s.pos = toVec(static_cast<AActor*>(o)->K2_GetActorLocation()); s.vel = velocityOf(o);
        out.began.push_back({now, s.id, level, pathOf(o->GetClassPrivate()), s.pos, s.vel}); flying.push_back(s); ++count;
    }
    fresh.clear();
    const bool send = due(nextStates, now, 1.0 / 30);
    std::erase_if(flying, [&](Own& s) {
        auto* a = static_cast<AActor*>(s.actor.Get());
        if (!a) { out.ended.push_back({now, s.id, ThrownEnd::Gone, s.pos, {}}); return true; }
        const Vec3 at = toVec(a->K2_GetActorLocation());
        UObject* m = objectProperty(a, STR("ProjectileMovement"));
        // Its movement has let go of it and it stays where it is. Some let go and are then led along a path instead.
        const bool held = m && objectProperty(m, STR("UpdatedComponent"));
        s.flew = s.flew || held;
        s.still = s.flew && !held && (at - s.pos).length() < 0.5f ? s.still + 1 : 0;
        s.pos = at; s.vel = velocityOf(a);
        if (s.still >= 2) {
            Call on(a, STR("GetAttachParentActor"));
            UObject* to = on.run() ? on.get<UObject*>(STR("ReturnValue")) : nullptr;
            const FRotator r = a->K2_GetActorRotation();
            UObject* mesh = objectProperty(a, STR("StaticMesh"));
            Call seen(mesh, STR("IsVisible"));
            if ((at - me).length() < 200 && mesh && seen.run() && !seen.get<bool>(STR("ReturnValue"))) { out.ended.push_back({now, s.id, ThrownEnd::Gone, at, {}}); return true; } // it came back and was caught
            out.ended.push_back({now, s.id, to && enemyClass() && to->IsA(enemyClass()) ? ThrownEnd::Struck : ThrownEnd::Landed, at, {static_cast<float>(r.GetPitch()), static_cast<float>(r.GetYaw()), static_cast<float>(r.GetRoll())}});
            return true;
        }
        if (send) {
            if (out.states.empty() || out.states.back().shots.size() == ShotStates::kMax) { out.states.emplace_back(); out.states.back().sent = now; }
            out.states.back().shots.push_back({s.id, s.pos, s.vel});
        }
        return false;
    });
    return out;
}

void Throws::receive(int player, const Thrown& t) {
    if (copies.size() >= 120) return;
    auto& c = copies[{player, t.id}];
    c.spawn = t; c.motion.push({t.sent, t.pos, t.vel, 0});
}
void Throws::receive(int player, const ShotStates& b) { for (const auto& s : b.shots) if (const auto c = copies.find({player, s.id}); c != copies.end()) c->second.motion.push({b.sent, s.pos, s.vel, 0}); }
void Throws::receive(int player, const ThrownEnd& e) { if (const auto c = copies.find({player, e.id}); c != copies.end()) { c->second.end = e; c->second.motion.push({e.sent, e.pos, {}, 0}); } }

void Throws::make(Copy& c, AActor* beside) {
    const auto t0 = std::chrono::steady_clock::now();
    UObject* o = loadAsset(StringType(c.spawn.cls.begin(), c.spawn.cls.end()).c_str());
    if (!o || !o->IsA(UClass::StaticClass()) || !flies(static_cast<UClass*>(o))) { ++failed; return; }
    const FRotator r = along(c.spawn.vel);
    const Transform at = placed(c.spawn.pos, {static_cast<float>(r.GetPitch()), static_cast<float>(r.GetYaw()), 0});
    making = true;
    Call begin(gameplayStatics(), STR("BeginDeferredActorSpawnFromClass"));
    begin.set(STR("WorldContextObject"), static_cast<UObject*>(beside)).set(STR("ActorClass"), o).set(STR("SpawnTransform"), at).set(STR("CollisionHandlingOverride"), uint8_t{1});
    if (AActor* a = begin.run() ? begin.get<AActor*>(STR("ReturnValue")) : nullptr) {
        dummies.push_back(a);
        Call(a, STR("SetActorEnableCollision")).set(STR("bNewActorEnableCollision"), false).run();
        Call(gameplayStatics(), STR("FinishSpawningActor")).set(STR("Actor"), a).set(STR("SpawnTransform"), at).run();
        if (UObject* m = objectProperty(a, STR("ProjectileMovement"))) { // it is led from here
            Call(m, STR("SetUpdatedComponent")).set(STR("NewUpdatedComponent"), static_cast<UObject*>(nullptr)).run();
            Call(m, STR("SetComponentTickEnabled")).set(STR("bEnabled"), false).run();
        }
        c.actor = FWeakObjectPtr(a);
    } else ++failed;
    making = false;
    longest = std::max(longest, std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
}

// It hit something. The object's own scripts for that make the burst, the sound and the mark; the blow itself is refused.
void Throws::land(Copy& c, double now) {
    auto* a = static_cast<AActor*>(c.actor.Get());
    c.landed = now;
    const FRotator way = along(c.spawn.vel);
    Vec3 back = c.spawn.vel * (-1.f / std::max(c.spawn.vel.length(), 1.f));
    if (back.length() < 0.5f) back = {0, 0, 1};
    std::vector<StringType> stops;
    for (UStruct* s = a->GetClassPrivate(); s; s = s->GetSuperStruct()) for (UFunction* f : TFieldRange<UFunction>(s, EFieldIterationFlags::None)) if (const auto n = f->GetName(); n.find(STR("OnProjectileStopDelegate")) != StringType::npos) stops.push_back(n);
    for (const auto& n : stops) {
        if (!c.actor.Get()) return;
        Call stop(a, n.c_str());
        auto* p = stop.function() ? stop.function()->FindProperty(FName(STR("ImpactResult"), FNAME_Find)) : nullptr;
        if (!p || p->GetClass().GetName() != STR("StructProperty")) continue;
        uint8_t* hit = stop.raw(STR("ImpactResult"));
        for (FProperty* f : TFieldRange<FProperty>(static_cast<FStructProperty*>(p)->GetStruct(), EFieldIterationFlags::None)) {
            const auto what = f->GetName();
            const Vec3* v = what == STR("Location") || what == STR("ImpactPoint") ? &c.end->pos : what == STR("Normal") || what == STR("ImpactNormal") ? &back : nullptr;
            if (v && f->GetSize() == sizeof(F3)) std::memcpy(hit + f->GetOffset_Internal(), v, sizeof(F3));
        }
        stop.run();
    }
    if (!c.actor.Get()) return;
    Call(a, STR("ImpactFX")).set(STR("Pos"), F3{c.end->pos.x, c.end->pos.y, c.end->pos.z}).set(STR("Normal"), F3{back.x, back.y, back.z}).run();
    if (c.end->how == ThrownEnd::Struck) { // it would hang in the air when that one moves on
        if (UObject* mesh = objectProperty(a, STR("StaticMesh"))) Call(mesh, STR("SetVisibility")).set(STR("bNewVisibility"), false).run();
    } else place(a, c.end->pos, FRotator(c.end->rot.x, c.end->rot.y, c.end->rot.z));
}

void Throws::follow(AActor* beside, double now, uint32_t level, const std::array<double, 4>& show) {
    for (auto it = copies.begin(); it != copies.end();) {
        Copy& c = it->second;
        const double at = show[static_cast<size_t>(it->first.first)];
        auto* a = static_cast<AActor*>(c.actor.Get());
        const auto end = [&](const char* why) {
            if (trace) log(std::format(STR("test: thrown {} of player {} ended: {}, {}"), it->first.second, it->first.first + 1, StringType(why, why + std::strlen(why)), StringType(c.spawn.cls.begin(), c.spawn.cls.end())));
            if (a) a->K2_DestroyActor();
            it = copies.erase(it);
        };
        if (c.spawn.level != level || at - c.spawn.sent > 90) { end("old"); continue; }
        if (c.spawn.sent > at) { ++it; continue; }
        if (!c.made) {
            c.made = true;
            if (at - c.spawn.sent < 1 && beside) make(c, beside);
            a = static_cast<AActor*>(c.actor.Get());
        }
        if (!a) { end(c.landed > 0 ? "dissolved" : "not there"); continue; }
        if (c.landed > 0) { if (now - c.landed > 12) end("landed"); else ++it; continue; }
        if (c.end && at >= c.end->sent) {
            if (c.end->how == ThrownEnd::Gone) { end("gone"); continue; }
            place(a, c.end->pos, a->K2_GetActorRotation());
            land(c, now);
            ++it; continue;
        }
        Interpolator::Sample s;
        if (c.motion.sample(at, s)) {
            const bool moves = s.vel.length() > 1;
            place(a, s.pos, moves ? along(s.vel) : a->K2_GetActorRotation());
            if (UObject* turning = objectProperty(a, STR("ScytheRotationRoot"))) Call(turning, STR("K2_SetRelativeRotation")).set(STR("NewRotation"), F3{0, static_cast<float>(std::fmod(now * -800, 360)), 0}).run();
            if (UObject* m = objectProperty(a, STR("ProjectileMovement"))) if (auto* v = valueOf<F3>(m, STR("Velocity"))) *v = {s.vel.x, s.vel.y, s.vel.z}; // some spin or grow by it
        }
        ++it;
    }
    dummies.clear();
    for (auto& [id, c] : copies) if (UObject* o = c.actor.Get()) dummies.push_back(o);
}
} // namespace qdp
