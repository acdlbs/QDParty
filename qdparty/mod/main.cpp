// QDParty: co-op for Queen's Domain, as a UE4SS C++ mod.
#include "game.hpp"
#include "party.hpp"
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

using namespace RC;
using namespace RC::Unreal;

namespace {
StringType wide(const std::string& s) { return StringType(s.begin(), s.end()); }

struct Settings {
    std::string name = "Player", address, key, autoStart, testLevel;
    std::string testEnemy;
    bool testWalk = false, testWatch = false;
    double testDownTime = 0;
    bool testWorld = false;
    bool testRegroup = false;
    float testBeside = 250, testHealth = 0, testRescue = 0;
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
            if (k == "Name" && !v.empty()) s.name = v;
            if (k == "Address") s.address = v;
            if (k == "Key") s.key = v;
            if (k == "AutoStart") s.autoStart = v; // host or join: for tests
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
    enum Command { None, Host, Join, Leave, Regroup };
    struct Teammate { qdp::RemoteClock clock{1.0 / 30}; qdp::Interpolator motion; qdp::TeammateBody body; uint32_t level = 0; float health = 0, maxHealth = 100; bool down = false; float raising = 0; bool falling = false; uint32_t attacks = 0; double heard = -1e9, downAt = 0; };

    std::atomic<int> command{None}; // keys arrive on UE4SS's thread, everything else runs on the game's
    qdp::UdpSocket socket;
    qdp::BadConnection connection{socket}; // plain, unless a test asks for lag
    qdp::Session session{connection};
    qdp::Game game;
    std::array<Teammate, qdp::kMaxPlayers> team;
    qdp::Session::State shown = qdp::Session::State::Idle;
    qdp::Enemies enemies;
    qdp::Targeting targeting;
    qdp::Shots shots;
    qdp::World world;
    qdp::Mortality mortality;
    qdp::Hud hud;
    bool wasDown = false, introSkipped = false;
    double diedAt = 0;
    float lastAttack = -1;
    uint32_t attacks = 0;
    std::string notice;
    double noticeUntil = 0;
    double lastHurt = -1e9; // when this player last lost health
    float localLoss = 0, lastHealth = -1, shownHealth = -1; // health lost to anything but what the host passed on
    static constexpr float kRaiseReach = 250;
    double nextChoice = 0;
    double nextState = 0, nextReport = 0, nextEnemies = 0;
    float hurtSent = 0, hurtTaken = 0;
    double spent = 0, longest = 0, longestFrame = 0, lastTick = 0, countedFrom = 0;
    int frames = 0;
    double nextRecord = 0;
    double nextSwing = 0;
    int testHits = 0;
    double nextTestHit = 0;
    int hostEnemies = 0, killsShown = 0;
    uint32_t testKilled = 0;
    std::string autoStart;
    double testStepAt = 0, describeAt = 0;
    bool broken = false;

    static double seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

public:
    QDParty() {
        ModName = STR("QDParty");
        ModVersion = STR("0.7.0");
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
            if (shown == qdp::Session::State::Hosting) for (const auto& c : world.history()) session.send(c.encode(), true, p);
        };
        session.onLeave = [this](int p) { log("player " + std::to_string(p + 1) + " left"); forget(p); };
        targeting.byShot = [this](qdp::Vec3 body) { return shots.struckNear(body); };
        targeting.onHurt = [this](int p, float amount) {
            hurtSent += amount;
            session.send(qdp::Hurt{amount}.encode(), true, p);
        };
        enemies.onHit = [this](uint32_t id, float amount) {
            session.send(qdp::EnemyHit{id, amount}.encode(), true, 0);
            if (Settings::testing()) log("test: hit " + enemies.describe(id) + " for " + std::to_string(int(amount)));
        };
        session.onMessage = [this](int from, std::span<const uint8_t> d) { receive(from, d); };
    }

    auto on_unreal_init() -> void override {
        if (GetModuleHandleW(L"QDCoop.dll")) { log("QDCoop is running too. The two can not be used together: QDParty stays off."); return; }
        Hook::FCallbackOptions o;
        o.OwnerModName = STR("QDParty");
        o.HookName = STR("Tick");
        Hook::RegisterEngineTickPostCallback([this](auto&, UEngine*, float, bool) { tick(); }, o);
        autoStart = Settings::load().autoStart;
        log("ready (game " + qdp::Game::build() + "). Ctrl+F5 host, Ctrl+F6 join, Ctrl+F7 leave, Ctrl+F8 go to a teammate.");
    }

private:
    void forget(int p) { auto& t = team[static_cast<size_t>(p)]; t.body.remove(); t.motion.clear(); t.clock.reset(); t.heard = -1e9; }

