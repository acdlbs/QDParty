// The game messages carried by a Session. Every decode validates the whole message.
#pragma once
#include "wire.hpp"
#include <algorithm>
#include <optional>

namespace qdp {
constexpr float kWorldLimit = 4'000'000.f; // 40 km: anything further is a bad packet
inline bool sane(Vec3 v) { return std::abs(v.x) < kWorldLimit && std::abs(v.y) < kWorldLimit && std::abs(v.z) < kWorldLimit; }

enum class Msg : uint8_t { PlayerState = 1, ShotSpawn, ShotStates, ShotEnd, Enemies, Hurt, EnemyHit, EnemyAnim, WorldChange };

struct PlayerState {
    double sent = 0;    // the sender's clock
    uint32_t level = 0; // hash of the level's name: players in different levels do not see each other
    Vec3 pos, vel;
    float yaw = 0, pitch = 0, health = 0, maxHealth = 0;
    bool down = false;  // waiting for a teammate
    float raise = 0;    // how far a teammate has got, 0 to 1
    bool falling = false;
    uint32_t attacks = 0; // counts up with every attack
    Bytes encode() const {
        Writer w; w.num(static_cast<uint8_t>(Msg::PlayerState)); w.num(sent); w.num(level); w.vec(pos); w.vec(vel);
        w.num(yaw); w.num(pitch); w.num(health); w.num(maxHealth); w.num(static_cast<uint8_t>(down)); w.num(raise); w.num(static_cast<uint8_t>(falling)); w.num(attacks); return w.out;
    }
    static std::optional<PlayerState> decode(Reader& r) {
        PlayerState s; s.sent = r.num<double>(); s.level = r.num<uint32_t>(); s.pos = r.vec(); s.vel = r.vec();
        s.yaw = r.num<float>(); s.pitch = r.num<float>(); s.health = r.num<float>(); s.maxHealth = r.num<float>();
        s.down = r.num<uint8_t>() != 0; s.raise = r.num<float>(); s.falling = r.num<uint8_t>() != 0; s.attacks = r.num<uint32_t>();
        if (!r.done() || !sane(s.pos) || !sane(s.vel)) return std::nullopt;
        return s;
    }
};

struct ShotSpawn {
    double sent = 0;
    uint32_t id = 0, level = 0, enemy = 0; // enemy: whose shot it is, 0 if unknown
    std::string cls; // Blueprint class path; must be a game enemy projectile
    Vec3 pos, vel;
    float damage = 0;
    Bytes encode() const {
        Writer w; w.num(static_cast<uint8_t>(Msg::ShotSpawn)); w.num(sent); w.num(id); w.num(level); w.num(enemy); w.str(cls, 200); w.vec(pos); w.vec(vel); w.num(damage);
        return w.out;
    }
    static bool allowedClass(const std::string& c) {
        // Only game Blueprint classes from the enemy folder, so a peer can not make this game load or spawn anything else.
        return c.starts_with("/Game/Enemies/") && c.ends_with("_C") && c.find("..") == std::string::npos &&
               std::all_of(c.begin(), c.end(), [](unsigned char ch) { return std::isalnum(ch) || ch == '/' || ch == '_' || ch == '.' || ch == '-'; });
    }
    static std::optional<ShotSpawn> decode(Reader& r) {
        ShotSpawn s; s.sent = r.num<double>(); s.id = r.num<uint32_t>(); s.level = r.num<uint32_t>(); s.enemy = r.num<uint32_t>(); s.cls = r.str(200); s.pos = r.vec(); s.vel = r.vec(); s.damage = r.num<float>();
        if (!r.done() || !(s.damage >= 0 && s.damage <= 10'000) || !sane(s.pos) || !sane(s.vel) || !allowedClass(s.cls)) return std::nullopt;
        return s;
    }
};

// Where the host's shots are, many to a packet.
struct ShotStates {
    struct Shot { uint32_t id = 0; Vec3 pos, vel; };
    static constexpr size_t kMax = 40;
    double sent = 0;
    std::vector<Shot> shots;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::ShotStates)); w.num(sent); w.num(static_cast<uint8_t>(shots.size())); for (const auto& s : shots) { w.num(s.id); w.vec(s.pos); w.vec(s.vel); } return w.out; }
    static std::optional<ShotStates> decode(Reader& r) {
        ShotStates b; b.sent = r.num<double>(); const auto n = r.num<uint8_t>(); if (n > kMax) return std::nullopt;
        for (int i = 0; i < n; ++i) { Shot s; s.id = r.num<uint32_t>(); s.pos = r.vec(); s.vel = r.vec(); if (!sane(s.pos) || !sane(s.vel)) return std::nullopt; b.shots.push_back(s); }
        if (!r.done()) return std::nullopt;
        return b;
    }
};
// The host's shot hit something or ran out.
struct ShotEnd {
    double sent = 0;
    uint32_t id = 0;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::ShotEnd)); w.num(sent); w.num(id); return w.out; }
    static std::optional<ShotEnd> decode(Reader& r) { ShotEnd e; e.sent = r.num<double>(); e.id = r.num<uint32_t>(); if (!r.done()) return std::nullopt; return e; }
};

