// A non-blocking UDP socket for Session, and "address:port" parsing.
#pragma once
#include "session.hpp"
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
std::optional<Endpoint> parseEndpoint(const std::string& text, uint16_t defaultPort);
uint64_t secureRandom();
} // namespace qdp