    void tick() {
        if (broken) return;
        const double began = seconds();
        struct Timed { QDParty& m; double t; ~Timed() { const double d = seconds() - t; m.spent += d; m.longest = std::max(m.longest, d); ++m.frames; if (m.lastTick > 0) m.longestFrame = std::max(m.longestFrame, t - m.lastTick); m.lastTick = t; } } timed{*this, began};
        try { step(began); }
        catch (const std::exception& e) { broken = true; log(std::string("stopped after an error: ") + e.what()); }
    }

    void step(double now) {
        if (!autoStart.empty() && game.localPlayer(now)) {
            command = autoStart == "host" ? Host : autoStart == "join" ? Join : None;
            autoStart.clear();
            if (const auto level = Settings::load().testLevel; !level.empty()) game.openLevel(now, level);
        }
        if (const int c = command.exchange(None)) run(c, now);
        session.update(now);
        connection.flush();
        using S = qdp::Session::State;
        if (session.state() != shown) {
            shown = session.state();
            if (shown == S::Joined) log("joined the host");
            if (shown == S::Failed) log(session.error());
            if (shown == S::Failed || shown == S::Idle) {
                for (int i = 0; i < qdp::kMaxPlayers; ++i) forget(i);
                enemies.release();
                targeting.stop();
                shots.stop();
                world.stop();
                mortality.stop(game, now);
                hud.stop();
            } else if (shown == S::Hosting || shown == S::Joined) { shots.start(shown == S::Hosting); mortality.start(); hud.start(); world.start(); }
            if (const double d = Settings::testing() ? Settings::load().testDownTime : 0; d > 0) mortality.rule.firstTime = mortality.rule.leastTime = d;
        }
        if (shown != S::Hosting && shown != S::Joined) return;
        const auto me = game.localPlayer(now);
        if (me) enemies.scan(me->level);
        party(me, now);
        if (me) {
            for (const auto& c : world.changes(me->level)) { session.send(c.encode(), true); if (Settings::testing()) log("test: world change sent: " + world.look(c.id)); }
            const int before = world.applied;
            world.apply(me->level);
            if (Settings::testing() && world.applied != before) log("test: world change applied: " + world.look(world.last));
        }
        if (me && me->lastAttack != lastAttack) { if (lastAttack >= 0) ++attacks; lastAttack = me->lastAttack; }
        if (me && now >= nextState) {
            nextState = now + 1.0 / 30;
            qdp::PlayerState s; s.sent = now; s.level = me->level; s.pos = me->pos; s.vel = me->vel; s.yaw = me->yaw; s.health = mortality.rule.down() ? 0 : me->health; s.maxHealth = me->maxHealth; s.down = mortality.rule.down(); s.raise = mortality.rule.progress(); s.falling = me->falling; s.attacks = attacks;
            session.send(s.encode(), false);
        }
        if (me && shown == S::Hosting && now >= nextEnemies) {
            nextEnemies = now + 1.0 / 15;
            std::vector<qdp::Vec3> players{me->pos};
            for (auto& t : team) { qdp::Interpolator::Sample s; if (t.level == me->level && now - t.heard < 5 && t.motion.sample(t.clock.show(now), s)) players.push_back(s.pos); }
            if (const auto dead = enemies.deaths(me->level); !dead.enemies.empty()) session.send(dead.encode(), true);
            hostEnemies = 0;
            for (const auto& b : enemies.report(now, me->level, players)) { hostEnemies += int(b.enemies.size()); session.send(b.encode(), false); }
        }
        if (me && shown == S::Hosting) for (const auto& a : enemies.animations(now)) {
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
            players[0] = {true, me->pos, me->yaw, mortality.rule.down() ? 0 : me->health};
            for (size_t i = 1; i < players.size(); ++i) {
                qdp::Interpolator::Sample s;
                auto& t = team[i];
                if (t.level == me->level && now - t.heard < 5 && t.motion.sample(t.clock.show(now), s)) players[i] = {true, s.pos, s.yaw, t.health};
            }
            const bool choose = now >= nextChoice;
            if (choose) nextChoice = now + 0.25;
            if (!Settings::testing() || !Settings::load().testNoTargets) targeting.update(game, now, players, choose ? &enemies : nullptr);
        }
        if (me && shown == S::Joined) {
            enemies.follow(now, me->level);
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
            const auto& e = enemies.stats;
            if (shown == S::Hosting) line += "; enemies sent " + std::to_string(hostEnemies) + "; " + targeting.status() + ", animations sent " + std::to_string(enemies.animsSent) + ", damage passed on " + std::to_string(int(hurtSent));
            else line += "; enemies from the host " + std::to_string(e.fromHost) + ", matched " + std::to_string(e.matched) + " (not loaded here " + std::to_string(e.unplaced) + "), off by " + std::to_string(int(e.gap)) + " cm (when first matched " + std::to_string(int(e.firstGap)) + "), animations " + std::to_string(enemies.animsPlayed) + " played " + std::to_string(enemies.animsFailed) + " failed, ghosts " + std::to_string(enemies.ghosts) + ", my health " + std::to_string(me ? int(me->health) : 0) + ", damage taken from the host " + std::to_string(int(hurtTaken));
            line += std::format("; hurt by this game {:.0f}, deaths held back {}, hud drawn {}", localLoss, mortality.held, hud.drawn);
            line += std::format("; shots {}, failed {}, own ones removed {}", shots.count, shots.failed, shots.removed);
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
            describeAt = 0;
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
            if (me && t.level == me->level && now - t.heard < 5 && t.motion.sample(t.clock.show(now), s)) t.body.show(game, now, s.pos, s.yaw, {s.vel, t.down, t.falling, t.attacks});
            else t.body.remove();
        }
    }

