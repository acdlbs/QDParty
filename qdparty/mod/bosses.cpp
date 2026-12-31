#include "bosses.hpp"
#include "throws.hpp"
#include "reflect.hpp"
#include <Unreal/FFrame.hpp>
#include <Unreal/Hooks/Hooks.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <format>
#include <unordered_map>

namespace qdp {
namespace {
UClass* shotBase() { static UClass* c = nullptr; if (!c) c = UObjectGlobals::StaticFindObject<UClass*>(nullptr, nullptr, STR("/Game/Enemies/Shared/Enemy_Projectile_Base.Enemy_Projectile_Base_C")); return c; }
bool isShot(UObject* o) { return shotBase() && o->GetClassPrivate()->IsChildOf(shotBase()); }

float* damageAmount(FProperty* p, UObject* o) { // of a property that is one of the game's damage structs
    auto* s = static_cast<FStructProperty*>(p);
    for (FProperty* f : TFieldRange<FProperty>(s->GetStruct(), EFieldIterationFlags::None))
        if (f->GetName() == STR("DamageAmount") && f->GetSize() == sizeof(float)) return reinterpret_cast<float*>(p->ContainerPtrToValuePtr<uint8_t>(o) + f->GetOffset_Internal());
    return nullptr;
}
UObject* defaultsOf(UClass* c) {
    auto path = c->GetFullName(); // "BlueprintGeneratedClass /Game/A/B.B_C"
    if (const auto space = path.find(STR(' ')); space != StringType::npos) path = path.substr(space + 1);
    const auto dot = path.rfind(STR('.'));
    return dot == StringType::npos ? nullptr : UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, (path.substr(0, dot + 1) + STR("Default__") + path.substr(dot + 1)).c_str());
}
std::string plain(const StringType& s) { return std::string(s.begin(), s.end()); }

// Calls f(property, kind) for every setting of a kind that can be sent, declared by the game's Blueprints.
template <class F> void eachSetting(UObject* o, F&& f) {
    using P = HazardSpawn::Prop;
    for (UStruct* c = o->GetClassPrivate(); c && c->GetFullName().find(STR("/Script/")) == StringType::npos; c = c->GetSuperStruct())
        for (FProperty* p : TFieldRange<FProperty>(c, EFieldIterationFlags::None)) {
            const auto type = p->GetClass().GetName();
            const auto name = p->GetName();
            if (name == STR("UberGraphFrame") || name.starts_with(STR("Timeline_")) || name.find(STR("__Direction_")) != StringType::npos) continue;
            if (type == STR("FloatProperty")) f(p, P::Number);
            else if (type == STR("IntProperty")) f(p, P::Integer);
            else if (type == STR("BoolProperty") && p->GetSize() == 1) f(p, P::Flag);
            else if (type == STR("NameProperty")) f(p, P::Name);
            else if (type == STR("ObjectProperty")) f(p, P::Enemy);
            else if (type == STR("StructProperty")) { if (damageAmount(p, o)) f(p, P::Amount); else if (static_cast<FStructProperty*>(p)->GetStruct()->GetName() == STR("Vector")) f(p, P::Vector); }
        }
}

std::vector<HazardSpawn::Prop> settingsOf(UObject* o, UObject* player, const std::function<uint32_t(UObject*)>& idOf) {
    using P = HazardSpawn::Prop;
    std::vector<P> out;
    UObject* usual = defaultsOf(o->GetClassPrivate());
    if (!usual) return out;
    eachSetting(o, [&](FProperty* p, P::Kind kind) {
        const auto* a = p->ContainerPtrToValuePtr<uint8_t>(o); const auto* b = p->ContainerPtrToValuePtr<uint8_t>(usual);
        P s; s.name = plain(p->GetName()); s.kind = kind;
        if (s.name.size() > 60) return;
        if (kind == P::Amount) { s.vec.x = std::clamp(*damageAmount(p, o), 0.f, 10'000.f); if (s.vec.x == *damageAmount(p, usual)) return; out.push_back(s); return; }
        if (std::memcmp(a, b, static_cast<size_t>(p->GetSize())) == 0) return;
        switch (kind) {
        case P::Number: s.vec.x = *reinterpret_cast<const float*>(a); break;
        case P::Integer: s.integer = *reinterpret_cast<const int32*>(a); break;
        case P::Flag: s.integer = *a != 0; break;
        case P::Vector: std::memcpy(&s.vec, a, 12); break;
        case P::Name: s.text = plain(reinterpret_cast<const FName*>(a)->ToString()); if (s.text.size() > 60) return; break;
        default: {
            UObject* v = *reinterpret_cast<UObject* const*>(a);
            if (!v || !v->IsA(actorClass())) return; // its own parts, sounds, ...
            if (v == player) { s.kind = P::Player; break; }
            s.integer = static_cast<int32_t>(idOf(v));
            if (!s.integer) return;
        }
        }
        out.push_back(s);
    });
    return out;
}

void applySettings(UObject* o, const std::vector<HazardSpawn::Prop>& props, UObject* player, Enemies& enemies) {
    using P = HazardSpawn::Prop;
    eachSetting(o, [&](FProperty* p, P::Kind kind) {
        const auto name = plain(p->GetName());
        const auto s = std::find_if(props.begin(), props.end(), [&](const P& x) { return x.name == name && (x.kind == kind || (kind == P::Enemy && x.kind == P::Player)); });
        if (s == props.end()) return;
        auto* a = p->ContainerPtrToValuePtr<uint8_t>(o);
        switch (s->kind) {
        case P::Number: *reinterpret_cast<float*>(a) = s->vec.x; break;
        case P::Integer: *reinterpret_cast<int32*>(a) = s->integer; break;
        case P::Flag: *a = s->integer != 0; break;
        case P::Vector: std::memcpy(a, &s->vec, 12); break;
        case P::Amount: *damageAmount(p, o) = s->vec.x; break;
        case P::Name: *reinterpret_cast<FName*>(a) = FName(StringType(s->text.begin(), s->text.end()).c_str(), FNAME_Add); break;
        case P::Player: case P::Enemy: {
            UObject* v = s->kind == P::Player ? player : enemies.synced(static_cast<uint32_t>(s->integer));
            UClass* want = static_cast<FObjectPropertyBase*>(p)->GetPropertyClass(); // never an object of another class
            if (v && want && v->GetClassPrivate()->IsChildOf(want)) *reinterpret_cast<UObject**>(a) = v;
        }
        }
    });
}
Vec3 turnOf(AActor* a) { const auto r = a->K2_GetActorRotation(); return {static_cast<float>(r.GetPitch()), static_cast<float>(r.GetYaw()), static_cast<float>(r.GetRoll())}; }
} // namespace

// By kind and by name: the enemy folder also holds characters to talk to, paths, rewards and scene helpers.
bool Hazards::covers(UClass* c) {
    static std::unordered_map<UClass*, std::pair<StringType, bool>> known; // the name too: a class can be unloaded and its place reused
    const auto full = c->GetFullName();
    if (const auto k = known.find(c); k != known.end() && k->second.first == full) return k->second.second;
    auto decide = [&] {
        if (full.find(STR(" /Game/Enemies/")) == StringType::npos || !actorClass() || !c->IsChildOf(actorClass()) || (enemyClass() && c->IsChildOf(enemyClass())) || (shotBase() && c->IsChildOf(shotBase())) || (World::base() && c->IsChildOf(World::base()))) return false;
        UStruct* up = c; // only plain actors: no pawns, lights, effects or volumes
        while (up && up->GetFullName().find(STR("/Script/")) == StringType::npos) up = up->GetSuperStruct();
        if (up != actorClass()) return false;
        const auto name = c->GetName();
        for (const auto* no : {STR("NPC"), STR("Pickup"), STR("Interact"), STR("Spline"), STR("SPL"), STR("Controller"), STR("Orientation"), STR("Cutscene"), STR("Spawner_C"), STR("Door"), STR("Bestiary"), STR("Deco"), STR("Drop"), STR("Paths")}) if (name.find(no) != StringType::npos) return false;
        for (UStruct* u = c; u; u = u->GetSuperStruct()) if (u->GetName().starts_with(STR("NPC_"))) return false;
        return true;
    };
    const bool yes = decide();
    known[c] = {full, yes};
    return yes;
}

void Hazards::start(bool host) {
    stop();
    hosting = host;
    active = this;
    if (hooked) return;
    hooked = true;
    Hook::FCallbackOptions o;
    o.OwnerModName = STR("QDParty");
    o.HookName = STR("HazardBegan");
    static const FName began(STR("ReceiveBeginPlay"), FNAME_Add);
    // Before it begins: what is set now is what the enemy set, not yet what the thing changes about itself.
    Hook::RegisterProcessEventPreCallback([](auto&, UObject* self, UFunction* f, void*) {
        if (active && !active->making && f && f->GetNamePrivate() == began) active->begin(self);
    }, o);
}

void Hazards::stop() {
    for (auto& [id, c] : copies) if (auto* a = static_cast<AActor*>(c.actor.Get())) a->K2_DestroyActor();
    copies.clear(); begun.clear(); going.clear(); known = nullptr;
    active = nullptr;
}

void Hazards::begin(UObject* o) {
    if (!covers(o->GetClassPrivate())) return;
    Made m; m.actor = FWeakObjectPtr(o);
    if (hosting && known) m.props = settingsOf(o, objectProperty(o, STR("Instigator")), [&](UObject* e) { return known->idOf(e); });
    begun.push_back(std::move(m));
}

Hazards::Report Hazards::report(double now, uint32_t level, Enemies& enemies) {
    Report out;
    known = &enemies;
    for (auto& m : begun) if (UObject* o = m.actor.Get()) {
        bool part = false;
        const uint32_t enemy = enemies.idOf(enemyBehind(o, part));
        auto* a = static_cast<AActor*>(o);
        HazardSpawn s; s.sent = now; s.id = nextId++; s.level = level; s.enemy = enemy; s.cls = pathOf(o->GetClassPrivate());
        s.pos = toVec(a->K2_GetActorLocation()); s.rot = turnOf(a); s.scale = toVec(a->GetActorScale3D());
        s.props = std::move(m.props);
        // Damage is often filled in after making the thing.
        eachSetting(o, [&](FProperty* p, HazardSpawn::Prop::Kind kind) {
            if (kind != HazardSpawn::Prop::Amount) return;
            const auto name = plain(p->GetName());
            std::erase_if(s.props, [&](const auto& x) { return x.name == name; });
            addEffects(s.effects, qdp::effectsOf(o, p->GetName().c_str()));
            HazardSpawn::Prop d; d.name = name; d.kind = kind; d.vec.x = std::clamp(*damageAmount(p, o), 0.f, 10'000.f);
            if (name.size() <= 60) s.props.insert(s.props.begin(), d); // first, so that it always fits
        });
        if (s.scale.length() < 0.01f) s.scale = {1, 1, 1}; // some grow from nothing by themselves
        if (!ShotSpawn::allowedClass(s.cls)) continue;
        going.push_back({m.actor, s.id, s.pos, s.rot});
        out.began.push_back(std::move(s)); ++count;
    }
    begun.clear();
    const bool send = due(nextStates, now, 1.0 / 30);
    std::erase_if(going, [&](Going& g) {
        auto* a = static_cast<AActor*>(g.actor.Get());
        if (!a) { out.ended.push_back({now, g.id}); return true; }
        const Vec3 at = toVec(a->K2_GetActorLocation()), turn = turnOf(a);
        const bool moves = (at - g.pos).length() > 0.5f || std::abs(wrapDegrees(turn.x - g.rot.x)) + std::abs(wrapDegrees(turn.y - g.rot.y)) + std::abs(wrapDegrees(turn.z - g.rot.z)) > 0.1f;
        if (send && (moves || g.moved)) {
            g.moved = moves; // and once more after it stops
            g.pos = at; g.rot = turn;
            if (out.states.empty() || out.states.back().hazards.size() == HazardStates::kMax) { out.states.emplace_back(); out.states.back().sent = now; }
            out.states.back().hazards.push_back({g.id, at, turn});
        }
        return false;
    });
    return out;
}

const std::vector<Effect>* Hazards::effectsOf(UObject* o) {
    if (active) for (auto& [id, c] : active->copies) if (c.actor.Get() == o) return &c.spawn.effects;
    return nullptr;
}
void Hazards::receive(const HazardSpawn& s) { if (copies.size() < 200) { auto& c = copies[s.id]; c.spawn = s; c.place.push({s.sent, s.pos, {}, s.rot.y}); c.turn.push({s.sent, {s.rot.x, 0, s.rot.z}, {}, 0}); } }
void Hazards::receive(const HazardStates& b) { for (const auto& s : b.hazards) if (const auto c = copies.find(s.id); c != copies.end()) { c->second.place.push({b.sent, s.pos, {}, s.rot.y}); c->second.turn.push({b.sent, {s.rot.x, 0, s.rot.z}, {}, 0}); } }
void Hazards::receive(const HazardEnd& e) { if (const auto c = copies.find(e.id); c != copies.end()) c->second.end = e.sent; }

void Hazards::follow(Game& game, double now, double show, uint32_t level, Enemies& enemies) {
    // What a copy of the host's enemy makes on its own (its animations can) would be a second one.
    for (auto& m : begun) if (UObject* o = m.actor.Get()) { bool part = false; if (enemies.idOf(enemyBehind(o, part))) { static_cast<AActor*>(o)->K2_DestroyActor(); ++removed; } }
    begun.clear();
    AActor* me = game.pawn(now);
    for (auto it = copies.begin(); it != copies.end();) {
        Copy& c = it->second;
        auto* a = static_cast<AActor*>(c.actor.Get());
        const bool over = c.end > 0 && show >= c.end;
        if (c.spawn.level != level || over || show - c.spawn.sent > 300 || (c.made && !a)) { if (a) a->K2_DestroyActor(); it = copies.erase(it); continue; }
        if (c.spawn.sent > show) { ++it; continue; }
        if (!c.made) {
            c.made = true;
            UObject* cls = show - c.spawn.sent < 1.5 ? loadAsset(StringType(c.spawn.cls.begin(), c.spawn.cls.end()).c_str()) : nullptr;
            if (cls && me && cls->IsA(UClass::StaticClass()) && covers(static_cast<UClass*>(cls))) {
                const Transform at = placed(c.spawn.pos, c.spawn.rot, c.spawn.scale);
                UObject* owner = enemies.synced(c.spawn.enemy);
                making = true;
                Call begin(gameplayStatics(), STR("BeginDeferredActorSpawnFromClass"));
                begin.set(STR("WorldContextObject"), static_cast<UObject*>(me)).set(STR("ActorClass"), cls).set(STR("SpawnTransform"), at).set(STR("CollisionHandlingOverride"), uint8_t{1}).set(STR("Owner"), owner);
                a = begin.run() ? begin.get<AActor*>(STR("ReturnValue")) : nullptr;
                if (a) {
                    if (owner) setObject(a, STR("Instigator"), owner);
                    applySettings(a, c.spawn.props, me, enemies);
                    Call(gameplayStatics(), STR("FinishSpawningActor")).set(STR("Actor"), a).set(STR("SpawnTransform"), at).run();
                    c.actor = FWeakObjectPtr(a); ++count;
                }
                making = false;
            }
            if (!a) ++failed;
        }
        Interpolator::Sample p, t;
        if (a && c.place.sample(show, p) && c.turn.sample(show, t)) {
            const Vec3 turn{t.pos.x, p.yaw, t.pos.z};
            if ((toVec(a->K2_GetActorLocation()) - p.pos).length() > 0.5f || (turnOf(a) - turn).length() > 0.1f) {
                FHitResult hit{};
                a->K2_SetActorLocationAndRotation(toUnreal(p.pos), FRotator(turn.x, turn.y, turn.z), false, hit, true);
            }
        }
        ++it;
    }
}

std::string Hazards::test(Game& game, double now, UObject* enemy, const std::string& cls, Vec3 at) {
    UObject* c = loadAsset(StringType(cls.begin(), cls.end()).c_str());
    AActor* me = game.pawn(now);
    if (!c || !me || !c->IsA(UClass::StaticClass()) || !covers(static_cast<UClass*>(c))) return "could not make " + cls;
    const Transform t = placed(at, {});
    Call begin(gameplayStatics(), STR("BeginDeferredActorSpawnFromClass"));
    begin.set(STR("WorldContextObject"), static_cast<UObject*>(me)).set(STR("ActorClass"), c).set(STR("SpawnTransform"), t).set(STR("CollisionHandlingOverride"), uint8_t{1}).set(STR("Owner"), enemy);
    AActor* a = begin.run() ? begin.get<AActor*>(STR("ReturnValue")) : nullptr;
    if (!a) return "could not spawn " + cls;
    setObject(a, STR("Instigator"), enemy);
    eachSetting(a, [&](FProperty* p, HazardSpawn::Prop::Kind k) { if (k == HazardSpawn::Prop::Amount) *damageAmount(p, a) = 11; });
    Call(gameplayStatics(), STR("FinishSpawningActor")).set(STR("Actor"), a).set(STR("SpawnTransform"), t).run();
    return "made " + cls;
}

void Rules::start(bool host) {
    stop();
    hosting = host;
    active = this;
    if (hooked) return;
    hooked = true;
    Hook::FCallbackOptions o;
    o.OwnerModName = STR("QDParty");
    o.HookName = STR("Rules");
    static const FName hit(STR("TryApplyDamage"), FNAME_Add), lose(STR("DamageHP"), FNAME_Add), rested(STR("PlayerRested"), FNAME_Add), left(STR("PlayerTeleportedOutOfBossArena"), FNAME_Add),
        pause(STR("SetPauseTimeDilation"), FNAME_Add), pauseEnemies(STR("SetPausedEnemyTimeDilation"), FNAME_Add),
        wake(STR("ActivateEnemy"), FNAME_Add), switchOn(STR("Activate"), FNAME_Add),
        die(STR("Kill"), FNAME_Add), reward(STR("AddXP"), FNAME_Add), even(STR("EqualizeHP"), FNAME_Add),
        fight(STR("StartFight"), FNAME_Add), bridge(STR("BndEvt__JosamiLord_Spawner_BridgeCenterTrigger_K2Node_ComponentBoundEvent_0_ActorBeginOverlapSignature__DelegateSignature"), FNAME_Add),
        book(STR("CustomEvent_0"), FNAME_Add), shield(STR("SpecialShieldBreak"), FNAME_Add), affect(STR("ApplyStatusEffectsFromDamageTick"), FNAME_Add),
        whaleIn(STR("BndEvt__WhaleKing_Spawner_Cylinder_K2Node_ComponentBoundEvent_0_ComponentBeginOverlapSignature__DelegateSignature"), FNAME_Add),
        stoneOut(STR("BndEvt__WhaleKing_SZ_Spawner_ArenaArea_K2Node_ComponentBoundEvent_1_ComponentEndOverlapSignature__DelegateSignature"), FNAME_Add),
        stoneIn(STR("BndEvt__WhaleKing_SZ_Spawner_ArenaArea_K2Node_ComponentBoundEvent_2_ComponentBeginOverlapSignature__DelegateSignature"), FNAME_Add),
        mageOut(STR("BndEvt__Boner_Black_Mage_Spawner_ArenaTrigger_K2Node_ComponentBoundEvent_1_ComponentEndOverlapSignature__DelegateSignature"), FNAME_Add),
        defence(STR("Get Defense Damage Mult"), FNAME_Add),
        scene(STR("BeginCutscene"), FNAME_Add), counted(STR("Enemy Took Hit"), FNAME_Add), act(STR("RunAction_BP"), FNAME_Add);
    Hook::RegisterProcessLocalScriptFunctionPreCallback([](auto&, UObject* self, FFrame& frame, void* result) {
        Rules* r = active;
        UFunction* f = frame.Node();
        if (!r || !f || !self) return;
        // Return at once instead of running the script: EX_Return, EX_Nothing, EX_EndOfScript.
        static uint8 nothing[] = {0x04, 0x0B, 0x53, 0x53};
        if (Throws::refuses(self, frame)) { frame.Code() = nothing; return; }
        const FName name = f->GetNamePrivate();
        if (name == rested) { // by a player at a checkpoint; the game also does this for itself after loading
            UObject* by = frame.PreviousFrame() ? frame.PreviousFrame()->Object() : nullptr;
            if (!r->resting && by && by->GetClassPrivate()->GetName().find(STR("Checkpoint")) != StringType::npos) { r->restAsked = true; ++r->restsHeld; frame.Code() = nothing; }
            return;
        }
        if (name == whaleIn || name == stoneIn || name == stoneOut) { // Enemies::arenas does this, by who is inside
            if (r->hosting || (r->arenaFollows && r->arenaFollows(self))) { frame.Code() = nothing; return; }
            FProperty* p = name == stoneOut ? nullptr : f->FindProperty(FName(STR("OtherActor"), FNAME_Find)); // out of the host's reach: this game's own, and the host hears of it
            if (p && frame.Locals() && *reinterpret_cast<UObject**>(frame.Locals() + p->GetOffset_Internal()) == r->player.Get() && r->onWake) r->onWake(self, Wake::Arena);
            return;
        }
        if (name == mageOut) { if (r->together) frame.Code() = nothing; return; } // one of them leaving is not all of them
        if (name == defence) { // asked once for every hit on a player: how much of it armour lets through
            if (r->fierce <= 1.001f || !result) return;
            auto* asking = frame.PreviousFrame();
            if (!asking || !asking->Node() || asking->Node()->GetNamePrivate() != hit || !asking->Locals()) return;
            bool part = false;
            FProperty* p = asking->Node()->FindProperty(FName(STR("Applier"), FNAME_Find));
            UObject* by = p && p->GetSize() == 8 ? *reinterpret_cast<UObject* const*>(asking->Locals() + p->GetOffset_Internal()) : nullptr;
            if (!r->landing && !enemyBehind(by, part)) return; // not an enemy's doing
            static UObject* const stats = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Game/Player/PlayerStatsAndUtils.Default__PlayerStatsAndUtils_C"));
            Call full(stats, STR("Calculate Full Defense Multiplier"));
            full.set(STR("__WorldContext"), self);
            if (!full.run()) return;
            *static_cast<float*>(result) = full.get<float>(STR("Mult")) * r->fierce;
            ++r->fiercer;
            frame.Code() = nothing;
            return;
        }
        if (name == act) { if (r->hosting && r->onAction) r->onAction(self); return; }
        if (name == counted) { if (Enemies::telling) frame.Code() = nothing; return; } // charges the local player's weapon
        if (name == affect) {
            UObject* me = r->player.Get();
            if (!me || self->GetClassPrivate() != me->GetClassPrivate()) return;
            FProperty* p = f->FindProperty(FName(STR("Damage"), FNAME_Find));
            if (!p || !frame.Locals() || p->GetClass().GetName() != STR("StructProperty")) return;
            const uint8_t* at = frame.Locals() + p->GetOffset_Internal();
            for (auto* out = frame.OutParms(); out; out = out->NextOutParm) if (out->Property == p) at = out->PropAddr;
            const auto own = effectsIn(at, static_cast<FStructProperty*>(p)->GetStruct());
            if (self != me) { // a teammate's body: poison and the rest belong to the teammate
                UObject* by = nullptr;
                if (FProperty* a = f->FindProperty(FName(STR("Applier"), FNAME_Find)); a && a->GetClass().GetName() == STR("ObjectProperty")) by = *reinterpret_cast<UObject* const*>(frame.Locals() + a->GetOffset_Internal());
                if (r->hosting && r->onEffects) { r->effectsSent += !own.empty(); r->onEffects(self, own, by); }
                frame.Code() = nothing;
                return;
            }
            if (r->hosting) return;
            // A copy of the host's shot or puddle does what its class does; what the enemy added to it comes on top.
            int steps = 0;
            for (auto* by = frame.PreviousFrame(); by && steps < 8; by = by->PreviousFrame(), ++steps) {
                const auto* more = Shots::effectsOf(by->Object());
                if (!more) more = Hazards::effectsOf(by->Object());
                if (!more) continue;
                std::vector<Effect> missing;
                for (const auto& e : *more) if (std::none_of(own.begin(), own.end(), [&](const Effect& x) { return x.kind == e.kind; })) missing.push_back(e);
                if (!missing.empty()) { ++r->effectsAdded; giveEffects(me, missing); }
                return;
            }
            return;
        }
        if (name == scene) {
            const auto who = self->GetClassPrivate()->GetName();
            if (r->passingOn || !r->onScene) return;
            if (who == STR("RitualCutsceneManager_C")) r->onScene(Scene::Ritual);
            else if (who == STR("Ending3CutsceneManager_C")) r->onScene(Scene::Banish);
            else if (who == STR("Ending4CutsceneManager_C")) r->onScene(Scene::Eat);
            return;
        }
        if (name == shield) {
            if (!r->hosting && !r->passingOn && r->onWake && r->followsHost && r->followsHost(self)) if (UObject* s = objectProperty(self, STR("OwningSpawner"))) r->onWake(s, Wake::Shield);
            return;
        }
        if (name == die) {
            // A boss's end can be a next stage or one of several endings. The host's game decides which, and when.
            UObject* mine = r->player.Get();
            const auto* from = frame.PreviousFrame() ? frame.PreviousFrame()->Node() : nullptr;
            if (!r->hosting && self != mine && from && from->GetNamePrivate() == hit && r->followsHost && r->followsHost(self) && Enemies::inBossFight(self)) { ++r->killsHeld; frame.Code() = nothing; return; } // the experience goes to whom the enemy was fighting, which may be a teammate's stand-in
            if (enemyClass() && self->IsA(enemyClass())) if (UObject* me = r->player.Get()) setObject(self, STR("TargetPlayer"), me);
            return;
        }
        if (name == even) { if (!r->hosting) frame.Code() = nothing; return; } // the host's numbers follow; here it would look like a hit
        if (name == reward) { ++(self == r->player.Get() ? r->rewards : r->rewardsLost); return; }
        // A fight with a boss that is not there would shut its doors and play its music for nothing. The host still hears of it.
        const auto refuse = [&] { if (!r->hosting && !r->passingOn && r->absent && r->absent(self)) { ++r->fightsRefused; frame.Code() = nothing; } };
        if (r->someAbsent && !r->hosting && name != wake && name != switchOn && name != fight && name != bridge && name != book) {
            static std::unordered_map<uint32_t, bool> entering; // by name: functions that begin when somebody walks in
            const auto [at, isNew] = entering.try_emplace(static_cast<uint32_t>(name.GetComparisonIndex().ToUnstableInt()), false);
            if (isNew) { const auto n = f->GetName(); at->second = n.rfind(STR("BndEvt__"), 0) == 0 && n.find(STR("BeginOverlap")) != StringType::npos; }
            if (at->second) refuse();
        }
        struct AtEnd { std::function<void()> f; ~AtEnd() { if (f) f(); } } atEnd;
        if (name == wake || name == switchOn || name == fight || name == bridge || name == book) atEnd.f = refuse;
        if (name == wake || name == switchOn || name == fight || name == bridge || name == book) {
            if (r->passingOn || !r->onWake || !Enemies::isSpawner(self)) return;
            if (name == book && self->GetClassPrivate()->GetName() != STR("Necronomicon_Boss_Spawner_C")) return;
            // Joined, anything that wakes an enemy matters; the host's own game only has to tell of bosses.
            if (r->hosting && (name == wake || !Enemies::isBoss(self))) return;
            if (name == switchOn) { // not when loading puts back what was on before
                FProperty* p = f->FindProperty(FName(STR("ActivateByLoad"), FNAME_Find));
                if (!p || !frame.Locals() || *(frame.Locals() + p->GetOffset_Internal())) return;
            }
            if (FProperty* p = name == fight || name == bridge ? f->FindProperty(FName(STR("OtherActor"), FNAME_Find)) : nullptr; p && frame.Locals())
                if (*reinterpret_cast<UObject**>(frame.Locals() + p->GetOffset_Internal()) != r->player.Get()) return; // not this player walked in
            // Only the first step is passed on: the others follow from it in every game by themselves.
            for (auto* up = frame.PreviousFrame(); up; up = up->PreviousFrame()) {
                const FName n = up->Node() ? up->Node()->GetNamePrivate() : FName();
                if ((n == switchOn || n == fight || n == bridge || n == book) && Enemies::isSpawner(up->Object())) return;
            }
            UObject* by = frame.PreviousFrame() ? frame.PreviousFrame()->Object() : nullptr;
            if (by && by != self && Enemies::isSpawner(by)) return;
            r->onWake(self, name == wake ? Wake::Enemy : name == switchOn ? Wake::Spawner : name == fight ? Wake::Fight : name == bridge ? Wake::Bridge : Wake::Book);
            return;
        }
        if (name == pause || name == pauseEnemies) { // menus and pickups stop time; nobody can stop it for the others
            FProperty* p = f->FindProperty(FName(name == pause ? STR("Pause") : STR("Paused"), FNAME_Find));
            if (r->together && p && p->GetSize() == 1 && frame.Locals()) *(frame.Locals() + p->GetOffset_Internal()) = 0;
            return;
        }
        if (name == left) {
            if (r->passingOn) return;
            if (!r->hosting || (r->stillFought && r->stillFought(toVec(static_cast<AActor*>(self)->K2_GetActorLocation())))) { ++r->resetsHeld; frame.Code() = nothing; }
            return;
        }
        if (name == hit) {
            UObject* me = r->player.Get();
            UObject* by = frame.PreviousFrame() ? frame.PreviousFrame()->Object() : nullptr; // whose script does the hitting
            if (me && self == me) ++r->struck;
            if (!me || !by || self->GetClassPrivate() != me->GetClassPrivate()) return;
            bool part = false;
            UObject* enemy = enemyBehind(by, part);
            // Shots and hazards hurt a teammate in the teammate's own game, by what they saw. Everything an enemy
            // does with its own body is decided by the host.
            if (r->hosting) { if (self != me && by->IsA(actorClass()) && (isShot(by) || Hazards::covers(by->GetClassPrivate()))) { ++r->hitsLeftToPlayers; frame.Code() = nothing; }
                else if (self != me && r->onStrike) { // as strong as it was struck, before the armour of whoever plays in this game
                    auto at = [&](const TCHAR* n, const TCHAR* type) -> const uint8_t* {
                        FProperty* p = f->FindProperty(FName(n, FNAME_Find));
                        if (!p || p->GetClass().GetName() != type) return nullptr;
                        for (auto* out = frame.OutParms(); out; out = out->NextOutParm) if (out->Property == p) return out->PropAddr;
                        return frame.Locals() ? frame.Locals() + p->GetOffset_Internal() : nullptr;
                    };
                    const auto* damage = at(STR("DamageToApply"), STR("StructProperty"));
                    const auto* who = at(STR("Applier"), STR("ObjectProperty"));
                    const auto* from = at(STR("HitLocation"), STR("StructProperty"));
                    const auto* valid = at(STR("HitLocationIsValid"), STR("BoolProperty"));
                    UObject* applier = who ? *reinterpret_cast<UObject* const*>(who) : nullptr;
                    if (!damage || !applier || !from || !valid) return;
                    auto* striker = static_cast<AActor*>(enemyBehind(applier, part));
                    UStruct* type = static_cast<FStructProperty*>(f->FindProperty(FName(STR("DamageToApply"), FNAME_Find)))->GetStruct();
                    uint8_t flags = flagsIn(damage, type);
                    float amount = amountIn(damage, type);
                    if (!striker || !flags || !(amount > 0)) return; // the body's lost health tells of it
                    if (const auto* sick = valueOf<float>(striker, STR("DiseaseDamageDebuff"))) amount *= std::clamp(1 - *sick, 0.f, 1.f);
                    Vec3 off;
                    if (*valid) { flags |= Hurt::Blockable; off = *reinterpret_cast<const Vec3*>(from) - toVec(striker->K2_GetActorLocation()); }
                    if (amount > 0) r->onStrike(self, applier, std::min(amount, 100'000.f), flags, off);
                } }
            else if (self == me && enemy && !part && r->followsHost && r->followsHost(enemy) && !(flag(me, STR("Grabbed")) && flag(enemy, STR("DoinAOrb")))) { ++r->hitsLeftToHost; frame.Code() = nothing; } // while her orb holds this player, the Queen hurts them here
            return;
        }
        if (name == lose) {
            if (r->exact || (r->toughness <= 1.001f && r->sturdy <= 1.001f) || (frame.PreviousFrame() && frame.PreviousFrame()->Node() && frame.PreviousFrame()->Node()->GetNamePrivate() == lose)) return;
            if (!r->hosting && !(r->followsHost && r->followsHost(self))) return;
            if (!enemyClass() || !self->IsA(enemyClass())) return;
            const float share = Enemies::inBossFight(self) ? r->toughness : r->sturdy;
            FProperty* p = f->FindProperty(FName(STR("ReceivedHPDamage"), FNAME_Find));
            float* amount = nullptr;
            for (auto* out = frame.OutParms(); out && !amount; out = out->NextOutParm) if (out->Property == p) amount = reinterpret_cast<float*>(out->PropAddr);
            if (!amount && p && !p->HasAnyPropertyFlags(CPF_OutParm) && frame.Locals()) amount = reinterpret_cast<float*>(frame.Locals() + p->GetOffset_Internal());
            if (amount && *amount > 0) { *amount /= share; ++r->softened; }
        }
    }, o);
}

bool Rules::show(Scene::Kind kind) {
    UObject* me = player.Get();
    std::vector<UObject*> all;
    UObjectGlobals::FindAllOf(kind == Scene::Ritual ? STR("SecretSkullRitual_BP_C") : STR("Sipeha_NPC_C"), all);
    // Only for a player who is there too. Every part of the map exists all the time; one that is not shown lies at 0,0,0.
    if (me) { const Vec3 at = toVec(static_cast<AActor*>(me)->K2_GetActorLocation()); std::erase_if(all, [&](UObject* o) { const Vec3 p = toVec(static_cast<AActor*>(o)->K2_GetActorLocation()); return p.length() < 1 || (p - at).length() > 6000; }); }
    if (all.empty() || !me) return false;
    passingOn = true;
    const bool ok = kind == Scene::Ritual
        ? Call(all[0], STR("BndEvt__SecretSkullRitual_BP_Sphere_K2Node_ComponentBoundEvent_0_ComponentBeginOverlapSignature__DelegateSignature")).set(STR("OtherActor"), me).run()
        : Call(all[0], kind == Scene::Banish ? STR("Banish") : STR("Eat")).run();
    passingOn = false;
    return ok && objectProperty(me, STR("CurrentCutsceneManager"));
}

void Rules::stop() { active = nullptr; restAsked = false; toughness = sturdy = fierce = 1; }

void Rules::rest(Enemies& enemies) { enemies.bringBack(); }
void Rules::bringSome(Enemies& enemies) {
    resting = true;
    enemies.bringSome();
    resting = false;
}
} // namespace qdp
