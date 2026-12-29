#include "../core/messages.hpp"
#include "../core/motion.hpp"
#include "../core/laststand.hpp"
#include "../core/threat.hpp"
#include "../core/udp.hpp"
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
    { // heavy loss, reordering, repeats: reliable is complete and in order; unreliable never goes backwards
        Net n; n.loss = 0.3; n.jitter = 0.1; n.repeat = 0.1; Player h(n, 1), a(n, 2);
        h.s.host(cfg("Host")); a.s.join(cfg("Ann"), {1, 27800}, 0); run(n, {&h, &a}, 5); CHECK(a.s.state() == Session::State::Joined);
        for (uint32_t i = 0; i < 300; ++i) { h.s.send(msg(i), true); h.s.send(msg(100000 + i), false); run(n, {&h, &a}, 1 / 30.); }
        run(n, {&h, &a}, 30);
        uint32_t rel = 0, un = 0, lastUn = 0; bool order = true;
        for (auto& [f, d] : a.got) { const auto v = val(d); if (v < 100000) order &= v == rel++; else { order &= v > lastUn; lastUn = v; ++un; } }
        CHECK(rel == 300); CHECK(order); CHECK(un > 100 && un < 300);
    }
    { // refusals and strangers
        Net n; Player h(n, 1), a(n, 2), b(n, 3), c(n, 4), d(n, 5), e(n, 6);
        h.s.host(cfg("Host"));
        a.s.join(cfg("x", "WRONG"), {1, 27800}, 0); run(n, {&h, &a}, 13); CHECK(a.s.state() == Session::State::Failed && h.s.players().size() == 1);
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
            auto e = EnemyHit{9, v}.encode(); Reader q(e); q.num<uint8_t>(); CHECK(EnemyHit::decode(q).has_value() == (v == 12.5f)); }
    }
    { // animations
        EnemyAnim a{1.5, 7, "/Game/Enemies/Mossy/Attack_Montage.Attack_Montage", 0.2f, 1.f}; auto d = a.encode(); Reader r(d); r.num<uint8_t>(); auto o = EnemyAnim::decode(r);
        CHECK(o && o->montage == a.montage && o->sent == 1.5); CHECK(!EnemyAnim::allowed("/Game/UI/Menu.Menu")); CHECK(EnemyAnim::allowed(""));
    }
    { // teammate movement
        Interpolator i; for (int k = 0; k <= 20; ++k) i.push({k * 0.05, {k * 10.f, 0, 0}, {200, 0, 0}, k % 2 ? -179.f : 179.f});
        Interpolator::Sample o; CHECK(i.sample(0.525, o) && std::abs(o.pos.x - 105) < 0.5f && std::abs(o.yaw) > 178.9f && std::abs(o.vel.x - 200) < 1);
        CHECK(i.sample(9, o) && o.pos.x <= 241 && o.vel.x == 0); // stops soon after the last state instead of flying on
        i.push({9.5, {500, 0, 0}, {}, 0}); i.push({9.53, {800, 0, 0}, {}, 0}); CHECK(i.sample(9.515, o) && o.pos.x == 800); // 3 m in a moment: moved, not walked
        i.push({10, {90000, 0, 0}, {}, 0}); CHECK(i.sample(10, o) && o.pos.x == 90000);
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
        e = E::None; t = 100; s.fall(t, true); run(19, 0, true); CHECK(e == E::None); run(2, 0, true); CHECK(e == E::Died); // less time the second time
        e = E::None; t = 200; s.fall(t, true); run(1, 0, false); CHECK(e == E::Died); // nobody left
        s.rested(); e = E::None; t = 300; s.fall(t, true); run(28, 0, true); CHECK(e == E::None);
    }
    { // the level
        for (const int32_t n : {0, 63, 64, -1}) { auto d = WorldChange{1, 2, n, 5}.encode(); Reader r(d); r.num<uint8_t>(); CHECK(WorldChange::decode(r).has_value() == (n == 0 || n == 63)); }
    }
    { // shots
        ShotSpawn s{2.5, 7, 9, 11, "/Game/Enemies/Shared/A.A_C", {1, 2, 3}, {4, 5, 6}, 17}; auto d = s.encode(); Reader r(d); r.num<uint8_t>(); auto o = ShotSpawn::decode(r);
        CHECK(o && o->sent == 2.5 && o->enemy == 11 && o->vel.z == 6 && o->damage == 17);
        ShotStates b; b.sent = 3; for (uint32_t k = 0; k < ShotStates::kMax; ++k) b.shots.push_back({k, {float(k), 0, 0}, {}}); auto e = b.encode(); Reader q(e); q.num<uint8_t>(); auto u = ShotStates::decode(q);
        CHECK(u && u->shots.size() == ShotStates::kMax && u->shots[9].pos.x == 9 && e.size() < 1200);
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
