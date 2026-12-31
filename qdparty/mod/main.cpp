// QDParty: co-op for Queen's Domain, as a UE4SS C++ mod.
#include "game.hpp"
#include "beams.hpp"
#include "bosses.hpp"
#include "throws.hpp"
#include "looks.hpp"
#include "party.hpp"
#include "saves.hpp"
#include "steam.hpp"
#include "reflect.hpp"
#include "../core/messages.hpp"
#include "../core/motion.hpp"
#include "../core/udp.hpp"
#include <DynamicOutput/DynamicOutput.hpp>
#include <Mod/CppUserModBase.hpp>
#include <Unreal/Hooks/Hooks.hpp>
#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace RC;
using namespace RC::Unreal;

namespace {
StringType wide(const std::string& s) { // from UTF-8: names can have any letters
    std::wstring w(s.size(), L' ');
    w.resize(static_cast<size_t>(MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()))));
    return StringType(w.begin(), w.end());
}

struct Settings {
    std::string name, address, key, autoStart, testLevel;
    std::string testEnemy;
    bool testWalk = false, testWatch = false;
    double testDownTime = 0;
    bool testWorld = false;
    bool testRegroup = false;
    float testBeside = 250, testHealth = 0, testRescue = 0;
    std::string testHazard, testRest;
    double testLeave = 0, testStall = 0, testCut = 0, testCutFor = 2;
    bool testDodge = false;
    bool testWake = false;
    std::string testTrials;
    int testSlot = -1;
    std::string save = "continue", testMenu, look;
    bool steam = true, shareItems = false, showPing = true;
    std::string pingKey = "MiddleMouseButton", pingPad = "Gamepad_RightThumbstick"; // the engine's names for them
    // For every further player: how much more health bosses and other enemies have, and how many times stronger they strike.
    float bossHealth = 0.6f, enemyHealth = 0.5f, enemyDamage = 1.3f;
    float testStep = 0, testLag = 0, testJitter = 0, testLoss = 0;
    int testHits = 0;
    bool testKill = false, testVisit = false, testNoTargets = false;
    uint16_t port = 27800;

    static std::filesystem::path file() {
        // For testing with two copies of the game on one PC: each can be given its own settings.
        wchar_t other[1024]{};
        if (const auto n = GetEnvironmentVariableW(L"QDPARTY_INI", other, 1024); n > 0 && n < 1024) return other;
        HMODULE self{};
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&file), &self);
        wchar_t path[1024]{};
        GetModuleFileNameW(self, path, 1023);
        return std::filesystem::path(path).parent_path().parent_path() / "qdparty.ini"; // Mods/QDParty/dlls/main.dll
    }
    static bool testing() { static const bool t = GetEnvironmentVariableW(L"QDPARTY_INI", nullptr, 0) > 0; return t; }
    static Settings load() {
        Settings s;
        std::ifstream in(file());
        for (std::string line; std::getline(in, line);) {
            const auto eq = line.find('=');
            if (eq == std::string::npos || line[0] == ';') continue;
            auto trim = [](std::string v) { const auto a = v.find_first_not_of(" \t\r"), b = v.find_last_not_of(" \t\r"); return a == std::string::npos ? std::string{} : v.substr(a, b - a + 1); };
            const auto k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
            if (k == "Name" && v != "Player") s.name = v; // "Player" was in the example file: nobody chose it
            if (k == "Address") s.address = v;
            if (k == "Key") s.key = v;
            if (k == "AutoStart") s.autoStart = v; // host or join: for tests
            if (k == "BossHealthPerPlayer") s.bossHealth = std::clamp(static_cast<float>(std::atof(v.c_str())), 0.f, 2.f);
            if (k == "EnemyHealthPerPlayer") s.enemyHealth = std::clamp(static_cast<float>(std::atof(v.c_str())), 0.f, 2.f);
            if (k == "EnemyDamagePerPlayer") s.enemyDamage = std::clamp(static_cast<float>(std::atof(v.c_str())), 1.f, 3.f);
            if (k == "TestHazard") s.testHazard = v; // class to make beside the teammate
            if (k == "Save") s.save = v;             // continue, fresh or same
            if (k == "Look") s.look = v;
            if (k == "Steam") s.steam = v != "0";
            if (k == "ShowPing") s.showPing = v != "0";
            if (k == "TestCut") s.testCut = std::atof(v.c_str());       // every so many seconds nothing gets through,
            if (k == "TestCutFor") s.testCutFor = std::atof(v.c_str()); // for this long
            if (k == "PingKey") s.pingKey = v;
            if (k == "PingPad") s.pingPad = v;
            if (k == "ShareItems") s.shareItems = v != "0";
            if (k == "TestSlot") s.testSlot = std::atoi(v.c_str());
            if (k == "TestMenu") s.testMenu = v;     // keys to press, one every second
            if (k == "TestTrials") s.testTrials = v;
            if (k == "TestWake") s.testWake = v == "1";
            if (k == "TestRest") s.testRest = v;     // seconds after the start to rest
            if (k == "TestStall") s.testStall = std::atof(v.c_str()); // seconds after the start to send nothing, for 4 s
            if (k == "TestDodge") s.testDodge = v == "1";
            if (k == "TestLeave") s.testLeave = std::atof(v.c_str()); // seconds after the start to leave; back 5 s later
            if (k == "TestHits") s.testHits = std::atoi(v.c_str());
            if (k == "TestKill") s.testKill = v == "1";
            if (k == "TestNoTargets") s.testNoTargets = v == "1";
            if (k == "TestVisit") s.testVisit = v == "1";
            if (k == "TestLevel") s.testLevel = v;
            if (k == "TestLag") s.testLag = static_cast<float>(std::atof(v.c_str())); // milliseconds each way
            if (k == "TestJitter") s.testJitter = static_cast<float>(std::atof(v.c_str()));
            if (k == "TestLoss") s.testLoss = static_cast<float>(std::atof(v.c_str())); // percent
            if (k == "TestEnemy") s.testEnemy = v;
            if (k == "TestHealth") s.testHealth = static_cast<float>(std::atof(v.c_str()));
            if (k == "TestRescue") s.testRescue = static_cast<float>(std::atof(v.c_str()));
            if (k == "TestWalk") s.testWalk = v == "1";
            if (k == "TestWatch") s.testWatch = v == "1";
            if (k == "TestDownTime") s.testDownTime = std::atof(v.c_str());
            if (k == "TestRegroup") s.testRegroup = v == "1";
            if (k == "TestWorld") s.testWorld = v == "1";
            if (k == "TestBeside") s.testBeside = static_cast<float>(std::atof(v.c_str()));
            if (k == "TestStep") s.testStep = static_cast<float>(std::atof(v.c_str()));
            if (k == "Port") { const int p = std::atoi(v.c_str()); if (p > 0 && p < 65536) s.port = static_cast<uint16_t>(p); }
        }
        return s;
    }
    // Changes one line of the file and leaves the rest as it is.
    static bool keep(const std::string& name, const std::string& value) {
        std::vector<std::string> lines; bool found = false;
        { std::ifstream in(file()); std::error_code e; if (!in && std::filesystem::exists(file(), e)) return false; // unreadable now: do not lose it
          for (std::string l; std::getline(in, l);) { if (!l.empty() && l.back() == '\r') l.pop_back(); const auto eq = l.find('='); if (eq != std::string::npos && l.substr(0, l.find_last_not_of(" \t", eq - 1) + 1) == name) { l = name + "=" + value; found = true; } lines.push_back(l); } }
        if (!found) lines.push_back(name + "=" + value);
        std::ofstream out(file(), std::ios::trunc); for (const auto& l : lines) out << l << '\n';
        return out.good();
    }
};

// To UE4SS's log, and to qdparty.log beside the settings.
void log(const std::string& s) {
    Output::send<LogLevel::Default>(STR("[QDParty] {}\n"), wide(s));
    static std::ofstream out(Settings::file().replace_extension(".log"), std::ios::trunc);
    out << s << std::endl;
}

std::string newKey() {
    static constexpr char letters[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"; // 32: no I, O, 0 or 1
    std::string k; auto r = qdp::secureRandom();
    for (int i = 0; i < 8; ++i, r >>= 5) k += letters[r & 31];
    return k;
}
} // namespace

class QDParty final : public CppUserModBase {
    enum Command { None, Host, Join, Leave, Regroup, OwnSave };
    struct Teammate { double sent = 0; qdp::RemoteClock clock{1.0 / 30}; qdp::Interpolator motion; qdp::TeammateBody body; uint32_t level = 0; float health = 0, maxHealth = 100; bool down = false; float raising = 0; int helping = -1; bool falling = false, watching = false; uint32_t attacks = 0, area = 0; double heard = -1e9, downAt = 0; int ping = 0; };