    void party(const std::optional<qdp::LocalPlayer>& me, double now) {
        using E = qdp::LastStand::Event;
        hud.mates.clear();
        bool anyone = false, near_ = false;
        int helpers = 0;
        const Teammate* fallen = nullptr;
        std::string fallenName;
        for (size_t i = 0; i < team.size(); ++i) {
            auto& t = team[i];
            if (now - t.heard > 5) continue;
            const auto n = session.players().find(static_cast<int>(i));
            qdp::Hud::Mate m;
            m.name = n != session.players().end() && !n->second.empty() ? n->second : "Player " + std::to_string(i + 1);
            m.health = t.health; m.maxHealth = t.maxHealth; m.down = t.down;
            qdp::Interpolator::Sample s;
            m.here = me && t.level == me->level && t.motion.sample(t.clock.show(now), s);
            if (m.here) {
                m.pos = s.pos; m.distance = (s.pos - me->pos).length();
                near_ = m.distance < kRaiseReach;
                if (!t.down && t.health > 0) { anyone = true; helpers += near_; }
                if (t.down && near_) { fallen = &t; fallenName = m.name; }
            }
            hud.mates.push_back(std::move(m));
        }
        if (const float wait = Settings::testing() ? Settings::load().testRescue : 0; wait > 0 && me) for (auto& t : team) {
            qdp::Interpolator::Sample s;
            if (!t.down) t.downAt = now;
            else if (now - t.downAt > wait && t.motion.sample(t.clock.show(now), s) && (s.pos - me->pos).length() > kRaiseReach) { game.moveTo(now, s.pos + qdp::Vec3{-180, 0, 30}); log("test: went to raise a teammate"); t.downAt = now; }
        }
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
            hud.small = "Raising " + fallenName;
            hud.progress = fallen->raising;
        }
        else if (now < noticeUntil) hud.small = notice;
        if (me) {
            if (lastHealth > me->health + 0.01f && !mortality.rule.down()) localLoss += lastHealth - me->health;
            if (me->health < shownHealth - 0.01f) lastHurt = now;
            lastHealth = shownHealth = me->health;
        }
    }

    // To a teammate in the same level. Not a way out of a fight, so not soon after being hurt.
    void regroup(double now) {
        const auto me = game.localPlayer(now);
        if (!me || mortality.rule.down()) return;
        if (now - lastHurt < 10) { notice = "Not in a fight"; noticeUntil = now + 3; return; }
        for (auto& t : team) {
            qdp::Interpolator::Sample s;
            if (now - t.heard > 5 || t.level != me->level || t.down || t.health <= 0 || !t.motion.sample(t.clock.show(now), s)) continue;
            game.moveTo(now, s.pos + qdp::Vec3{0, 0, 20});
            log("went to a teammate");
            return;
        }
        notice = "No teammate to go to"; noticeUntil = now + 3;
    }

    void keepSaves() {
        const auto to = game.backUpSaves();
        log(to ? "your saves were copied to QDPartyBackups\\" + to->filename().string() : "no saves were copied: none found, or the copy failed");
    }

    void run(int c, double now) {
        if (c == Regroup) return regroup(now);
        const auto s = Settings::load();
        qdp::Session::Config config{s.name, s.key, qdp::Game::build(), 10.0};
        session.leave();
        if (c == Leave) { log("left the session"); return; }
        if (c == Host) {
            if (config.key.empty()) config.key = newKey();
            keepSaves();
            connection.clock = seconds; connection.lag = s.testLag / 1000; connection.jitter = s.testJitter / 1000; connection.loss = s.testLoss / 100;
            if (!socket.open(s.port)) return log("UDP port " + std::to_string(s.port) + " is in use");
            session.host(config);
            log("hosting on UDP port " + std::to_string(s.port) + ", join key " + config.key);
            return;
        }
        const auto at = qdp::parseEndpoint(s.address, 27800);
        if (!at || s.key.empty()) return log("set Address and Key in qdparty.ini first");
        connection.clock = seconds; connection.lag = s.testLag / 1000; connection.jitter = s.testJitter / 1000; connection.loss = s.testLoss / 100;
        if (!socket.open(0)) return log("no UDP port could be opened");
        keepSaves();
        session.join(config, *at, now);
        log("joining " + s.address);
    }

    void receive(int from, std::span<const uint8_t> d) {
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
        if (type == qdp::Msg::EnemyAnim && from == 0 && shown == qdp::Session::State::Joined) {
            if (const auto a = qdp::EnemyAnim::decode(r)) enemies.receive(*a);
            return;
        }
        if (type == qdp::Msg::Hurt && from == 0 && shown == qdp::Session::State::Joined) {
            if (const auto h = qdp::Hurt::decode(r)) { if (mortality.rule.safe(seconds())) return; hurtTaken += h->amount; game.hurtLocalPlayer(seconds(), h->amount); lastHealth -= h->amount; }
            return;
        }
        if (type == qdp::Msg::WorldChange) { if (const auto c = qdp::WorldChange::decode(r)) world.receive(*c); return; }
        if (type == qdp::Msg::EnemyHit && shown == qdp::Session::State::Hosting) {
            const double now = seconds();
            qdp::Interpolator::Sample at;
            auto& t = team[static_cast<size_t>(from)];
            const auto h = qdp::EnemyHit::decode(r);
            if (!h || !t.motion.sample(t.clock.show(now), at)) return;
            const auto [enemy, share] = enemies.takeHit(*h, at.pos);
            if (enemy) targeting.hit(enemy, from, share, now);
            if (Settings::testing()) log("test: player " + std::to_string(from + 1) + " hit for " + std::to_string(int(h->amount)) + (enemy ? ": " : ", refused: ") + enemies.describe(h->id));
            return;
        }
        if (type != qdp::Msg::PlayerState) return;
        const auto s = qdp::PlayerState::decode(r);
        if (!s) return;
        auto& t = team[static_cast<size_t>(from)];
        if (t.level != s->level) { t.motion.clear(); t.level = s->level; }
        t.heard = seconds();
        t.health = s->health;
        t.maxHealth = s->maxHealth;
        if (t.down != s->down) log("player " + std::to_string(from + 1) + (s->down ? " is down" : s->health > 0 ? " was raised" : " died"));
        t.down = s->down;
        t.raising = s->raise;
        t.falling = s->falling;
        t.attacks = s->attacks;
        t.clock.heard(s->sent, t.heard);
        t.motion.push({s->sent, s->pos, s->vel, s->yaw});
    }
};

extern "C" {
__declspec(dllexport) CppUserModBase* start_mod() { return new QDParty(); }
__declspec(dllexport) void uninstall_mod(CppUserModBase* mod) { delete mod; }
}
