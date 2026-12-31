#include "party.hpp"
#include "reflect.hpp"
#include <unordered_map>
#include <Unreal/FFrame.hpp>
#include <Unreal/Hooks/Hooks.hpp>
#include <format>

namespace qdp {
void Mortality::start() { rule.reset(); playing = true; watch(player.Get()); }
void Mortality::watch(UObject* pawn) {
    if (!playing || !player.Get()) player = pawn;
    active = this;
    if (hooked) return;
    hooked = true;
    Hook::FCallbackOptions o;
    o.OwnerModName = STR("QDParty");
    o.HookName = STR("Death");
    Hook::RegisterProcessLocalScriptFunctionPreCallback([](auto&, UObject* self, FFrame& frame, void*) {
        if (!active || !frame.Node()) return;
        if (active->refuses(self, frame.Node())) ++active->refused;
        else if (!active->playing || !active->kill || frame.Node() != active->kill || !active->holdBack(self)) return;
        // Return at once instead of running the script: EX_Return, EX_Nothing, EX_EndOfScript.
        static uint8 nothing[] = {0x04, 0x0B, 0x53, 0x53};
        frame.Code() = nothing;
    }, o);
}

bool Mortality::holdBack(UObject* who) {
    if (who != player.Get()) return true; // a teammate's body for enemies: the game would end this player's game
    if (letDie) return die();
    // Falling out of the world: lying at the bottom would help nobody.
    if (const auto* pit = valueOf<bool>(who, STR("DiedToDeathPit")); pit && *pit) return die();
    if (!rule.fall(clock, standing)) return die();
    ++held;
    return true;
}
bool Mortality::die() { if (!dying) { dying = true; if (onDeath) onDeath(); } return false; } // once for each life

// Everything the player's keys, mouse and pad can set off. Switching the game's input off is not enough: many of its scripts
// switch it on again, and the stick and the mouse move the player past it.
Mortality::Input Mortality::kindOf(UFunction* f) {
    static std::unordered_map<uint32_t, Input> known; // by name: the functions themselves can move when a level is loaded
    const auto [at, isNew] = known.try_emplace(static_cast<uint32_t>(f->GetNamePrivate().GetComparisonIndex().ToUnstableInt()), Input::Other);
    if (!isNew) return at->second;
    const auto n = f->GetName();
    const auto begins = [&](const TCHAR* w) { return n.rfind(w, 0) == 0; };
    Input k = Input::Other;
    if (n == STR("AddRightAnalogueInput") || n == STR("HandleYawInput") || n == STR("HandlePitchInput") || begins(STR("InpAxisEvt_"))) k = Input::Look;
    else if (n == STR("AddMovementInputAxes")) k = Input::Move;
    else if (begins(STR("InpActEvt_Pause"))) k = Input::Other;
    else if (begins(STR("InpActEvt_Interact"))) k = Input::Use;
    else if (begins(STR("InpActEvt_")) || n == STR("ScriptUseItem") || n == STR("UseHealingItem")) k = Input::Act;
    return at->second = k;
}
bool Mortality::refuses(UObject* who, UFunction* f) const {
    if (!(still || busy || menu || raiseHere) || who != player.Get()) return false;
    switch (kindOf(f)) {
    case Input::Other: return false;
    case Input::Look: return still || menu;
    case Input::Use: return true;
    default: return still || busy || menu;
    }
}
std::string Mortality::push(UObject* pawn, bool fall) {
    if (fall) { if (auto* h = valueOf<float>(pawn, STR("Health"))) *h = 0; Call(pawn, STR("Kill")).run(); return "health gone"; }
    struct F2 { float x, y; };
    Call(pawn, STR("EnableInput")).set(STR("PlayerController"), objectProperty(pawn, STR("Controller"))).run(); // as many scripts of the game do
    const bool moved = Call(pawn, STR("AddMovementInputAxes")).set(STR("Axes"), F2{1, 0}).run();
    const bool looked = Call(pawn, STR("HandleYawInput")).set(STR("InputPin"), 1.f).run();
    const bool hit = Call(pawn, STR("InpActEvt_Attack_K2Node_InputActionEvent_4")).run();
    Call(pawn, STR("AddAmountTOHealth")).set(STR("Amount"), 5.f).run();
    return std::format("{} {} {}", moved, looked, hit);
}
// Ends what they were just doing, and any key they still hold.
void Mortality::stand(UObject* who) {
    Call(who, STR("CancelCurrentAttacks")).run();
    Call(who, STR("CancelDash")).run();
    for (const auto* held_ : {STR("AttackPressed"), STR("AltAttackPressed"), STR("InteractHeld")}) if (auto* b = valueOf<bool>(who, held_)) *b = false;
}

LastStand::Event Mortality::update(Game& game, double now, bool anyoneStanding, int helpers) {
    clock = now;
    standing = anyoneStanding;
    AActor* p = game.pawn(now);
    if (p != player.Get()) { player = p; still = busy = raiseHere = dying = false; rule.reset(); if (p && onLife) onLife(); } // a new life
    if (!p) return LastStand::Event::None;
    kill = p->GetFunctionByNameInChain(STR("Kill"));
    auto* health = valueOf<float>(p, STR("Health"));
    if (!health) return LastStand::Event::None;
    if (rule.down()) *health = 1; // nor does anything they took before heal them now
    else if (rule.safe(now) && *health < 1) *health = 1;
    const auto e = rule.update(now, helpers, anyoneStanding);
    if (e == LastStand::Event::Raised) {
        const auto* base = valueOf<float>(p, STR("BaseHealth"));
        Call(p, STR("Set Health Points")).set(STR("NewVal"), (base ? *base : 100.f) * rule.raisedHealth).run();
    }
    if (const bool lies = rule.down() && e != LastStand::Event::Died; lies != still) { still = lies; if (lies) stand(p); }
    if (raiseHere) if (auto* b = valueOf<bool>(p, STR("InteractHeld"))) *b = false;
    if (still || busy) { // they may still fall
        struct F3 { float x, y, z; };
        if (UObject* legs = objectProperty(p, STR("CharacterMovement"))) if (auto* v = valueOf<F3>(legs, STR("Velocity"))) v->x = v->y = 0;
    }
    if (e == LastStand::Event::Died) {
        letDie = true;
        *health = 0;
        Call(p, STR("Kill")).run();
        letDie = false;
    }
    return e;
}

void Mortality::stop() { still = busy = raiseHere = playing = false; rule.reset(); }

void Hud::start() {
    active = this;
    if (hooked) return;
    hooked = true;
    Hook::FCallbackOptions o;
    o.OwnerModName = STR("QDParty");
    o.HookName = STR("Hud");
    static const FName question(STR("ReceiveDrawHUD"), FNAME_Add);
    Hook::RegisterProcessEventPostCallback([](auto&, UObject* self, UFunction* f, void* params) {
        if (!active || !f || f->GetNamePrivate() != question || !params) return;
        const auto* size = static_cast<const int32*>(params); // SizeX, SizeY
        active->draw(self, size[0], size[1]);
    }, o);
}

void Hud::draw(UObject* hud, int width, int height) {
    struct Color { float r, g, b, a; };
    struct Text { const wchar_t* data; int32 num, max; };
    const float unit = height / 1080.f;
    ++drawn;
    auto rect = [&](Color c, float x, float y, float w, float h) {
        Call(hud, STR("DrawRect")).set(STR("RectColor"), c).set(STR("ScreenX"), x).set(STR("ScreenY"), y).set(STR("ScreenW"), w).set(STR("ScreenH"), h).run();
    };
    auto text = [&](const std::string& s, Color c, float x, float y, float scale, bool centred) {
        std::wstring w(s.size(), L' ');
        w.resize(static_cast<size_t>(MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()))));
        const Text t{w.c_str(), static_cast<int32>(w.size() + 1), static_cast<int32>(w.size() + 1)};
        scale *= unit;
        if (centred) {
            Call size(hud, STR("GetTextSize"));
            size.set(STR("Text"), t).set(STR("Scale"), scale);
            if (size.run()) x -= size.get<float>(STR("OutWidth")) / 2;
        }
        auto put = [&](Color col, float dx) { Call(hud, STR("DrawText")).set(STR("Text"), t).set(STR("TextColor"), col).set(STR("ScreenX"), x + dx).set(STR("ScreenY"), y + dx).set(STR("Scale"), scale).run(); };
        put({0, 0, 0, c.a * 0.8f}, 2 * unit);
        put(c, 0);
    };
    const Color bone{0.85f, 0.8f, 0.68f, 1}, blood{0.62f, 0.05f, 0.04f, 1}, dark{0, 0, 0, 0.55f}, gold{0.85f, 0.62f, 0.2f, 1};
    if (!menu.empty()) {
        const float w = 760 * unit, row = 46 * unit, h = row * (menu.size() + 2.2f), left = (width - w) / 2;
        float top = (height - h) / 2;
        rect({0.02f, 0.018f, 0.015f, 0.88f}, left, top, w, h);
        rect(gold, left, top, w, 3 * unit); rect(gold, left, top + h - 3 * unit, w, 3 * unit);
        top += 24 * unit;
        for (size_t i = 0; i < menu.size(); ++i, top += row) {
            const bool on = static_cast<int>(i) == chosen && !menu[i].title;
            if (on) rect({0.35f, 0.24f, 0.08f, 0.55f}, left + 16 * unit, top - 6 * unit, w - 32 * unit, row - 6 * unit);
            text(menu[i].text, menu[i].title ? gold : bone, left + 32 * unit, top, menu[i].title ? 1.7f : 1.45f, false);
            if (!menu[i].value.empty()) text("< " + menu[i].value + " >", on ? gold : bone, left + 400 * unit, top, 1.45f, false);
        }
        text(hint, {0.6f, 0.57f, 0.5f, 1}, width / 2.f, top + 10 * unit, 1.1f, true);
        return;
    }
    const auto own = [&](int player) { if (player < 0) return bone; const auto t = Game::tint(player); return Color{std::pow(t.r, 1.5f), std::pow(t.g, 1.5f), std::pow(t.b, 1.5f), 1}; };
    struct F3 { float x, y, z; };
    float y = 170 * unit;
    for (const auto& m : mates) {
        const float x = 40 * unit, w = 260 * unit, share = m.maxHealth > 0 ? std::clamp(m.health / m.maxHealth, 0.f, 1.f) : 0;
        text(m.name + (m.down ? "  DOWN" : m.here ? "" : "  elsewhere"), m.down ? blood : own(m.player), x, y, 1.3f, false);
        rect(dark, x, y + 26 * unit, w, 9 * unit);
        rect(blood, x, y + 26 * unit, w * share, 9 * unit);
        if (m.silent) text("no signal", gold, x + w + 14 * unit, y + 18 * unit, 1.05f, false);
        else if (m.ping >= 0) text(std::to_string(m.ping) + " ms", m.ping >= 200 ? gold : Color{0.5f, 0.48f, 0.42f, 0.8f}, x + w + 14 * unit, y + 18 * unit, 1.05f, false);
        y += 52 * unit;
        if (!m.here || m.distance > 6000) continue;
        Call project(hud, STR("Project"));
        project.set(STR("Location"), F3{m.pos.x, m.pos.y, m.pos.z + 125});
        if (!project.run()) continue;
        const F3 at = project.get<F3>(STR("ReturnValue"));
        if (at.z <= 0 || at.x < 0 || at.x > width || at.y < 0 || at.y > height) continue; // behind, or off the screen
        text(m.down ? m.name + " is down" : m.name, m.down ? gold : own(m.player), at.x, at.y, m.down ? 1.5f : 1.1f, true);
    }
    if (!warning.empty()) { text(warning, gold, 40 * unit, y, 1.2f, false); y += 32 * unit; }
    y += 12 * unit;
    for (const auto& l : feed.shown) { text(l.text, own(l.player), 40 * unit, y, 1.35f, false); y += 32 * unit; }
    for (const auto& m : marks) {
        Call project(hud, STR("Project"));
        project.set(STR("Location"), F3{m.pos.x, m.pos.y, m.pos.z});
        if (!project.run()) continue;
        const F3 at = project.get<F3>(STR("ReturnValue"));
        if (at.z <= 0 || at.x < 0 || at.x > width || at.y < 0 || at.y > height) continue;
        const float r = 11 * unit;
        const auto diamond = [&](Color c, float size, float thick) {
            const float x[] = {at.x, at.x + size, at.x, at.x - size}, z[] = {at.y - size, at.y, at.y + size, at.y};
            for (int i = 0; i < 4; ++i) Call(hud, STR("DrawLine")).set(STR("StartScreenX"), x[i]).set(STR("StartScreenY"), z[i]).set(STR("EndScreenX"), x[(i + 1) % 4]).set(STR("EndScreenY"), z[(i + 1) % 4]).set(STR("LineColor"), c).set(STR("LineThickness"), thick).run();
        };
        diamond({0, 0, 0, 0.8f}, r, 6 * unit); diamond(own(m.player), r, 3 * unit);
        text(m.text, own(m.player), at.x, at.y - 40 * unit, 1.1f, true);
    }
    if (!message.empty()) text(message, blood, width / 2.f, height * 0.33f, 3.f, true);
    if (!small.empty()) {
        const float w = std::max(460.f, small.size() * 15.f) * unit; // dark behind it, for bright sand and snow
        rect({0, 0, 0, 0.42f}, (width - w) / 2, height * 0.41f - 9 * unit, w, (progress >= 0 ? 62 : 48) * unit);
        text(small, bone, width / 2.f, height * 0.41f, 1.9f, true);
    }
    if (progress >= 0) {
        const float w = 320 * unit;
        rect(dark, (width - w) / 2, height * 0.435f, w, 10 * unit);
        rect(gold, (width - w) / 2, height * 0.435f, w * std::clamp(progress, 0.f, 1.f), 10 * unit);
    }
}
} // namespace qdp