    std::atomic<int> command{None}; // keys arrive on UE4SS's thread, everything else runs on the game's
    qdp::UdpSocket socket;
    qdp::BadConnection connection{socket}; // plain, unless a test asks for lag
    qdp::SteamLink link{connection};       // and Steam users beside it
    qdp::Session session{link};
    qdp::Steam steam;
    qdp::Saves saves;
    qdp::Game game;
    std::array<Teammate, qdp::kMaxPlayers> team;
    qdp::Session::State shown = qdp::Session::State::Idle;
    qdp::Enemies enemies;
    qdp::Targeting targeting;
    qdp::Shots shots;
    qdp::Throws throws;
    qdp::World world;
    qdp::Hazards hazards;
    qdp::Beams beams;
    double beamTime = 0;
    std::vector<qdp::Vec3> around; // host: where everybody is
    qdp::Rules rules;
    float bossHealth = 0.6f, enemyHealth = 0.5f, enemyDamage = 1.3f;
    bool shareItems = false; std::string itemsTold; // the host's choice; what was said about it
    // Raising someone: whom, since when it is not possible again after a blow, and what the key is called.
    int helping = -1; double raiseAgainAt = 0; bool raiseReleased = true, raisePad = false, testRaise = false, testHold = false; double pushUntil = 0; std::string raiseKey; double raiseKeyAt = -1e9; int struckWas = 0; double interruptedAt = -1e9;
    int look = 0; bool lookChanged = false; qdp::TeammateBody preview;
    std::pair<int, std::string> gallery{-1, ""}; qdp::Vec3 galleryAt; float galleryYaw = 0; uint32_t galleryHits = 0; std::array<qdp::TeammateBody, 4> shownThere;
    // The menu
    struct Item { std::string text, value; std::function<void()> enter; std::function<void(int)> turn; bool preview = false; };
    enum class Page { Closed, Main, Friends } page = Page::Closed;
    int chosen = 0;
    bool inputTaken = false;
    std::vector<qdp::Steam::Friend> friends;
    qdp::SaveChoice saveChoice = qdp::SaveChoice::Continue;
    bool saveChosen = false;
    // Joining or hosting
    std::optional<qdp::Invitation> invitation; // a friend's, to be used instead of the settings
    std::string key;                           // the host's own
    int waiting = None;                        // starts once the other save has loaded
    double waitingSince = 0, nextSteam = 0, closeSteamAt = 0;
    RC::Unreal::FWeakObjectPtr oldPawn, lastPawn;
    double pawnSince = 0;
    std::string inviteWaiting;
    std::optional<qdp::Scene::Kind> scene; double sceneAt = 0; // a teammate's, to be shown here
    size_t testKeys = 0; double nextTestKey = 0;
    bool testWoken = false; double describedAt = 0;
    uint32_t woken = 0;
    double wokenAt = -1e9;
    uint32_t endedFight = 0; double endedAt = -1e9; // joined: the last fight ended because the host does not have its boss
    double nextAnims = 0, bossToldAt = -1e9, testRestAt = 0, testLeaveAt = 0, nextHazard = 0;
    qdp::Mortality mortality;
    qdp::Hud hud;
    qdp::Marks marks;
    std::wstring pingKey, pingPad;
    bool pingAsked = false; // for tests
    bool wasDown = false, introSkipped = false;
    double diedAt = 0;
    float lastAttack = -1;
#ifdef QDP_DEV
    // For pictures. film <enemy> <behind> <aside> <above>: this player is a camera behind the others, looking past them at that enemy.
    // fight <enemy> <how near> <degrees>: go around it, look at it, swing.
    struct Staged { std::string film, fight; int of = 0; float back = 0, aside = 0, up = 0, near_ = 0, turn = 0; double nextSwing = 0, nextHide = 0; } staged;
    bool stage(const std::string& what) {
        char word[64] = "";
        if (what == "rest") { rules.restAsked = true; return true; } // as at a checkpoint
        staged.of = 0; // or behind this one of them
        if (std::sscanf(what.c_str(), "film %63s %f %f %f %d", word, &staged.back, &staged.aside, &staged.up, &staged.of) >= 4) { staged.film = word; staged.fight.clear(); return true; }
        if (std::sscanf(what.c_str(), "fight %63s %f %f", word, &staged.near_, &staged.turn) == 3) { staged.fight = word; staged.film.clear(); return true; }
        return false;
    }
    void playStaged(const qdp::LocalPlayer& me, double now) {
        qdp::Vec3 foe;
        if (!staged.fight.empty() && qdp::tryFind(staged.fight, me.pos, foe)) {
            const float a = (staged.turn + (staged.near_ < 0 ? 0 : 25) * static_cast<float>(std::sin(now * 0.9 + staged.turn))) / 57.29578f;
            const qdp::Vec3 to = foe + qdp::Vec3{std::cos(a), std::sin(a), 0} * std::abs(staged.near_); // below 0: stand still there
            const float dx = to.x - me.pos.x, dy = to.y - me.pos.y, far_ = std::sqrt(dx * dx + dy * dy);
            if (far_ > 50) game.walk(now, {dx / far_, dy / far_, 0});
            game.look(now, foe + qdp::Vec3{0, 0, 60});
            if (now >= staged.nextSwing) { staged.nextSwing = now + 1.5; ++attacks; if (staged.near_ > 0) enemies.hurtNearest(me.pos, 12); }
        }
        if (staged.film.empty()) return;
        qdp::Vec3 middle; int n = 0;
        for (auto& t : team) if (qdp::Interpolator::Sample s; now - t.heard < 2 && t.level == me.level && (!staged.of || &t == &team[static_cast<size_t>(staged.of - 1)]) && t.motion.sample(t.clock.show(now), s)) { middle = middle + s.pos; ++n; }
        if (!n) return;
        middle = middle * (1.f / n);
        if (!qdp::tryFind(staged.film, middle, foe)) foe = middle + qdp::Vec3{300, 0, 0};
        qdp::Vec3 way = foe - middle; way.z = 0; way = way * (1 / std::max(way.length(), 1.f));
        const qdp::Vec3 at = middle - way * staged.back + qdp::Vec3{-way.y, way.x, 0} * staged.aside + qdp::Vec3{0, 0, staged.up};
        if (now >= staged.nextHide) { staged.nextHide = now + 1; qdp::tryHide(static_cast<RC::Unreal::AActor*>(game.pawn(now))); }
        game.moveTo(now, at);
        game.look(now, staged.of ? middle + way * 700.f + qdp::Vec3{0, 0, 60} : middle * 0.45f + foe * 0.55f + qdp::Vec3{0, 0, 40});
        hud.mates.clear(); hud.small.clear();
    }
    bool filming() const { return !staged.film.empty(); }
#else
    bool stage(const std::string&) { return false; }
    static constexpr bool filming() { return false; }
#endif
    uint32_t attacks = 0; double swungAt = -1e9;
    std::string notice;
    double noticeUntil = 0;
    double lastHurt = -1e9; // when this player last lost health
    int goingTo = -1;       // the teammate this player is on the way to, while the part of the map around them loads
    qdp::Vec3 goingFrom;
    double goingSince = 0;
    uint32_t areaFrom = 0; bool goingBack = false; // the teammate was gone: the part of the map this player came from again
    float localLoss = 0, lastHealth = -1, shownHealth = -1; // health lost to anything but what the host passed on
    static constexpr float kRaiseReach = 250;
    double nextChoice = 0;
    double nextState = 0, nextReport = 0, nextEnemies = 0;
    bool everyEnemy = false;
    float hurtSent = 0, hurtTaken = 0;
    struct Blow { qdp::Hurt hurt; double heard; };
    std::vector<Blow> blows; // joined: the host's enemies' hits, each waiting for its moment on this screen
    int dodged = 0, blocked = 0, tooLate = 0;
    qdp::Invitation lastJoin; double reconnectUntil = 0, nextReconnect = 0, joinedAt = 0, silentSince = 0; bool goToTeam = false;
    qdp::Session::Traffic lossWas; double nextLoss = 0; float lossNow = 0; bool showPing = true;
    double stallAt = 0, cutAt = 0;
    double spent = 0, longest = 0, longestFrame = 0, lastTick = 0, countedFrom = 0;
    int frames = 0;
    double nextRecord = 0;
    double nextSwing = 0;
    int testHits = 0;
    double nextTestHit = 0;
    int hostEnemies = 0, killsShown = 0;
    uint32_t testKilled = 0;
    std::string autoStart;
    double soloSkipAt = 0;
    double testStepAt = 0, describeAt = 0, dissectAt = 0;
    bool broken = false;

    static double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

public:
    QDParty() {
        ModName = STR("QDParty");
        ModVersion = STR("0.20.0");
        ModDescription = STR("Co-op for Queen's Domain");
        const Input::Handler::ModifierKeyArray ctrl{Input::ModifierKey::CONTROL};
        register_keydown_event(Input::Key::F5, ctrl, [this] { command = Host; });
        register_keydown_event(Input::Key::F6, ctrl, [this] { command = Join; });
        register_keydown_event(Input::Key::F7, ctrl, [this] { command = Leave; });
        register_keydown_event(Input::Key::F8, ctrl, [this] { command = Regroup; });
        session.random = qdp::secureRandom;
        enemies.onSavable = [this](RC::Unreal::UObject* o, uint32_t id) { world.found(o, id); };
        session.onJoin = [this](int p, const std::string& n) {
            log(n + " is player " + std::to_string(p + 1));
            enemies.stagesAgain();
            beams.again();
            if (shown == qdp::Session::State::Hosting) for (const auto& c : world.history()) session.send(c.encode(), true, p);
        };
        session.onLeave = [this](int p) { log("player " + std::to_string(p + 1) + " left"); forget(p); marks.left(p); world.left(p); };
        world.onShared = [this](const qdp::WorldChange& c, const std::string& item) {
            const bool known = c.by != qdp::kNobody && c.by != session.self();
            const auto who = known ? nameOf(c.by) : std::string("Your team");
            say(item.empty() ? who + " opened a chest" : who + " found: " + item, known ? c.by : -1);
        };
        shots.onOther = [this](RC::Unreal::UObject* o) { throws.began(o); };
        shots.onEnemy = [this](RC::Unreal::UObject* e) { enemies.began(e); };
        rules.followsHost = [this](RC::Unreal::UObject* e) { return enemies.idOf(e) != 0; };
        rules.onWake = [this](RC::Unreal::UObject* spawner, qdp::Wake::Kind kind) {
            const auto me = game.localPlayer(seconds());
            if (!me) return;
            const uint32_t id = qdp::hashOf(spawner);
            if (seconds() - wokenAt < 1 && id == woken) return;
            woken = id; wokenAt = seconds();
            if (Settings::testing()) log("test: this player began " + std::to_string(static_cast<int>(kind)) + " at " + enemies.describe(id));
            const auto w = qdp::Wake{me->level, id, kind}.encode();
            if (shown == qdp::Session::State::Hosting) session.send(w, true);
            else session.send(w, true, 0);
        };
        rules.absent = [this](RC::Unreal::UObject* s) { return enemies.absent(s); };
        enemies.onGone = [this](RC::Unreal::UObject* s, bool awake) { // its fight had begun: the arena opens and falls silent
            const bool begun = awake || (woken == qdp::hashOf(s) && seconds() - wokenAt < 15);
            if (Settings::testing()) log(std::string("test: a boss the host does not have is hidden") + (begun ? ", and its fight ended: " : ": ") + enemies.describe(qdp::hashOf(s)));
            // The game puts the boss back afterwards, and that one is hidden as well: once is enough.
            if (!begun || (endedFight == qdp::hashOf(s) && seconds() - endedAt < 30)) return;
            endedFight = qdp::hashOf(s); endedAt = seconds();
            rules.passingOn = true;
            qdp::endFight(s);
            rules.passingOn = false;
        };
        mortality.onDeath = [this] { log(saves.keep(game, seconds()) ? "your progress was saved before you died" : "your progress could NOT be saved before you died"); };
        mortality.onLife = [this] { world.again(); };
        rules.arenaFollows = [this](RC::Unreal::UObject* s) { return enemies.follows(s); };
        enemies.onArena = [this](RC::Unreal::UObject* s) { // the fight begins in every game at the same time
            if (const auto me = game.localPlayer(seconds())) session.send(qdp::Wake{me->level, qdp::hashOf(s), qdp::Wake::Arena}.encode(), true);
            if (Settings::testing()) log("test: somebody is in the arena of " + enemies.describe(qdp::hashOf(s)));
        };
        rules.onScene = [this](qdp::Scene::Kind kind) {
            const auto me = game.localPlayer(seconds());
            if (me) session.send(qdp::Scene{me->level, kind}.encode(), true);
        };
        rules.onEffects = [this](RC::Unreal::UObject* body, const std::vector<qdp::Effect>& e, RC::Unreal::UObject* by) { targeting.affect(body, e, by); };
        rules.onAction = [this](RC::Unreal::UObject* a) { beams.acting(a); };
        rules.onStrike = [this](RC::Unreal::UObject* body, RC::Unreal::UObject* by, float amount, uint8_t flags, qdp::Vec3 from) { targeting.strike(body, by, amount, flags, from); };
        rules.stillFought = [this](qdp::Vec3 boss) {
            const double now = seconds();
            for (auto& t : team) if (qdp::Interpolator::Sample s; now - t.heard < 5 && !t.down && t.health > 0 && t.motion.sample(t.clock.show(now), s) && (s.pos - boss).length() < 6000) return true;
            return false;
        };
        targeting.onHurt = [this](int p, const qdp::Hurt& h) {
            hurtSent += h.amount;
            if (Settings::testing() && !h.effects.empty()) log("test: sent " + effectNames(h.effects) + " to player " + std::to_string(p + 1));
            session.send(h.encode(), true, p);
        };
        enemies.onHit = [this](const qdp::EnemyHit& h) {
            session.send(h.encode(), true, 0);
            if (Settings::testing()) log("test: hit " + enemies.describe(h.id) + " for " + std::to_string(int(h.amount)));
        };
        steam.onInvitation = [this](const std::string& c) { inviteWaiting = c; };
        session.onMessage = [this](int from, std::span<const uint8_t> d) { receive(from, d); };
    }

    auto on_unreal_init() -> void override {
        if (GetModuleHandleW(L"QDCoop.dll")) { log("QDCoop is running too. The two can not be used together: QDParty stays off."); return; }
        Hook::FCallbackOptions o;
        o.OwnerModName = STR("QDParty");
        o.HookName = STR("Tick");
        Hook::RegisterEngineTickPostCallback([this](auto&, UEngine*, float, bool) { tick(); }, o);
        autoStart = Settings::load().autoStart;
        log("ready (game " + qdp::Game::build() + "). Ctrl+F5 host, Ctrl+F6 join, Ctrl+F7 leave, Ctrl+F8 go to a teammate, F9 menu.");
        if (const std::wstring c = GetCommandLineW(); c.find(L"QDPARTY-") != std::wstring::npos) inviteWaiting = std::string(c.begin(), c.end()); // started by Steam for an invitation
    }

private:
    static std::string effectNames(const std::vector<qdp::Effect>& v) {
        static const char* const names[] = {"poison", "heavy", "sticky", "weaken", "disease", "knockdown", "fire", "magic poison", "gem curse", "binding", "wound"};
        std::string s;
        for (const auto& e : v) s += (s.empty() ? "" : ", ") + std::string(names[e.kind]) + (e.amount > 0 ? " " + std::to_string(int(e.amount)) : "");
        return s;
    }

