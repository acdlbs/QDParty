// Poison, fire, heavy, knockdowns and the rest: what a hit does besides its damage. The game keeps these as tags on
// the damage. They are read from there, sent as a short list, and given to a player by the game's own functions.
#include "reflect.hpp"
#include <Unreal/Property/FStructProperty.hpp>

namespace qdp {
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
} // namespace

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
