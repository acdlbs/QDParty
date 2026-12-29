// Session traffic through Steam's relays, so that nobody has to open a port. A Steam user is given a made-up
// Endpoint (0.0.0.n), and Session does not notice the difference. Steam's functions are passed in: the game has its
// library loaded already, and tests use a pretend one.
#pragma once
#include "session.hpp"
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>

namespace qdp {
// Steam's flat C interface, as far as it is needed. Layouts from the public Steamworks SDK 1.63.
struct SteamApi {
    struct Identity { int32_t type = 0, size = 0; uint8_t data[128]{}; }; // SteamNetworkingIdentity
    struct Message { void* data; int32_t size; uint32_t connection; Identity peer; int64_t userData, received, number; void (*freeData)(Message*); void (*release)(Message*); int32_t channel, flags; int64_t user; uint16_t lane, pad; };
    static_assert(sizeof(Identity) == 136 && offsetof(Message, peer) == 16 && offsetof(Message, release) == 184);
    void* messages = nullptr;
    int (*send)(void* self, const Identity& to, const void* data, uint32_t size, int flags, int channel) = nullptr;
    int (*receive)(void* self, int channel, Message** out, int most) = nullptr;
    bool (*accept)(void* self, const Identity& who) = nullptr;
    bool (*close)(void* self, const Identity& who) = nullptr;
    void (*setId)(Identity* who, uint64_t id) = nullptr;
    uint64_t (*getId)(const Identity* who) = nullptr;
    bool complete() const { return messages && send && receive && accept && close && setId && getId; }
};

class SteamLink final : public Datagrams {
public:
    explicit SteamLink(Datagrams& other) : net(other) {} // everything that is not a Steam user goes there
    void use(const SteamApi& a) { api = a; }
    bool ready() const { return api.complete(); }
    static bool isSteam(const Endpoint& e) { return e.ip != 0 && e.ip < 256; }
    // The address that stands for this user from now on; nothing when Steam is not there or too many are known.
    std::optional<Endpoint> endpointOf(uint64_t user) {
        if (!ready() || user == 0) return std::nullopt;
        for (size_t i = 0; i < users.size(); ++i) if (users[i] == user) return Endpoint{static_cast<uint32_t>(i + 1), 1};
        if (users.size() >= 200) return std::nullopt;
        users.push_back(user);
        return Endpoint{static_cast<uint32_t>(users.size()), 1};
    }
    // Someone wants to talk. A host lets them (the join key decides about the rest); a player only their host.
    bool requested(uint64_t user) {
        if (!ready() || !(open || (expected && expected == user))) return false;
        SteamApi::Identity who; api.setId(&who, user);
        return api.accept(api.messages, who);
    }
    bool open = false;      // hosting
    uint64_t expected = 0;  // joining this user
    void closeAll() {
        if (ready()) for (const auto u : users) { SteamApi::Identity who; api.setId(&who, u); api.close(api.messages, who); }
        users.clear(); open = false; expected = 0;
    }
    void send(const Endpoint& to, std::span<const uint8_t> data) override {
        if (!isSteam(to)) return net.send(to, data);
        if (!ready() || to.ip > users.size()) return;
        SteamApi::Identity who; api.setId(&who, users[to.ip - 1]);
        api.send(api.messages, who, data.data(), static_cast<uint32_t>(data.size()), 1 | 32, kChannel); // no nagle; reopen when broken
    }
    bool receive(Endpoint& from, Bytes& data) override {
        while (ready()) {
            SteamApi::Message* m = nullptr;
            if (api.receive(api.messages, kChannel, &m, 1) < 1 || !m) break;
            const uint64_t user = api.getId(&m->peer);
            const bool fine = m->data && m->size > 0 && m->size <= 2000 && (open || user == expected);
            const auto at = fine ? endpointOf(user) : std::nullopt;
            if (at) { from = *at; const auto* p = static_cast<const uint8_t*>(m->data); data.assign(p, p + m->size); }
            if (m->release) m->release(m);
            if (at) return true;
        }
        while (net.receive(from, data)) if (!isSteam(from)) return true; // no real packet may pass for a Steam user's
        return false;
    }
private:
    static constexpr int kChannel = 27;
    Datagrams& net;
    SteamApi api;
    std::vector<uint64_t> users;
};

// What a player gives a friend to join: "QDPARTY-<Steam ID>-<key>" or "address:port key". Taken from the clipboard,
// a Steam invitation or the command line, so read with care.
struct Invitation {
    uint64_t steam = 0;
    std::string address, key;
    static bool goodKey(const std::string& k) { return k.size() >= 4 && k.size() <= 32 && std::all_of(k.begin(), k.end(), [](unsigned char c) { return std::isalnum(c); }); }
    std::string text() const { return steam ? "QDPARTY-" + std::to_string(steam) + "-" + key : address + " " + key; }
    static std::optional<Invitation> read(std::string s) {
        if (s.size() > 2000) return std::nullopt;
        Invitation i;
        if (const auto at = s.find("QDPARTY-"); at != std::string::npos) {
            size_t p = at + 8; int digits = 0;
            for (; p < s.size() && std::isdigit(static_cast<unsigned char>(s[p])); ++p) if (++digits <= 19) i.steam = i.steam * 10 + static_cast<uint64_t>(s[p] - '0');
            if (digits < 5 || digits > 19 || p >= s.size() || s[p] != '-') return std::nullopt;
            for (++p; p < s.size() && std::isalnum(static_cast<unsigned char>(s[p])); ++p) i.key += s[p];
            return i.steam && goodKey(i.key) ? std::optional(i) : std::nullopt;
        }
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
        const auto start = s.find_first_not_of(" \t\r\n"); if (start == std::string::npos) return std::nullopt;
        s = s.substr(start);
        const auto gap = s.find_first_of(" \t"); if (gap == std::string::npos || gap > 60) return std::nullopt;
        i.address = s.substr(0, gap); i.key = s.substr(s.find_first_not_of(" \t", gap));
        return goodKey(i.key) && i.address.find('.') != std::string::npos ? std::optional(i) : std::nullopt;
    }
};
} // namespace qdp