    std::string nameOf(int player) const {
        const auto n = session.players().find(player);
        return n != session.players().end() && !n->second.empty() && n->second != "Player" ? n->second : "Player " + std::to_string(player + 1);
    }
    void say(const std::string& s, int player) { hud.feed.add(s, player); if (Settings::testing()) log("test: message: " + s); }

    // Points out what the player is looking at.
    void ping(const qdp::LocalPlayer& me, double now) {
        const auto a = game.aim(now);
        if (!a) return;
        qdp::Ping p; p.level = me.level;
        if (const auto e = enemies.aimedAt(*a)) { p.kind = qdp::Ping::Enemy; p.id = e->first; p.pos = e->second; }
        else if (const auto t = world.aimedAt(*a)) { p.kind = t->chest ? qdp::Ping::Chest : qdp::Ping::Item; p.id = t->id; p.pos = t->pos; }
        else if (a->reach < 20'000) p.pos = a->from + a->way * a->reach;
        else return; // the sky
        if (!marks.put(session.self(), p, now)) return;
        session.send(p.encode(), true);
        game.sound(now, kPingSound);
        if (Settings::testing()) log("test: pinged " + std::to_string(p.kind) + " " + std::to_string(p.id) + std::format(" at {:.0f} {:.0f} {:.0f} from {:.0f} m", p.pos.x, p.pos.y, p.pos.z, (p.pos - me.pos).length() / 100));
    }
    static constexpr auto kPingSound = STR("/Game/Audio/AudioSource/Special_MenuSelect.Special_MenuSelect");
    void showMarks(const std::optional<qdp::LocalPlayer>& me, double now) {
        hud.feed.update(now);
        marks.tidy(now);
        hud.marks.clear();
        if (!me) return;
        if (page == Page::Closed && (pingAsked || (!pingKey.empty() && game.pressed(now, pingKey.c_str())) || (!pingPad.empty() && game.pressed(now, pingPad.c_str())))) ping(*me, now);
        pingAsked = false;
        std::erase_if(marks.all, [&](qdp::Marks::Mark& m) { // an enemy's goes with it, and ends when it dies
            if (m.what.level != me->level) return false;
            qdp::Vec3 at = m.what.pos + qdp::Vec3{0, 0, m.what.kind == qdp::Ping::Spot ? 20.f : 70.f};
            if (m.what.kind == qdp::Ping::Enemy) { if (const auto e = enemies.above(m.what.id)) { at = *e; m.what.pos = at - qdp::Vec3{0, 0, 130}; m.seen = true; } else if (m.seen) return true; else at.z += 60; }
            hud.marks.push_back({(m.player == session.self() ? std::string{} : nameOf(m.player) + "  ") + std::to_string(int((at - me->pos).length() / 100)) + " m", at, m.player});
            return false;
        });
    }

    // What is needed to come back after a crash: the invitation used, or the key hosted with. Only in this file.
    static std::filesystem::path lastFile() { return Settings::file().replace_extension(".last"); }
    static long long today() { return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }
    static void remember(const std::string& what, const std::string& value) { std::ofstream(lastFile(), std::ios::trunc) << what << "\n" << today() << "\n" << value << "\n"; }
    static std::string remembered(const std::string& what) {
        std::ifstream in(lastFile()); std::string w, at, value;
        if (!std::getline(in, w) || !std::getline(in, at) || !std::getline(in, value) || w != what) return {};
        const long long age = today() - std::atoll(at.c_str());
        return age >= 0 && age < 12 * 3600 ? value : std::string{};
    }
    static void forgetLast() { std::error_code e; std::filesystem::remove(lastFile(), e); }

    // After the connection broke: back to the same host, for some minutes.
    void reconnect(double now) {
        if (reconnectUntil <= 0) return;
        if (shown == qdp::Session::State::Joined) { reconnectUntil = 0; return; }
        if (shown != qdp::Session::State::Failed) return;
        if (now > reconnectUntil) { reconnectUntil = 0; return tell("The host could not be reached any more. F9 to rejoin"); }
        if (now < nextReconnect || !game.pawn(now) || waiting != None) return;
        nextReconnect = now + 2;
        connect(lastJoin, now);
    }

    void forget(int p) { throws.forget(p); auto& t = team[static_cast<size_t>(p)]; t.body.remove(); t.motion.clear(); t.clock.reset(); t.heard = -1e9; t.sent = 0; enemies.counted[static_cast<size_t>(p)] = 0; }

    void tick() {
        if (broken) return;
        const double began = seconds();
        struct Timed { QDParty& m; double t; ~Timed() { const double d = seconds() - t; m.spent += d; m.longest = std::max(m.longest, d); ++m.frames; if (m.lastTick > 0) m.longestFrame = std::max(m.longestFrame, t - m.lastTick); m.lastTick = t; } } timed{*this, began};
        try { step(began); }
        catch (const std::exception& e) { broken = true; log(std::string("stopped after an error: ") + e.what()); }
    }

    void step(double now) {
        if (!autoStart.empty() && game.localPlayer(now)) {
            if (game.levelName(now) == "title_screen") {
                static bool opened = false;
                if (!opened) { opened = true; dissect(now, "title"); if (const auto level = Settings::load().testLevel; !level.empty()) game.openLevel(now, level); }
            } else {
                command = autoStart == "host" ? Host : autoStart == "join" ? Join : None;
                if (autoStart == "none") soloSkipAt = now + 5; // a new save starts with a scene
                autoStart.clear();
            }
        }
        if (testLeaveAt > 0 && now > testLeaveAt) {
            const bool away = shown == qdp::Session::State::Idle;
            log(away ? "test: coming back" : "test: leaving");
            command = away ? Join : Leave;
            testLeaveAt = away ? -1 : now + 5;
        }
        if (soloSkipAt > 0 && now > soloSkipAt) { soloSkipAt = 0; game.skipIntro(now); }
        if (Settings::testing() && dissectAt >= 0 && GetEnvironmentVariableW(L"QDPARTY_DISSECT", nullptr, 0) > 0) {
            if (dissectAt == 0) dissectAt = now + 30;
            else if (now > dissectAt) { dissectAt = -1; dissect(now, "level"); }
        }
        outside(now);
        {   // A level that is still loading its parts must not be left again at once: the engine can crash on that.
            auto* p = game.pawn(now);
            if (p != lastPawn.Get()) { lastPawn = p; pawnSince = now; }
        }
        if (const int c = command; c != None) {
            if (c == Leave || c == Regroup || now - pawnSince > 8 || !game.pawn(now)) { command = None; run(c, now); }
            else if (now >= noticeUntil) tell("One moment...");
        }
        if (static const auto t = Settings::load(); Settings::testing() && t.testCut > 0 && (cutAt > 0 || shown == qdp::Session::State::Joined)) {
            if (cutAt == 0) cutAt = now + t.testCut;
            const bool cut = now > cutAt && now < cutAt + t.testCutFor;
            if (cut != connection.cut) log(cut ? "test: connection cut" : "test: connection back");
            connection.cut = cut;
            if (now > cutAt + t.testCutFor) cutAt = now + t.testCut;
        }
        proceed(now);
        reconnect(now);
        menu(now);
        if (shown == qdp::Session::State::Joining) if (const auto me = game.localPlayer(now)) enemies.scan(me->level); // it forgets what it heard when the level is a new one
        session.update(now);
        connection.flush();
        using S = qdp::Session::State;
        if (session.state() != shown) {
            shown = session.state();
            silentSince = now;
            if (shown == S::Joined) { tell(reconnectUntil > 0 ? "You are back with the host" : "You joined the host"); reconnectUntil = 0; joinedAt = now; remember("join", lastJoin.text()); }
            if (shown == S::Failed && session.lost()) reconnectUntil = now + 180;
            if (shown == S::Failed) { if (reconnectUntil <= 0 || session.lost()) tell(session.lost() ? "Connection lost. Reconnecting..." : session.error()); else { notice = "Reconnecting..."; noticeUntil = now + 5; } }
            if (shown == S::Failed || shown == S::Idle) {
                for (int i = 0; i < qdp::kMaxPlayers; ++i) forget(i);
                enemies.release();
                targeting.stop();
                shots.stop();
                throws.stop();
                hazards.stop();
                beams.stop();
                rules.stop();
                blows.clear();
                world.stop();
                mortality.stop();
                hud.clear();
                marks.all.clear();
            } else if (shown == S::Hosting || shown == S::Joined) { shots.start(shown == S::Hosting); throws.start(); beams.start(); hazards.start(shown == S::Hosting); rules.start(shown == S::Hosting); { const auto s = Settings::load(); bossHealth = s.bossHealth; enemyHealth = s.enemyHealth; enemyDamage = s.enemyDamage; world.shareItems = shareItems = shown == S::Hosting && s.shareItems; itemsTold.clear(); helping = -1; showPing = s.showPing; pingKey = wide(s.pingKey); pingPad = wide(s.pingPad); } mortality.start(); world.start(); }
            if (const double d = Settings::testing() ? Settings::load().testDownTime : 0; d > 0) mortality.rule.firstTime = mortality.rule.leastTime = d;
        }
        if (shown != S::Hosting && shown != S::Joined) { hud.small = now < noticeUntil ? notice : std::string{}; if (goingTo >= 0 && game.pawn(now)) goOn(now); return; }
        const auto me = game.localPlayer(now);
        if (me) enemies.scan(me->level);
        party(me, now);
#ifdef QDP_DEV
        if (me) playStaged(*me, now);
#endif
        if (goToTeam && me && shown == S::Joined && now - joinedAt > 3 && goingTo < 0) { // rejoined: beside the others again
            if (now - joinedAt > 20) goToTeam = false;
            for (auto& t : team) if (now - t.heard < 1 && t.level == me->level && !t.down && t.health > 0) { goToTeam = false; lastHurt = -1e9; regroup(now); break; }
        }
        showMarks(me, now);
        const int players = 1 + static_cast<int>(std::count_if(team.begin(), team.end(), [&](const Teammate& t) { return me && t.level == me->level && now - t.heard < 5; }));
        rules.together = players > 1;
        rules.update(game, now);
        rules.someAbsent = enemies.hiddenNow > 0;
        if (players > 1) game.keepRunning(now);
        if (shown == S::Hosting) {
            enemies.toughness = qdp::bossToughness(players, bossHealth);
            enemies.sturdy = qdp::bossToughness(players, enemyHealth);
            enemies.fierce = qdp::fierceness(players, enemyDamage);
            enemies.sharing = shareItems;
        }
        rules.toughness = enemies.toughness; rules.sturdy = enemies.sturdy; rules.fierce = enemies.fierce;
        world.shareItems = enemies.sharing;
        if (me && players > 1 && (shown == S::Hosting || (now - joinedAt > 6 && enemies.stats.fromHost)) && now >= noticeUntil) { // once, and again when the host changes it
            const std::string is = enemies.sharing ? "Items are shared: what one of you finds, everyone gets. What enemies drop stays your own" : "Items, chests and skills are your own. Doors and shortcuts open for everyone";
            if (is != itemsTold) { itemsTold = is; notice = is; noticeUntil = now + 8; }
        }
        if (me) enemies.showBars(now, me->pos, game.pawn(now));
        rules.bringSome(enemies);
        if (rules.restAsked && me) {
            rules.restAsked = false;
            if (shown == S::Hosting) rest(session.self(), me->level, me->pos, now);
            else session.send(qdp::Rest{qdp::Rest::Ask, me->level, static_cast<uint8_t>(session.self()), me->pos}.encode(), true, 0);
        }
        if (me) if (const auto boss = enemies.bossFight(me->level)) {
            if (now - bossToldAt > 20 && qdp::Vec3{boss->x - me->pos.x, boss->y - me->pos.y, 0}.length() > 5000 && now >= noticeUntil) { notice = "A teammate is fighting a boss: Ctrl+F8 to join them"; noticeUntil = now + 8; }
            bossToldAt = now;
        }
        if (me) {
            for (const auto& c : world.changes(me->level, session.self())) { session.send(c.encode(), true); marks.taken(c.id); if (Settings::testing()) log("test: world change sent: " + world.look(c.id)); }
            const int before = world.applied;
            world.apply(me->level);
            goOn(now);
            if (Settings::testing()) qdp::tryGoOn(static_cast<RC::Unreal::AActor*>(game.pawn(now)));
            if (Settings::testing() && world.applied != before) log("test: world change applied: " + world.look(world.last));
        }
        if (me && me->lastAttack != lastAttack) { if (lastAttack >= 0 && now - swungAt > 0.3) { ++attacks; swungAt = now; } lastAttack = me->lastAttack; }
        if (me) { // what this player throws, and what the others do
            throws.trace = Settings::testing();
            const auto r = throws.report(now, me->level, me->pos);
            for (const auto& s : r.began) {
                session.send(s.encode(), true);
                if (now - swungAt > 0.3) { ++attacks; swungAt = now; } // teammates see the arm move too
                if (Settings::testing()) log(std::format("test: threw {} {} at {:.0f} {:.0f} {:.0f}, {:.0f} cm/s", s.id, s.cls, s.pos.x, s.pos.y, s.pos.z, s.vel.length()));
            }
            for (const auto& s : r.states) session.send(s.encode(), false);
            for (const auto& s : r.ended) { session.send(s.encode(), true); if (Settings::testing()) log(std::format("test: threw {} ended {} at {:.0f} {:.0f} {:.0f}", s.id, static_cast<int>(s.how), s.pos.x, s.pos.y, s.pos.z)); }
            std::array<double, qdp::kMaxPlayers> at{};
            for (size_t i = 0; i < team.size(); ++i) at[i] = team[i].clock.show(now);
            throws.follow(static_cast<RC::Unreal::AActor*>(game.pawn(now)), now, me->level, at);
        }
        if (me && qdp::due(nextState, now, 1.0 / 30)) {
            qdp::PlayerState s; s.sent = now; s.level = me->level; s.pos = me->pos; s.vel = me->vel; s.yaw = me->yaw; s.health = mortality.rule.down() ? 0 : me->health; s.maxHealth = me->maxHealth; s.down = mortality.rule.down(); s.raise = mortality.rule.progress(); s.helping = helping >= 0 ? static_cast<uint8_t>(helping) : qdp::kNobody; s.falling = me->falling; s.attacks = attacks; s.watching = me->watching || filming(); s.area = game.area(now); s.look = static_cast<uint8_t>(look); s.ping = static_cast<uint16_t>(shown == S::Joined ? std::clamp(session.ping(0) * 1000, 0.0, 9999.0) : 0.0);
            session.send(s.encode(), false);
        }
        if (me && shown == S::Hosting && qdp::due(nextEnemies, now, 1.0 / 30)) { // those that move near a player; every second time all of them
            everyEnemy = !everyEnemy;
            around = {me->pos};
            auto& players = around;
            for (auto& t : team) { qdp::Interpolator::Sample s; if (t.level == me->level && now - t.heard < 5 && t.motion.sample(t.clock.show(now), s)) players.push_back(s.pos); }
            if (const auto dead = enemies.deaths(me->level); !dead.enemies.empty()) session.send(dead.encode(), true);
            if (everyEnemy) hostEnemies = 0;
            for (const auto& b : enemies.missing(now, me->level, me->pos)) session.send(b.encode(), false);
            for (const auto& b : enemies.report(now, me->level, players, everyEnemy)) { if (everyEnemy) hostEnemies += int(b.enemies.size()); session.send(b.encode(), false); }
        }
        if (me && shown == S::Hosting) {
            for (const auto& s : enemies.summons(now, me->level)) session.send(s.encode(), true);
            const auto r = hazards.report(now, me->level, enemies);
            for (const auto& s : r.began) { session.send(s.encode(), true); if (Settings::testing()) log("test: hazard " + s.cls + " with " + std::to_string(s.props.size()) + " settings"); }
            for (const auto& s : r.states) session.send(s.encode(), false);
            for (const auto& s : r.ended) session.send(s.encode(), true);
            const double t0 = seconds();
            const auto b = beams.report(now, around, enemies);
            beamTime += seconds() - t0;
            for (const auto& s : b.began) { session.send(s.encode(), true); if (Settings::testing()) log("test: beam " + std::to_string(s.id) + " " + s.part + " " + s.asset + " of " + enemies.describe(s.enemy)); }
            for (const auto& s : b.states) session.send(s.encode(), false);
            for (const auto& s : b.ended) session.send(s.encode(), true);
            for (const auto& s : std::exchange(beams.let, {})) { session.send(s.encode(), true); if (Settings::testing()) log("test: let off " + s.asset + (s.attached ? " on " : " by ") + enemies.describe(s.enemy)); }
        }
        if (me && shown == S::Hosting && qdp::due(nextAnims, now, 1.0 / 30)) for (const auto& a : enemies.animations(now)) {
            session.send(a.encode(), true);
            if (Settings::testing()) { static std::ofstream anims(Settings::file().replace_extension(".anims.txt"), std::ios::trunc); anims << a.id << " " << a.position << " " << a.montage << "\n"; }
        }
        if (me && shown == S::Hosting) {
            shots.trace = Settings::testing();
            const auto r = shots.report(now, me->level, enemies);
            for (const auto& s : r.began) { session.send(s.encode(), true); if (Settings::testing()) log("test: shot " + s.cls); }
            for (const auto& s : r.states) session.send(s.encode(), false);
            for (const auto& s : r.ended) session.send(s.encode(), true);
        }
        if (me && shown == S::Hosting) {
            std::array<qdp::Targeting::Player, qdp::kMaxPlayers> players;
            players[0] = {true, me->pos, me->yaw, mortality.rule.down() || me->watching ? 0 : me->health}; // nobody fights who watches a scene
            for (size_t i = 1; i < players.size(); ++i) {
                qdp::Interpolator::Sample s;
                auto& t = team[i];
                if (t.level == me->level && now - t.heard < 5 && t.motion.sample(t.clock.show(now), s)) players[i] = {true, s.pos, s.yaw, t.watching || now - t.heard > 1 ? 0 : t.health}; // nor someone whose connection hangs: they could do nothing about it
            }
            std::vector<qdp::Vec3> near_{me->pos};
            for (size_t i = 1; i < players.size(); ++i) if (players[i].present) near_.push_back(players[i].pos);
            rules.passingOn = true;
            enemies.begin(now, near_, game.pawn(now), false);
            enemies.arenas(now, near_, false);
            rules.passingOn = false;
            const bool choose = now >= nextChoice;
            if (choose) nextChoice = now + 0.25;
            if (!Settings::testing() || !Settings::load().testNoTargets) targeting.update(game, now, players, enemies, choose);
        }
        if (me && shown == S::Hosting) for (const auto& s : enemies.stages()) { session.send(s.encode(), true); if (Settings::testing()) log("test: stage " + std::to_string(s.state) + "." + std::to_string(s.part) + (s.special ? " special " : " ") + enemies.describe(s.id)); }
        if (me && scene && !me->watching && !mortality.rule.down()) {
            const auto kind = *scene;
            scene.reset();
            if (now - sceneAt < 60) log(std::string("a teammate began a scene: ") + (rules.show(kind) ? "shown here too" : "not possible here"));
        }
        if (me && shown == S::Joined) {
            rules.passingOn = true;
            enemies.begin(now, {me->pos}, game.pawn(now), true);
            enemies.arenas(now, {me->pos}, true);
            rules.passingOn = false;
            enemies.self = session.self();
            enemies.follow(now, me->level, me->pos);
            landBlows(me->pos, now);
            hazards.follow(game, now, enemies.showing(), me->level, enemies);
            beams.follow(enemies.showing(), game.pawn(now), enemies);
            shots.trace = Settings::testing();
            shots.follow(game, now, enemies.showing(), me->level, enemies);
            if (enemies.kills != killsShown) { killsShown = enemies.kills; log("an enemy died in the host's game: " + enemies.describe(enemies.lastKill)); }
        }
        if (me && Settings::testing() && testStepAt == -2 && describeAt == 0) {
            static const auto s = Settings::load();
            if (s.testWalk) { // in circles, with a swing now and then
                game.walk(now, {static_cast<float>(std::cos(now * 0.8)), static_cast<float>(std::sin(now * 0.8)), 0});
                if (now >= nextSwing) { nextSwing = now + 3; ++attacks; }
            }
            qdp::Interpolator::Sample at;
            for (auto& t : team) if (s.testWatch && now - t.heard < 2 && t.motion.sample(t.clock.show(now), at)) game.look(now, at.pos);
            static std::ofstream players(Settings::file().replace_extension(".players.csv"), std::ios::trunc);
            for (size_t i = 0; i < team.size(); ++i) if (auto& t = team[i]; now - t.heard < 2 && t.motion.sample(t.clock.show(now), at)) players << std::format("{:.4f},{},{:.1f},{:.1f},{:.1f}\n", t.clock.show(now), i + 1, at.pos.x, at.pos.y, at.pos.z);
            players << std::format("{:.4f},{},{:.1f},{:.1f},{:.1f}\n", now, session.self() + 1, me->pos.x, me->pos.y, me->pos.z);
            players.flush();
        }
        if (Settings::testing() && me && testStepAt == -2 && describeAt == 0) {
            static const auto t0 = Settings::load();
            if (shown == S::Hosting && !t0.testHazard.empty() && now >= nextHazard) { // beside each teammate, as a boss would
                nextHazard = now + 4;
                qdp::Interpolator::Sample at;
                for (auto& t : team) if (now - t.heard < 2 && t.motion.sample(t.clock.show(now), at)) if (auto* by = enemies.nearestTo(at.pos)) {
                    static size_t turn = 0; std::vector<std::string> kinds; std::stringstream in(t0.testHazard); for (std::string k; std::getline(in, k, ',');) kinds.push_back(k);
                    log("test: " + hazards.test(game, now, by, kinds[turn++ % kinds.size()], at.pos - qdp::Vec3{0, 0, 80}));
                }
            }
            if (t0.testWake && !testWoken && now - describedAt > 4) { testWoken = true; log("test: walked into the reach of " + enemies.wakeNearest(me->pos)); }
            { // TestTrials=8 summon,14 lose: seconds after the start, and what
                static std::vector<std::pair<double, std::string>> trials = [] { std::vector<std::pair<double, std::string>> v; std::stringstream in(t0.testTrials); for (std::string p; std::getline(in, p, ',');) v.push_back({std::atof(p.c_str()), p.substr(p.find(' ') + 1)}); return v; }();
                if (!trials.empty() && now - describedAt > trials.front().first) { const auto what = trials.front().second; trials.erase(trials.begin()); if (stage(what)) log("test: " + what); else if (what == "ping") pingAsked = true; else if (what == "hold" || what == "let go") { testHold = what == "hold"; log("test: " + what); } else if (what == "fall") log("test: " + mortality.push(game.pawn(now), true)); else if (what == "push") { pushUntil = now + 2; log(std::format("test: pushes begin at {:.0f} {:.0f}, yaw {:.0f}, health {:.0f}, attacks {}", me->pos.x, me->pos.y, me->yaw, me->health, attacks)); } else if (what.starts_with("strike ")) { float lost = 0; rules.landing = true; qdp::Hurt h{static_cast<float>(std::atof(what.c_str() + 7))}; h.flags = qdp::Hurt::Struck; const auto took = game.hurtLocalPlayer(now, h, enemies.nearestTo(me->pos), lost); rules.landing = false; log(std::format("test: struck with {:.0f}: lost {:.1f}, answer {}", h.amount, lost, int(took))); } else if (what == "host again") command = Host; else if (what == "join again") command = Join; else if (what.starts_with("accept ")) inviteWaiting = what.substr(7); else if (what.starts_with("gallery ")) { int first = 0; char w[16]{}; if (std::sscanf(what.c_str(), "gallery %d %15s", &first, w) == 2) { gallery = {first, w}; galleryAt = me->pos; galleryYaw = me->yaw; ++galleryHits; } } else if (what == "visit item") { if (const auto to = world.nearest(me->pos)) game.moveTo(now, *to + qdp::Vec3{120, 60, 90}); } else if (what.starts_with("look player ") || what.starts_with("side player ") || what.starts_with("beside player ")) { auto& t = team[static_cast<size_t>(what.back() - '1') % team.size()]; if (qdp::Interpolator::Sample s; t.motion.sample(t.clock.show(now), s)) { game.moveTo(now, s.pos + (what[0] == 'b' ? qdp::Vec3{-100, -205, 10} : what[0] == 's' ? qdp::Vec3{-150, 330, 20} : qdp::Vec3{-150, -330, 20})); game.look(now, what[0] == 'b' ? s.pos - qdp::Vec3{0, 0, 50} : s.pos); } } else if (what.starts_with("look ")) { const auto to = what == "look enemy" ? enemies.nearest(me->pos) : what == "look item" ? world.nearest(me->pos) : std::nullopt; if (to) game.look(now, *to); log("test: " + what + (to ? "" : ": nothing")); } else if (what.starts_with("tint ")) { for (auto& t : team) t.body.colour(std::stof(what.substr(5))); log("test: " + what); } else if (what == "regroup") { lastHurt = -1e9; regroup(now); } else if (what == "title") { log("test: to the title screen, slot " + std::to_string(saves.slot(game, now))); game.openLevel(now, "title_screen"); } else if (what == "beams") log("test: beams: " + beams.status()); else log("test: " + enemies.trial(what, game.pawn(now), me->pos)); }
            }
            if (pushUntil > 0) {
                const auto did = mortality.push(game.pawn(now), false);
                if (now > pushUntil) { pushUntil = 0; log(std::format("test: pushes end at {:.0f} {:.0f}, yaw {:.0f}, health {:.0f}, attacks {}, refused {} ({})", me->pos.x, me->pos.y, me->yaw, me->health, attacks, mortality.refused, did)); }
            }
            if (t0.testStall > 0) {
                if (stallAt == 0) stallAt = now + t0.testStall;
                connection.loss = now > stallAt && now < stallAt + 4 ? 1 : t0.testLoss / 100;
            }
            if (t0.testLeave > 0 && testLeaveAt == 0) testLeaveAt = now + t0.testLeave;
            if (const double wait = std::atof(t0.testRest.c_str()); wait > 0) {
                if (testRestAt == 0) testRestAt = now + wait;
                else if (testRestAt > 0 && now > testRestAt) { testRestAt = -1; log("test: resting"); rules.restAsked = true; }
            }
        }
        if (testHits > 0 && me && now >= nextTestHit) {
            nextTestHit = now + 2;
            --testHits;
            enemies.hurtNearest(me->pos, 15);
        }
        if (Settings::testing() && describeAt == 0 && testStepAt == -2 && now >= nextRecord) {
            nextRecord = now + 1.0 / 30;
            static std::ofstream csv(Settings::file().replace_extension(".csv"), std::ios::trunc);
            if (me) csv << std::format("{:.4f},0,{:.1f},{:.1f},{:.1f}\n", shown == S::Hosting ? now : enemies.showing(), me->pos.x, me->pos.y, me->pos.z);
            static std::ofstream shotsCsv(Settings::file().replace_extension(".shots.csv"), std::ios::trunc);
            shots.record(shotsCsv, shown == S::Hosting ? now : enemies.showing());
            shotsCsv.flush();
            enemies.record(csv, shown == S::Hosting ? now : enemies.showing());
        }
        if (now >= nextReport) {
            nextReport = now + (Settings::testing() ? 5 : 30);
            auto at = [](qdp::Vec3 v) { return std::to_string(int(v.x)) + " " + std::to_string(int(v.y)) + " " + std::to_string(int(v.z)); };
            std::string line = "status: me " + (me ? at(me->pos) + " level " + std::to_string(me->level) : std::string("not in a level"));
            for (int i = 0; i < qdp::kMaxPlayers; ++i) {
                qdp::Interpolator::Sample s;
                auto& t = team[static_cast<size_t>(i)];
                if (now - t.heard < 5 && t.motion.sample(t.clock.show(now), s)) line += "; player " + std::to_string(i + 1) + " " + at(s.pos) + " level " + std::to_string(t.level) + (t.body.shown() ? " shown" : " not shown") + " ping " + std::to_string(int(session.ping(i) * 1000)) + " ms";
            }
            line += connectionNow(now);
            const auto& e = enemies.stats;
            if (shown == S::Hosting) line += "; enemies sent " + std::to_string(hostEnemies) + "; " + targeting.status() + ", animations sent " + std::to_string(enemies.animsSent) + ", damage passed on " + std::to_string(int(hurtSent));
            else line += "; enemies from the host " + std::to_string(e.fromHost) + ", matched " + std::to_string(e.matched) + " (not loaded here " + std::to_string(e.unplaced) + "), off by " + std::to_string(int(e.gap)) + " cm (when first matched " + std::to_string(int(e.firstGap)) + "), animations " + std::to_string(enemies.animsPlayed) + " played " + std::to_string(enemies.animsFailed) + " failed, ghosts " + std::to_string(enemies.ghosts) + ", my health " + std::to_string(me ? int(me->health) : 0) + ", damage taken from the host " + std::to_string(int(hurtTaken));
            line += std::format("; hurt by this game {:.0f}, deaths held back {}, hud drawn {}", localLoss, mortality.held, hud.drawn);
            line += std::format("; shots {}, failed {}, own ones removed {}", shots.count, shots.failed, shots.removed);
            line += std::format("; thrown {}, shown now {}, failed {}, refused {}, slowest {:.0f} ms", throws.count, throws.shown(), throws.failed, throws.refused, throws.longest * 1000);
            line += std::format("; beams {}, failed {}, effects shown {}, made here too {}; hazards {}, failed {}, own ones removed {}; enemies made {}, hidden {}, fights refused {}, brought back {}, own summons removed {}; toughness {:.1f}/{:.1f}, softened {}, damage x{:.2f} ({}), keys refused {}, hits left to players {}, to the host {}, rests held {}, boss resets held {}, rewards {}, lost {}, staggers {}, effects sent {}, added {}, boss ends left to the host {}, fights begun by others {}, items shared {} (had {}, unread {}, not here yet {})", beams.count, beams.failed, beams.burstsShown, beams.burstsOwn, hazards.count, hazards.failed, hazards.removed, enemies.made, enemies.hiddenNow, rules.fightsRefused, enemies.returned, enemies.removed, rules.toughness, rules.sturdy, rules.softened, rules.fierce, rules.fiercer, mortality.refused, rules.hitsLeftToPlayers, rules.hitsLeftToHost, rules.restsHeld, rules.resetsHeld, rules.rewards, rules.rewardsLost, enemies.staggers, rules.effectsSent, rules.effectsAdded, rules.killsHeld, enemies.begunHere, world.items, world.owned, world.unread, world.later());
            if (Settings::testing()) line += std::format("; beams {:.3f} ms a frame", frames ? std::exchange(beamTime, 0) / frames * 1000 : 0);
            line += std::format("; mod {:.2f} ms a frame, longest {:.1f}; {:.0f} frames a second, longest frame {:.0f} ms", frames ? spent / frames * 1000 : 0, longest * 1000, frames / std::max(0.001, now - countedFrom), longestFrame * 1000);
            spent = longest = longestFrame = 0; frames = 0; countedFrom = now;
            log(line);
            if (shown == S::Joined && Settings::testing() && e.farthest > 300) log("test: farthest " + std::to_string(int(e.farthest)) + " cm: " + enemies.describe(e.which));
            if (shown == S::Hosting && Settings::testing()) log("awake:" + targeting.awake());
        }
        if (testStepAt == 0 && std::any_of(team.begin(), team.end(), [](const Teammate& t) { return t.body.shown(); })) {
            testStepAt = now + 5; // once a teammate is here, wait for the level to settle
        } else if (testStepAt > 0 && now > testStepAt) {
            testStepAt = -1;
            if (const float d = Settings::load().testStep; d != 0) { game.skipIntro(now); game.stepForward(now, d); log("test: stepped forward"); testStepAt = -2; describeAt = now + 6; }
        } else if (describeAt > 0 && now > describeAt) {
            describeAt = 0; describedAt = now;
            game.describe(now, Settings::file().replace_extension(".classes.txt"));
            log("test: described");
            if (me && Settings::load().testWorld) { log("test: savable objects:" + world.census()); log("test: changing " + world.test(me->pos)); }
            if (shown == S::Joined) testHits = Settings::load().testHits;
            if (const float h = Settings::load().testHealth; h > 0) game.setHealth(now, h);
            if (me && Settings::load().testVisit) { // stand beside an enemy, far from the host
                const auto kind = Settings::load().testEnemy;
                const auto beside = Settings::load().testBeside;
                if (const auto h = kind.empty() ? std::nullopt : enemies.home(me->pos, kind)) { game.moveTo(now, *h + qdp::Vec3{beside, 0, 120}); log("test: went to an enemy (" + kind + ")"); }
                else if (const auto e = enemies.nearest(me->pos)) { game.moveTo(now, *e + qdp::Vec3{250, 0, 60}); log("test: went to an enemy"); }
            }
            if (shown == S::Hosting && me && Settings::load().testKill) { testKilled = enemies.killNearest(me->pos); log("test: killed " + enemies.describe(testKilled)); }
        }
        for (auto& t : team) {
            qdp::Interpolator::Sample s;
            t.body.player = static_cast<int>(&t - team.data());
            if (me && t.level == me->level && now - t.heard < 5 && t.motion.sample(t.clock.show(now), s)) t.body.show(game, now, s.pos, s.yaw, {s.vel, t.down, t.falling, t.attacks});
            else t.body.remove();
        }
        if (Settings::testing() && gallery.first >= 0 && me) { // for tests: some of the characters side by side
            static double nextHit = 0; if (gallery.second == "attack" && now > nextHit) { nextHit = now + 0.9; ++galleryHits; }
            const float y = galleryYaw * 3.14159265f / 180; const qdp::Vec3 ahead{std::cos(y), std::sin(y), 0}, right{-std::sin(y), std::cos(y), 0};
            for (int i = 0; i < 4; ++i) {
                auto& b = shownThere[static_cast<size_t>(i)]; b.look = gallery.first + i; b.player = i;
                if (b.look >= qdp::kLookCount) { b.remove(); continue; }
                const auto& w = gallery.second;
                b.show(game, now, galleryAt + ahead * 300.f + right * ((i - 1.5f) * 140.f) + qdp::Vec3{0, 0, 75}, galleryYaw + (w == "back" ? 0.f : 180.f), {w == "walk" ? ahead * -450.f : qdp::Vec3{}, w == "die", w == "fall", w == "attack" ? galleryHits : 0u});
            }
        }
    }

    void party(const std::optional<qdp::LocalPlayer>& me, double now) {
        using E = qdp::LastStand::Event;
        hud.mates.clear();
        bool anyone = false, near_ = false;
        int helpers = 0, fallenAt = -1; float fallenFar = kRaiseReach;
        const Teammate* fallen = nullptr;
        std::string fallenName;
        if (now >= nextLoss) {
            nextLoss = now + 4;
            const auto t = session.traffic(); const auto due_ = t.expected - lossWas.expected, came = t.arrived - lossWas.arrived;
            lossNow = due_ > 60 && due_ > came ? static_cast<float>(due_ - came) / due_ : 0; lossWas = t;
        }
        hud.warning.clear();
        if (shown == qdp::Session::State::Joined && now - std::max(team[0].heard, silentSince) > 1.5) hud.warning = "No signal from the host for " + std::to_string(int(now - std::max(team[0].heard, silentSince))) + " s";
        else if (lossNow > 0.08f) hud.warning = "Bad connection: " + std::to_string(int(lossNow * 100)) + " % is lost";
        for (size_t i = 0; i < team.size(); ++i) {
            auto& t = team[i];
            if (now - t.heard > 5) continue;
            qdp::Hud::Mate m;
            m.name = nameOf(static_cast<int>(i)); m.player = static_cast<int>(i);
            m.health = t.health; m.maxHealth = t.maxHealth; m.down = t.down;
            m.silent = now - t.heard > 1;
            if (showPing) m.ping = static_cast<int>(shown == qdp::Session::State::Hosting ? session.ping(static_cast<int>(i)) * 1000 : session.ping(0) * 1000 + t.ping);
            qdp::Interpolator::Sample s;
            m.here = me && t.level == me->level && t.motion.sample(t.clock.show(now), s);
            if (m.here) {
                m.pos = s.pos; m.distance = (s.pos - me->pos).length();
                near_ = m.distance < kRaiseReach;
                if (!t.down && t.health > 0) { anyone = true; helpers += t.helping == session.self() && m.distance < kRaiseReach * 1.6f && now - t.heard < 1; }
                // The nearest one, but whoever is being raised already first.
                if (t.down && near_ && (static_cast<int>(i) == helping || (fallenAt != helping || helping < 0) && m.distance < fallenFar)) { fallen = &t; fallenAt = static_cast<int>(i); fallenFar = m.distance; fallenName = m.name; }
            }
            hud.mates.push_back(std::move(m));
        }
        if (const float wait = Settings::testing() ? Settings::load().testRescue : 0; wait > 0 && me) for (auto& t : team) {
            qdp::Interpolator::Sample s;
            if (!t.down) t.downAt = now;
            else if (now - t.downAt > wait && t.motion.sample(t.clock.show(now), s) && (s.pos - me->pos).length() > kRaiseReach) { game.moveTo(now, s.pos + qdp::Vec3{-180, 0, 30}); log("test: went to raise a teammate"); t.downAt = now; testRaise = true; }
        }
        raise(me, fallenAt, now);
        const auto e = mortality.update(game, now, anyone, helpers);
        if (!wasDown && mortality.rule.down()) log("you are down");
        wasDown = mortality.rule.down();
        if (e == E::Raised) log("you were raised");
        if (e == E::Died) { log("nobody raised you: you died"); diedAt = now; }
        if (Settings::testing() && Settings::load().testRegroup && diedAt > 0 && me) { // for tests
            if (now - diedAt > 24) { diedAt = 0; regroup(now); }
            else if (now - diedAt > 20 && !introSkipped) { introSkipped = true; game.skipIntro(now); }
        }
        hud.message.clear(); hud.small.clear(); hud.progress = -1;
        if (mortality.rule.down()) {
            hud.message = "YOU ARE DOWN";
            hud.small = helpers ? "A teammate is raising you" : "A teammate can raise you: " + std::to_string(int(std::ceil(mortality.rule.timeLeft(now)))) + " s";
            hud.progress = helpers ? mortality.rule.progress() : -1;
        } else if (fallen) {
            const bool cut = now - interruptedAt < 1.5;
            hud.small = helping >= 0 ? "Raising " + fallenName : cut ? "Interrupted!" : "Hold [" + raiseKey + "] to raise " + fallenName;
            hud.progress = helping >= 0 ? fallen->raising : -1;
        }
        else if (now < noticeUntil) hud.small = notice;
        if (me) {
            if (lastHealth > me->health + 0.01f && !mortality.rule.down()) localLoss += lastHealth - me->health;
            if (me->health < shownHealth - 0.01f) lastHurt = now;
            lastHealth = shownHealth = me->health;
        }
    }

    // Holding the key for using things beside someone who is down raises them. It takes a moment in which this player can do nothing
    // else, and a blow ends it: enemies have to be dealt with first.
    void raise(const std::optional<qdp::LocalPlayer>& me, int whom, double now) {
        const bool can = me && whom >= 0 && !mortality.rule.down() && me->health > 0 && !me->watching && page == Page::Closed;
        bool pad = raisePad;
        const bool held = can && (testRaise || testHold || game.holding(now, STR("Interact"), pad));
        if (!can) testRaise = false;
        if (can && (now - raiseKeyAt > 20 || pad != raisePad)) { raisePad = pad; raiseKeyAt = now; raiseKey = game.keyFor(now, STR("Interact"), pad); if (raiseKey.empty()) raiseKey = "E"; }
        if (!held) raiseReleased = true;
        const bool hurt = rules.struck != struckWas && me && me->health < shownHealth - 0.01f; // not by poison: by somebody
        struckWas = rules.struck;
        if (helping >= 0 && hurt) { interruptedAt = now; raiseAgainAt = now + 1; raiseReleased = testRaise || testHold; log("struck while raising a teammate"); helping = -1; }
        else if (!held || !raiseReleased || now < raiseAgainAt || (helping >= 0 && helping != whom)) helping = -1;
        else if (helping < 0) { helping = whom; if (Settings::testing()) log("test: raising player " + std::to_string(whom + 1)); }
        mortality.raiseHere = can;
        mortality.busy = helping >= 0;
    }

    // Host: someone rests. Enemies return for everyone, or, while another player is fighting, for no one.
    void rest(int player, uint32_t level, qdp::Vec3 at, double now) {
        std::string why; // for the log
        bool busy = player != 0 && now - lastHurt < 6;
        if (busy) why = "; the host was just hurt";
        for (int p = 0; p < qdp::kMaxPlayers; ++p) if (p != player && (p == 0 || now - team[static_cast<size_t>(p)].heard < 5)) {
            const auto c = targeting.chase(p);
            busy |= c.fight;
            if (!c.enemy.empty()) why += std::format("; {} is after player {}, {:.0f} m away{}", c.enemy, p + 1, c.distance / 100, c.fight ? "" : ", not a fight");
        }
        if (const auto boss = enemies.bossFight(level)) { // it may be after somebody else just now
            why += "; a boss is awake";
            const auto me = game.localPlayer(now);
            if (player != 0 && me && !mortality.rule.down() && (me->pos - *boss).length() < 6000) busy = true;
            for (int p = 1; p < qdp::kMaxPlayers; ++p) { auto& t = team[static_cast<size_t>(p)]; if (qdp::Interpolator::Sample at; p != player && now - t.heard < 5 && !t.down && t.motion.sample(t.clock.show(now), at) && (at.pos - *boss).length() < 6000) busy = true; }
        }
        qdp::Rest r{busy ? qdp::Rest::Refused : qdp::Rest::Granted, level, static_cast<uint8_t>(player), at};
        log("player " + std::to_string(player + 1) + (busy ? " rests, but a teammate is fighting: the enemies stay" : " rests: the enemies return") + why);
        if (!busy) session.send(r.encode(), true);
        else if (player) session.send(r.encode(), true, player);
        rested(r, now);
    }
    void landBlows(qdp::Vec3 me, double now) {
        std::erase_if(blows, [&](const Blow& b) {
            if (enemies.showing() < b.hurt.sent && now - b.heard < 0.4) return false;
            if (Settings::testing() && Settings::load().testDodge && b.hurt.enemy) if (const auto e = enemies.placeOf(b.hurt.enemy)) { // for tests: out of its reach just in time
                const auto off = me - *e; me = me + off * (400 / std::max(off.length(), 1.f)); game.moveTo(now, me);
            }
            if (enemies.showing() - b.hurt.sent > 1) { ++tooLate; return true; } // from while the connection hung
            if (const auto e = enemies.placeOf(b.hurt.enemy); e && b.hurt.dodged(me, *e)) { ++dodged; return true; }
            float lost = 0;
            rules.landing = true;
            const auto took = mortality.rule.safe(now) ? qdp::Game::Took::Nothing : game.hurtLocalPlayer(now, b.hurt, enemies.synced(b.hurt.enemy), lost);
            rules.landing = false;
            if (took == qdp::Game::Took::Hurt) ++rules.struck;
            if (took == qdp::Game::Took::Nothing) { if (Settings::testing()) log("test: a blow of " + std::to_string(int(b.hurt.amount)) + " did nothing: " + (mortality.rule.safe(now) ? "just raised or down" : "on the ground or in a scene")); return true; }
            hurtTaken += lost; lastHealth -= lost; blocked += took == qdp::Game::Took::Blocked;
            if (Settings::testing()) log(std::format("test: struck for {:.1f}, flags {}, lost {:.1f}{}", b.hurt.amount, b.hurt.flags, lost, took == qdp::Game::Took::Blocked ? ", blocked" : ""));
            if (Settings::testing() && !b.hurt.effects.empty()) log("test: got " + effectNames(b.hurt.effects));
            return true;
        });
    }
    // For the log: what the connection is like.
    std::string connectionNow(double now) {
        const auto t = session.traffic();
        const double secs = std::max(0.1, now - trafficAt);
        const auto lost = t.expected - trafficWas.expected, came = t.arrived - trafficWas.arrived;
        auto s = std::format("; connection: {:.0f} KB/s out, {:.0f} in, {:.1f} % lost", (t.out - trafficWas.out) / 1000.0 / secs, (t.in - trafficWas.in) / 1000.0 / secs, lost > came ? 100.0 * (lost - came) / lost : 0.0);
        if (shown == qdp::Session::State::Joined) s += std::format(", host shown {:.0f} ms late, blows dodged {}, blocked {}, too late {}", enemies.delay() * 1000, dodged, blocked, tooLate);
        trafficWas = t; trafficAt = now;
        return s;
    }
    qdp::Session::Traffic trafficWas;
    double trafficAt = 0;
    void rested(const qdp::Rest& r, double now) {
        const bool mine = r.player == session.self();
        if (r.kind == qdp::Rest::Refused) { if (mine) { notice = "A teammate is fighting: the enemies stay"; noticeUntil = now + 5; } return; }
        const auto me = game.localPlayer(now);
        if (!me || me->level != r.level) return;
        rules.rest(enemies);
        mortality.rule.rested();
        if (mine) return;
        const auto n = session.players().find(r.player);
        notice = (n != session.players().end() && !n->second.empty() ? n->second : std::string("A teammate")) + " rested";
        if ((me->pos - r.pos).length() < 1500 && !mortality.rule.down()) { game.refresh(now); notice += " with you"; }
        else notice += ": the enemies have returned";
        noticeUntil = now + 5;
        log(notice);
    }

    // Waits where they are until the other part of the map is there, so that nobody falls through it.
    void goOn(double now) {
        if (goingTo < 0) return;
        if (pawnSince > goingSince) { goingTo = -1; return; } // died, or loaded a save
        auto& t = team[static_cast<size_t>(goingTo)];
        game.moveTo(now, goingFrom);
        if (now - goingSince < 0.5 || (game.loadingArea(now) && now - goingSince < 60)) return;
        qdp::Interpolator::Sample s;
        const bool there = !goingBack && now - t.heard < 5 && t.motion.sample(t.clock.show(now), s);
        if (there) game.moveTo(now, s.pos + qdp::Vec3{0, 0, 20});
        else if (!goingBack && areaFrom && game.area(now) != areaFrom && game.enterArea(now, areaFrom)) { // the ground here is not loaded any more
            goingBack = true; goingSince = now;
            return tell("Your teammate is gone: back to where you were");
        }
        log(there ? "went to a teammate in another area" : goingBack ? "back where this player was" : "the teammate was gone");
        goingTo = -1;
    }

    // To a teammate in the same level. Not a way out of a fight, so not soon after being hurt.
    void regroup(double now) {
        const auto me = game.localPlayer(now);
        if (!me || mortality.rule.down()) return;
        if (now - lastHurt < 10) { notice = "Not in a fight"; noticeUntil = now + 3; return; }
        for (auto& t : team) {
            qdp::Interpolator::Sample s;
            if (now - t.heard > 5 || t.level != me->level || t.down || t.health <= 0 || !t.motion.sample(t.clock.show(now), s)) continue;
            const uint32_t here = game.area(now);
            if (t.area && t.area != here && game.enterArea(now, t.area)) {
                areaFrom = here; goingBack = false;
                goingTo = static_cast<int>(&t - &team[0]); goingFrom = me->pos; goingSince = now;
                notice = "On the way to your teammate"; noticeUntil = now + 4;
                return;
            }
            game.moveTo(now, s.pos + qdp::Vec3{0, 0, 20});
            log("went to a teammate");
            return;
        }
        notice = "No teammate to go to"; noticeUntil = now + 3;
    }

    // Developer builds: QDPARTY_DISSECT names a folder; classes.txt in it lists assets to load first.
    void dissect(double, const char* part) {
        wchar_t to[1024]{};
        if (const auto n = GetEnvironmentVariableW(L"QDPARTY_DISSECT", to, 1024); n == 0 || n >= 1024) return;
        std::vector<std::string> load;
        if (part == std::string("level")) { std::ifstream in(std::filesystem::path(to) / "classes.txt"); for (std::string l; std::getline(in, l);) if (!l.empty()) load.push_back(l); }
        log("test: dissected " + std::to_string(game.dissect(std::filesystem::path(to) / part, load)));
    }

    void keepSaves() {
        const auto to = game.backUpSaves();
        log(to ? "your saves were copied to QDPartyBackups\\" + to->filename().string() : "no saves were copied: none found, or the copy failed");
    }

    // Things that come from outside the game: Steam, invitations, and the title screen.
    void outside(double now) {
        if (!steam.running() && now >= nextSteam) {
            nextSteam = now + 5;
            static const bool wanted = Settings::load().steam;
            if (wanted && steam.start(link)) log(steam.status());
        }
        if (closeSteamAt > 0 && now > closeSteamAt) { closeSteamAt = 0; link.closeAll(); }
        saves.watch(game, now);
        static double nextLevel = 0; static bool inLevel = false;
        if (now >= nextLevel) { nextLevel = now + 0.5; if (Settings::testing()) { static int was = -2; if (const int n = saves.slot(game, now); n != was) { was = n; log("test: save slot " + std::to_string(n)); } } const auto l = game.levelName(now); inLevel = !l.empty() && l != "title_screen"; if (inLevel) hud.start(); }
        if (!inviteWaiting.empty() && inLevel && waiting == None) {
            const auto i = qdp::Invitation::read(inviteWaiting);
            inviteWaiting.clear();
            if (!i) return tell("The invitation could not be read");
            if (shown == qdp::Session::State::Joined && i->text() == lastJoin.text()) return; // there already
            invitation = i;
            command = Join;
        }
    }
    void tell(const std::string& s) { notice = s; noticeUntil = seconds() + 5; log(s); }

    static std::string clipboard() {
        std::string out;
        if (!OpenClipboard(nullptr)) return out;
        if (HANDLE h = GetClipboardData(CF_TEXT)) if (const auto* t = static_cast<const char*>(GlobalLock(h))) { out.assign(t, strnlen(t, std::min<size_t>(GlobalSize(h), 2000))); GlobalUnlock(h); }
        CloseClipboard();
        return out;
    }
    static bool copy(const std::string& s) {
        if (!OpenClipboard(nullptr)) return false;
        EmptyClipboard();
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, s.size() + 1);
        bool ok = false;
        if (h) { std::memcpy(GlobalLock(h), s.c_str(), s.size() + 1); GlobalUnlock(h); ok = SetClipboardData(CF_TEXT, h) != nullptr; if (!ok) GlobalFree(h); }
        CloseClipboard();
        return ok;
    }
    std::string myInvitation() const { qdp::Invitation i; i.steam = steam.self(); i.key = key; return i.text(); }

