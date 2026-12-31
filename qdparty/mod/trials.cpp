// For tests only, asked for with TestTrials in the settings: does what a player would have to walk to and do by hand.
#include "reflect.hpp"
#include <format>
#include <Unreal/Property/FBoolProperty.hpp>
#include <Unreal/Property/FStructProperty.hpp>
#include <Unreal/Property/FArrayProperty.hpp>

namespace qdp {
float* shotDamage(UObject* shot);
namespace {
std::string plain(const StringType& s) { return std::string(s.begin(), s.end()); }
Vec3 placeOf(UObject* o) { // also in a part of the map that is not shown, where the engine itself says 0,0,0
    if (const Vec3 v = toVec(static_cast<AActor*>(o)->K2_GetActorLocation()); v.length() > 1) return v;
    UObject* root = objectProperty(o, STR("RootComponent"));
    const auto* v = root ? valueOf<Vec3>(root, STR("RelativeLocation")) : nullptr;
    return v ? *v : Vec3{};
}
std::string where(Vec3 v) { return std::to_string(int(v.x)) + " " + std::to_string(int(v.y)) + " " + std::to_string(int(v.z)); }
template <class F> UObject* closest(const TCHAR* cls, Vec3 to, F&& ok) {
    std::vector<UObject*> all; UObjectGlobals::FindAllOf(cls, all);
    UObject* best = nullptr; float d = 1e9f;
    for (auto* o : all) if (const Vec3 at = placeOf(o); at.length() > 1 && ok(o) && (at - to).length() < d) { best = o; d = (at - to).length(); }
    return best;
}
bool has(UObject* o, const std::string& word) { return plain(o->GetClassPrivate()->GetName()).find(word) != std::string::npos; }

// The parts of the map in an area.
std::vector<std::string> partsOf(UObject* list) {
    std::vector<std::string> out;
    auto* p = static_cast<FArrayProperty*>(list->GetPropertyByNameInChain(STR("LevelNames")));
    if (!p) return out;
    const auto type = plain(p->GetInner()->GetClass().GetName());
    const auto* v = p->ContainerPtrToValuePtr<uint8_t>(list);
    const auto* data = *reinterpret_cast<const uint8_t* const*>(v); const int32 n = *reinterpret_cast<const int32*>(v + 8);
    for (int32 i = 0; i < n && data; ++i) {
        const auto* at = data + i * p->GetInner()->GetSize();
        if (type == "NameProperty") out.push_back(plain(reinterpret_cast<const FName*>(at)->ToString()));
        else if (type == "StrProperty") { const auto* c = *reinterpret_cast<const TCHAR* const*>(at); if (c) out.push_back(plain(StringType(c))); }
        else { out.push_back("(" + type + ")"); break; }
    }
    return out;
}
struct Way { bool on = false; Vec3 from, to; double since = 0; UObject* manager = nullptr; } way;
double seconds() { return static_cast<double>(GetTickCount64()) / 1000; }
} // namespace

void tryGoOn(AActor* me) {
    if (!way.on || !me) return;
    FHitResult hit{};
    Call busy(way.manager, STR("IsProcessingLevelChanges"));
    const bool loading = busy.set(STR("WorldContextObject"), static_cast<UObject*>(me)).run() && busy.get<bool>(STR("ReturnValue"));
    if (seconds() - way.since < 0.5 || (loading && seconds() - way.since < 25)) { me->K2_SetActorLocation(toUnreal(way.from), false, hit, true); return; }
    way.on = false;
    me->K2_SetActorLocation(toUnreal(way.to), false, hit, true);
}

bool tryFind(const std::string& word, Vec3 near_, Vec3& at) {
    static FWeakObjectPtr last; static std::string lastWord; static double looked = -1e9;
    if (word != lastWord || !last.Get() && seconds() - looked > 0.5) {
        looked = seconds(); lastWord = word;
        UObject* o = closest(STR("EnemyBase_C"), near_, [&](UObject* x) { return has(x, word) && !flag(x, STR("bDead")); });
        last = o ? FWeakObjectPtr(o) : FWeakObjectPtr();
    }
    if (UObject* o = last.Get()) { at = toVec(static_cast<AActor*>(o)->K2_GetActorLocation()); return true; }
    return false;
}
void tryHide(AActor* me) {
    if (auto* h = valueOf<bool>(me, STR("ShouldHideHUD"))) *h = true;
    Call(me, STR("SetActorHiddenInGame")).set(STR("bNewHidden"), true).run();
    Call(me, STR("SetActorEnableCollision")).set(STR("bNewActorEnableCollision"), false).run();
    if (UObject* m = objectProperty(me, STR("CharacterMovement"))) Call(m, STR("SetMovementMode")).set(STR("NewMovementMode"), uint8_t{5}).set(STR("NewCustomMode"), uint8_t{0}).run();
    std::vector<UObject*> parts; UObjectGlobals::FindAllOf(STR("Actor"), parts);
    for (auto* o : parts) if (UObject* by = objectProperty(o, STR("Owner")); by == me) Call(o, STR("SetActorHiddenInGame")).set(STR("bNewHidden"), true).run();
}
std::string tryOut(const std::string& all, AActor* me, Vec3 at) {
    const auto space = all.find(' ');
    const std::string what = all.substr(0, space), arg = space == std::string::npos ? "" : all.substr(space + 1);
    const std::string tail = arg.empty() ? "" : " " + arg;
    if (what == "bosses") {
        std::vector<UObject*> found; UObjectGlobals::FindAllOf(STR("EnemySpawner_C"), found);
        std::string s = "bosses among " + std::to_string(found.size()) + " spawners:";
        for (auto* o : found) if (Enemies::isBoss(o)) s += "\n    " + plain(o->GetClassPrivate()->GetName()) + " at " + where(placeOf(o)) + " " + plain(o->GetOuterPrivate() ? o->GetOuterPrivate()->GetOuterPrivate()->GetName() : StringType{}) + (objectProperty(o, STR("CurrentManagedEnemy")) ? " has its enemy" : "");
        return s;
    }
    if (what == "parts") { // of the map, and where they lie
        std::vector<UObject*> found; UObjectGlobals::FindAllOf(STR("LevelStreaming"), found);
        std::string s = "parts of the map: " + std::to_string(found.size());
        for (auto* o : found) {
            const auto* t = valueOf<Transform>(o, STR("LevelTransform"));
            s += "\n    " + plain(o->GetName()) + " " + (flag(o, STR("bShouldBeLoaded")) ? "loaded" : "not loaded") + (t ? " at " + where({t->position[0], t->position[1], t->position[2]}) : "");
        }
        return s;
    }
    if (what == "lists") {
        std::vector<UObject*> lists; UObjectGlobals::FindAllOf(STR("FS_LevelList"), lists);
        std::string s = "areas:";
        for (auto* l : lists) { s += "\n    " + plain(l->GetName()) + ":"; for (auto& p : partsOf(l)) s += " " + p; }
        return s;
    }
    if (what == "to" || what == "place") { // to a kind of spawner; or to coordinates
        FHitResult hit{}; Vec3 v{}; UObject* goal = nullptr;
        if (what == "place") { if (std::sscanf(arg.c_str(), "%f %f %f", &v.x, &v.y, &v.z) != 3) return "bad place" + tail; }
        else { // or any other class, by its full name
            goal = closest(STR("EnemySpawner_C"), at, [&](UObject* x) { return has(x, arg); });
            if (!goal) goal = closest(STR("EnemySpawner_C"), at, [&](UObject* x) { UObject* d = objectProperty(x, STR("EnemyData")); return d && plain(d->GetName()).find(arg) != std::string::npos; });
            if (!goal) goal = closest(StringType(arg.begin(), arg.end()).c_str(), at, [](UObject*) { return true; });
            if (!goal) return "no spawner" + tail;
            v = placeOf(goal) + Vec3{500, 0, 150};
        }
        if (auto* h = valueOf<float>(me, STR("Health"))) *h = 100'000; // to see the whole fight
        if (what == "to") {
            const auto part = plain(goal->GetOuterPrivate()->GetOuterPrivate()->GetName());
            std::vector<UObject*> lists, managers; UObjectGlobals::FindAllOf(STR("FS_LevelList"), lists); UObjectGlobals::FindAllOf(STR("FS_LevelManager"), managers);
            for (auto* l : lists) for (auto& p : partsOf(l)) if (!managers.empty() && p.find(part) != std::string::npos && plain(l->GetName()) != "IntroCutscene") {
                way = {true, at, v, seconds(), managers[0]};
                Call(managers[0], STR("RunPriorityLoad")).set(STR("WorldContextObject"), static_cast<UObject*>(me)).set(STR("List"), l).set(STR("bMoveToTriggerListAfterFinished"), true).run();
                Call(managers[0], STR("ClearTriggerLevelLists")).set(STR("WorldContextObject"), static_cast<UObject*>(me)).run();
                return "went to" + tail + " at " + where(v) + " in " + plain(l->GetName());
            }
        }
        me->K2_SetActorLocation(toUnreal(v), false, hit, true);
        return "went to" + tail + " at " + where(v);
    }
    if (what == "begin") { // the way a player begins the fight with this boss
        UObject* o = closest(STR("EnemySpawner_C"), at, [&](UObject* x) { return Enemies::isBoss(x) && has(x, arg); });
        if (!o) return "no boss" + tail;
        const auto name = plain(o->GetClassPrivate()->GetName());
        const TCHAR* fn = o->GetFunctionByNameInChain(STR("StartFight")) ? STR("StartFight") : name == "Necronomicon_Boss_Spawner_C" ? STR("CustomEvent_0") : STR("Activate");
        if (name == "JosamiLord_Spawner_C") fn = STR("BndEvt__JosamiLord_Spawner_BridgeCenterTrigger_K2Node_ComponentBoundEvent_0_ActorBeginOverlapSignature__DelegateSignature");
        Call start(o, fn);
        if (UFunction* f = o->GetFunctionByNameInChain(fn); f && f->FindProperty(FName(STR("OtherActor"), FNAME_Add))) start.set(STR("OtherActor"), static_cast<UObject*>(me));
        return std::string(start.run() ? "began " : "could not begin ") + name + " by " + plain(fn) + ", " + std::to_string(int((placeOf(o) - at).length() / 100)) + " m away";
    }
    if (what == "affect") { // host: an enemy's hit with this effect on the nearest teammate's body
        UObject* body = nullptr;
        std::vector<UObject*> found; UObjectGlobals::FindAllOf(me->GetClassPrivate()->GetName().c_str(), found);
        for (auto* o : found) if (o != me) body = o;
        UObject* by = closest(STR("EnemyBase_C"), at, [](UObject*) { return true; });
        UObject* maker = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Game/Items/Weapons/DamageUtils.Default__DamageUtils_C"));
        if (!maker) { std::vector<UObject*> m; UObjectGlobals::FindObjects(1, STR("DamageUtils_C"), nullptr, m, 0, 0, false); if (!m.empty()) maker = m[0]; }
        if (!body || !maker) return std::string("nobody to affect") + (maker ? "" : ", no maker");
        UFunction* make = nullptr;
        for (UFunction* f : TFieldRange<UFunction>(maker->GetClassPrivate(), EFieldIterationFlags::None)) if (const auto n = plain(f->GetName()); n.starts_with("Apply" + arg)) make = f;
        UFunction* apply = body->GetFunctionByNameInChain(STR("TryApplyDamage"));
        if (!make || !apply) return "no such effect" + tail;
        std::vector<uint8_t> a(static_cast<size_t>(make->GetParmsSize()) + 16, 0), b(static_cast<size_t>(apply->GetParmsSize()) + 16, 0);
        FProperty *in = make->FindProperty(FName(STR("Damage"), FNAME_Add)), *to = apply->FindProperty(FName(STR("DamageToApply"), FNAME_Add)), *from = nullptr;
        for (FProperty* p : TFieldRange<FProperty>(make, EFieldIterationFlags::None)) {
            if (!p->HasAnyPropertyFlags(CPF_Parm)) continue;
            if (p->GetClass().GetName() == STR("StructProperty") && p != in) from = p;
            if (p->GetClass().GetName() == STR("FloatProperty")) *reinterpret_cast<float*>(a.data() + p->GetOffset_Internal()) = 20;
            if (p->GetClass().GetName() == STR("ObjectProperty")) *reinterpret_cast<UObject**>(a.data() + p->GetOffset_Internal()) = me;
        }
        if (!in || !from || !to || from->GetSize() != to->GetSize()) return "the effect could not be made" + tail;
        for (FProperty* p : TFieldRange<FProperty>(static_cast<FStructProperty*>(in)->GetStruct(), EFieldIterationFlags::None)) if (p->GetName() == STR("DamageAmount")) *reinterpret_cast<float*>(a.data() + in->GetOffset_Internal() + p->GetOffset_Internal()) = 7;
        maker->ProcessEvent(make, a.data());
        std::memcpy(b.data() + to->GetOffset_Internal(), a.data() + from->GetOffset_Internal(), static_cast<size_t>(to->GetSize()));
        if (FProperty* p = apply->FindProperty(FName(STR("Applier"), FNAME_Add))) *reinterpret_cast<UObject**>(b.data() + p->GetOffset_Internal()) = by;
        body->ProcessEvent(apply, b.data());
        return "hit a teammate's body with " + plain(make->GetName());
    }
    if (what == "throw") { // <class path below /Game/Items/Weapons, without the _C>: by the game's own function for it
        const auto path = "/Game/Items/Weapons/" + arg + "." + arg.substr(arg.rfind('/') + 1) + "_C";
        UObject* c = loadAsset(StringType(path.begin(), path.end()).c_str());
        const auto strong = [&](AActor* one) { // a new save's knives do next to nothing: enough to count hits by
            std::vector<UObject*> made; if (one) made.push_back(one); else UObjectGlobals::FindAllOf(c->GetName().c_str(), made);
            for (auto* o : made) if (objectProperty(o, STR("Owner")) == me) if (float* d = shotDamage(o)) *d = 200;
        };
        if (arg.starts_with("Daggers/")) { const bool ok = c && Call(me, STR("FireDagger")).set(STR("Class"), c).run(); if (ok) strong(nullptr); return (ok ? "threw" : "could not throw") + tail; }
        // The others as the weapons' own scripts do it
        UObject* camera = objectProperty(me, STR("FirstPersonCamera"));
        Call from(camera, STR("K2_GetComponentToWorld"));
        if (!c || !from.run()) return "could not throw" + tail;
        const auto where_ = from.get<Transform>(STR("ReturnValue"));
        Call begin(gameplayStatics(), STR("BeginDeferredActorSpawnFromClass"));
        begin.set(STR("WorldContextObject"), static_cast<UObject*>(me)).set(STR("ActorClass"), c).set(STR("SpawnTransform"), where_).set(STR("CollisionHandlingOverride"), uint8_t{1}).set(STR("Owner"), static_cast<UObject*>(me));
        AActor* a = begin.run() ? begin.get<AActor*>(STR("ReturnValue")) : nullptr;
        if (!a) return "could not throw" + tail;
        if (std::vector<UObject*> curves; settingOf(a, STR("TravelDistanceDamageCurve"))) { UObjectGlobals::FindAllOf(STR("CurveFloat"), curves); if (curves.empty()) return "no curve" + tail; setObject(a, STR("TravelDistanceDamageCurve"), curves[0]); }
        setObject(a, STR("Instigator"), me);
        strong(a);
        return (Call(gameplayStatics(), STR("FinishSpawningActor")).set(STR("Actor"), a).set(STR("SpawnTransform"), where_).run() ? "threw" : "could not throw") + tail;
    }
    if (what == "sight") { // the enemies of this kind near here: can they be seen, touched and hurt?
        std::vector<UObject*> all_; UObjectGlobals::FindAllOf(STR("EnemyBase_C"), all_);
        const auto touch = [](UObject* part) { Call c(part, STR("GetCollisionEnabled")); return c.run() ? int(c.get<uint8_t>(STR("ReturnValue"))) : -1; };
        std::string s = "sight" + tail + ":";
        for (auto* o : all_) if (has(o, arg) && (placeOf(o) - at).length() < 9000) {
            auto* hidden = o->GetPropertyByNameInChain(STR("bHidden"));
            const auto* hp = valueOf<float>(o, STR("HP"));
            s += "\n    sight " + plain(o->GetClassPrivate()->GetName()) + (hidden && static_cast<FBoolProperty*>(hidden)->GetPropertyValueInContainer(o) ? " HIDDEN" : " shown") + " capsule " + std::to_string(touch(objectProperty(o, STR("CapsuleComponent")))) + " mesh " + std::to_string(touch(objectProperty(o, STR("Mesh"))))
                + (flag(o, STR("InTrapMode")) ? " in-trap" : "") + (flag(o, STR("bIsAIDisabled")) ? " ai-off" : "") + (flag(objectProperty(o, STR("OwningSpawner")), STR("DisableDamageTillTrapTriggered")) ? " guarded" : "") + (flag(o, STR("bAggrod")) ? " awake" : "") + (flag(o, STR("bDead")) ? " dead" : "") + " hp " + std::to_string(int(hp ? *hp : -1)) + " at " + where(placeOf(o)) + ", " + std::to_string(int((placeOf(o) - at).length() / 100)) + " m away";
        }
        return s;
    }
    if (what == "pelt") { // <part of an enemy's class> <weapon, as for throw>: thrown at it from 6 m away, to be stopped by whatever stops a throw
        const auto cut = arg.find(' '); const std::string word = arg.substr(0, cut), weapon = cut == std::string::npos ? "" : arg.substr(cut + 1);
        UObject* o = closest(STR("EnemyBase_C"), at, [&](UObject* x) { return has(x, word) && !flag(x, STR("bDead")); });
        const auto path = "/Game/Items/Weapons/" + weapon + "." + weapon.substr(weapon.rfind('/') + 1) + "_C";
        UObject* c = loadAsset(StringType(path.begin(), path.end()).c_str());
        if (!o || !c) return "nothing to pelt" + tail;
        UObject* mesh = objectProperty(o, STR("Mesh"));
        Call bounds(UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/Engine.Default__KismetSystemLibrary")), STR("GetComponentBounds"));
        const Vec3 middle = bounds.set(STR("Component"), mesh).run() ? bounds.get<Vec3>(STR("Origin")) : placeOf(o), size = bounds.get<Vec3>(STR("BoxExtent"));
        Vec3 way_ = middle - at; way_.z = 0; way_ = way_ * (1 / std::max(way_.length(), 1.f));
        const Vec3 from = middle - way_ * (600 + std::min(std::max(size.x, size.y), 1500.f));
        const Transform where_ = placed(from, {0, std::atan2(way_.y, way_.x) * 57.29578f, 0});
        Call begin(gameplayStatics(), STR("BeginDeferredActorSpawnFromClass"));
        begin.set(STR("WorldContextObject"), static_cast<UObject*>(me)).set(STR("ActorClass"), c).set(STR("SpawnTransform"), where_).set(STR("CollisionHandlingOverride"), uint8_t{1}).set(STR("Owner"), static_cast<UObject*>(me));
        AActor* a = begin.run() ? begin.get<AActor*>(STR("ReturnValue")) : nullptr;
        if (!a) return "could not pelt" + tail;
        setObject(a, STR("Instigator"), me);
        if (float* d = shotDamage(a)) *d = 200;
        return (Call(gameplayStatics(), STR("FinishSpawningActor")).set(STR("Actor"), a).set(STR("SpawnTransform"), where_).run() ? "pelted" : "could not pelt") + tail + " from " + where(from) + " towards " + where(middle);
    }
    if (what == "call") { // <class> <function>: on the nearest one
        const auto cut = arg.find(' '); const std::string cls = arg.substr(0, cut), fn = cut == std::string::npos ? "" : arg.substr(cut + 1);
        UObject* o = closest(StringType(cls.begin(), cls.end()).c_str(), at, [](UObject* x) { return !flag(x, STR("bDead")); });
        return (o && Call(o, StringType(fn.begin(), fn.end()).c_str()).run() ? "called" : "could not call") + tail;
    }
    if (what == "attack") { // <class> <number>: one of its attacks, now
        const auto cut = arg.find(' '); const int32 n = cut == std::string::npos ? 0 : std::atoi(arg.c_str() + cut);
        UObject* o = closest(StringType(arg.begin(), arg.begin() + static_cast<ptrdiff_t>(std::min(cut, arg.size()))).c_str(), at, [](UObject* x) { return !flag(x, STR("bDead")); });
        if (auto* v = o ? valueOf<int32>(o, STR("SelectedAttackConfig")) : nullptr) *v = n;
        return (o && Call(o, STR("AttemptAttack")).set(STR("AutoChosenAttack"), n).run() ? "attacks:" : "could not attack:") + tail;
    }
    if (what == "book") { // the Necronomicon's arena
        UObject* o = closest(STR("Necronomicon_Boss_Spawner_C"), at, [](UObject*) { return true; });
        if (!o) return "no book";
        std::string s = "book:";
        for (const auto* n : {STR("InteractBox"), STR("EaterLoc"), STR("BookBlockerBox")}) { Call c(objectProperty(o, n), STR("GetCollisionEnabled")); s += " " + plain(n) + (c.run() && c.get<uint8_t>(STR("ReturnValue")) ? " solid" : " open"); }
        Call shut(objectProperty(o, STR("Door")), STR("GetActorEnableCollision"));
        struct List { UObject** data; int32 num, max; };
        const auto* list = valueOf<List>(o, STR("BossFightActivatables"));
        return s + ", to wake " + std::to_string(list ? list->num : -1) + ", door " + (shut.run() && shut.get<bool>(STR("ReturnValue")) ? "there" : "not there");
    }
    if (what == "lock") { // the nearest chest gets a lock for what this player picked up last
        UObject* o = closest(STR("Chest_C"), at, [](UObject* x) { Call c(x, STR("GetSavableActorDataAtIndex")); return toVec(static_cast<AActor*>(x)->K2_GetActorLocation()).length() > 1 && c.run() && !c.get<bool>(STR("ValueAsBool")); });
        Call get(UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Game/Blueprints/ActiveSaveGetter.Default__ActiveSaveGetter_C")), STR("GetCurrentlyActiveSave"));
        get.set(STR("__WorldContext"), static_cast<UObject*>(me));
        UObject* save = get.run() ? get.get<UObject*>(STR("Save")) : nullptr;
        struct Item { UObject* what; int32 count, pad, next, index; }; struct List { Item* data; int32 num, max; };
        const auto* items = save ? valueOf<List>(save, STR("InventoryContents")) : nullptr;
        UObject* key = nullptr;
        for (int32 i = 0; items && i < items->num; ++i) if (items->data[i].what && items->data[i].count > 0 && items->data[i].count < 1000) key = items->data[i].what;
        auto* uses = o ? valueOf<bool>(o, STR("ConsumeKey")) : nullptr;
        if (!key || !uses) return "nothing to lock";
        *uses = true; setObject(o, STR("RequiredKey"), key);
        return "locked " + plain(o->GetName()) + " for " + plain(key->GetName());
    }
    if (what == "sword") { // the Queen hurt enough by the one weapon that leads on to Sipeha
        UObject* o = closest(STR("Queen_BP_C"), at, [](UObject*) { return true; });
        auto* v = o ? valueOf<float>(o, STR("SpecialSwordTriggerHP")) : nullptr;
        if (v) *v = -1;
        return v ? "the sword has done its part" : "no Queen";
    }
    if (what == "facts") { // keys in use, the teammate's knight, items
        struct Arr { uint8_t* data; int32 num, max; };
        std::string s = "facts:";
        UObject* in = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/Engine.Default__InputSettings"));
        for (const auto* list : {STR("ActionMappings"), STR("AxisMappings")}) {
            auto* p = static_cast<FArrayProperty*>(in->GetPropertyByNameInChain(list));
            const auto& v = *p->ContainerPtrToValuePtr<Arr>(in); auto* t = static_cast<FStructProperty*>(p->GetInner());
            UStruct* st = t->GetStruct(); int32 key = -1, name = -1;
            for (FProperty* m : TFieldRange<FProperty>(st, EFieldIterationFlags::None)) { if (m->GetName() == STR("Key")) key = m->GetOffset_Internal(); if (m->GetName() == STR("ActionName") || m->GetName() == STR("AxisName")) name = m->GetOffset_Internal(); }
            for (int32 i = 0; i < v.num; ++i) { auto* e = v.data + i * t->GetSize(); s += "\n    key " + plain(reinterpret_cast<FName*>(e + key)->ToString()) + " = " + plain(reinterpret_cast<FName*>(e + name)->ToString()); }
        }
        const auto params = [&](UObject* m) {
            for (int depth = 0; m && depth < 6; ++depth, m = objectProperty(m, STR("Parent"))) {
                s += "\n      " + std::string(depth, ' ') + pathOf(m);
                auto* p = m->GetPropertyByNameInChain(STR("VectorParameterValues"));
                if (!p) continue;
                const auto& v = *p->ContainerPtrToValuePtr<Arr>(m); const int32 size = static_cast<FArrayProperty*>(p)->GetInner()->GetSize();
                for (int32 i = 0; i < v.num; ++i) { auto* e = v.data + i * size; const auto* c = reinterpret_cast<const float*>(e + 16); s += std::format(" [{} {:.2f} {:.2f} {:.2f}]", plain(reinterpret_cast<FName*>(e)->ToString()), c[0], c[1], c[2]); }
            }
        };
        UObject* mesh = loadAsset(STR("/Game/Enemies/JosamiKnight_00/Josami24/JosamiKnight.JosamiKnight"));
        if (auto* p = mesh ? mesh->GetPropertyByNameInChain(STR("Materials")) : nullptr) {
            const auto& v = *p->ContainerPtrToValuePtr<Arr>(mesh); const int32 size = static_cast<FArrayProperty*>(p)->GetInner()->GetSize();
            for (int32 i = 0; i < v.num; ++i) { s += "\n    slot " + std::to_string(i); params(*reinterpret_cast<UObject**>(v.data + i * size)); }
        }
        std::vector<UObject*> all;
        for (const auto* c : {STR("MaterialInstanceConstant"), STR("Material")}) { UObjectGlobals::FindAllOf(c, all); for (auto* m : all) if (m && pathOf(m).find("osami") != std::string::npos) { s += "\n    loaded:"; params(m); } all.clear(); }
        if (UObject* pick = closest(STR("ItemPickup_Base_C"), at, [](UObject*) { return true; })) {
            Call c(pick, STR("GetPickupConfigData"));
            UObject* data = c.run() ? c.get<UObject*>(STR("ItemData")) : nullptr;
            s += "\n    item " + (data ? pathOf(data) : std::string("none"));
            if (data) for (UStruct* u = data->GetClassPrivate(); u; u = u->GetSuperStruct()) { for (FProperty* p : TFieldRange<FProperty>(u, EFieldIterationFlags::None)) s += "\n      " + plain(p->GetName()) + " " + plain(p->GetClass().GetName()); for (UFunction* f : TFieldRange<UFunction>(u, EFieldIterationFlags::None)) s += "\n      fn " + plain(f->GetName()); }
        }
        return s;
    }
    if (what == "bones") { // of every character, in the body of a teammate that is here
        UObject* actor = closest(STR("SkeletalMeshActor"), at, [](UObject*) { return true; });
        UObject* c = objectProperty(actor, STR("SkeletalMeshComponent")); if (!c) return "bones: no body here";
        std::string s = "bones:";
        for (const auto* p : {STR("/Game/NPCs/Knight/Knight_mesh.Knight_mesh"), STR("/Game/Player/Assets/FPModel/Player2026/Player_FullChar_2026.Player_FullChar_2026"), STR("/Game/NPCs/Raider/Raider_Mesh.Raider_Mesh"), STR("/Game/NPCs/King/King.King"), STR("/Game/NPCs/Scientist/Scientist_Mesh.Scientist_Mesh"), STR("/Game/NPCs/Chef/Chef_Mesh.Chef_Mesh"), STR("/Game/NPCs/Merchant/Merchant_Mesh.Merchant_Mesh"), STR("/Game/NPCs/Librarian/Librarian_Mesh.Librarian_Mesh"),
                STR("/Game/Enemies/JosamiKnight_00/Josami24/JosamiKnight.JosamiKnight"), STR("/Game/Enemies/JosamiLord/JosamiLord.JosamiLord"), STR("/Game/Enemies/Boner_00/Skeletons24/Boner_MediumArmor_Mesh.Boner_MediumArmor_Mesh"), STR("/Game/Enemies/Boner_00/Skeletons24/Boner_HeavyArmor_Mesh.Boner_HeavyArmor_Mesh"), STR("/Game/Enemies/FishManer_00/Fishmaner_New_Mesh.Fishmaner_New_Mesh"), STR("/Game/Enemies/Gargler_00/Gargler_Mesh.Gargler_Mesh"), STR("/Game/Enemies/MechaKnight/MechaKnight.MechaKnight"), STR("/Game/Enemies/BoneMachine/BoneMachine.BoneMachine"), STR("/Game/Enemies/Necronomicon/Zombie/NecroZombie_Mesh.NecroZombie_Mesh")}) {
            UObject* mesh = loadAsset(p); s += "\nMESH " + plain(p) + (mesh ? "" : " not found"); if (!mesh) continue;
            Call(c, STR("SetSkeletalMesh")).set(STR("NewMesh"), mesh).set(STR("bReinitPose"), true).run();
            if (UObject* k = objectProperty(mesh, STR("Skeleton"))) s += " skeleton " + plain(k->GetName());
            struct Names { FName* data; int32 num, max; };
            Call all(c, STR("GetAllSocketNames")); if (!all.run()) { s += " no names"; continue; }
            const auto n = all.get<Names>(STR("ReturnValue")); s += " :";
            for (int32 i = 0; i < n.num; ++i) {
                s += " " + plain(n.data[i].ToString());
                Call up(c, STR("GetParentBone")); up.set(STR("BoneName"), n.data[i]); if (up.run()) s += "<" + plain(up.get<FName>(STR("ReturnValue")).ToString());
                Call where3(c, STR("GetSocketTransform")); where3.set(STR("InSocketName"), n.data[i]).set(STR("TransformSpace"), uint8_t{2}); if (where3.run()) { const auto t = where3.get<Transform>(STR("ReturnValue")); s += std::format("@{:.0f},{:.0f},{:.0f}", t.position[0], t.position[1], t.position[2]); }
            }
        }
        return s;
    }
    if (what == "models") { // what the game's characters are made of: mesh, equipment and where it is held
        struct Arr { UObject** data; int32 num, max; };
        std::string s = "models:";
        const auto one = [&](UObject* c, const std::string& how) {
            if (!c) return;
            UObject* mesh = objectProperty(c, STR("SkeletalMesh")); if (!mesh) mesh = objectProperty(c, STR("StaticMesh"));
            if (!mesh) return;
            s += "\n      " + how + " " + plain(c->GetName()) + " = " + pathOf(mesh);
            for (const auto* n : {STR("RelativeLocation"), STR("RelativeRotation"), STR("RelativeScale3D")}) if (const auto* v = valueOf<Vec3>(c, n)) s += std::format(" ({:.1f} {:.1f} {:.1f})", v->x, v->y, v->z);
            if (auto* m = valueOf<Arr>(c, STR("OverrideMaterials"))) for (int32 i = 0; i < m->num; ++i) if (m->data[i]) s += " +" + pathOf(m->data[i]);
        };
        for (const auto* path : {STR("/Game/Enemies/JosamiLord/JosamiLord_BP"), STR("/Game/Enemies/JosamiLord/JosamiLord_DummyNPC"), STR("/Game/Enemies/UndeadKnight/UndeadKnight_BP"), STR("/Game/Enemies/BoneMachine/BoneMachine_BP"),
                STR("/Game/Enemies/Boner_00/Skeletons24/Gray/Boner_Gray_DualSword_BP"), STR("/Game/Enemies/Boner_00/Skeletons24/Black/Boner_Black_Berserker_BP"), STR("/Game/Enemies/Boner_00/Skeletons24/Black/Boner_Black_Dominator_BP"),
                STR("/Game/Enemies/FishManer_00/FishManer_Base_BP"), STR("/Game/Enemies/Gargler_00/Gargler_Base_BP"), STR("/Game/Enemies/Gargler_00/Gargler_Halberd_BP"), STR("/Game/Enemies/MechaKnight/MechaKnight_DualAxe_Base"), STR("/Game/Enemies/MechaKnight/MechaKnight_Lance_Base"),
                STR("/Game/Enemies/Necronomicon/Zombie/NecroZombie_BP"), STR("/Game/Enemies/Queen/Queen_BP"), STR("/Game/NPCs/Knight/Knight_NPC_BP"), STR("/Game/NPCs/Knight/Knight_NPC_BP_Helmet"), STR("/Game/NPCs/Raider/Raider_NPC_BP"), STR("/Game/NPCs/King/King_NPC_BP")}) {
            const StringType p = path; const auto name = p.substr(p.rfind(STR('/')) + 1);
            auto* cls = static_cast<UClass*>(loadAsset((p + STR(".") + name + STR("_C")).c_str()));
            s += "\n    " + plain(name) + (cls ? "" : ": not found");
            if (!cls) continue;
            one(objectProperty(cls->GetClassDefaultObject(), STR("Mesh")), "body");
            for (UStruct* u = cls; u; u = u->GetSuperStruct()) {
                if (UObject* scs = objectProperty(u, STR("SimpleConstructionScript"))) if (auto* nodes = valueOf<Arr>(scs, STR("AllNodes")))
                    for (int32 i = 0; i < nodes->num; ++i) if (UObject* n = nodes->data[i]) { const auto* at = valueOf<FName>(n, STR("AttachToName")); one(objectProperty(n, STR("ComponentTemplate")), "at " + (at ? plain(at->ToString()) : std::string("?"))); }
                if (UObject* h = objectProperty(u, STR("InheritableComponentHandler"))) if (auto* p2 = static_cast<FArrayProperty*>(h->GetPropertyByNameInChain(STR("Records")))) {
                    struct Raw { uint8_t* data; int32 num, max; }; const auto& v = *p2->ContainerPtrToValuePtr<Raw>(h); auto* st = static_cast<FStructProperty*>(p2->GetInner()); int32 off = -1;
                    for (FProperty* m : TFieldRange<FProperty>(static_cast<UStruct*>(st->GetStruct()), EFieldIterationFlags::None)) if (m->GetName() == STR("ComponentTemplate")) off = m->GetOffset_Internal();
                    if (off >= 0) for (int32 i = 0; i < v.num; ++i) one(*reinterpret_cast<UObject**>(v.data + i * st->GetSize() + off), "changed");
                }
            }
        }
        return s;
    }
    if (what == "state") { // of this player and the nearest Queen or Whale King
        const auto* h = valueOf<float>(me, STR("Health"));
        std::string s = "state: health " + std::to_string(int(h ? *h : -1)) + (flag(me, STR("Grabbed")) ? ", grabbed" : "") + (flag(me, STR("KnockedDown")) ? ", on the ground" : "") + " at " + where(at);
        if (UObject* m = objectProperty(me, STR("CurrentCutsceneManager"))) s += ", watching " + plain(m->GetName());
        for (const auto* cls : {STR("Queen_BP_C"), STR("Sipeha_BP_C"), STR("Whaleking_Boss_BP_C")}) if (UObject* o = closest(cls, at, [](UObject*) { return true; })) {
            s += "; " + plain(o->GetClassPrivate()->GetName()) + (flag(o, STR("bDead")) ? " dead" : "") + (flag(o, STR("DoinAOrb")) ? " holds someone" : "") + (flag(o, STR("HornBroken")) ? " has no horn" : "") + (flag(o, STR("CurrentStaggerIsKnockdown")) ? " is brought down" : "");
            if (const auto* v = valueOf<int32>(o, STR("CurrentStateIndex"))) s += " stage " + std::to_string(*v);
            { Call hp(o, STR("Enemy_GetHP")); if (hp.run()) s += " hp " + std::to_string(int(hp.get<float>(STR("HP")))); }
            for (const auto* n : {STR("CurrentLegHealth"), STR("CurrentHornHealth")}) if (const auto* v = valueOf<float>(o, n)) s += " " + plain(n) + " " + std::to_string(int(*v));
        }
        return s;
    }
    if (what == "break") { // blows of 60 on the Whale King's legs or horn, as its own function for hits counts them
        UObject* o = closest(STR("Whaleking_Boss_BP_C"), at, [](UObject* x) { return !flag(x, STR("bDead")); });
        auto* v = o ? valueOf<float>(o, arg == "horn" ? STR("CurrentHornHealth") : STR("CurrentLegHealth")) : nullptr;
        if (!v) return "nothing to break";
        *v -= 60;
        return std::string(Call(o, STR("DamageHP")).set(STR("ReceivedHPDamage"), 5.f).run() ? "struck its " : "could not strike its ") + arg;
    }
    if (what == "armour") {
        Call c(me, STR("Get Defense Damage Mult"));
        return c.run() ? "own armour lets through " + std::to_string(c.get<float>(STR("ReturnValue"))) : "no armour";
    }
    if (what == "weaken") return Call(me, STR("ApplyWeakenEffect")).run() ? "weakened" : "could not weaken";
    if (what == "parry") { // a shield held up for good, towards the nearest enemy
        auto** held = valueOf<UObject*>(me, STR("CurrentInHandWeapon"));
        if (!held) return "nothing to hold";
        if (!*held || !has(*held, "ParryShield")) {
            UObject* cls = loadAsset(STR("/Game/Items/Weapons/ParryShield/ParryShield_WeaponScript.ParryShield_WeaponScript_C"));
            const Transform t = placed({}, {});
            Call add(me, STR("AddComponentByClass"));
            add.set(STR("Class"), cls).set(STR("RelativeTransform"), t);
            UObject* a = cls && add.run() ? add.get<UObject*>(STR("ReturnValue")) : nullptr;
            if (!a) return "no shield";
            setObject(a, STR("PlayerRef"), me);
            *held = a;
        }
        if (auto* on = (*held)->GetValuePtrByPropertyNameInChain<bool>(STR("Parry Active"))) *on = true;
        if (auto* much = (*held)->GetValuePtrByPropertyNameInChain<float>(STR("Parry Power"))) *much = arg.empty() ? 1.f : std::stof(arg);
        if (UObject* e = closest(STR("EnemyBase_C"), at, [](UObject* x) { return !flag(x, STR("bDead")); })) {
            const Vec3 to = placeOf(e) - at;
            Call(objectProperty(me, STR("Controller")), STR("SetControlRotation")).set(STR("NewRotation"), Vec3{0, std::atan2(to.y, to.x) * 57.29578f, 0}).run();
        }
        return "shield up" + tail;
    }
    if (what == "item" || what == "chest") { // the nearest one still there
        UObject* o = what == "item" ? closest(STR("ItemPickup_Base_C"), at, [](UObject* x) { return toVec(static_cast<AActor*>(x)->K2_GetActorLocation()).length() > 1 && !plain(x->GetName()).ends_with("_C") && plain(x->GetName()).find("_C_214") == std::string::npos && !flag(x, STR("IsADrop")) && !flag(x, STR("TransientPickup")) && !flag(x, STR("Acquired")) && !plain(x->GetName()).empty(); })
                                    : closest(STR("Chest_C"), at, [](UObject* x) { Call s(x, STR("GetSavableActorDataAtIndex")); return toVec(static_cast<AActor*>(x)->K2_GetActorLocation()).length() > 1 && s.run() && !s.get<bool>(STR("ValueAsBool")); });
        if (!o) return "no " + what;
        const bool ok = what == "item" ? Call(o, STR("Interact")).set(STR("PlayerInteracting"), static_cast<UObject*>(me)).run() : Call(o, STR("Open")).run();
        return (ok ? "took " : "could not take ") + plain(o->GetName()) + " " + std::to_string(int((placeOf(o) - at).length() / 100)) + " m away";
    }
    if (what == "again") { // Continue, after a death
        std::vector<UObject*> m; UObjectGlobals::FindAllOf(STR("FS_GameInstance_C"), m);
        return !m.empty() && Call(m[0], STR("Load Game")).set(STR("Death"), true).run() ? "continued" : "could not continue";
    }
    if (what == "xp") return Call(me, STR("Player_GiveXP")).set(STR("Amt"), int32(std::atoi(arg.c_str()))).run() ? "got experience" + tail : "no experience";
    if (what == "wear") { // a fact of this player's save: is the nearest object of this class switched?
        UObject* o = closest(StringType(arg.begin(), arg.end()).c_str(), at, [](UObject*) { return true; });
        Call is(o, STR("GetSavableActorDataAtIndex")); is.set(STR("Index"), int32{0});
        return o && is.run() ? "state of " + plain(o->GetName()) + " " + std::to_string(is.get<int32>(STR("Value"))) + (o->GetPropertyByNameInChain(STR("Lit")) ? flag(o, STR("Lit")) ? " lit" : " dark" : "") : "no state" + tail;
    }
    if (what == "stock") { // how much this player carries
        Call get(UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Game/Blueprints/ActiveSaveGetter.Default__ActiveSaveGetter_C")), STR("GetCurrentlyActiveSave"));
        get.set(STR("__WorldContext"), static_cast<UObject*>(me));
        UObject* save = get.run() ? get.get<UObject*>(STR("Save")) : nullptr;
        const auto* map = save ? valueOf<uint8_t>(save, STR("InventoryContents")) : nullptr;
        if (!map) return "no inventory";
        struct Item { UObject* what; int32 count, pad, next, index; };
        const auto* items = *reinterpret_cast<Item* const*>(map); const int32 n = *reinterpret_cast<const int32*>(map + 8), room = *reinterpret_cast<const int32*>(map + 52);
        int32 kinds = 0, total = 0; std::string names;
        for (int32 i = 0; i < n && n < 5000; ++i) if (items[i].what && items[i].count > 0 && items[i].count < 1'000'000) { ++kinds; total += items[i].count; names += " " + plain(items[i].what->GetName()) + "x" + std::to_string(items[i].count); }
        const auto* lv = valueOf<int32>(save, STR("SavedPlayerLevel")); const auto* px = valueOf<int32>(save, STR("XPAmount"));
        return "level " + std::to_string(lv ? *lv : -1) + " xp " + std::to_string(px ? *px : -1) + " carries " + std::to_string(total) + " things of " + std::to_string(kinds) + " kinds (free " + std::to_string(room) + "):" + names;
    }
    if (what == "flags") { // which bosses this player's save calls beaten
        std::string s = "beaten:";
        UObject* saves = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Game/Blueprints/SaveFunctions.Default__SaveFunctions_C"));
        if (!saves) { std::vector<UObject*> m; UObjectGlobals::FindObjects(1, STR("SaveFunctions_C"), nullptr, m, 0, 0, false); if (!m.empty()) saves = m[0]; }
        for (const auto* n : {STR("BlackRobotsDefeated"), STR("RedLordsDead"), STR("DemonBossesKilled"), STR("WitchSkeletonKilled"), STR("ShrineBossKilled"), STR("NecronimiconDefeated"), STR("NecronomiconDefeated"), STR("WhaleKingIsDead"), STR("SZWhaleKingIsDead"), STR("BridgeLordDead"), STR("ROSDragonDead"), STR("BloodDuoDefeated"), STR("RoyalDuoDefeated"), STR("EvilFishWifeDefeated"), STR("QueenDead"), STR("Ending1Complete"), STR("SkullRitualCompleted")}) {
            Call get(saves, STR("GetNamedSaveData"));
            get.set(STR("Name"), FName(n, FNAME_Add)).set(STR("__WorldContext"), static_cast<UObject*>(me));
            if (!get.run()) return "the save could not be asked";
            if (get.get<int32>(STR("Value")) > 0) s += " " + plain(n);
        }
        return s;
    }
    if (what == "finish") { // the blow or grab that ends a boss left on its knees
        UObject* o = closest(STR("EnemyBase_C"), at, [&](UObject* x) { if (!flag(x, STR("DeathIsSuspended"))) return false; Call i(x, STR("GetInteractInfo")); i.set(STR("InteractingPlayer"), static_cast<UObject*>(me)); return i.run() && i.get<bool>(STR("IsInteractible")); });
        if (!o) return "nobody to finish";
        Call can(o, STR("GetInteractInfo")); can.set(STR("InteractingPlayer"), static_cast<UObject*>(me));
        const bool open = can.run() && can.get<bool>(STR("IsInteractible"));
        const bool ok = open && Call(o, STR("Interact")).set(STR("PlayerInteracting"), static_cast<UObject*>(me)).run();
        return (ok ? "finished " : open ? "could not finish " : "nothing to do for ") + plain(o->GetName()) + " " + std::to_string(int((placeOf(o) - at).length())) + " away";
    }
    if (what == "close") { // the message after that, read and closed
        UObject* o = closest(STR("EnemyBase_C"), at, [](UObject* x) { return flag(x, STR("DeathIsSuspended")); });
        for (const auto* n : {STR("killforreal"), STR("Ended")}) if (o && o->GetFunctionByNameInChain(n)) return (Call(o, n).run() ? "finished for good " : "could not close ") + plain(o->GetName());
        return "nothing to close";
    }
    if (what == "items") {
        std::vector<UObject*> found; UObjectGlobals::FindAllOf(STR("ItemPickup_Base_C"), found);
        std::sort(found.begin(), found.end(), [&](UObject* a, UObject* b) { return (placeOf(a) - at).length() < (placeOf(b) - at).length(); });
        std::string s = std::to_string(found.size()) + " items:";
        for (size_t i = 0; i < found.size() && i < 25; ++i) { UObject* x = found[i]; s += "\n    item " + plain(x->GetName()) + " in " + plain(x->GetOuterPrivate()->GetOuterPrivate()->GetName()) + " " + std::to_string(int((placeOf(x) - at).length() / 100)) + " m" + (toVec(static_cast<AActor*>(x)->K2_GetActorLocation()).length() > 1 ? "" : " not shown") + (flag(x, STR("IsADrop")) ? " drop" : "") + (flag(x, STR("TransientPickup")) ? " transient" : "") + (flag(x, STR("Acquired")) ? " acquired" : ""); }
        return s;
    }
    if (what == "inspect") { // every property of the first few objects of a class
        std::vector<UObject*> found; UObjectGlobals::FindAllOf(StringType(arg.begin(), arg.end()).c_str(), found);
        std::string s = std::to_string(found.size()) + tail;
        for (size_t i = 0; i < found.size() && i < 4; ++i) {
            s += "\n    " + plain(found[i]->GetFullName());
            for (UStruct* c = found[i]->GetClassPrivate(); c; c = c->GetSuperStruct()) for (FProperty* p : TFieldRange<FProperty>(c, EFieldIterationFlags::None)) {
                const auto type = plain(p->GetClass().GetName()); const auto* v = p->ContainerPtrToValuePtr<uint8_t>(found[i]);
                s += "\n      ." + plain(p->GetName()) + " " + type + " " + std::to_string(p->GetSize()) + " @" + std::to_string(p->GetOffset_Internal());
                if (type == "ObjectProperty") { auto* o = *reinterpret_cast<UObject* const*>(v); s += o ? " " + plain(o->GetName()) : " null"; }
                if (type == "ArrayProperty") s += " of " + std::to_string(*reinterpret_cast<const int32*>(v + 8));
            }
        }
        return s;
    }
    if (what == "scene") {
        UObject* o = nullptr; std::vector<UObject*> found; UObjectGlobals::FindAllOf(STR("SecretSkullRitual_BP_C"), found); if (!found.empty()) o = found[0];
        if (!o) return "no ritual";
        Call(o, STR("BndEvt__SecretSkullRitual_BP_Sphere_K2Node_ComponentBoundEvent_0_ComponentBeginOverlapSignature__DelegateSignature")).set(STR("OtherActor"), static_cast<UObject*>(me)).run();
        return std::string("walked into the ritual: ") + (objectProperty(me, STR("CurrentCutsceneManager")) ? "it began" : "nothing");
    }
    if (what == "watch") return objectProperty(me, STR("CurrentCutsceneManager")) ? "watching " + plain(objectProperty(me, STR("CurrentCutsceneManager"))->GetName()) : "watching nothing";
    if (what == "remember") { // a fact in this player's save: <name> <value>
        const auto cut = arg.find(' '); const std::string name = arg.substr(0, cut); const int32 value = cut == std::string::npos ? 1 : std::atoi(arg.c_str() + cut);
        std::vector<UObject*> m; UObjectGlobals::FindObjects(1, STR("SaveFunctions_C"), nullptr, m, 0, 0, false);
        UObject* saves = UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Game/Blueprints/SaveSystem/SaveFunctions.Default__SaveFunctions_C"));
        if (!saves && !m.empty()) saves = m[0];
        return (Call(saves, STR("SaveNamedData")).set(STR("Name"), FName(StringType(name.begin(), name.end()).c_str(), FNAME_Add)).set(STR("Data"), value).set(STR("RefreshQuestStates"), true).set(STR("__WorldContext"), static_cast<UObject*>(me)).run() ? "remembers " : "could not remember ") + arg;
    }
    if (what == "skip") { UObject* m = objectProperty(me, STR("CurrentCutsceneManager")); return m && Call(m, STR("SkipCutscene")).run() ? "skipped the scene" : "no scene to skip"; }
    return "? " + all;
}
} // namespace qdp
