// Poison, fire, heavy, knockdowns and the rest: what a hit does besides its damage. The game keeps these as tags on
// the damage. They are read from there, sent as a short list, and given to a player by the game's own functions.
#include "reflect.hpp"
#include <unordered_map>
#include <Unreal/Property/FStructProperty.hpp>

namespace qdp {
namespace {
struct Members {
    FName name; UObject* outer = nullptr; // a class can be unloaded and its place reused by another
    std::unordered_map<StringType, int32> settings; // -1: it has none of that name
    std::unordered_map<StringType, FWeakObjectPtr> functions;
};
Members& membersOf(UObject* o) {
    thread_local std::unordered_map<UClass*, Members> known;
    UClass* c = o->GetClassPrivate();
    Members& m = known[c];
    if (m.outer != c->GetOuterPrivate() || m.name != c->GetNamePrivate()) m = {c->GetNamePrivate(), c->GetOuterPrivate(), {}, {}};
    return m;
}
} // namespace
std::string textOf(UObject* o, const TCHAR* name) {
    FProperty* p = o ? o->GetPropertyByNameInChain(name) : nullptr;
    if (!p || p->GetClass().GetName() != STR("TextProperty") || p->GetSize() != 24) return {};
    struct Text { uint64_t a[3]; }; struct String { const wchar_t* data; int32 num, max; };
    Call c(UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, STR("/Script/Engine.Default__KismetTextLibrary")), STR("Conv_TextToString"));
    c.set(STR("InText"), *p->ContainerPtrToValuePtr<Text>(o)); // only lent: the game keeps it
    if (!c.run()) return {};
    const auto s = c.get<String>(STR("ReturnValue"));
    if (!s.data || s.num < 2 || s.num > 200) return {};
    std::string out(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, s.data, s.num - 1, nullptr, 0, nullptr, nullptr)), ' ');
    WideCharToMultiByte(CP_UTF8, 0, s.data, s.num - 1, out.data(), static_cast<int>(out.size()), nullptr, nullptr);
    return out;
}
void* settingOf(UObject* o, const TCHAR* name) {
    if (!o) return nullptr;
    auto [it, fresh] = membersOf(o).settings.try_emplace(name, -1);
    if (fresh) if (FProperty* p = o->GetPropertyByNameInChain(name)) it->second = p->GetOffset_Internal();
    return it->second < 0 ? nullptr : reinterpret_cast<uint8_t*>(o) + it->second;
}
UFunction* functionOf(UObject* o, const TCHAR* name) {
    auto& f = membersOf(o).functions[name];
    if (UObject* known = f.Get()) return static_cast<UFunction*>(known);
    UFunction* found = o->GetFunctionByNameInChain(name);
    if (found) f = FWeakObjectPtr(found);
    return found;
}

namespace {
struct RawArray { const uint8_t* data; int32 num, max; };
// The engine's TMap<tag, number>: elements with a bit each that says whether it is in use.
struct RawMap { RawArray elements; uint32 bits[4]; const uint32* more; int32 count, room, firstFree, free; uint8_t hash[24]; };
static_assert(sizeof(RawMap) == 80);
struct Element { FName tag; float value; int32 next, index; };
static_assert(sizeof(Element) == 20);
constexpr int32 kMost = 64;

struct Known { Effect::Kind kind; const TCHAR* tag; const TCHAR* amount; }; // magic poison has an amount and no tag
constexpr Known kKnown[] = {
    {Effect::Poison, STR("Damage.Tags.ApplyPoison"), nullptr}, {Effect::Heavy, STR("Damage.Tags.ApplyHeavy"), nullptr},
    {Effect::Sticky, STR("Damage.Tags.ApplySticky"), nullptr}, {Effect::Weaken, STR("Damage.Tags.ApplyWeaken"), nullptr},
    {Effect::Disease, STR("Damage.Tags.ApplyDisease"), nullptr}, {Effect::Knockdown, STR("Damage.Tags.Knockdown"), STR("Damage.Data.PlayerKnockdownStyle")},
    {Effect::Fire, STR("Damage.Tags.ApplyMagicFire"), STR("Damage.Data.MagicFireDamage")}, {Effect::MagicPoison, nullptr, STR("Damage.Data.MagicPoisonDamage")},
    {Effect::GemCurse, STR("Damage.Tags.GemCurse"), nullptr}, {Effect::Binding, STR("Damage.Tags.ApplyBinding"), nullptr},
    {Effect::Wound, STR("Damage.Tags.ApplyWound"), STR("Damage.Data.WoundAmount")},
};
const RawArray* tagsIn(const uint8_t* damage, UStruct* type) {
    if (damage && type) for (FProperty* p : TFieldRange<FProperty>(type, EFieldIterationFlags::None)) if (p->GetName() == STR("DamageTags") && p->GetSize() == 32) return reinterpret_cast<const RawArray*>(damage + p->GetOffset_Internal());
    return nullptr;
}
} // namespace