    std::vector<Item> items(double now) {
        using S = qdp::Session::State;
        std::vector<Item> v;
        if (page == Page::Friends) {
            for (const auto& f : friends) {
                if (v.size() >= 12) break;
                v.push_back({(Settings::testing() ? "Friend " + std::to_string(v.size() + 1) : f.name.substr(0, 40)) + (f.playing ? "  (playing)" : ""), "", [this, id = f.id] {
                    if (Settings::testing()) return tell("test: would invite"); // never from a test
                    tell(steam.invite(id, myInvitation()) ? "Invitation sent" : "Steam did not send the invitation"); }, {}});
            }
            v.push_back({"Back", "", [this] { page = Page::Main; chosen = 0; }, {}});
            return v;
        }
        if (shown == S::Hosting || shown == S::Joined || shown == S::Joining) {
            if (shown == S::Hosting && steam.running()) {
                v.push_back({"Invite a Steam friend", "", [this] { friends = steam.friends(); page = Page::Friends; chosen = 0; if (friends.empty()) tell("No friends are online"); }, {}});
                v.push_back({"Copy an invitation to send", "", [this] { tell(copy(myInvitation()) ? "Copied: send it to your friend" : "The clipboard is busy"); }, {}});
            }
            if (shown != S::Joining) v.push_back({"Go to a teammate", "", [this] { command = Regroup; page = Page::Closed; }, {}});
            v.push_back({shown == S::Hosting ? "Stop hosting" : "Leave", "", [this] { command = Leave; page = Page::Closed; }, {}});
        } else {
            if (reconnectUntil > 0) v.push_back({"Stop reconnecting", "", [this] { command = Leave; page = Page::Closed; }, {}});
            else if (const auto i = qdp::Invitation::read(remembered("join"))) v.push_back({"Rejoin the last game", "", [this, i] { invitation = i; goToTeam = true; command = Join; page = Page::Closed; }, {}});
            v.push_back({"Host a game", "", [this] { command = Host; page = Page::Closed; }, {}});
            v.push_back({"Join: paste a friend's invitation", "", [this] {
                const auto i = qdp::Invitation::read(clipboard());
                if (!i) return tell("Copy your friend's invitation first");
                invitation = i; goToTeam = false; command = Join; page = Page::Closed; }, {}});
            if (const auto s = Settings::load(); !s.address.empty() && !s.key.empty()) v.push_back({"Join the address in qdparty.ini", "", [this] { invitation.reset(); command = Join; page = Page::Closed; }, {}});
            if (saves.shared(game, now)) v.push_back({"Return to your own save", "", [this] { command = OwnSave; page = Page::Closed; }, {}});
            else {
                static const char* const names[] = {"co-op save", "new copy of this save", "this save itself"};
                v.push_back({"Play with", names[static_cast<int>(saveChoice)], {}, [this](int d) { saveChoice = static_cast<qdp::SaveChoice>((static_cast<int>(saveChoice) + 3 + d) % 3); }});
            }
        }
        if (shown == S::Hosting || shown == S::Idle || shown == S::Failed) {
            static bool known = false, sharing = false;
            if (!known) { known = true; sharing = Settings::load().shareItems; }
            v.push_back({"Items when you host", sharing ? "shared by all" : "each their own", {}, [this](int) {
                sharing = !sharing; shareItems = sharing;
                if (!Settings::keep("ShareItems", sharing ? "1" : "0")) log("the choice about items could not be kept in qdparty.ini"); }});
        }
        v.push_back({"Teammates see you as", qdp::kLooks[look].title, {}, [this](int d) { look = (look + qdp::kLookCount + d) % qdp::kLookCount; lookChanged = true; }, true});
        v.push_back({"Close", "", [this] { page = Page::Closed; }, {}});
        return v;
    }