// Where the host's enemies are. An enemy is named by its spawner, which the level places alike in every game.
struct EnemyBatch {
    struct Enemy { uint32_t id = 0; Vec3 pos; float yaw = 0; bool dead = false; float hp = 0; };
    static constexpr size_t kMax = 45; // fits one packet
    double sent = 0;
    uint32_t level = 0;
    std::vector<Enemy> enemies;
    Bytes encode() const {
        Writer w; w.num(static_cast<uint8_t>(Msg::Enemies)); w.num(sent); w.num(level);
        const size_t n = std::min(enemies.size(), kMax); w.num(static_cast<uint8_t>(n));
        for (size_t i = 0; i < n; ++i) {
            const auto& e = enemies[i];
            w.num(e.id); w.vec(e.pos); w.num(static_cast<int16_t>(std::clamp(e.yaw, -180.f, 180.f) * 180.f)); w.num(static_cast<uint8_t>(e.dead)); w.num(e.hp);
        }
        return w.out;
    }
    static std::optional<EnemyBatch> decode(Reader& r) {
        EnemyBatch b; b.sent = r.num<double>(); b.level = r.num<uint32_t>(); const size_t n = r.num<uint8_t>();
        if (!r.ok || n > kMax) return std::nullopt;
        for (size_t i = 0; i < n; ++i) {
            Enemy e; e.id = r.num<uint32_t>(); e.pos = r.vec(); e.yaw = r.num<int16_t>() / 180.f; e.dead = r.num<uint8_t>() != 0; e.hp = r.num<float>();
            if (!r.ok || !sane(e.pos)) return std::nullopt;
            b.enemies.push_back(e);
        }
        return r.done() ? std::optional(b) : std::nullopt;
    }
};

// Host to one player: an enemy hurt you.
struct Hurt {
    float amount = 0;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::Hurt)); w.num(amount); return w.out; }
    static std::optional<Hurt> decode(Reader& r) { Hurt h; h.amount = r.num<float>(); if (!r.done() || !(h.amount > 0) || h.amount > 100'000) return std::nullopt; return h; }
};

// A joined player to the host: I took this much health off your enemy.
struct EnemyHit {
    uint32_t id = 0;
    float amount = 0;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::EnemyHit)); w.num(id); w.num(amount); return w.out; }
    static std::optional<EnemyHit> decode(Reader& r) { EnemyHit h; h.id = r.num<uint32_t>(); h.amount = r.num<float>(); if (!r.done() || !(h.amount > 0) || h.amount > 100'000) return std::nullopt; return h; }
};

// Host to everyone: an enemy began an animation (an attack, a stagger), or stopped one (empty name).
struct EnemyAnim {
    double sent = 0;
    uint32_t id = 0;
    std::string montage;
    float position = 0, rate = 1;
    bool hold = false; // keep repeating it until told otherwise
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::EnemyAnim)); w.num(sent); w.num(id); w.str(montage, 250); w.num(position); w.num(rate); w.num(static_cast<uint8_t>(hold)); return w.out; }
    static bool allowed(const std::string& c) { // only the game's enemy assets may be loaded on another PC's word
        return c.empty() || (c.starts_with("/Game/Enemies/") && c.find("..") == std::string::npos &&
               std::all_of(c.begin(), c.end(), [](unsigned char ch) { return std::isalnum(ch) || ch == '/' || ch == '_' || ch == '.' || ch == '-'; }));
    }
    static std::optional<EnemyAnim> decode(Reader& r) {
        EnemyAnim a; a.sent = r.num<double>(); a.id = r.num<uint32_t>(); a.montage = r.str(250); a.position = r.num<float>(); a.rate = r.num<float>(); a.hold = r.num<uint8_t>() != 0;
        if (!r.done() || !allowed(a.montage) || a.position < 0 || a.position > 600 || a.rate < 0.05f || a.rate > 10) return std::nullopt;
        return a;
    }
};

// Something in the level was changed for good: a door opened, a lever pulled, a barricade broken.
struct WorldChange {
    uint32_t level = 0, id = 0; // id: hash of the object's name in the level
    int32_t index = 0, value = 0;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::WorldChange)); w.num(level); w.num(id); w.num(index); w.num(value); return w.out; }
    static std::optional<WorldChange> decode(Reader& r) {
        WorldChange c; c.level = r.num<uint32_t>(); c.id = r.num<uint32_t>(); c.index = r.num<int32_t>(); c.value = r.num<int32_t>();
        if (!r.done() || c.index < 0 || c.index > 63) return std::nullopt;
        return c;
    }
};
} // namespace qdp