float amountIn(const uint8_t* damage, UStruct* type) {
    if (damage && type) for (FProperty* p : TFieldRange<FProperty>(type, EFieldIterationFlags::None)) if (p->GetName() == STR("DamageAmount") && p->GetSize() == 4) return *reinterpret_cast<const float*>(damage + p->GetOffset_Internal());
    return 0;
}

uint8_t flagsIn(const uint8_t* damage, UStruct* type) {
    static const FName crush(STR("Damage.Tags.DeathCrush"), FNAME_Add), pit(STR("Damage.Tags.DeathPit"), FNAME_Add), tick(STR("Damage.Tags.DOTTick"), FNAME_Add), fire(STR("Damage.Tags.MagicFireInternalTick"), FNAME_Add),
        down(STR("Damage.Tags.IgnoreKnockdownInvincibility"), FNAME_Add), fallen(STR("Damage.Tags.IgnorePitInvincibility"), FNAME_Add);
    uint8_t out = Hurt::Struck;
    const RawArray* tags = tagsIn(damage, type);
    if (!tags) return 0;
    for (int32 i = 0; tags->data && i < std::min(tags->num, kMost); ++i) {
        const FName& n = reinterpret_cast<const FName*>(tags->data)[i];
        if (n == crush || n == pit || n == tick || n == fire) return 0;
        if (n == down) out |= Hurt::EvenDown;
        if (n == fallen) out |= Hurt::EvenFallen;
    }
    return out;
}

bool strike(UObject* player, UObject* by, const Hurt& hurt, Vec3 from, bool& landed) {
    static const FName down(STR("Damage.Tags.IgnoreKnockdownInvincibility"), FNAME_Add), fallen(STR("Damage.Tags.IgnorePitInvincibility"), FNAME_Add), blockable(STR("Damage.Tags.Blockable"), FNAME_Add);
    Call c(player, STR("TryApplyDamage"));
    FProperty* p = c.function() ? c.function()->FindProperty(FName(STR("DamageToApply"), FNAME_Find)) : nullptr;
    if (!p || p->GetClass().GetName() != STR("StructProperty")) return false;
    auto* damage = static_cast<uint8_t*>(c.find(STR("DamageToApply"), static_cast<size_t>(p->GetSize())));
    // The game copies the tags from here; they stay ours. The effects follow separately, if the blow lands.
    FName names[3]; int32 n = 0;
    if (hurt.flags & Hurt::Blockable) names[n++] = blockable;
    if (hurt.flags & Hurt::EvenDown) names[n++] = down;
    if (hurt.flags & Hurt::EvenFallen) names[n++] = fallen;
    bool amount = false, tags = false;
    for (FProperty* q : TFieldRange<FProperty>(static_cast<FStructProperty*>(p)->GetStruct(), EFieldIterationFlags::None)) {
        auto* at = damage + q->GetOffset_Internal();
        if (q->GetName() == STR("DamageAmount") && q->GetSize() == 4) { *reinterpret_cast<float*>(at) = hurt.amount; amount = true; }
        if (q->GetName() == STR("DamageTags") && q->GetSize() == 32) { if (n) *reinterpret_cast<RawArray*>(at) = {reinterpret_cast<const uint8_t*>(names), n, n}; tags = true; }
        if (q->GetSize() == 80) reinterpret_cast<RawMap*>(at)->firstFree = -1; // an empty map
    }
    if (!amount || !tags) return false;
    c.set(STR("Applier"), by).set(STR("HitLocation"), from).set(STR("HitLocationIsValid"), (hurt.flags & Hurt::Blockable) != 0);
    if (!c.run()) return false;
    landed = c.get<bool>(STR("ReturnValue"));
    if (FProperty* out = c.function()->FindProperty(FName(STR("AppliedDamage"), FNAME_Find))) out->DestroyValue(c.find(STR("AppliedDamage"), static_cast<size_t>(out->GetSize())));
    return true;
}

