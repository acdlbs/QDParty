// The game messages carried by a Session. Every decode validates the whole message.
#pragma once
#include "wire.hpp"
#include <algorithm>
#include <optional>

namespace qdp {
constexpr float kWorldLimit = 4'000'000.f; // 40 km: anything further is a bad packet
inline bool sane(Vec3 v) { return std::abs(v.x) < kWorldLimit && std::abs(v.y) < kWorldLimit && std::abs(v.z) < kWorldLimit; }

enum class Msg : uint8_t { PlayerState = 1, ProjectileSpawn, ProjectileState, ProjectileEnd };

struct PlayerState {
    uint32_t level = 0; // hash of the level's name: players in different levels do not see each other
    Vec3 pos, vel;
    float yaw = 0, pitch = 0, health = 0, maxHealth = 0;
    Bytes encode() const {
        Writer w; w.num(static_cast<uint8_t>(Msg::PlayerState)); w.num(level); w.vec(pos); w.vec(vel);
        w.num(yaw); w.num(pitch); w.num(health); w.num(maxHealth); return w.out;
    }
    static std::optional<PlayerState> decode(Reader& r) {
        PlayerState s; s.level = r.num<uint32_t>(); s.pos = r.vec(); s.vel = r.vec();
        s.yaw = r.num<float>(); s.pitch = r.num<float>(); s.health = r.num<float>(); s.maxHealth = r.num<float>();
        if (!r.done() || !sane(s.pos) || !sane(s.vel)) return std::nullopt;
        return s;
    }
};

struct ProjectileSpawn {
    uint32_t id = 0, level = 0;
    std::string cls; // Blueprint class path; must be a game enemy projectile
    Vec3 pos, vel;
    Bytes encode() const {
        Writer w; w.num(static_cast<uint8_t>(Msg::ProjectileSpawn)); w.num(id); w.num(level); w.str(cls, 200); w.vec(pos); w.vec(vel);
        return w.out;
    }
    static bool allowedClass(const std::string& c) {
        // Only game Blueprint classes from the enemy folder, so a peer can not make this game load or spawn anything else.
        return c.starts_with("/Game/Enemies/") && c.ends_with("_C") && c.find("..") == std::string::npos &&
               std::all_of(c.begin(), c.end(), [](unsigned char ch) { return std::isalnum(ch) || ch == '/' || ch == '_' || ch == '.' || ch == '-'; });
    }
    static std::optional<ProjectileSpawn> decode(Reader& r) {
        ProjectileSpawn s; s.id = r.num<uint32_t>(); s.level = r.num<uint32_t>(); s.cls = r.str(200); s.pos = r.vec(); s.vel = r.vec();
        if (!r.done() || !sane(s.pos) || !sane(s.vel) || !allowedClass(s.cls)) return std::nullopt;
        return s;
    }
};

struct ProjectileState {
    uint32_t id = 0;
    Vec3 pos, vel;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::ProjectileState)); w.num(id); w.vec(pos); w.vec(vel); return w.out; }
    static std::optional<ProjectileState> decode(Reader& r) {
        ProjectileState s; s.id = r.num<uint32_t>(); s.pos = r.vec(); s.vel = r.vec();
        if (!r.done() || !sane(s.pos) || !sane(s.vel)) return std::nullopt;
        return s;
    }
};

struct ProjectileEnd {
    uint32_t id = 0;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::ProjectileEnd)); w.num(id); return w.out; }
    static std::optional<ProjectileEnd> decode(Reader& r) { ProjectileEnd e; e.id = r.num<uint32_t>(); if (!r.done()) return std::nullopt; return e; }
};
} // namespace qdp
