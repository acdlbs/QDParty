#include "../core/steam.hpp"
#include "../core/messages.hpp"
#include "../core/motion.hpp"
#include "../core/laststand.hpp"
#include "../core/marks.hpp"
#include "../core/threat.hpp"
#include "../core/udp.hpp"
#include <set>
#include <cstdio>
#include <memory>
#include <random>
#include <thread>
using namespace qdp;

static int fails = 0, checks = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; std::printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// A simulated network with delay, jitter (so reordering), loss and repeats.
struct Net {
    struct Packet { double due; Endpoint from, to; Bytes data; };
    std::vector<Packet> flying; std::mt19937 rng{7}; double now = 0, loss = 0, delay = 0.05, jitter = 0, repeat = 0;
    double roll() { return std::uniform_real_distribution<>(0, 1)(rng); }
    struct Port final : Datagrams {
        Net& n; Endpoint at; Port(Net& n, Endpoint at) : n(n), at(at) {}
        void send(const Endpoint& to, std::span<const uint8_t> d) override {
            for (int i = 0; i < (n.roll() < n.repeat ? 2 : 1); ++i)
                if (n.roll() >= n.loss) n.flying.push_back({n.now + n.delay + n.roll() * n.jitter, at, to, Bytes(d.begin(), d.end())});
        }
        bool receive(Endpoint& from, Bytes& d) override {
            for (size_t i = 0; i < n.flying.size(); ++i) if (n.flying[i].to == at && n.flying[i].due <= n.now) {
                from = n.flying[i].from; d = std::move(n.flying[i].data); n.flying.erase(n.flying.begin() + static_cast<std::ptrdiff_t>(i)); return true; }
            return false;
        }
    };
};
struct Player {
    Net::Port port; Session s; std::vector<std::pair<int, Bytes>> got; std::vector<int> left; std::mt19937_64 rng;
    Player(Net& n, uint32_t ip) : port(n, {ip, 27800}), s(port), rng(ip) {
        s.random = [this] { return rng(); };
        s.onMessage = [this](int f, std::span<const uint8_t> d) { got.push_back({f, Bytes(d.begin(), d.end())}); };
        s.onLeave = [this](int p) { left.push_back(p); };
    }
};
static void run(Net& n, std::initializer_list<Player*> ps, double secs) { for (double e = n.now + secs; n.now < e;) { n.now += 1 / 60.; for (auto* p : ps) p->s.update(n.now); } }
static Session::Config cfg(const char* name, const char* key = "KEY123", const char* build = "13598") { return {name, key, build, 10.0}; }
static Bytes msg(uint32_t v) { Writer w; w.num(v); return w.out; }
static uint32_t val(const Bytes& b) { Reader r(b); return r.num<uint32_t>(); }