std::vector<Effect> effectsIn(const uint8_t* damage, UStruct* type) {
    std::vector<Effect> out;
    if (!damage || !type) return out;
    const RawArray* tags = nullptr; const RawMap* data = nullptr;
    for (FProperty* p : TFieldRange<FProperty>(type, EFieldIterationFlags::None)) {
        if (p->GetName() == STR("DamageTags") && p->GetSize() == 32) tags = reinterpret_cast<const RawArray*>(damage + p->GetOffset_Internal());
        if (p->GetName() == STR("DataTags") && p->GetSize() == 80) data = reinterpret_cast<const RawMap*>(damage + p->GetOffset_Internal());
    }
    auto tagged = [&](const FName& n) {
        if (!tags || !tags->data || tags->num <= 0 || tags->num > kMost) return false;
        for (int32 i = 0; i < tags->num; ++i) if (reinterpret_cast<const FName*>(tags->data)[i] == n) return true;
        return false;
    };
    auto amount = [&](const FName& n) -> std::optional<float> {
        if (!data || !data->elements.data || data->elements.num <= 0 || data->elements.num > kMost) return std::nullopt;
        const uint32* bits = data->more ? data->more : data->bits;
        for (int32 i = 0; i < data->elements.num; ++i) if (bits[i / 32] >> (i % 32) & 1)
            if (const auto& e = reinterpret_cast<const Element*>(data->elements.data)[i]; e.tag == n) return e.value;
        return std::nullopt;
    };
    static const auto names = [] {
        std::vector<std::pair<FName, FName>> v;
        for (const auto& k : kKnown) v.push_back({k.tag ? FName(k.tag, FNAME_Add) : FName(), k.amount ? FName(k.amount, FNAME_Add) : FName()});
        return v;
    }();
    for (size_t i = 0; i < std::size(kKnown); ++i) {
        const auto much = kKnown[i].amount ? amount(names[i].second) : std::nullopt;
        if (kKnown[i].tag ? tagged(names[i].first) : much.has_value()) out.push_back({kKnown[i].kind, std::clamp(much.value_or(0.f), 0.f, 10'000.f)});
    }
    return out;
}

std::vector<Effect> effectsOf(UObject* o, const TCHAR* setting) {
    auto* p = o ? static_cast<FStructProperty*>(o->GetPropertyByNameInChain(setting)) : nullptr;
    return p && p->GetClass().GetName() == STR("StructProperty") ? effectsIn(p->ContainerPtrToValuePtr<uint8_t>(o), p->GetStruct()) : std::vector<Effect>{};
}

void addEffects(std::vector<Effect>& to, const std::vector<Effect>& more) {
    for (const auto& m : more) {
        const auto at = std::find_if(to.begin(), to.end(), [&](const Effect& e) { return e.kind == m.kind; });
        if (at == to.end()) to.push_back(m);
        else at->amount = std::max(at->amount, m.amount);
    }
}

void giveEffects(UObject* player, const std::vector<Effect>& effects) {
    for (const auto& e : effects) switch (e.kind) {
    case Effect::Poison: Call(player, STR("ApplyPoison")).run(); break;
    case Effect::Heavy: Call(player, STR("ApplyHeavyEffect")).run(); break;
    case Effect::Sticky: Call(player, STR("ApplyStickyEffect")).run(); break;
    case Effect::Weaken: Call(player, STR("ApplyWeakenEffect")).run(); break;
    case Effect::Disease: Call(player, STR("ApplyDiseaseEffect")).run(); break;
    case Effect::Knockdown: Call(player, STR("TriggerKnockdown")).set(STR("Variant"), static_cast<int32>(e.amount + 0.5f)).run(); break;
    case Effect::Fire: Call(player, STR("ApplyMagicFire")).set(STR("TotalDamage"), e.amount).run(); break;
    case Effect::MagicPoison: Call(player, STR("ApplyMagicPoison")).set(STR("Amount"), e.amount).run(); break;
    case Effect::GemCurse: Call(objectProperty(player, STR("FlyingSwordChargeLogic")), STR("Apply Gem Curse")).run(); break;
    case Effect::Binding: Call(player, STR("ApplyBinding")).run(); break;
    case Effect::Wound: Call(player, STR("ApplyWounds")).set(STR("Amount"), e.amount).run(); break;
    }
}
} // namespace qdp