    void menu(double now) {
        const bool here = game.pawn(now) != nullptr;
        if (!saveChosen) { saveChosen = true; look = qdp::lookOf(Settings::load().look); const auto w = Settings::load().save; saveChoice = w == "fresh" ? qdp::SaveChoice::Fresh : w == "same" ? qdp::SaveChoice::Same : qdp::SaveChoice::Continue; }
        std::string test;
        if (Settings::testing() && now >= nextTestKey && here && game.levelName(now) != "title_screen") {
            nextTestKey = now + 1;
            static const auto all = Settings::load().testMenu;
            if (testKeys < all.size()) test = all.substr(testKeys++, 1); // o open, u up, d down, l left, r right, e enter, . wait
        }
        auto key_ = [&](std::string_view t, std::initializer_list<const wchar_t*> names) { if (test == t) return true; for (const auto* n : names) if (game.pressed(now, n)) return true; return false; };
        if (key_("o", {L"F9"})) { page = page == Page::Closed && here && game.levelName(now) != "title_screen" ? Page::Main : Page::Closed; chosen = 0; }
        if (!here) page = Page::Closed;
        if (page != Page::Closed) {
            auto v = items(now);
            const int n = static_cast<int>(v.size());
            if (key_("u", {L"Up", L"W", L"Gamepad_DPad_Up"})) chosen = (chosen + n - 1) % n;
            if (key_("d", {L"Down", L"S", L"Gamepad_DPad_Down"})) chosen = (chosen + 1) % n;
            chosen = std::clamp(chosen, 0, n - 1);
            const auto& at = v[static_cast<size_t>(chosen)];
            const int turn = key_("r", {L"Right", L"D", L"Gamepad_DPad_Right"}) - key_("l", {L"Left", L"A", L"Gamepad_DPad_Left"});
            if (turn && at.turn) at.turn(turn);
            if (key_("e", {L"Enter", L"SpaceBar", L"Gamepad_FaceButton_Bottom"})) { if (at.enter) { const auto f = at.enter; f(); } else if (at.turn) at.turn(1); }
            if (key_("b", {L"BackSpace", L"Gamepad_FaceButton_Right"})) { page = page == Page::Friends ? Page::Main : Page::Closed; chosen = 0; }
        }
        const bool open = page != Page::Closed;
        if (lookChanged && !open) { lookChanged = false; if (!Settings::keep("Look", qdp::kLooks[look].key)) log("your look could not be kept in qdparty.ini"); }
        if (open != inputTaken) { inputTaken = open; if (open) mortality.watch(game.pawn(now)); mortality.menu = open; }
        hud.menu.clear();
        if (!open) { preview.remove(); return; }
        const auto v = items(now);
        using S = qdp::Session::State;
        hud.menu.push_back({page == Page::Friends ? "Invite a friend" : shown == S::Hosting ? "Hosting, " + std::to_string(session.players().size()) + " here" : shown == S::Joined ? "Playing together" : shown == S::Joining ? "Joining..." : "Play together", "", true});
        for (const auto& i : v) hud.menu.push_back({i.text, i.value, false});
        const auto me = game.localPlayer(now);
        if (me && page == Page::Main && v[static_cast<size_t>(std::clamp(chosen, 0, static_cast<int>(v.size()) - 1))].preview) { // beside the menu, as others see it
            const float y = me->yaw * 3.14159265f / 180;
            preview.look = look; preview.player = std::max(session.self(), 0);
            preview.show(game, now, me->pos + qdp::Vec3{std::cos(y), std::sin(y), 0} * 270.f + qdp::Vec3{-std::sin(y), std::cos(y), 0} * 215.f, me->yaw + 200, {});
        } else preview.remove();
        hud.chosen = std::clamp(chosen, 0, static_cast<int>(v.size()) - 1) + 1;
        hud.hint = now < noticeUntil ? notice : "Arrows: choose    Enter: select    F9: close";
    }

