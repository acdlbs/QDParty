// Host/join sessions for up to four players over datagrams. The host is player 0 and relays for the others.
// No sockets or clocks in here: the caller passes both in, so tests can simulate loss, delay and reordering.
#pragma once
#include "wire.hpp"
#include <array>
#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <string_view>

namespace qdp {
struct Endpoint {
    uint32_t ip = 0;   // host byte order
    uint16_t port = 0;
    bool operator==(const Endpoint&) const = default;
};

class Datagrams {
public:
    virtual ~Datagrams() = default;
    virtual void send(const Endpoint& to, std::span<const uint8_t> data) = 0;
    virtual bool receive(Endpoint& from, Bytes& data) = 0; // false when nothing is waiting
};

constexpr int kMaxPlayers = 4;
constexpr size_t kMaxPayload = 1100;
constexpr uint16_t kProtocol = 12;
constexpr size_t kMaxName = 24; // bytes

// A name as it can be sent and drawn: whole UTF-8 characters only, no line breaks or other control characters, no spaces around it.
std::string tidyName(std::string_view raw);

class Session {
public:
    enum class State { Idle, Hosting, Joining, Joined, Failed };
    struct Config {
        std::string name = "Player";
        std::string key;        // join key; a host never answers a wrong one
        std::string gameBuild;  // must match on both PCs
        double timeout = 10.0;  // seconds without a packet before a player counts as gone
    };
    // from: player number. Unreliable messages may be lost or overtake each other, but none arrives twice.
    std::function<void(int from, std::span<const uint8_t> data)> onMessage;
    std::function<void(int player, const std::string& name)> onJoin;
    std::function<void(int player)> onLeave;
    std::function<uint64_t()> random; // must be unpredictable; required

    explicit Session(Datagrams& net) : net(net) {}

    void host(Config c);
    void join(Config c, Endpoint hostAt, double now);
    void leave();
    void update(double now);
    // to: a player number, or -1 for everyone else
    void send(std::span<const uint8_t> data, bool reliable, int to = -1);

    State state() const { return st; }
    int self() const { return me; }
    const std::string& error() const { return err; }
    bool lost() const { return cutOff; } // failed because the host was not heard any more; coming back may work
    const std::map<int, std::string>& players() const { return names; }
    struct Traffic { uint64_t out = 0, in = 0, expected = 0, arrived = 0; }; // bytes; and unreliable packets, to know the loss
    const Traffic& traffic() const { return total; }
    double ping(int player) const { auto i = peers.find(st == State::Hosting ? player : 0); return i == peers.end() ? 0 : i->second.rtt; }

private:
    struct Peer {
        Endpoint at;
        uint64_t token = 0, nonce = 0;
        double lastHeard = 0, lastPing = -1, rtt = 0.1;
        bool measured = false;
        uint32_t sendSeq = 0;
        std::array<uint32_t, kMaxPlayers> recvSeq{}; // newest unreliable packet, per original sender
        std::array<uint64_t, kMaxPlayers> recvOlder{};       // which of the 64 before it came too
        std::array<uint32_t, kMaxPlayers> relaySeq{};
        uint32_t relOut = 0, relIn = 0;
        struct Pending { uint32_t seq; Bytes data; double sentAt; int again = 0; };
        std::deque<Pending> pending;
        std::map<uint32_t, Bytes> early; // reliable packets that came before one they follow
        bool ackDue = false;
    };
    enum class Kind : uint8_t { Hello = 1, Welcome, Reject, Unreliable, Reliable, Ack, Ping, Pong, Bye };

    Datagrams& net;
    Traffic total;
    Config cfg;
    State st = State::Idle;
    std::string err;
    bool cutOff = false;
    int me = 0;
    double clock = 0, joinStarted = 0, lastHello = -1;
    uint64_t myNonce = 0;
    Endpoint hostAt;
    std::map<int, Peer> peers; // host: every joined player; joined: only player 0
    std::map<int, std::string> names;

    static Writer header(Kind k, uint64_t token);
    void transmit(Peer& p, Kind k, std::span<const uint8_t> body);
    void queueReliable(Peer& p, int from, int kind, std::span<const uint8_t> data);
    void sendUnreliable(Peer& p, int from, std::span<const uint8_t> data);
    void handle(const Endpoint& from, std::span<const uint8_t> packet);
    void handleHello(const Endpoint& from, Reader& r);
    void deliver(int peerId, Reader& r, bool reliable);
    void drop(int player, bool tell);
    void fail(std::string why);
    void reset();
};
} // namespace qdp
