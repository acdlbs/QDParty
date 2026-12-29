#include "udp.hpp"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#include <bcrypt.h>
#include <charconv>
#include <stdexcept>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "bcrypt.lib")
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif

namespace qdp {
UdpSocket::UdpSocket() : s(INVALID_SOCKET) { WSADATA d; started = WSAStartup(MAKEWORD(2, 2), &d) == 0; }
UdpSocket::~UdpSocket() { close(); if (started) WSACleanup(); }
void UdpSocket::close() { if (s != INVALID_SOCKET) closesocket(s); s = INVALID_SOCKET; }

bool UdpSocket::open(uint16_t port, bool loopbackOnly) {
    close();
    s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return false;
    u_long nonBlocking = 1; ioctlsocket(s, FIONBIO, &nonBlocking);
    BOOL off = FALSE; DWORD n = 0; // without this, one unreachable peer makes recvfrom fail for all of them
    WSAIoctl(s, SIO_UDP_CONNRESET, &off, sizeof off, nullptr, 0, &n, nullptr, nullptr);
    const int room = 1 << 20; // what arrives while the game is busy loading must not push out the rest
    setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&room), sizeof room);
    setsockopt(s, SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&room), sizeof room);
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(loopbackOnly ? INADDR_LOOPBACK : INADDR_ANY);
    if (bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) { close(); return false; }
    return true;
}
uint16_t UdpSocket::port() const {
    sockaddr_in a{}; int n = sizeof a;
    return getsockname(s, reinterpret_cast<sockaddr*>(&a), &n) == 0 ? ntohs(a.sin_port) : 0;
}
void UdpSocket::send(const Endpoint& to, std::span<const uint8_t> data) {
    if (s == INVALID_SOCKET) return;
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(to.port); a.sin_addr.s_addr = htonl(to.ip);
    sendto(s, reinterpret_cast<const char*>(data.data()), static_cast<int>(data.size()), 0, reinterpret_cast<sockaddr*>(&a), sizeof a);
}
bool UdpSocket::receive(Endpoint& from, Bytes& data) {
    if (s == INVALID_SOCKET) return false;
    data.resize(2048);
    sockaddr_in a{}; int n = sizeof a;
    const int got = recvfrom(s, reinterpret_cast<char*>(data.data()), static_cast<int>(data.size()), 0, reinterpret_cast<sockaddr*>(&a), &n);
    if (got < 0) { data.clear(); return WSAGetLastError() == WSAEMSGSIZE; } // too large: skip it, keep reading
    data.resize(static_cast<size_t>(got));
    from = {ntohl(a.sin_addr.s_addr), ntohs(a.sin_port)};
    return true;
}
std::optional<Endpoint> parseEndpoint(const std::string& text, uint16_t defaultPort) {
    const auto colon = text.find(':');
    Endpoint e; e.port = defaultPort;
    if (colon != std::string::npos) {
        const char* b = text.data() + colon + 1; const char* end = text.data() + text.size();
        const auto [p, ec] = std::from_chars(b, end, e.port);
        if (ec != std::errc{} || p != end || e.port == 0) return std::nullopt;
    }
    in_addr a{};
    if (inet_pton(AF_INET, text.substr(0, colon).c_str(), &a) != 1) return std::nullopt;
    e.ip = ntohl(a.s_addr);
    return e;
}
uint64_t secureRandom() {
    uint64_t v = 0;
    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(&v), sizeof v, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) throw std::runtime_error("no system random source");
    return v;
}
} // namespace qdp