    void run(int c, double now) {
        if (c == Regroup) return regroup(now);
        using S = qdp::Session::State;
        if (c == Host && shown == S::Hosting) return tell("You are hosting already"); // starting again would throw everybody out
        if (c == Join && !invitation && (shown == S::Hosting || shown == S::Joined)) return tell("Leave this session first");
        waiting = None; reconnectUntil = 0;
        if (c != Join) goToTeam = false;
        if (c == Leave && shown == qdp::Session::State::Hosting) forgetLast(); // ended on purpose: a new key next time
        if (c == Leave || session.state() != qdp::Session::State::Idle) { session.leave(); closeSteamAt = now + 1; } // the goodbye has to get out
        if (c == Leave) return tell("You left the session");
        if (c == OwnSave) { saves.back(game, now); return tell(saves.said); }
        if (!game.pawn(now) || game.levelName(now) == "title_screen") return tell("Load your save first");
        const auto s = Settings::load();
        if (c == Join && !invitation) {
            qdp::Invitation i; i.address = s.address; i.key = s.key;
            if (i.address.empty() || i.key.empty()) return tell("Paste an invitation from the menu (F9), or set Address and Key in qdparty.ini");
            invitation = i;
        }
        keepSaves();
        if (Settings::testing()) { if (s.testSlot >= 0 && saves.slot(game, now) < 0) saves.setSlot(s.testSlot); if (saves.slot(game, now) < 0) saveChoice = qdp::SaveChoice::Same; }
        oldPawn = game.pawn(now);
        const auto r = saves.enter(game, now, saveChoice);
        tell(saves.said);
        if (r == qdp::Saves::Result::Failed) { invitation.reset(); return; }
        if (saveChoice == qdp::SaveChoice::Fresh) saveChoice = qdp::SaveChoice::Continue; // a copy once, not at every start
        waiting = c;
        waitingSince = r == qdp::Saves::Result::Loading ? now : -1;
    }

