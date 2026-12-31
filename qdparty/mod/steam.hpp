// The Steam library the game has loaded: the connection, invitations and friends.
#pragma once
#include "../core/steam.hpp"
#include <functional>

namespace qdp {
class Steam {
public:
    ~Steam();
    // Finds the library the game uses. False if the game runs without Steam.
    bool start(SteamLink& link);
    bool running() const { return started; }
    uint64_t self() const { return me; }
    std::string name() const; // what the player is called on Steam; empty without it
    std::function<void(const std::string& connect)> onInvitation; // the player accepted a friend's invitation
    struct Friend { uint64_t id = 0; std::string name; bool playing = false; }; // playing: this game
    std::vector<Friend> friends() const;  // those online, the ones in this game first
    bool invite(uint64_t who, const std::string& connect);
    std::string status() const; // for the log: no names, no ids
private:
    template <class R, class... A> bool find(R (*&f)(A...), const char* name);
    void* library = nullptr;
    void *people = nullptr, *listener[2]{};
    bool started = false;
    uint64_t me = 0;
    uint32_t app = 0;
    void (*unregister)(void*) = nullptr;
    int (*countFriends)(void*, int) = nullptr;
    uint64_t (*friendAt)(void*, int, int) = nullptr;
    const char* (*nameOf)(void*, uint64_t) = nullptr;
    const char* (*ownName)(void*) = nullptr;
    int (*stateOf)(void*, uint64_t) = nullptr;
    bool (*gameOf)(void*, uint64_t, void*) = nullptr;
    bool (*inviteUser)(void*, uint64_t, const char*) = nullptr;
};
} // namespace qdp
