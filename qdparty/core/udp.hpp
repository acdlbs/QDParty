// A non-blocking UDP socket for Session, and "address:port" parsing.
#pragma once
#include "session.hpp"
#include <functional>
#include <random>
namespace qdp {
class UdpSocket final : public Datagrams {
public:
    UdpSocket();
    ~UdpSocket() override;
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;
    bool open(uint16_t port, bool loopbackOnly = false); // port 0: any free port
    void close();
    uint16_t port() const;
    void send(const Endpoint& to, std::span<const uint8_t> data) override;
    bool receive(Endpoint& from, Bytes& data) override;
private:
    uintptr_t s;
    bool started = false;
};
// Passes datagrams on late and drops some, to test with a connection worse than two copies on one PC have.
class BadConnection final : public Datagrams {
public:
    explicit BadConnection(Datagrams& real) : net(real) {}
    double lag = 0, jitter = 0, loss = 0; // seconds, seconds, share; each way
    bool cut = false; // nothing gets through, either way
    std::function<double()> clock;
    void send(const Endpoint& to, std::span<const uint8_t> data) override {
        if (cut) return;
        if (lag <= 0 && jitter <= 0 && loss <= 0) return net.send(to, data);
        if (chance(rng) < loss) return;
        late.push_back({clock() + lag + jitter * chance(rng), to, Bytes(data.begin(), data.end())});
    }
    bool receive(Endpoint& from, Bytes& data) override { flush(); while (net.receive(from, data)) if (!cut) return true; return false; }
    void flush() { if (late.empty()) return; const double now = clock(); std::erase_if(late, [&](const Late& l) { if (l.due > now) return false; net.send(l.to, l.data); return true; }); }
private:
    struct Late { double due; Endpoint to; Bytes data; };
    Datagrams& net;
    std::vector<Late> late;
    std::mt19937 rng{7};
    std::uniform_real_distribution<> chance{0, 1};
};
std::optional<Endpoint> parseEndpoint(const std::string& text, uint16_t defaultPort);
uint64_t secureRandom();
} // namespace qdp