    // Hosts or joins as soon as the save to play with is there.
    void proceed(double now) {
        if (waiting == None) return;
        // The session before has to be cleared away first, and its goodbye has to be out.
        if (closeSteamAt > 0 || (shown != qdp::Session::State::Idle && shown != qdp::Session::State::Failed)) return;
        if (waitingSince >= 0) {
            if (now - waitingSince > 90) { waiting = None; invitation.reset(); return tell("The save took too long to load"); }
            auto* p = game.pawn(now);
            if (!p || now - waitingSince < 2 || p == oldPawn.Get() || game.levelName(now) == "title_screen") return;
        }
        const int c = waiting;
        waiting = None;
        if (c == Host) return host();
        const auto i = invitation;
        invitation.reset();
        if (i) connect(*i, now);
    }
    qdp::Session::Config prepare() {
        const auto s = Settings::load();
        connection.clock = seconds; connection.lag = s.testLag / 1000; connection.jitter = s.testJitter / 1000; connection.loss = s.testLoss / 100;
        closeSteamAt = 0; link.closeAll();
        auto name = qdp::tidyName(s.name); // set by hand, or else the one from Steam
        if (name.empty()) name = qdp::tidyName(steam.name());
        if (name.empty()) name = "Player";
        return {name, s.key, qdp::Game::build(), 25.0}; // loading a level can take over ten seconds
    }
    void host() {
        auto config = prepare(); const auto s = Settings::load();
        if (config.key.empty()) config.key = remembered("host"); // after a crash the friends' invitations still work
        if (config.key.empty()) config.key = newKey();
        remember("host", config.key);
        key = config.key;
        const bool udp = socket.open(s.port);
        if (!udp && !link.ready()) return tell("UDP port " + std::to_string(s.port) + " is in use");
        link.open = true;
        session.host(config);
        log((udp ? "hosting on UDP port " + std::to_string(s.port) : "hosting through Steam only: UDP port " + std::to_string(s.port) + " is in use") + (steam.running() ? "" : ", join key " + config.key)); // with Steam the invitation has it
        tell("Hosting. Press F9 to invite friends");
    }
    void connect(const qdp::Invitation& to, double now) {
        auto config = prepare();
        const auto* i = &to;
        config.key = i->key;
        std::optional<qdp::Endpoint> at;
        if (i->steam) {
            if (!link.ready()) return tell("This invitation needs Steam, which is not running");
            if (i->steam == steam.self()) return tell("That is your own invitation");
            link.expected = i->steam;
            at = link.endpointOf(i->steam);
        } else at = qdp::parseEndpoint(i->address, 27800);
        if (!at) return tell("The address could not be read");
        if (!socket.open(0) && !i->steam) return tell("No UDP port could be opened");
        lastJoin = *i;
        session.join(config, *at, now);
        if (reconnectUntil <= 0) tell("Joining...");
    }