int main() {
    { // join, names, relay between two joined players, directed messages
        Net n; Player h(n, 1), a(n, 2), b(n, 3);
        h.s.host(cfg("Host")); a.s.join(cfg("Ann"), {1, 27800}, 0); b.s.join(cfg("Bob"), {1, 27800}, 0); run(n, {&h, &a, &b}, 2);
        CHECK(a.s.state() == Session::State::Joined && b.s.state() == Session::State::Joined);
        CHECK(h.s.players().size() == 3 && a.s.players().size() == 3 && b.s.players().size() == 3 && a.s.self() != b.s.self());
        a.s.send(msg(5), true); a.s.send(msg(6), true, b.s.self()); a.s.send(msg(7), true, 0); run(n, {&h, &a, &b}, 1);
        CHECK(h.got.size() == 2 && val(h.got[0].second) == 5 && val(h.got[1].second) == 7 && h.got[0].first == a.s.self());
        CHECK(b.got.size() == 2 && val(b.got[1].second) == 6 && b.got[0].first == a.s.self() && a.got.empty());
        CHECK(std::abs(h.s.ping(a.s.self()) - 0.1) < 0.05);
        b.s.leave(); run(n, {&h, &a, &b}, 1);
        CHECK(h.left.size() == 1 && a.left.size() == 1 && a.s.players().size() == 2);
        h.s.leave(); run(n, {&h, &a}, 1); CHECK(a.s.state() == Session::State::Failed);
    }
    { // heavy loss, reordering, repeats: reliable is complete and in order; unreliable never comes twice
        Net n; n.loss = 0.3; n.jitter = 0.1; n.repeat = 0.1; Player h(n, 1), a(n, 2);
        h.s.host(cfg("Host")); a.s.join(cfg("Ann"), {1, 27800}, 0); run(n, {&h, &a}, 5); CHECK(a.s.state() == Session::State::Joined);
        for (uint32_t i = 0; i < 300; ++i) { h.s.send(msg(i), true); h.s.send(msg(100000 + i), false); run(n, {&h, &a}, 1 / 30.); }
        run(n, {&h, &a}, 30);
        uint32_t rel = 0, un = 0; bool order = true; std::set<uint32_t> once;
        for (auto& [f, d] : a.got) { const auto v = val(d); if (v < 100000) order &= v == rel++; else { order &= once.insert(v).second; ++un; } }
        CHECK(rel == 300); CHECK(order); CHECK(un > 180 && un < 240); // 30 % lost, and nothing more
    }
    { // refusals and strangers
        Net n; Player h(n, 1), a(n, 2), b(n, 3), c(n, 4), d(n, 5), e(n, 6);
        h.s.host(cfg("Host"));
        a.s.join(cfg("x", "WRONG"), {1, 27800}, 0); run(n, {&h, &a}, 26); CHECK(a.s.state() == Session::State::Failed && h.s.players().size() == 1);
        a.s.join(cfg("x", "KEY123", "13571"), {1, 27800}, n.now); run(n, {&h, &a}, 1); CHECK(a.s.state() == Session::State::Failed && a.s.error().find("game") != std::string::npos);
        for (auto* p : {&b, &c, &d}) p->s.join(cfg("p"), {1, 27800}, n.now);
        run(n, {&h, &b, &c, &d}, 1); e.s.join(cfg("late"), {1, 27800}, n.now); run(n, {&h, &b, &c, &d, &e}, 1);
        CHECK(h.s.players().size() == 4 && e.s.error().find("full") != std::string::npos);
        std::mt19937 rng(3); const auto before = h.got.size(); // random bytes, also behind a valid start
        for (int i = 0; i < 20000; ++i) { Bytes j(rng() % 80); for (auto& x : j) x = static_cast<uint8_t>(rng()); if (i % 2 && j.size() > 5) { const uint8_t m[] = {'Q','D','P','1'}; std::copy(m, m + 4, j.begin()); j[4] = static_cast<uint8_t>(1 + rng() % 9); }
            e.port.send({1, 27800}, j); if (i % 100 == 0) run(n, {&h, &b, &c, &d}, 0.05); }
        run(n, {&h, &b, &c, &d}, 1); CHECK(h.s.players().size() == 4 && h.got.size() == before);
        run(n, {&h, &b, &c}, 12); CHECK(h.s.players().size() == 3); // d vanished without a word
    }
    { // messages: round trip, truncation, bad numbers, classes a peer may name
        PlayerState s; s.level = 9; s.pos = {1, 2, 3}; s.yaw = 90; s.health = 50; auto b = s.encode();
        Reader r(b); CHECK(r.num<uint8_t>() == 1); auto t = PlayerState::decode(r); CHECK(t && t->pos.y == 2 && t->yaw == 90 && t->health == 50);
        for (size_t i = 1; i < b.size(); ++i) { Reader q(std::span(b).first(i)); q.num<uint8_t>(); CHECK(!PlayerState::decode(q)); }
        s.pos.x = NAN; b = s.encode(); Reader r2(b); r2.num<uint8_t>(); CHECK(!PlayerState::decode(r2));
        CHECK(ShotSpawn::allowedClass("/Game/Enemies/Queen/Queen_Orb_Projectile.Queen_Orb_Projectile_C"));
        CHECK(!ShotSpawn::allowedClass("/Script/Engine.Actor")); CHECK(!ShotSpawn::allowedClass("/Game/Enemies/../UI/Menu.Menu_C"));
    }
    { // enemies
        EnemyBatch b; b.level = 4; for (uint32_t i = 0; i < 60; ++i) b.enemies.push_back({i, {float(i), 2, 3}, -179.5f, i % 2 == 1, i * 2.f});
        auto d = b.encode(); CHECK(d.size() <= kMaxPayload); Reader r(d); r.num<uint8_t>(); auto o = EnemyBatch::decode(r);
        CHECK(o && o->enemies.size() == EnemyBatch::kMax && o->enemies[7].pos.x == 7 && o->enemies[7].hp == 14 && o->enemies[7].dead && !o->enemies[8].dead && std::abs(o->enemies[3].yaw + 179.5f) < 0.02f);
        for (size_t i = 1; i < d.size(); i += 7) { Reader q(std::span(d).first(i)); q.num<uint8_t>(); CHECK(!EnemyBatch::decode(q)); }
    }
    { // damage: only a real, positive amount
        for (float v : {12.5f, 0.f, -5.f, 1e9f, float(NAN), float(INFINITY)}) { auto d = Hurt{v}.encode(); Reader r(d); r.num<uint8_t>(); CHECK(Hurt::decode(r).has_value() == (v == 12.5f));
            auto e = EnemyHit{9, v}.encode(); Reader q(e); q.num<uint8_t>(); CHECK(EnemyHit::decode(q).has_value() == (v == 12.5f)); e = EnemyHit{9, 1, v}.encode(); Reader s(e); s.num<uint8_t>(); const auto h = EnemyHit::decode(s); CHECK(h.has_value() == (v == 12.5f || v == 0)); if (h) CHECK(h->stagger == v); }
    }
    { // beams
        BeamLook l; l.pos = {1, 2, 3}; l.has = BeamLook::Start | BeamLook::End; l.start = {10, 0, 0}; l.end = {100, 0, 0}; l.rot = {0, 170, 0};
        BeamBegin b{1.5, 7, 9, "CurrentLaser", "/Game/FX/Beam.Beam", l}; auto d = b.encode(); Reader r(d); r.num<uint8_t>(); const auto o = BeamBegin::decode(r); CHECK(o && o->look == l && o->part == "CurrentLaser" && o->enemy == 9);
        for (size_t i = 1; i < d.size(); ++i) { Reader q(std::span(d).first(i)); q.num<uint8_t>(); CHECK(!BeamBegin::decode(q)); }
        for (const char* bad : {"/Engine/X.X", "C:/x", "/Game/../x"}) { b.asset = bad; d = b.encode(); Reader q(d); q.num<uint8_t>(); CHECK(!BeamBegin::decode(q)); }
        BeamLook all = l; all.has = BeamLook::All; BeamStates s; s.sent = 2; for (uint32_t i = 0; i < BeamStates::kMax; ++i) s.beams.push_back({i, all}); d = s.encode(); CHECK(d.size() <= kMaxPayload); Reader q(d); q.num<uint8_t>(); const auto t = BeamStates::decode(q); CHECK(t && t->beams.size() == BeamStates::kMax && t->beams[3].look == all);
        s.beams[0].look.end.x = NAN; d = s.encode(); Reader u(d); u.num<uint8_t>(); CHECK(!BeamStates::decode(u));
        BeamPath p; p.push(1, l); BeamLook m = l; m.end = {200, 0, 0}; m.rot = {0, -170, 0}; p.push(3, m); m.end = {500, 0, 0}; p.push(2, m); const auto v = p.at(1.5); CHECK(v && v->end.x == 300 && std::abs(v->rot.y - 180) < .01f && v->start.x == 10); CHECK(p.at(0)->end.x == 100 && p.at(9)->end.x == 200);
    }
    { // animations
        EnemyAnim a{1.5, 7, "/Game/Enemies/Mossy/Attack_Montage.Attack_Montage", 0.2f, 1.f}; auto d = a.encode(); Reader r(d); r.num<uint8_t>(); auto o = EnemyAnim::decode(r);
        CHECK(o && o->montage == a.montage && o->sent == 1.5); CHECK(!EnemyAnim::allowed("/Game/UI/Menu.Menu")); CHECK(EnemyAnim::allowed(""));
    }
    { // teammate movement
        Interpolator i; for (int k = 0; k <= 20; ++k) i.push({k * 0.05, {k * 10.f, 0, 0}, {200, 0, 0}, k % 2 ? -179.f : 179.f});
        Interpolator::Sample o; CHECK(i.sample(0.525, o) && std::abs(o.pos.x - 105) < 0.5f && std::abs(o.yaw) > 178.9f && std::abs(o.vel.x - 200) < 1);
        CHECK(i.sample(9, o) && o.pos.x <= 241 && o.vel.x == 0); // stops soon after the last state instead of flying on
        i.push({9.5, {500, 0, 0}, {}, 0}); i.push({9.53, {800, 0, 0}, {}, 0}); CHECK(i.sample(9.515, o) && o.pos.x == 500); CHECK(i.sample(9.531, o) && o.pos.x == 800); // 3 m in a moment: moved, not walked, and not early
        i.push({10, {90000, 0, 0}, {}, 0}); CHECK(i.sample(10, o) && o.pos.x == 90000);
    }
    { // a gap while somebody turns round: glides to the truth instead of jumping; and without a gap it is exact
        for (const bool gap : {false, true}) {
            Interpolator soft, hard; soft.soft = 300; Interpolator::Sample a, b; float jumpSoft = 0, jumpHard = 0, end = 0; Vec3 was, wasHard; int k = 0;
            const auto truth = [](double t) { return Vec3{static_cast<float>(t < 1 ? 500 * t : 1000 - 500 * t), 0, 0}; };
            for (double t = 0; t < 2; t += 1 / 120.) {
                for (; k / 30. < t + 0.05; ++k) if (!gap || k <= 30 || k > 36) { soft.push({k / 30., truth(k / 30.), {}, 0}); hard.push({k / 30., truth(k / 30.), {}, 0}); }
                CHECK(soft.sample(t, a) && hard.sample(t, b));
                if (t > 0) { jumpSoft = std::max(jumpSoft, (a.pos - was).length()); jumpHard = std::max(jumpHard, (b.pos - wasHard).length()); }
                was = a.pos; wasHard = b.pos; end = (a.pos - b.pos).length(); if (!gap) CHECK(end < 0.01f);
            }
            CHECK(end < 1); if (gap) CHECK(jumpHard > 30 && jumpSoft < jumpHard * 0.5f);
        }
    }
    { // the connection breaks: the player knows it was that, and comes back from the same address while the host still waits for the old one
        Net n; Player h(n, 1), a(n, 2), b(n, 3); auto c = cfg("Host"); c.timeout = 25; h.s.host(c); auto ca = cfg("Ann"); ca.timeout = 3;
        a.s.join(ca, {1, 27800}, 0); b.s.join(cfg("Bob"), {1, 27800}, 0); run(n, {&h, &a, &b}, 2); const int was = a.s.self();
        n.loss = 1; run(n, {&h, &a, &b}, 5); CHECK(a.s.state() == Session::State::Failed && a.s.lost() && h.s.players().size() == 3);
        n.loss = 0; a.s.join(ca, {1, 27800}, n.now); run(n, {&h, &a, &b}, 2);
        CHECK(a.s.state() == Session::State::Joined && !a.s.lost() && a.s.self() == was && h.s.players().size() == 3 && b.s.players().size() == 3 && h.left.size() == 1);
        h.s.leave(); run(n, {&h, &a}, 1); CHECK(a.s.state() == Session::State::Failed && !a.s.lost()); // ended by the host: no use in coming back
    }
    { // one that was overtaken still counts, a repeat does not; an old one never brings back what was shown
        Interpolator i; Interpolator::Sample o; for (double t : {0., .1, .3, .2, .2}) i.push({t, {t == .2 ? 50.f : 0.f, 0, 0}, {}, 0}); CHECK(i.sample(.2, o) && o.pos.x == 50); CHECK(i.sample(.25, o) && std::abs(o.pos.x - 25) < .1f);
        i.push({.1, {99, 0, 0}, {}, 0}); CHECK(i.sample(.26, o) && o.pos.x < 25);
    }
    { // an enemy's health while two players hit it
        HealthView h; CHECK(h.show(100, 0) == 100); h.hit(1, 10); h.hit(2, 10); CHECK(h.show(100, 0) == 80); CHECK(h.show(70, 0) == 50); // the friend's 30 shows at once
        CHECK(h.show(60, 1) == 50); CHECK(h.show(50, 2) == 50 && !h.waiting()); h.hit(3, 80); CHECK(h.show(50, 2) == 1); CHECK(h.show(50, 3) == 50); CHECK(h.show(-3, 3) == -3);
    }
    { // an even pace at 60 frames a second, and no burst after a hitch
        double next = 0; int n = 0; for (int f = 0; f < 600; ++f) n += due(next, f / 60. + (f % 3) * 1e-4, 1 / 30.); CHECK(n >= 298 && n <= 301);
        n = 0; for (int f = 0; f < 6; ++f) n += due(next, 20 + f / 60., 1 / 30.); CHECK(n <= 4);
    }
    { // one late packet does not slow everything after it, a hitch is not taken for a new clock, a new clock is
        RemoteClock c(1 / 30.); double t = 0; for (; t < 10; t += 1 / 30.) c.heard(t + 500, t + .05); const double calm = c.delay();
        c.heard(t + 500, t + .3); CHECK(std::abs(c.delay() - calm) < .01); c.heard(t + 495, t); const double at = c.show(t); CHECK(std::abs(at - (t + 500 - .05 - calm)) < .02);
        for (int i = 0; i < 60; ++i, t += 1 / 30.) c.heard(t + 900, t + .05); CHECK(std::abs(c.show(t) - (t + 900 - .05 - c.delay())) < .05);
        for (int i = 0; i < 300; ++i, t += 1 / 30.) c.heard(t + 900, t + (i % 5 == 0 ? .15 : .05)); CHECK(c.delay() > calm + .08); // often late: wait for them
    }
    { // blows: gone from there is dodged; standing, stepping closer, or a hit of no enemy is not
        Hurt h{10}; h.sent = 5; h.enemy = 3; h.distance = 200; h.at = {200, 0, 0}; const auto d = h.encode(); Reader r(d); r.num<uint8_t>(); const auto o = Hurt::decode(r);
        CHECK(o && o->enemy == 3 && o->sent == 5 && o->at.x == 200); CHECK(!h.dodged({200, 0, 0}, {})); CHECK(!h.dodged({330, 0, 0}, {})); CHECK(h.dodged({450, 0, 0}, {})); CHECK(h.dodged({150, 260, 0}, {})); CHECK(!h.dodged({-60, 0, 0}, {}));
        h.enemy = 0; CHECK(!h.dodged({900, 0, 0}, {})); h.enemy = 3; h.distance = 1000; h.at = {1000, 0, 0}; CHECK(!h.dodged({1300, 0, 0}, {}));
    }
    { // a lost important message is made up for well before a round trip
        Net n; n.delay = 0.1; Player h(n, 1), a(n, 2); h.s.host(cfg("Host")); a.s.join(cfg("Ann"), {1, 27800}, 0); run(n, {&h, &a}, 3);
        n.loss = 1; h.s.send(msg(1), true); n.loss = 0; run(n, {&h, &a}, 0.16); CHECK(a.got.size() == 1);
        for (uint32_t i = 0; i < 200; ++i) h.s.send(msg(i), false); run(n, {&h, &a}, 1); CHECK(a.s.traffic().expected == a.s.traffic().arrived); CHECK(h.s.traffic().out > 2000);
    }
    { // smoothness on a bad connection: 40 ms and up to 90 ms more, 5 % lost, the other clock 1000 s ahead
        struct P { double due, sent; Vec3 pos; };
        auto path = [](double t) { return Vec3{static_cast<float>(400 * t), static_cast<float>(150 * std::sin(t * 2)), 0}; };
        std::mt19937 rng(5); std::uniform_real_distribution<> u(0, 1); std::vector<P> net;
        for (int k = 0; k < 900; ++k) if (const double s = k / 15.; u(rng) > 0.05) net.push_back({s + 0.04 + u(rng) * 0.09, s + 1000, path(s)});
        std::sort(net.begin(), net.end(), [](auto& x, auto& y) { return x.due < y.due; });
        Interpolator byArrival, bySender; RemoteClock clock(1.0 / 15); size_t n = 0; Vec3 lastA, lastS; double offA = 0, offS = 0, worst = 0, back = 0, prev = 0; int frames = 0;
        for (double now = 0; now < 58; now += 1 / 60.) {
            for (; n < net.size() && net[n].due <= now; ++n) { byArrival.push({now, net[n].pos, {}, 0}); clock.heard(net[n].sent, now); bySender.push({net[n].sent, net[n].pos, {}, 0}); }
            Interpolator::Sample a, s; const double t = clock.show(now);
            if (!byArrival.sample(now - 0.1, a) || !bySender.sample(t, s)) continue;
            if (now > 5) { // how unlike an even pace each frame's step is, and how far from the true path at the moment shown
                auto uneven = [](Vec3 now_, Vec3 before) { return std::abs((now_ - before).x - 400 / 60.f); };
                offA += uneven(a.pos, lastA); offS += uneven(s.pos, lastS); ++frames;
                worst = std::max<double>(worst, (s.pos - path(t - 1000)).length()); back = std::max(back, prev - t);
            }
            lastA = a.pos; lastS = s.pos; prev = t;
        }
        std::printf("bad connection, unevenness per frame: by arrival %.2f cm, by sender's clock %.2f cm; furthest from the true path %.1f cm; shown %.0f ms late\n", offA / frames, offS / frames, worst, (58 + 1000 - prev) * 1000);
        CHECK(offS < offA / 3); CHECK(worst < 25); CHECK(back <= 0);
    }
    { // going down
        using E = LastStand::Event; LastStand s; CHECK(!s.fall(0, false)); CHECK(s.fall(0, true) && s.down() && s.fall(0.1, true));
        E e = E::None; double t = 0; auto run = [&](double sec, int help, bool any) { for (const double end = t + sec; t < end && e == E::None; t += 0.05) e = s.update(t, help, any); };
        run(2, 1, true); CHECK(e == E::None && s.progress() > 0.5f); run(1.2, 1, true); CHECK(e == E::Raised && !s.down() && s.safe(t) && !s.safe(t + 3));
        { LastStand b; double n = 0; b.fall(0, true); for (; n < 2.5; n += 0.05) b.update(n, 1, true); CHECK(b.progress() > 0.7f); b.update(n, 0, true); CHECK(b.progress() == 0.f); for (const double end = n + 2.5; n < end; n += 0.05) CHECK(b.update(n, 1, true) != E::Raised); CHECK(b.down()); } // struck: from the start
        e = E::None; t = 100; s.fall(t, true); run(19, 0, true); CHECK(e == E::None); run(2, 0, true); CHECK(e == E::Died); // less time the second time
        e = E::None; t = 200; s.fall(t, true); run(1, 0, false); CHECK(e == E::Died); // nobody left
        s.rested(); e = E::None; t = 300; s.fall(t, true); run(28, 0, true); CHECK(e == E::None);
    }
    { // the level
        for (const int32_t n : {0, 63, 64, -1}) { auto d = WorldChange{1, 2, n, 5}.encode(); Reader r(d); r.num<uint8_t>(); CHECK(WorldChange::decode(r).has_value() == (n == 0 || n == 63)); }
    }
    { // who did it, and pointing things out
        for (const int by : {0, 3, 4, 254, 255}) { auto d = WorldChange{1, 2, 0, 5, static_cast<uint8_t>(by)}.encode(); Reader r(d); r.num<uint8_t>(); const auto c = WorldChange::decode(r); CHECK(c.has_value() == (by < 4 || by == 255)); CHECK(!c || c->by == by); }
        Ping p{Ping::Enemy, 7, 9, {1, 2, 3}}; auto d = p.encode(); { Reader r(d); r.num<uint8_t>(); const auto o = Ping::decode(r); CHECK(o && o->kind == Ping::Enemy && o->level == 7 && o->id == 9 && o->pos.z == 3); }
        for (size_t n = 1; n < d.size(); ++n) { Reader r(std::span<const uint8_t>(d.data(), n)); r.num<uint8_t>(); CHECK(!Ping::decode(r)); }
        d[1] = 4; { Reader r(d); r.num<uint8_t>(); CHECK(!Ping::decode(r)); }
        auto far_ = Ping{Ping::Spot, 1, 0, {1e9f, 0, 0}}.encode(); { Reader r(far_); r.num<uint8_t>(); CHECK(!Ping::decode(r)); }
        const Aim a{{0, 0, 0}, {1, 0, 0}, 1000};
        CHECK(aimedAt(a, {500, 0, 0}, 50) == 0.f); CHECK(aimedAt(a, {500, 40, 0}, 50)); CHECK(!aimedAt(a, {500, 200, 0}, 50)); CHECK(!aimedAt(a, {-500, 0, 0}, 50)); // behind
        CHECK(aimedAt(a, {1100, 0, 0}, 50)); CHECK(!aimedAt(a, {1500, 0, 0}, 50)); CHECK(*aimedAt(a, {500, 10, 0}, 50) < *aimedAt(a, {500, 30, 0}, 50)); // behind the wall; the better one
        Marks m; CHECK(m.put(1, p, 0)); CHECK(!m.put(1, p, 0.2)); CHECK(m.put(2, p, 0.2)); CHECK(m.put(1, p, 1) && m.all.size() == 2); // one for each player
        m.tidy(12.5); CHECK(m.all.size() == 1); m.taken(9); CHECK(m.all.size() == 1); m.put(3, {Ping::Item, 7, 9, {}}, 12.5); m.taken(9); CHECK(m.all.size() == 1); m.left(1); CHECK(m.all.empty());
        CHECK(withoutBlanks("{Num} Ancient Coins") == "Ancient Coins" && withoutBlanks("Jar Hammer") == "Jar Hammer" && withoutBlanks("{Num}").empty() && withoutBlanks("a {b") == "a {b");
        Feed f; for (int i = 0; i < 40; ++i) f.add(std::to_string(i), 1); f.update(0); CHECK(f.shown.size() == 5 && f.shown[0].text == "0"); f.update(5); CHECK(f.shown[4].text == "4");
        f.update(6.1); CHECK(f.shown.size() == 1); size_t lines = 0; std::string last; for (double t = 6.2; t < 40; t += 0.1) { f.update(t); if (!f.shown.empty()) last = f.shown.back().text; lines = std::max(lines, f.shown.size()); } CHECK(lines <= 5 && f.shown.empty() && last == "and 35 more");
    }
    { // shots
        ShotSpawn s{2.5, 7, 9, 11, "/Game/Enemies/Shared/A.A_C", {1, 2, 3}, {4, 5, 6}, 17}; auto d = s.encode(); Reader r(d); r.num<uint8_t>(); auto o = ShotSpawn::decode(r);
        CHECK(o && o->sent == 2.5 && o->enemy == 11 && o->vel.z == 6 && o->damage == 17);
        ShotStates b; b.sent = 3; for (uint32_t k = 0; k < ShotStates::kMax; ++k) b.shots.push_back({k, {float(k), 0, 0}, {}}); auto e = b.encode(); Reader q(e); q.num<uint8_t>(); auto u = ShotStates::decode(q);
        CHECK(u && u->shots.size() == ShotStates::kMax && u->shots[9].pos.x == 9 && e.size() < 1200);
    }
    { // what players throw
        Thrown t{2.5, 7, 9, "/Game/Items/Weapons/Daggers/A.A_C", {1, 2, 3}, {4, 5, 6}}; auto d = t.encode(); Reader r(d); CHECK(r.num<uint8_t>() == static_cast<uint8_t>(Msg::Thrown)); auto o = Thrown::decode(r);
        CHECK(o && o->sent == 2.5 && o->id == 7 && o->level == 9 && o->pos.z == 3 && o->vel.z == 6 && o->cls == t.cls);
        for (const char* bad : {"/Game/Enemies/Queen/Queen_Orb_Projectile.Queen_Orb_Projectile_C", "/Game/Items/Weapons/../A.A_C", "/Script/Engine.Actor", ""}) { t.cls = bad; auto x = t.encode(); Reader q(x); q.num<uint8_t>(); CHECK(!Thrown::decode(q)); }
        d.pop_back(); Reader cut(d); cut.num<uint8_t>(); CHECK(!Thrown::decode(cut));
        ThrownStates b; b.shots.push_back({3, {1, 0, 0}, {}}); auto e = b.encode(); Reader q(e); CHECK(q.num<uint8_t>() == static_cast<uint8_t>(Msg::ThrownStates)); auto u = ShotStates::decode(q); CHECK(u && u->shots.size() == 1 && u->shots[0].id == 3);
        ThrownEnd z{4, 7, ThrownEnd::Struck, {1, 2, 3}, {10, 20, 30}}; auto g = z.encode(); Reader p(g); p.num<uint8_t>(); auto v = ThrownEnd::decode(p); CHECK(v && v->how == ThrownEnd::Struck && v->rot.y == 20 && v->pos.x == 1);
        g[13] = 9; Reader wrong(g); wrong.num<uint8_t>(); CHECK(!ThrownEnd::decode(wrong));
    }
    { // a homing shot over a connection of 40-130 ms with 5 % lost, shown in the host's time: on its path all the way
        std::mt19937 rng(9); std::uniform_real_distribution<> u(0, 1); struct P { double due, sent; Vec3 pos, vel; }; std::vector<P> net; std::vector<Vec3> truth;
        Vec3 pos{0, 0, 0}, vel{800, 0, 0}, target{3000, 2500, 0}; const float dt = 1 / 120.f;
        for (int f = 0; f < 480; ++f) { const Vec3 to = target - pos; vel = vel + (to * (800.f / to.length()) - vel) * (2.f * dt); if (f % 4 == 0 && u(rng) > .05) net.push_back({f * dt + .04 + u(rng) * .09, f * dt, pos, vel}); truth.push_back(pos); pos = pos + vel * dt; }
        std::sort(net.begin(), net.end(), [](auto& x, auto& y) { return x.due < y.due; });
        Interpolator way; RemoteClock clock(1.0 / 30); size_t n = 0; float worst = 0;
        for (double now = 0; now < 3.9; now += 1 / 144.) {
            for (; n < net.size() && net[n].due <= now; ++n) { clock.heard(net[n].sent, now); way.push({net[n].sent, net[n].pos, net[n].vel, 0}); }
            Interpolator::Sample s; const double t = clock.show(now);
            if (now > 1 && t > 0 && way.sample(t, s)) worst = std::max(worst, (s.pos - truth[static_cast<size_t>(std::min(479., t / dt))]).length());
        }
        std::printf("homing shot, furthest from the host's path at the moment shown: %.0f cm\n", worst); CHECK(worst < 30);
    }
    { // attacks that are not projectiles, summoned enemies, resting
        using P = HazardSpawn::Prop; HazardSpawn h; h.sent = 4; h.id = 3; h.level = 2; h.enemy = 8; h.cls = "/Game/Enemies/Queen/QueenLaser_BP.QueenLaser_BP_C"; h.pos = {1, 2, 3}; h.rot = {0, 90, 0}; h.scale = {2, 2, 1};
        h.props = {{"Duration", P::Number, {2.5f, 0, 0}}, {"Count", P::Integer, {}, -4}, {"Snap", P::Flag, {}, 1}, {"Bone", P::Name, {}, 0, "head"}, {"Aim", P::Vector, {7, 8, 9}}, {"Damage", P::Amount, {30, 0, 0}}, {"Queen", P::Enemy, {}, 8}, {"Player", P::Player}};
        auto d = h.encode(); Reader r(d); r.num<uint8_t>(); auto o = HazardSpawn::decode(r);
        CHECK(o && o->props.size() == 8 && o->props[0].vec.x == 2.5f && o->props[1].integer == -4 && o->props[3].text == "head" && o->props[4].vec.z == 9 && o->props[6].integer == 8 && o->props[7].name == "Player" && o->scale.x == 2 && o->rot.y == 90);
        for (size_t i = 1; i < d.size(); ++i) { Reader q(std::span(d).first(i)); q.num<uint8_t>(); CHECK(!HazardSpawn::decode(q)); }
        h.props.assign(60, {std::string(60, 'x'), P::Name, {}, 0, std::string(60, 'y')}); auto big = h.encode(); CHECK(big.size() <= kMaxPayload); { Reader q(big); q.num<uint8_t>(); auto u = HazardSpawn::decode(q); CHECK(u && !u->props.empty()); }
        h.props = {{"Damage", P::Amount, {-5, 0, 0}}}; { auto b = h.encode(); Reader q(b); q.num<uint8_t>(); CHECK(!HazardSpawn::decode(q)); }
        h.props.clear(); h.cls = "/Script/Engine.Actor"; { auto b = h.encode(); Reader q(b); q.num<uint8_t>(); CHECK(!HazardSpawn::decode(q)); }
        HazardStates b; b.sent = 5; for (uint32_t k = 0; k < HazardStates::kMax; ++k) b.hazards.push_back({k, {float(k), 0, 0}, {0, 45, 0}}); auto e = b.encode(); Reader q(e); q.num<uint8_t>(); auto u = HazardStates::decode(q); CHECK(u && u->hazards[9].pos.x == 9 && u->hazards[9].rot.y == 45 && e.size() <= kMaxPayload);
        Summon s{5, 2, "/Game/Enemies/Necro/Add_BP.Add_BP_C", "/Game/Enemies/Necro/Add_Data.Add_Data", {1, 2, 3}, 90}; auto f = s.encode(); { Reader x(f); x.num<uint8_t>(); auto y = Summon::decode(x); CHECK(y && y->data == s.data && y->yaw == 90); }
        s.data = "/Game/UI/Menu.Menu"; f = s.encode(); { Reader x(f); x.num<uint8_t>(); CHECK(!Summon::decode(x)); }
        Rest t{Rest::Granted, 7, 2, {4, 5, 6}}; auto g = t.encode(); { Reader x(g); x.num<uint8_t>(); auto y = Rest::decode(x); CHECK(y && y->kind == Rest::Granted && y->player == 2 && y->pos.y == 5); } g[1] = 9; { Reader x(g); x.num<uint8_t>(); CHECK(!Rest::decode(x)); }
        EnemyBatch m; m.toughness = 1.6f; m.enemies.push_back({1, {}, 0, false, 5, true, true, false}); m.enemies.push_back({2, {}, 0, false, 0, false, false, true}); auto k = m.encode(); { Reader x(k); x.num<uint8_t>(); auto y = EnemyBatch::decode(x); CHECK(y && y->toughness == 1.6f && y->enemies[0].awake && y->enemies[0].boss && !y->enemies[0].absent && !y->enemies[0].dead && y->enemies[1].absent); }
        { Wake n{3, 9, Wake::Fight}; auto z = n.encode(); Reader x(z); x.num<uint8_t>(); auto y = Wake::decode(x); CHECK(y && y->id == 9 && y->kind == Wake::Fight); z.back() = 9; Reader b2(z); b2.num<uint8_t>(); CHECK(!Wake::decode(b2)); Reader c(std::span(z).first(4)); c.num<uint8_t>(); CHECK(!Wake::decode(c)); }
        { Stage n{9, 1, 2, true}; auto z = n.encode(); Reader x(z); x.num<uint8_t>(); auto y = Stage::decode(x); CHECK(y && y->state == 1 && y->part == 2 && y->special); n.state = -1; z = n.encode(); Reader c(z); c.num<uint8_t>(); CHECK(!Stage::decode(c)); }
        { Scene n{9, Scene::Eat}; auto z = n.encode(); Reader x(z); x.num<uint8_t>(); auto y = Scene::decode(x); CHECK(y && y->level == 9 && y->kind == Scene::Eat); z.back() = 3; Reader c(z); c.num<uint8_t>(); CHECK(!Scene::decode(c)); }
        { // effects travel with a hit, a shot and a hazard; bad ones are refused
            const std::vector<Effect> fx{{Effect::Poison}, {Effect::Fire, 40}, {Effect::Wound, 3}};
            Hurt a{0, fx}; auto z = a.encode(); Reader x(z); x.num<uint8_t>(); auto y = Hurt::decode(x); CHECK(y && y->effects.size() == 3 && y->effects[1].kind == Effect::Fire && y->effects[1].amount == 40);
            for (size_t i = 1; i < z.size(); ++i) { Reader q2(std::span(z).first(i)); q2.num<uint8_t>(); CHECK(!Hurt::decode(q2)); }
            for (const Effect bad : {Effect{static_cast<Effect::Kind>(Effect::Last + 1), 1}, Effect{Effect::Fire, -1}, Effect{Effect::Fire, NAN}}) { auto w = Hurt{5, {bad}}.encode(); Reader q2(w); q2.num<uint8_t>(); CHECK(!Hurt::decode(q2)); }
            ShotSpawn sh{2.5, 7, 9, 11, "/Game/Enemies/Shared/A.A_C", {1, 2, 3}, {4, 5, 6}, 17, fx}; auto w = sh.encode(); Reader q2(w); q2.num<uint8_t>(); auto v = ShotSpawn::decode(q2); CHECK(v && v->effects.size() == 3 && v->damage == 17);
            HazardSpawn hz; hz.cls = "/Game/Enemies/Shared/A.A_C"; hz.effects = std::vector<Effect>(kMaxEffects, Effect{Effect::Fire, 2}); hz.props.assign(60, {std::string(60, 'x'), HazardSpawn::Prop::Name, {}, 0, std::string(60, 'y')}); auto big2 = hz.encode(); CHECK(big2.size() <= kMaxPayload); Reader q3(big2); q3.num<uint8_t>(); auto u2 = HazardSpawn::decode(q3); CHECK(u2 && u2->effects.size() == kMaxEffects);
            PlayerState p; p.watching = true; p.area = 77; p.look = 5; p.helping = 2; auto pb = p.encode(); Reader q4(pb); q4.num<uint8_t>(); auto p2 = PlayerState::decode(q4); CHECK(p2 && p2->watching && p2->area == 77 && p2->look == 5 && p2->helping == 2); p.helping = 7; pb = p.encode(); { Reader bad(pb); bad.num<uint8_t>(); CHECK(!PlayerState::decode(bad)); }
            EnemyHit eh{4, 10, 2, 7}; auto eb = eh.encode(); Reader q5(eb); q5.num<uint8_t>(); auto e2 = EnemyHit::decode(q5); CHECK(e2 && e2->special == 7); eh = {4, 0, 1, 0, 30, 20}; eb = eh.encode(); Reader q6(eb); q6.num<uint8_t>(); e2 = EnemyHit::decode(q6); CHECK(e2 && e2->amount == 0 && e2->legs == 30 && e2->horn == 20); // a parry only takes balance
            Hurt st{30}; st.flags = Hurt::Struck | Hurt::Blockable; st.from = {1, 2, 3}; auto sb = st.encode(); Reader q7(sb); q7.num<uint8_t>(); auto s2 = Hurt::decode(q7); CHECK(s2 && s2->flags == st.flags && s2->from.z == 3); st.flags = 16; sb = st.encode(); Reader q8(sb); q8.num<uint8_t>(); CHECK(!Hurt::decode(q8));
            Stage sg{3, 1, 2, false, true}; auto gb = sg.encode(); Reader q9(gb); q9.num<uint8_t>(); auto g2 = Stage::decode(q9); CHECK(g2 && !g2->special && g2->horn);
        }
        CHECK(fierceness(1, 1.3f) == 1.f && std::abs(fierceness(2, 1.3f) - 1.3f) < 1e-5f && std::abs(fierceness(4, 1.3f) - 2.197f) < 1e-3f);
        { EnemyBatch many; many.sturdy = 1.5f; many.fierce = 1.69f; many.sharing = true; auto on = many.encode(); { Reader x(on); x.num<uint8_t>(); auto y = EnemyBatch::decode(x); CHECK(y && y->sturdy == 1.5f && y->fierce == 1.69f && y->sharing); } many.fierce = 0.5f; on = many.encode(); Reader x(on); x.num<uint8_t>(); CHECK(!EnemyBatch::decode(x)); }
        CHECK(bossToughness(1, 0.6f) == 1.f && std::abs(bossToughness(3, 0.6f) - 2.2f) < 1e-5f);
    }
    { // invitations
        auto i = Invitation::read("  steam://x +connect QDPARTY-76561190000000001-ABCD2345\r\n"); CHECK(i && i->steam == 76561190000000001ull && i->key == "ABCD2345" && Invitation::read(i->text())->steam == i->steam);
        i = Invitation::read("192.168.1.5:27800 KEYKEY12\n"); CHECK(i && !i->steam && i->address == "192.168.1.5:27800" && i->key == "KEYKEY12");
        for (const char* bad : {"", " ", "hello there", "QDPARTY-", "QDPARTY-12345", "QDPARTY-12345-", "QDPARTY-12345-a b", "QDPARTY-99999999999999999999999-ABCDEFGH", "1.2.3.4", "1.2.3.4 a;b!"}) CHECK(!Invitation::read(bad));
        CHECK(!Invitation::read(std::string(5000, 'x')));
    }
    { // a whole session through a pretend Steam: host, two players and a stranger
        struct Mail { uint64_t from, to; Bytes data; }; static std::vector<Mail> post; static std::map<uint64_t, std::vector<uint64_t>> accepted; static int released; post.clear(); accepted.clear(); released = 0;
        struct User { uint64_t id; }; struct None_ : Datagrams { void send(const Endpoint&, std::span<const uint8_t>) override {} bool receive(Endpoint&, Bytes&) override { return false; } } none;
        auto api = [](User* u) { SteamApi a; a.messages = u;
            a.setId = [](SteamApi::Identity* w, uint64_t id) { w->type = 16; w->size = 8; std::memcpy(w->data, &id, 8); }; a.getId = [](const SteamApi::Identity* w) { uint64_t id; std::memcpy(&id, w->data, 8); return id; };
            a.send = [](void* s, const SteamApi::Identity& to, const void* d, uint32_t n, int, int) { uint64_t id; std::memcpy(&id, to.data, 8); const auto me = static_cast<User*>(s)->id; accepted[me].push_back(id); const auto* p = static_cast<const uint8_t*>(d); post.push_back({me, id, Bytes(p, p + n)}); return 1; };
            a.receive = [](void* s, int, SteamApi::Message** out, int) { const auto me = static_cast<User*>(s)->id; auto& ok = accepted[me];
                for (auto i = post.begin(); i != post.end(); ++i) if (i->to == me && std::find(ok.begin(), ok.end(), i->from) != ok.end()) { auto* m = new SteamApi::Message{}; m->size = int32_t(i->data.size()); m->data = new uint8_t[i->data.size()]; std::memcpy(m->data, i->data.data(), i->data.size()); std::memcpy(m->peer.data, &i->from, 8); m->release = [](SteamApi::Message* x) { delete[] static_cast<uint8_t*>(x->data); delete x; ++released; }; *out = m; post.erase(i); return 1; }
                return 0; };
            a.accept = [](void* s, const SteamApi::Identity& w) { uint64_t id; std::memcpy(&id, w.data, 8); accepted[static_cast<User*>(s)->id].push_back(id); return true; }; a.close = [](void*, const SteamApi::Identity&) { return true; }; return a; };
        User uh{7001}, ua{7002}, ub{7003}, ux{7004}; SteamLink lh(none), la(none), lb(none), lx(none); lh.use(api(&uh)); la.use(api(&ua)); lb.use(api(&ub)); lx.use(api(&ux));
        CHECK(!lh.requested(7002)); lh.open = true; la.expected = lb.expected = lx.expected = 7001; CHECK(!la.requested(7003)); CHECK(la.requested(7001));
        Session h(lh), a(la), b(lb), x(lx); h.random = a.random = b.random = x.random = secureRandom; int atB = 0; b.onMessage = [&](int from, std::span<const uint8_t> d) { atB += from == 1 && d.size() == 4; };
        h.host(cfg("Host")); a.join(cfg("Ann"), *la.endpointOf(7001), 0); auto wrong = cfg("Eve"); wrong.key = "WRONGKEY"; x.join(wrong, *lx.endpointOf(7001), 0); bool sent = false;
        for (int i = 0; i < 300; ++i) { for (auto id : {7002, 7003, 7004}) if (i == 5) CHECK(lh.requested(uint64_t(id))); h.update(i * 0.02); a.update(i * 0.02); if (i == 60) b.join(cfg("Bob"), *lb.endpointOf(7001), i * 0.02); b.update(i * 0.02); x.update(i * 0.02); if (!sent && b.state() == Session::State::Joined) { a.send(msg(1), true); sent = true; } }
        CHECK(a.state() == Session::State::Joined && b.state() == Session::State::Joined && x.state() != Session::State::Joined && h.players().size() == 3); CHECK(atB == 1 && released > 10);
    }
    { // names, from Steam or typed: any letters, never half of one
        CHECK(tidyName("Rowan") == "Rowan"); CHECK(tidyName("  Wren \n") == "Wren"); CHECK(tidyName("A\tsh\x7F") == "Ash"); CHECK(tidyName("").empty()); CHECK(tidyName(" \r\n ").empty());
        CHECK(tidyName(std::string(40, 'a')) == std::string(kMaxName, 'a')); CHECK(tidyName(std::string(23, 'a') + "\xC3\xA9") == std::string(23, 'a')); CHECK(tidyName(std::string(22, 'a') + "\xC3\xA9") == std::string(22, 'a') + "\xC3\xA9");
        CHECK(tidyName("\xE7\x8E\x8B\xF0\x9F\x90\x9F") == "\xE7\x8E\x8B\xF0\x9F\x90\x9F"); CHECK(tidyName("a\xFF\xE7\x8E") == "a"); CHECK(tidyName("\xC3" "b") == "b");
    }
    { // enemies that lie in wait, and effects let off once
        for (int i = 0; i < 16; ++i) { EnemyBatch m; EnemyBatch::Enemy e; e.id = 5; e.hp = 7; e.awake = true; e.hidden = i & 1; e.trap = i & 2; e.guarded = i & 4; e.untouchable = i & 8; m.enemies.push_back(e); auto d = m.encode(); Reader r(d); r.num<uint8_t>(); const auto o = EnemyBatch::decode(r); CHECK(o && o->enemies[0].hidden == e.hidden && o->enemies[0].trap == e.trap && o->enemies[0].guarded == e.guarded && o->enemies[0].untouchable == e.untouchable && o->enemies[0].awake && !o->enemies[0].dead && !o->enemies[0].absent && o->enemies[0].hp == 7); }
        Burst b; b.sent = 2.5; b.enemy = 9; b.asset = "/Game/FX/Splash.Splash"; b.attached = true; b.socket = "RoarCenter"; b.pos = {1, 2, 3}; b.rot = {4, 5, 6}; b.scale = {14, 14, 14}; b.order = -1;
        auto d = b.encode(); Reader r(d); r.num<uint8_t>(); const auto o = Burst::decode(r); CHECK(o && o->enemy == 9 && o->asset == b.asset && o->attached && o->socket == b.socket && o->pos.z == 3 && o->rot.x == 4 && o->scale.y == 14 && o->order == -1);
        for (size_t i = 1; i < d.size(); ++i) { Reader q(std::span(d).first(i)); q.num<uint8_t>(); CHECK(!Burst::decode(q)); }
        for (const char* bad : {"/Engine/X.X", "C:/x", "/Game/../x", ""}) { b.asset = bad; d = b.encode(); Reader q(d); q.num<uint8_t>(); CHECK(!Burst::decode(q)); }
        b.asset = "/Game/X.X"; b.scale = {5000, 1, 1}; d = b.encode(); { Reader q(d); q.num<uint8_t>(); CHECK(!Burst::decode(q)); }
    }
    { // enemy targeting
        using C = std::array<Candidate, 4>; Threat t;
        CHECK(t.pick(C{}, 0) == -1); CHECK(t.pick(C{{{true, 2000}, {true, 500}}}, 1) == 1); // the nearer one, not the host
        CHECK(t.pick(C{{{true, 480}, {true, 500}}}, 5) == 1);                              // no flicker over 20 cm
        t.hit(0, 0.2f, 6); CHECK(t.pick(C{{{true, 900}, {true, 500}}}, 6) == 0);           // the one who hurt it
        CHECK(t.pick(C{{{false, 900}, {true, 500}}}, 6.1) == 1);                           // a downed target is left at once
        t.hit(0, 0.2f, 10); CHECK(t.pick(C{{{true, 3000}, {true, 300}}}, 60) == 1);        // old damage fades
    }
    { // the real socket on this PC
        CHECK(parseEndpoint("192.168.1.20", 27800)->port == 27800); CHECK(parseEndpoint("10.0.0.1:99", 1)->port == 99);
        for (auto* bad : {"", "abc", "1.2.3", "1.2.3.4:", "1.2.3.4:70000", "1.2.3.4:5x"}) CHECK(!parseEndpoint(bad, 1));
        UdpSocket hs, as; CHECK(hs.open(0, true) && as.open(0, true)); Session h(hs), a(as); h.random = a.random = secureRandom; int got = 0;
        h.onMessage = [&](int, std::span<const uint8_t> d) { got += d.size() == 4; };
        h.host(cfg("Host")); a.join(cfg("Ann"), {0x7F000001, hs.port()}, 0); bool sent = false;
        for (int i = 0; i < 200 && !got; ++i) { h.update(i * 0.01); a.update(i * 0.01); if (a.state() == Session::State::Joined && !sent) { a.send(msg(1), true); sent = true; } std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
        CHECK(got == 1);
    }
    std::printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
