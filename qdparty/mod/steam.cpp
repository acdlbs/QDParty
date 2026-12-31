#include "steam.hpp"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace qdp {
namespace {
// Steam calls these through a table of virtual functions, so the order has to be that of the SDK's CCallbackBase.
class Callback {
public:
    virtual void Run(void* data) = 0;
    virtual void Run(void* data, bool failed, uint64_t call) = 0;
    virtual int GetCallbackSizeBytes() = 0;
protected:
    uint8_t flags = 0;
    int id = 0;
};
class Listener final : public Callback {
public:
    Listener(int size, std::function<void(void*)> f) : bytes(size), then(std::move(f)) {}
    void Run(void* data) override { then(data); }
    void Run(void* data, bool failed, uint64_t) override { if (!failed) then(data); }
    int GetCallbackSizeBytes() override { return bytes; }
private:
    int bytes;
    std::function<void(void*)> then;
};
constexpr int kJoinRequested = 337, kSessionRequested = 1251;
struct JoinRequested { uint64_t who; char connect[256]; };
struct GameInfo { uint64_t game; uint32_t ip; uint16_t port, queryPort; uint64_t lobby; };
} // namespace

template <class R, class... A> bool Steam::find(R (*&f)(A...), const char* name) {
    f = reinterpret_cast<R (*)(A...)>(GetProcAddress(static_cast<HMODULE>(library), name));
    return f != nullptr;
}

bool Steam::start(SteamLink& link) {
    if (started) return true;
    library = GetModuleHandleW(L"steam_api64.dll");
    if (!library) return false;
    void *(*messages)() = nullptr, *(*user)() = nullptr, *(*utils)() = nullptr, *(*networking)() = nullptr, *(*friendsApi)() = nullptr;
    int (*handle)() = nullptr;
    uint64_t (*idOf)(void*) = nullptr; uint32_t (*appOf)(void*) = nullptr;
    void (*relay)(void*) = nullptr; void (*listen)(void*, int) = nullptr;
    SteamApi a;
    if (!find(handle, "SteamAPI_GetHSteamUser") || handle() == 0) return false; // the library is there, but nobody started it
    if (!find(messages, "SteamAPI_SteamNetworkingMessages_SteamAPI_v002") || !find(user, "SteamAPI_SteamUser_v023") || !find(utils, "SteamAPI_SteamUtils_v010") || !find(networking, "SteamAPI_SteamNetworkingUtils_SteamAPI_v004") || !find(friendsApi, "SteamAPI_SteamFriends_v018")) return false;
    if (!find(a.send, "SteamAPI_ISteamNetworkingMessages_SendMessageToUser") || !find(a.receive, "SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel") || !find(a.accept, "SteamAPI_ISteamNetworkingMessages_AcceptSessionWithUser") || !find(a.close, "SteamAPI_ISteamNetworkingMessages_CloseSessionWithUser") || !find(a.setId, "SteamAPI_SteamNetworkingIdentity_SetSteamID64") || !find(a.getId, "SteamAPI_SteamNetworkingIdentity_GetSteamID64")) return false;
    if (!find(idOf, "SteamAPI_ISteamUser_GetSteamID") || !find(appOf, "SteamAPI_ISteamUtils_GetAppID") || !find(relay, "SteamAPI_ISteamNetworkingUtils_InitRelayNetworkAccess") || !find(listen, "SteamAPI_RegisterCallback") || !find(unregister, "SteamAPI_UnregisterCallback")) return false;
    if (!find(countFriends, "SteamAPI_ISteamFriends_GetFriendCount") || !find(friendAt, "SteamAPI_ISteamFriends_GetFriendByIndex") || !find(nameOf, "SteamAPI_ISteamFriends_GetFriendPersonaName") || !find(stateOf, "SteamAPI_ISteamFriends_GetFriendPersonaState") || !find(gameOf, "SteamAPI_ISteamFriends_GetFriendGamePlayed") || !find(inviteUser, "SteamAPI_ISteamFriends_InviteUserToGame")) return false;
    find(ownName, "SteamAPI_ISteamFriends_GetPersonaName"); // can do without
    a.messages = messages(); people = friendsApi();
    void *u = user(), *t = utils(), *n = networking();
    if (!a.messages || !people || !u || !t || !n) return false;
    me = idOf(u); app = appOf(t);
    relay(n); // connects to Steam's relays now, so that joining does not have to wait for it
    link.use(a);
    listener[0] = new Listener(sizeof(JoinRequested), [this](void* d) {
        const auto* j = static_cast<const JoinRequested*>(d);
        if (onInvitation) onInvitation(std::string(j->connect, strnlen(j->connect, sizeof j->connect)));
    });
    listener[1] = new Listener(sizeof(SteamApi::Identity), [&link, get = a.getId](void* d) { link.requested(get(static_cast<const SteamApi::Identity*>(d))); });
    listen(listener[0], kJoinRequested); listen(listener[1], kSessionRequested);
    return started = true;
}

Steam::~Steam() { for (auto* l : listener) if (l) { unregister(l); delete static_cast<Listener*>(l); } }

std::string Steam::name() const {
    const char* s = started && ownName ? ownName(people) : nullptr;
    return s ? s : "";
}

std::vector<Steam::Friend> Steam::friends() const {
    std::vector<Friend> out;
    if (!started) return out;
    const int n = countFriends(people, 4); // regular friends
    for (int i = 0; i < n && out.size() < 500; ++i) {
        Friend f; f.id = friendAt(people, i, 4);
        if (stateOf(people, f.id) == 0) continue; // offline
        if (const char* s = nameOf(people, f.id)) f.name = s;
        GameInfo g{};
        f.playing = gameOf(people, f.id, &g) && static_cast<uint32_t>(g.game & 0xFFFFFF) == app;
        out.push_back(std::move(f));
    }
    std::stable_sort(out.begin(), out.end(), [](const Friend& a, const Friend& b) { return a.playing > b.playing; });
    return out;
}

bool Steam::invite(uint64_t who, const std::string& connect) { return started && inviteUser(people, who, connect.c_str()); }
std::string Steam::status() const { return started ? "Steam is there (app " + std::to_string(app) + ")" : library ? "Steam's library is there, but not usable" : "no Steam"; }
} // namespace qdp
