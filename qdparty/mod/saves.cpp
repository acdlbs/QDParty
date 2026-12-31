#include "saves.hpp"
#include "reflect.hpp"

namespace qdp {
namespace {
struct Text { const wchar_t* data; int32 num, max; }; // FString
Text text(const std::wstring& s) { return {s.c_str(), static_cast<int32>(s.size() + 1), static_cast<int32>(s.size() + 1)}; }
UObject* library(const TCHAR* path) { return UObjectGlobals::StaticFindObject<UObject*>(nullptr, nullptr, path); }
UObject* gameInstance(Game& game, double now) {
    Call c(gameplayStatics(), STR("GetGameInstance"));
    c.set(STR("WorldContextObject"), static_cast<UObject*>(game.pawn(now)));
    return c.run() ? c.get<UObject*>(STR("ReturnValue")) : nullptr;
}
const std::wstring kSlot = L"FS.SaveSlot";
} // namespace

int Saves::slot(Game&, double) {
    Call c(library(STR("/Script/CommandsPlugin.Default__CVarUtils")), STR("GetInt32CVar"));
    c.set(STR("VarName"), text(kSlot));
    return c.run() ? c.get<int32>(STR("ReturnValue")) : -1;
}
bool Saves::setSlot(int n) {
    static const std::wstring none;
    return Call(library(STR("/Script/CommandsPlugin.Default__CVarUtils")), STR("SetInt32CVar")).set(STR("VarName"), text(kSlot)).set(STR("Value"), int32{n}).set(STR("HelpText"), text(none)).run();
}
std::string Saves::nameOf(int n, bool suspend) {
    Call c(library(STR("/Script/QueensDomain.Default__BlueprintUtils")), STR("GetSaveSlotName"));
    c.set(STR("SlotIndex"), int32{n}).set(STR("bSuspend"), suspend);
    if (!c.run()) return {};
    const auto t = c.get<Text>(STR("ReturnValue"));
    return t.data && t.num > 1 ? std::string(t.data, t.data + t.num - 1) : std::string{};
}
bool Saves::onDisk(int n) {
    const auto name = nameOf(n, false);
    if (name.empty()) return false;
    const std::wstring w(name.begin(), name.end());
    Call c(gameplayStatics(), STR("DoesSaveGameExist"));
    c.set(STR("SlotName"), text(w)).set(STR("UserIndex"), int32{0});
    return c.run() && c.get<bool>(STR("ReturnValue"));
}
bool Saves::shared(Game& game, double now) { return slot(game, now) >= kApart; }

bool Saves::write(Game& game, double now, bool suspend) {
    UObject* g = gameInstance(game, now);
    return Call(g, STR("Save Game to Disk")).set(STR("Suspend"), suspend).set(STR("SuspendIsSync"), suspend).run();
}
// Continue after a death reads the save written at the last checkpoint. Alone, everything since is undone. Together, the others'
// games go on, and this player's would have beaten bosses again, items to take twice, and an older level. So what they have is
// written first; where they wake up stays the checkpoint, and as after a rest nothing has to recover.
bool Saves::keep(Game& game, double now) {
    Call get(library(STR("/Game/Blueprints/ActiveSaveGetter.Default__ActiveSaveGetter_C")), STR("GetCurrentlyActiveSave"));
    get.set(STR("__WorldContext"), static_cast<UObject*>(game.pawn(now)));
    UObject* save = get.run() ? get.get<UObject*>(STR("Save")) : nullptr;
    FProperty* p = save ? save->GetPropertyByNameInChain(STR("ItemCooldownEndTimes")) : nullptr;
    if (p && p->GetSize() == 80) {
        struct Entry { UObject* item; float end; int32 pad, next, index; };
        struct List { Entry* data; int32 num, max; };
        const auto& all = *p->ContainerPtrToValuePtr<List>(save);
        for (int32 i = 0; all.data && i < std::min(all.num, 5000); ++i) all.data[i].end = 0;
    }
    return write(game, now, false);
}
bool Saves::load(Game& game, double now) { // as the title screen does it
    if (!Call(gameInstance(game, now), STR("ForceLoadNewSlot")).set(STR("Backup"), false).set(STR("BackupSlot"), int32{0}).run()) return false;
    game.openLevel(now, "Ruins_Level_00");
    return true;
}

Saves::Result Saves::enter(Game& game, double now, SaveChoice choice) {
    const int n = slot(game, now);
    if (choice == SaveChoice::Same) { said = "This save is used"; return Result::Ready; }
    if (n >= kApart && choice == SaveChoice::Continue) { said = "The co-op save is in use"; return Result::Ready; }
    if (n < 0 || n >= kApart) { said = n < 0 ? "Load a save first" : "Return to your own save first"; return Result::Failed; }
    const int apart = n + kApart;
    // A name of its own, or nothing is touched: two slots with one file would overwrite the player's save.
    if (nameOf(apart, false).empty() || nameOf(apart, false) == nameOf(n, false) || nameOf(apart, true) == nameOf(n, true)) { said = "The game has no room for a co-op save"; return Result::Failed; }
    if (!write(game, now, true)) { said = "Your own save could not be written"; return Result::Failed; } // up to this moment
    const bool go_on = choice == SaveChoice::Continue && onDisk(apart);
    if (!setSlot(apart) || slot(game, now) != apart) { setSlot(n); said = "The co-op save could not be chosen"; return Result::Failed; }
    if (go_on) {
        if (load(game, now)) { said = "Loading your co-op save"; return Result::Loading; }
        setSlot(n); said = "The co-op save could not be loaded"; return Result::Failed;
    }
    if (!write(game, now, false) || !write(game, now, true) || !onDisk(apart)) { setSlot(n); said = "The co-op save could not be written"; return Result::Failed; }
    said = "A co-op save was made from yours";
    return Result::Ready;
}

Saves::Result Saves::back(Game& game, double now) {
    const int n = slot(game, now);
    if (n < kApart) { said = "Your own save is in use"; return Result::Ready; }
    write(game, now, true);
    if (!setSlot(n - kApart)) { said = "Your own save could not be chosen"; return Result::Failed; }
    if (!load(game, now)) { setSlot(n); said = "Your own save could not be loaded"; return Result::Failed; }
    said = "Loading your own save";
    return Result::Loading;
}

void Saves::watch(Game& game, double now) {
    if (now < nextLook) return;
    nextLook = now + 0.5;
    if (game.levelName(now) != "title_screen") return;
    if (const int n = slot(game, now); n >= kApart && setSlot(n - kApart)) {
        Call(gameInstance(game, now), STR("ForceLoadNewSlot")).set(STR("Backup"), false).set(STR("BackupSlot"), int32{0}).run();
        log(STR("back at the title screen: your own save is the current one again"));
    }
}
} // namespace qdp
