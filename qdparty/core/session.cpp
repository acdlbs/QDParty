#include "session.hpp"
#include <algorithm>

namespace qdp {
namespace {
constexpr uint32_t kMagic = 0x31504451; // "QDP1"
constexpr double kHelloEvery = 0.5, kJoinFor = 25.0, kPingEvery = 1.0;
constexpr size_t kMaxPending = 2048;
constexpr uint32_t kEarlyWindow = 256;
enum Inner { User = 0, PlayerJoined = 1, PlayerLeft = 2 };
bool newer(uint32_t a, uint32_t b) { return static_cast<int32_t>(a - b) > 0; }
}

std::string tidyName(std::string_view raw) {
    std::string out;
    for (size_t i = 0; i < raw.size();) {
        const auto c = static_cast<uint8_t>(raw[i]);
        const size_t n = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
        bool whole = n && i + n <= raw.size();
        for (size_t k = 1; whole && k < n; ++k) whole = (static_cast<uint8_t>(raw[i + k]) & 0xC0) == 0x80;
        if (!whole) { ++i; continue; }
        if (out.size() + n > kMaxName) break;
        if (c >= 0x20 && c != 0x7F && !(c == ' ' && out.empty())) out += raw.substr(i, n);
        i += n;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

Writer Session::header(Kind k, uint64_t token) { Writer w; w.num(kMagic); w.num(static_cast<uint8_t>(k)); w.num(token); return w; }

void Session::reset() { peers.clear(); names.clear(); st = State::Idle; me = 0; err.clear(); cutOff = false; lastHello = -1; }

void Session::host(Config c) { leave(); reset(); cfg = std::move(c); st = State::Hosting; names[0] = cfg.name; }

void Session::join(Config c, Endpoint at, double now) {
    leave(); reset(); cfg = std::move(c); hostAt = at; myNonce = random(); clock = joinStarted = now; lastHello = -1; st = State::Joining;
}

void Session::leave() {
    for (auto& [id, p] : peers) for (int i = 0; i < 3; ++i) transmit(p, Kind::Bye, {}); // repeated: it may be lost
    reset();
}

void Session::fail(std::string why) { peers.clear(); names.clear(); st = State::Failed; err = std::move(why); }

void Session::transmit(Peer& p, Kind k, std::span<const uint8_t> body) {
    Writer w = header(k, p.token); w.raw(body); total.out += w.out.size(); net.send(p.at, w.out);
}

void Session::sendUnreliable(Peer& p, int from, std::span<const uint8_t> data) {
    Writer w; w.num(static_cast<uint8_t>(from)); w.num(++p.relaySeq[static_cast<size_t>(from)]); w.raw(data);
    transmit(p, Kind::Unreliable, w.out);
}

void Session::queueReliable(Peer& p, int from, int kind, std::span<const uint8_t> data) {
    if (p.pending.size() >= kMaxPending) { p.lastHeard = -1e9; return; } // hopelessly behind: times out on the next update
    Writer w; w.num(++p.relOut); w.num(static_cast<uint8_t>(kind)); w.num(static_cast<uint8_t>(from)); w.raw(data);
    p.pending.push_back({p.relOut, w.out, clock});
    transmit(p, Kind::Reliable, w.out);
}

void Session::send(std::span<const uint8_t> data, bool reliable, int to) {
    if ((st != State::Hosting && st != State::Joined) || data.empty() || data.size() > kMaxPayload) return;
    if (st == State::Joined) { // everything goes through the host
        Writer w; w.num(static_cast<int8_t>(to)); w.raw(data);
        auto& h = peers.begin()->second;
        reliable ? queueReliable(h, me, User, w.out) : sendUnreliable(h, me, w.out);
        return;
    }
    for (auto& [id, p] : peers) if (to < 0 || to == id) {
        Writer w; w.num(static_cast<int8_t>(id)); w.raw(data);
        reliable ? queueReliable(p, 0, User, w.out) : sendUnreliable(p, 0, w.out);
    }
}

void Session::drop(int player, bool tell) {
    if (!peers.erase(player)) return;
    names.erase(player);
    if (onLeave) onLeave(player);
    if (tell) for (auto& [id, p] : peers) { const uint8_t b = static_cast<uint8_t>(player); queueReliable(p, 0, PlayerLeft, {&b, 1}); }
}

void Session::update(double now) {
    clock = now;
    Endpoint from; Bytes data;
    for (int i = 0; i < 2000 && net.receive(from, data); ++i) handle(from, data);

    if (st == State::Joining) {
        if (now - joinStarted > kJoinFor) return fail("No answer from the host. Check the address, the join key and the firewall.");
        if (now - lastHello >= kHelloEvery) {
            lastHello = now;
            Writer w = header(Kind::Hello, 0);
            w.num(kProtocol); w.num(myNonce); w.str(cfg.key, 32); w.str(cfg.gameBuild, 64); w.str(cfg.name, kMaxName);
            net.send(hostAt, w.out);
        }
        return;
    }
    std::vector<int> gone;
    for (auto& [id, p] : peers) {
        if (now - p.lastHeard > cfg.timeout) { gone.push_back(id); continue; }
        const double resend = std::clamp(p.rtt * 1.5, 0.05, 0.5);
        const bool calm = p.pending.size() < 40;
        int budget = 32;
        for (auto& m : p.pending) {
            if (!budget) break;
            // A small one goes out a second time almost at once: everything after a lost one has to wait for it, and
            // finding out takes a round trip. After that ever more slowly, not to choke a connection that is stuck.
            const double wait = m.again == 0 ? (calm && m.data.size() < 400 ? std::min(0.03, resend) : resend) : std::min(resend * (1 << std::min(m.again - 1, 4)), 1.0);
            if (now - m.sentAt >= wait) { m.sentAt = now; ++m.again; transmit(p, Kind::Reliable, m.data); --budget; }
        }
        if (p.ackDue) { p.ackDue = false; Writer w; w.num(p.relIn); transmit(p, Kind::Ack, w.out); }
        if (now - p.lastPing >= kPingEvery) { p.lastPing = now; Writer w; w.num(now); transmit(p, Kind::Ping, w.out); }
    }
    for (int id : gone) {
        if (st == State::Joined) { fail("The connection to the host was lost."); cutOff = true; return; }
        drop(id, true);
    }
}

void Session::handleHello(const Endpoint& from, Reader& r) {
    const auto protocol = r.num<uint16_t>(); const auto nonce = r.num<uint64_t>();
    const auto key = r.str(32), build = r.str(64), name = r.str(kMaxName);
    if (!r.done() || key != cfg.key) return; // silence: do not reveal a session to someone without the key
    auto reject = [&](const char* why) { Writer w = header(Kind::Reject, nonce); w.str(why, 200); net.send(from, w.out); };
    if (protocol != kProtocol) return reject("The host has a different version of the mod.");
    if (build != cfg.gameBuild) return reject("The host has a different version of the game.");
    int id = 0;
    for (auto& [i, p] : peers) if (p.nonce == nonce && p.at == from) id = i; // our Welcome was lost: answer again
    if (!id) for (auto& [i, p] : peers) if (p.at == from && clock - p.lastHeard > 1) { drop(i, true); break; } // the same player, back after a break
    const bool isNew = !id;
    if (isNew) {
        for (int i = 1; i < kMaxPlayers && !id; ++i) if (!peers.count(i)) id = i;
        if (!id) return reject("The session is full.");
        Peer p; p.at = from; p.token = random(); p.nonce = nonce; p.lastHeard = clock;
        peers[id] = std::move(p);
        names[id] = name.empty() ? "Player " + std::to_string(id + 1) : name;
    }
    Peer& p = peers[id];
    Writer w = header(Kind::Welcome, nonce); w.num(p.token); w.num(static_cast<uint8_t>(id)); w.str(cfg.name, kMaxName);
    net.send(from, w.out);
    if (!isNew) return;
    for (auto& [other, q] : peers) if (other != id) {
        Writer a; a.num(static_cast<uint8_t>(id)); a.str(names[id], kMaxName); queueReliable(q, 0, PlayerJoined, a.out);
        Writer b; b.num(static_cast<uint8_t>(other)); b.str(names[other], kMaxName); queueReliable(p, 0, PlayerJoined, b.out);
    }
    if (onJoin) onJoin(id, names[id]);
}

void Session::handle(const Endpoint& from, std::span<const uint8_t> packet) {
    Reader r(packet);
    if (r.num<uint32_t>() != kMagic) return;
    const auto kind = static_cast<Kind>(r.num<uint8_t>());
    const auto token = r.num<uint64_t>();
    if (!r.ok) return;
    if (kind == Kind::Hello) { if (st == State::Hosting) handleHello(from, r); return; }
    if (st == State::Joining) {
        if (!(from == hostAt) || token != myNonce) return;
        if (kind == Kind::Reject) { auto why = r.str(200); if (r.done()) fail(why); return; }
        if (kind != Kind::Welcome) return;
        Peer h; h.at = from; h.token = r.num<uint64_t>(); h.lastHeard = clock;
        const int id = r.num<uint8_t>(); const auto hostName = r.str(kMaxName);
        if (!r.done() || id < 1 || id >= kMaxPlayers) return;
        me = id; peers[0] = std::move(h); names[0] = hostName; names[me] = cfg.name; st = State::Joined;
        if (onJoin) onJoin(0, hostName);
        return;
    }
    int id = -1;
    for (auto& [i, p] : peers) if (p.at == from && p.token == token) id = i; // both must match
    if (id < 0) return;
    Peer& p = peers[id];
    p.lastHeard = clock;
    total.in += packet.size();
    switch (kind) {
    case Kind::Ping: transmit(p, Kind::Pong, r.rest()); break;
    case Kind::Pong: { const double t = r.num<double>(); if (r.done() && t <= clock && clock - t < 10) { p.rtt = p.measured ? p.rtt * 0.8 + (clock - t) * 0.2 : clock - t; p.measured = true; } break; }
    case Kind::Ack: { const auto a = r.num<uint32_t>(); if (r.done()) while (!p.pending.empty() && !newer(p.pending.front().seq, a)) p.pending.pop_front(); break; }
    case Kind::Bye: if (st == State::Joined) fail("The host ended the session."); else drop(id, true); break;
    case Kind::Unreliable: deliver(id, r, false); break;
    case Kind::Reliable: {
        const auto seq = r.num<uint32_t>();
        if (!r.ok) return;
        p.ackDue = true;
        if (!newer(seq, p.relIn) || seq - p.relIn > kEarlyWindow) return; // a repeat, or absurdly far ahead
        const auto body = r.rest();
        p.early.try_emplace(seq, body.begin(), body.end());
        // Deliver everything that is now in order. A callback may end the session, so look the peer up each time.
        for (;;) {
            auto it = peers.find(id);
            if (it == peers.end() || it->second.token != token) return;
            auto next = it->second.early.find(it->second.relIn + 1);
            if (next == it->second.early.end()) return;
            const Bytes data = std::move(next->second);
            it->second.early.erase(next);
            ++it->second.relIn;
            Reader inner(data);
            deliver(id, inner, true);
        }
    }
    default: break;
    }
}

void Session::deliver(int peerId, Reader& r, bool reliable) {
    const int inner = reliable ? r.num<uint8_t>() : User;
    int from = r.num<uint8_t>();
    if (!r.ok || from >= kMaxPlayers) return;
    if (st == State::Hosting) from = peerId; // a player can not speak for another
    if (inner == PlayerJoined || inner == PlayerLeft) {
        if (st != State::Joined) return;
        const int who = r.num<uint8_t>();
        if (!r.ok || who < 1 || who >= kMaxPlayers || who == me) return;
        if (inner == PlayerJoined) { auto n = r.str(kMaxName); if (!r.done()) return; names[who] = n; if (onJoin) onJoin(who, n); }
        else if (names.erase(who) && onLeave) onLeave(who);
        return;
    }
    if (inner != User) return;
    if (!reliable) {
        const auto seq = r.num<uint32_t>();
        auto& last = peers[peerId].recvSeq[static_cast<size_t>(from)];
        auto& older = peers[peerId].recvOlder[static_cast<size_t>(from)]; // bit 0: the one just before the newest
        if (!r.ok) return;
        if (newer(seq, last)) {
            const uint32_t on = seq - last;
            if (last && on < 1000) total.expected += on;
            if (last) ++total.arrived;
            older = on > 64 ? 0 : (on == 64 ? 0 : older << on) | uint64_t{1} << (on - 1);
            last = seq;
        } else {
            const uint32_t back = last - seq;
            if (back == 0 || back > 64 || older >> (back - 1) & 1) return; // a repeat, or too old to matter
            older |= uint64_t{1} << (back - 1);
            ++total.arrived;
        }
    }
    const int to = r.num<int8_t>();
    if (!r.ok) return;
    const auto data = r.rest();
    if (data.empty() || data.size() > kMaxPayload) return;
    if (st == State::Hosting) {
        for (auto& [id, p] : peers) if (id != peerId && (to < 0 || to == id)) {
            Writer w; w.num(static_cast<int8_t>(id)); w.raw(data);
            reliable ? queueReliable(p, from, User, w.out) : sendUnreliable(p, from, w.out);
        }
        if (to > 0) return;
    }
    if (onMessage) onMessage(from, data);
}
} // namespace qdp