    void receive(int from, std::span<const uint8_t> d) {
        const auto shown = session.state(); // not as of the last frame: a boss's stage can come together with the welcome, and is sent once
        qdp::Reader r(d);
        const auto type = static_cast<qdp::Msg>(r.num<uint8_t>());
        if (type == qdp::Msg::Enemies && from == 0 && shown == qdp::Session::State::Joined) { // only the host may move enemies
            if (const auto b = qdp::EnemyBatch::decode(r)) enemies.receive(*b, seconds());
            return;
        }
        if (from == 0 && shown == qdp::Session::State::Joined) {
            if (type == qdp::Msg::ShotSpawn) { if (const auto s = qdp::ShotSpawn::decode(r)) shots.receive(*s); return; }
            if (type == qdp::Msg::ShotStates) { if (const auto s = qdp::ShotStates::decode(r)) shots.receive(*s); return; }
            if (type == qdp::Msg::ShotEnd) { if (const auto s = qdp::ShotEnd::decode(r)) shots.receive(*s); return; }
        }
        if (from == 0 && shown == qdp::Session::State::Joined) {
            if (type == qdp::Msg::HazardSpawn) { if (const auto s = qdp::HazardSpawn::decode(r)) hazards.receive(*s); return; }
            if (type == qdp::Msg::HazardStates) { if (const auto s = qdp::HazardStates::decode(r)) hazards.receive(*s); return; }
            if (type == qdp::Msg::BeamBegin) { if (const auto s = qdp::BeamBegin::decode(r)) beams.receive(*s); return; }
            if (type == qdp::Msg::BeamStates) { if (const auto s = qdp::BeamStates::decode(r)) beams.receive(*s); return; }
            if (type == qdp::Msg::Burst) { if (const auto s = qdp::Burst::decode(r)) beams.receive(*s); return; }
            if (type == qdp::Msg::BeamEnd) { if (const auto s = qdp::BeamEnd::decode(r)) beams.receive(*s); return; }
            if (type == qdp::Msg::HazardEnd) { if (const auto s = qdp::HazardEnd::decode(r)) hazards.receive(*s); return; }
            if (type == qdp::Msg::Summon) { if (const auto s = qdp::Summon::decode(r)) enemies.receive(*s, seconds()); return; }
        }
        if (type == qdp::Msg::Wake) {
            const auto w = qdp::Wake::decode(r);
            const double now_ = seconds();
            if (w && shown == qdp::Session::State::Joined && from == 0) enemies.receive(*w, seconds());
            if (!w || shown != qdp::Session::State::Hosting) return;
            rules.passingOn = true;
            const bool ok = enemies.wake(*w, game.pawn(seconds()));
            rules.passingOn = false;
            if (!ok && w->kind != qdp::Wake::Enemy) { // as soon as that part of the map is here
                enemies.receive(*w, seconds());
                if (now_ - bossToldAt > 20) { notice = nameOf(from) + " is at a boss: Ctrl+F8 to join them"; noticeUntil = now_ + 8; bossToldAt = now_; }
            }
            if (w->kind != qdp::Wake::Enemy) for (int p = 1; p < qdp::kMaxPlayers; ++p) if (p != from && session.players().contains(p)) session.send(w->encode(), true, p);
            if (Settings::testing()) log("test: player " + std::to_string(from + 1) + " woke (" + std::to_string(static_cast<int>(w->kind)) + ") " + enemies.describe(w->id) + (ok ? "" : ", but not here"));
            return;
        }
        if (type == qdp::Msg::Stage) { if (const auto s = qdp::Stage::decode(r); s && from == 0 && shown == qdp::Session::State::Joined) { enemies.receive(*s); if (Settings::testing()) log("test: stage heard " + std::to_string(s->state) + "." + std::to_string(s->part) + (this->shown == shown ? "" : ", with the welcome")); } return; }
        if (type == qdp::Msg::Scene) {
            const auto s = qdp::Scene::decode(r);
            const auto me = game.localPlayer(seconds());
            if (!s || !me || me->level != s->level) return;
            scene = s->kind; sceneAt = seconds();
            return;
        }
        if (type == qdp::Msg::Rest) {
            const auto s = qdp::Rest::decode(r);
            if (!s) return;
            if (s->kind == qdp::Rest::Ask && shown == qdp::Session::State::Hosting) rest(from, s->level, s->pos, seconds());
            if (s->kind != qdp::Rest::Ask && from == 0 && shown == qdp::Session::State::Joined) rested(*s, seconds());
            return;
        }
        if (type == qdp::Msg::EnemyAnim && from == 0 && shown == qdp::Session::State::Joined) {
            if (const auto a = qdp::EnemyAnim::decode(r)) enemies.receive(*a);
            return;
        }
        if (type == qdp::Msg::Hurt && from == 0 && shown == qdp::Session::State::Joined) {
            if (const auto h = qdp::Hurt::decode(r); h && blows.size() < 100) blows.push_back({*h, seconds()});
            return;
        }
        if (type == qdp::Msg::WorldChange) {
            auto c = qdp::WorldChange::decode(r);
            if (!c) return;
            if (from != 0) c->by = static_cast<uint8_t>(from); // only the host passes on what others did before
            marks.taken(c->id);
            world.receive(*c);
            if (Settings::testing()) log("test: world change heard: " + world.look(c->id) + (shown == qdp::Session::State::Joined || shown == qdp::Session::State::Hosting ? "" : ", before the start"));
            return;
        }
        if (type == qdp::Msg::Ping) {
            const auto p = qdp::Ping::decode(r);
            const double now = seconds();
            const auto me = game.localPlayer(now);
            if (!p || !me || me->level != p->level) return;
            const bool same = p->id && std::any_of(marks.all.begin(), marks.all.end(), [&](const qdp::Marks::Mark& m) { return m.player == from && m.what.id == p->id; });
            if (!marks.put(from, *p, now)) return;
            static const char* const what[] = {"a place", "an enemy", "an item", "a chest"};
            if (!same) say(nameOf(from) + " marked " + what[p->kind], from);
            game.sound(now, kPingSound);
            return;
        }
        if (type == qdp::Msg::EnemyHit && shown == qdp::Session::State::Hosting) {
            const double now = seconds();
            qdp::Interpolator::Sample at;
            auto& t = team[static_cast<size_t>(from)];
            const auto h = qdp::EnemyHit::decode(r);
            if (!h) return;
            ++enemies.counted[static_cast<size_t>(from)]; // also one that is refused: that player's game has to know
            if (!t.motion.sample(t.clock.show(now), at)) return;
            rules.exact = true; // that player's game has divided a boss's damage already
            const auto [enemy, share] = enemies.takeHit(*h, at.pos);
            rules.exact = false;
            if (enemy) targeting.hit(enemy, from, share, now);
            if (Settings::testing()) log("test: player " + std::to_string(from + 1) + " hit for " + std::to_string(int(h->amount)) + (enemy ? ": " : ", refused: ") + enemies.describe(h->id));
            return;
        }
        if (type == qdp::Msg::Thrown) { if (const auto s = qdp::Thrown::decode(r)) throws.receive(from, *s); return; }
        if (type == qdp::Msg::ThrownStates) { if (const auto s = qdp::ShotStates::decode(r)) throws.receive(from, *s); return; }
        if (type == qdp::Msg::ThrownEnd) { if (const auto s = qdp::ThrownEnd::decode(r)) throws.receive(from, *s); return; }
        if (type != qdp::Msg::PlayerState) return;
        const auto s = qdp::PlayerState::decode(r);
        if (!s) return;
        auto& t = team[static_cast<size_t>(from)];
        if (s->sent < t.sent) { // overtaken by a newer one: only where they were then is of use
            if (s->level == t.level) t.motion.push({s->sent, s->pos, s->vel, s->yaw});
            return;
        }
        t.sent = s->sent;
        if (t.level != s->level) { t.motion.clear(); t.level = s->level; }
        t.heard = seconds();
        t.body.look = s->look; t.ping = s->ping; t.motion.soft = 300;
        t.health = s->health;
        t.maxHealth = s->maxHealth;
        if (t.down != s->down) log("player " + std::to_string(from + 1) + (s->down ? " is down" : s->health > 0 ? " was raised" : " died"));
        t.down = s->down;
        t.raising = s->raise;
        t.helping = s->helping == qdp::kNobody ? -1 : s->helping;
        t.falling = s->falling;
        t.watching = s->watching;
        t.area = s->area;
        t.attacks = s->attacks;
        t.clock.heard(s->sent, t.heard);
        t.motion.push({s->sent, s->pos, s->vel, s->yaw});
    }
};

extern "C" {
__declspec(dllexport) CppUserModBase* start_mod() { return new QDParty(); }
__declspec(dllexport) void uninstall_mod(CppUserModBase* mod) { delete mod; }
}
