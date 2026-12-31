// The game messages carried by a Session. Every decode validates the whole message.
#pragma once
#include <deque>
#include <array>
#include "motion.hpp"
#include "wire.hpp"
#include <algorithm>
#include <optional>

namespace qdp {
constexpr float kWorldLimit = 4'000'000.f; // 40 km: anything further is a bad packet
inline bool sane(Vec3 v) { return std::abs(v.x) < kWorldLimit && std::abs(v.y) < kWorldLimit && std::abs(v.z) < kWorldLimit; }

enum class Msg : uint8_t { PlayerState = 1, ShotSpawn, ShotStates, ShotEnd, Enemies, Hurt, EnemyHit, EnemyAnim, WorldChange, HazardSpawn, HazardStates, HazardEnd, Summon, Rest, Wake, Stage, Scene, BeamBegin, BeamStates, BeamEnd, Ping, Thrown, ThrownStates, ThrownEnd, Burst };
constexpr uint8_t kNobody = 255; // no player in particular

// What a hit does besides its damage. Every one is something the game does to its own player.
struct Effect {
    enum Kind : uint8_t { Poison, Heavy, Sticky, Weaken, Disease, Knockdown, Fire, MagicPoison, GemCurse, Binding, Wound, Last = Wound };
    Kind kind = Poison;
    float amount = 0; // Knockdown: which fall; Fire, MagicPoison, Wound: how much
};
constexpr size_t kMaxEffects = 11;
inline void writeEffects(Writer& w, const std::vector<Effect>& v) {
    const size_t n = std::min(v.size(), kMaxEffects); w.num(static_cast<uint8_t>(n));
    for (size_t i = 0; i < n; ++i) { w.num(static_cast<uint8_t>(v[i].kind)); w.num(v[i].amount); }
}
inline bool readEffects(Reader& r, std::vector<Effect>& v) {
    const size_t n = r.num<uint8_t>(); if (!r.ok || n > kMaxEffects) return false;
    for (size_t i = 0; i < n; ++i) { const auto k = r.num<uint8_t>(); const float a = r.num<float>(); if (!r.ok || k > Effect::Last || !(a >= 0 && a <= 10'000)) return false; v.push_back({static_cast<Effect::Kind>(k), a}); }
    return true;
}

struct PlayerState {
    double sent = 0;    // the sender's clock
    uint32_t level = 0; // hash of the level's name: players in different levels do not see each other
    Vec3 pos, vel;
    float yaw = 0, pitch = 0, health = 0, maxHealth = 0;
    bool down = false;  // waiting for a teammate
    float raise = 0;    // how far a teammate has got, 0 to 1
    uint8_t helping = kNobody; // the player this one is raising
    bool falling = false;
    uint32_t attacks = 0; // counts up with every attack
    bool watching = false; // a cutscene: nothing can hurt them
    uint32_t area = 0;     // hash of the name of the part of the map that is loaded around them
    uint16_t ping = 0;     // milliseconds to the host and back; 0 from the host
    uint8_t look = 0;      // which character stands for them: a place in the list of looks
    Bytes encode() const {
        Writer w; w.num(static_cast<uint8_t>(Msg::PlayerState)); w.num(sent); w.num(level); w.vec(pos); w.vec(vel);
        w.num(yaw); w.num(pitch); w.num(health); w.num(maxHealth); w.num(static_cast<uint8_t>(down)); w.num(raise); w.num(static_cast<uint8_t>(falling)); w.num(attacks); w.num(static_cast<uint8_t>(watching)); w.num(area); w.num(look); w.num(ping); w.num(helping); return w.out;
    }
    static std::optional<PlayerState> decode(Reader& r) {
        PlayerState s; s.sent = r.num<double>(); s.level = r.num<uint32_t>(); s.pos = r.vec(); s.vel = r.vec();
        s.yaw = r.num<float>(); s.pitch = r.num<float>(); s.health = r.num<float>(); s.maxHealth = r.num<float>();
        s.down = r.num<uint8_t>() != 0; s.raise = r.num<float>(); s.falling = r.num<uint8_t>() != 0; s.attacks = r.num<uint32_t>(); s.watching = r.num<uint8_t>() != 0; s.area = r.num<uint32_t>(); s.look = r.num<uint8_t>(); s.ping = r.num<uint16_t>(); s.helping = r.num<uint8_t>();
        if (!r.done() || !sane(s.pos) || !sane(s.vel) || (s.helping >= 4 && s.helping != kNobody)) return std::nullopt;
        return s;
    }
};

struct ShotSpawn {
    double sent = 0;
    uint32_t id = 0, level = 0, enemy = 0; // enemy: whose shot it is, 0 if unknown
    std::string cls; // Blueprint class path; must be a game enemy projectile
    Vec3 pos, vel;
    float damage = 0;
    std::vector<Effect> effects = {};
    Bytes encode() const {
        Writer w; w.num(static_cast<uint8_t>(Msg::ShotSpawn)); w.num(sent); w.num(id); w.num(level); w.num(enemy); w.str(cls, 200); w.vec(pos); w.vec(vel); w.num(damage); writeEffects(w, effects);
        return w.out;
    }
    static bool allowedClass(const std::string& c) {
        // Only game Blueprint classes from the enemy folder, so a peer can not make this game load or spawn anything else.
        return c.starts_with("/Game/Enemies/") && c.ends_with("_C") && c.find("..") == std::string::npos &&
               std::all_of(c.begin(), c.end(), [](unsigned char ch) { return std::isalnum(ch) || ch == '/' || ch == '_' || ch == '.' || ch == '-'; });
    }
    static std::optional<ShotSpawn> decode(Reader& r) {
        ShotSpawn s; s.sent = r.num<double>(); s.id = r.num<uint32_t>(); s.level = r.num<uint32_t>(); s.enemy = r.num<uint32_t>(); s.cls = r.str(200); s.pos = r.vec(); s.vel = r.vec(); s.damage = r.num<float>();
        if (!readEffects(r, s.effects) || !r.done() || !(s.damage >= 0 && s.damage <= 10'000) || !sane(s.pos) || !sane(s.vel) || !allowedClass(s.cls)) return std::nullopt;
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

// What a player threw or shot, for the others to look at. It does nothing to anyone in their games: whom it hits is that player's own affair.
struct Thrown {
    double sent = 0;
    uint32_t id = 0, level = 0;
    std::string cls; // Blueprint class path; must be one of the game's weapons
    Vec3 pos, vel;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::Thrown)); w.num(sent); w.num(id); w.num(level); w.str(cls, 200); w.vec(pos); w.vec(vel); return w.out; }
    static bool allowedClass(const std::string& c) {
        return c.starts_with("/Game/Items/Weapons/") && c.ends_with("_C") && c.find("..") == std::string::npos &&
               std::all_of(c.begin(), c.end(), [](unsigned char ch) { return std::isalnum(ch) || ch == '/' || ch == '_' || ch == '.' || ch == '-'; });
    }
    static std::optional<Thrown> decode(Reader& r) {
        Thrown t; t.sent = r.num<double>(); t.id = r.num<uint32_t>(); t.level = r.num<uint32_t>(); t.cls = r.str(200); t.pos = r.vec(); t.vel = r.vec();
        if (!r.done() || !sane(t.pos) || !sane(t.vel) || !allowedClass(t.cls)) return std::nullopt;
        return t;
    }
};
// Where they are: like the host's shots, under another name.
struct ThrownStates : ShotStates {
    Bytes encode() const { auto out = ShotStates::encode(); out[0] = static_cast<uint8_t>(Msg::ThrownStates); return out; }
};
struct ThrownEnd {
    enum How : uint8_t { Gone, Landed, Struck, Last = Struck }; // Landed: in a wall or on the ground. Struck: somebody
    double sent = 0;
    uint32_t id = 0;
    How how = Gone;
    Vec3 pos, rot; // rot: pitch, yaw, roll
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::ThrownEnd)); w.num(sent); w.num(id); w.num(static_cast<uint8_t>(how)); w.vec(pos); w.vec(rot); return w.out; }
    static std::optional<ThrownEnd> decode(Reader& r) {
        ThrownEnd e; e.sent = r.num<double>(); e.id = r.num<uint32_t>(); const auto how = r.num<uint8_t>(); e.pos = r.vec(); e.rot = r.vec();
        if (!r.done() || how > Last || !sane(e.pos) || !sane(e.rot)) return std::nullopt;
        e.how = static_cast<How>(how); return e;
    }
};

// Where the host's enemies are. An enemy is named by its spawner, which the level places alike in every game.
struct EnemyBatch {
    // awake: it has noticed someone. boss: part of a boss fight. absent: the host's game has no such enemy now.
    // hidden: not to be seen yet, as a fish still under water. trap: it lies in wait. guarded: nothing hurts it until it has come out.
    // untouchable: whatever is thrown or swung goes through it.
    struct Enemy { uint32_t id = 0; Vec3 pos; float yaw = 0; bool dead = false; float hp = 0; bool awake = false, boss = false, absent = false, hidden = false, trap = false, guarded = false, untouchable = false; };
    static constexpr size_t kMax = 45; // fits one packet
    double sent = 0;
    uint32_t level = 0;
    float toughness = 1; // bosses take this many times fewer damage, for the size of the party
    float sturdy = 1;    // the same for every other enemy
    float fierce = 1;    // what enemies do to players counts this many times
    bool sharing = false; // what a player picks up everybody gets
    std::array<uint32_t, 4> counted{}; // for each player: how many of their hits the health below has in it
    std::vector<Enemy> enemies;
    Bytes encode() const {
        Writer w; w.num(static_cast<uint8_t>(Msg::Enemies)); w.num(sent); w.num(level); w.num(toughness); w.num(sturdy); w.num(fierce); w.num(static_cast<uint8_t>(sharing)); for (const auto c : counted) w.num(c);
        const size_t n = std::min(enemies.size(), kMax); w.num(static_cast<uint8_t>(n));
        for (size_t i = 0; i < n; ++i) {
            const auto& e = enemies[i];
            w.num(e.id); w.vec(e.pos); w.num(static_cast<int16_t>(std::clamp(e.yaw, -180.f, 180.f) * 180.f)); w.num(static_cast<uint8_t>(int(e.dead) | int(e.awake) << 1 | int(e.boss) << 2 | int(e.absent) << 3 | int(e.hidden) << 4 | int(e.trap) << 5 | int(e.guarded) << 6 | int(e.untouchable) << 7)); w.num(e.hp);
        }
        return w.out;
    }
    static std::optional<EnemyBatch> decode(Reader& r) {
        EnemyBatch b; b.sent = r.num<double>(); b.level = r.num<uint32_t>(); b.toughness = r.num<float>(); b.sturdy = r.num<float>(); b.fierce = r.num<float>(); b.sharing = r.num<uint8_t>() != 0; for (auto& c : b.counted) c = r.num<uint32_t>(); const size_t n = r.num<uint8_t>();
        if (!r.ok || n > kMax || !(b.toughness >= 1 && b.toughness <= 10) || !(b.sturdy >= 1 && b.sturdy <= 10) || !(b.fierce >= 1 && b.fierce <= 30)) return std::nullopt;
        for (size_t i = 0; i < n; ++i) {
            Enemy e; e.id = r.num<uint32_t>(); e.pos = r.vec(); e.yaw = r.num<int16_t>() / 180.f; const auto f = r.num<uint8_t>(); e.dead = f & 1; e.awake = f & 2; e.boss = f & 4; e.absent = f & 8; e.hidden = f & 16; e.trap = f & 32; e.guarded = f & 64; e.untouchable = f & 128; e.hp = r.num<float>();
            if (!r.ok || !sane(e.pos)) return std::nullopt;
            b.enemies.push_back(e);
        }
        return r.done() ? std::optional(b) : std::nullopt;
    }
};

// Host to one player: an enemy hurt you.
struct Hurt {
    float amount = 0;
    std::vector<Effect> effects = {};
    double sent = 0;     // the host's clock: when it landed there
    uint32_t enemy = 0;  // whose blow it was, if known
    float distance = 0;  // from that enemy to where the host had the player
    Vec3 at = {};        // where that was
    // An enemy's own blow comes as it was struck: armour, a parry and rings are for the game of the player it hits.
    enum Flag : uint8_t { Struck = 1, Blockable = 2, EvenDown = 4, EvenFallen = 8 };
    uint8_t flags = 0;
    Vec3 from = {};      // where the blow came from, seen from the enemy
    // The host saw the player where they were a moment ago. Who has got away since, on their own screen, was not hit:
    // the game knows no other way to dodge than being somewhere else.
    bool dodged(Vec3 me, Vec3 enemyHere) const {
        return enemy && (me - at).length() > std::max(200.f, distance * 0.35f) && (me - enemyHere).length() > distance - 50;
    }
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::Hurt)); w.num(amount); writeEffects(w, effects); w.num(sent); w.num(enemy); w.num(distance); w.vec(at); w.num(flags); w.vec(from); return w.out; }
    static std::optional<Hurt> decode(Reader& r) {
        Hurt h; h.amount = r.num<float>();
        const bool fine = readEffects(r, h.effects);
        h.sent = r.num<double>(); h.enemy = r.num<uint32_t>(); h.distance = r.num<float>(); h.at = r.vec(); h.flags = r.num<uint8_t>(); h.from = r.vec();
        if (!fine || !r.done() || h.flags > 15 || !sane(h.from) || !sane(h.at) || !std::isfinite(h.sent) || !(h.distance >= 0) || !(h.amount >= 0) || h.amount > 100'000 || (h.amount == 0 && h.effects.empty())) return std::nullopt;
        return h;
    }
};

// What an enemy's health looks like to a joined player: the host's number, less this player's own hits that are not in
// it yet. So friends' hits show at once, and one's own neither wait for the host nor jump back.
class HealthView {
public:
    void hit(uint32_t number, float amount) { mine.push_back({number, amount}); }
    float show(float host, uint32_t counted) {
        while (!mine.empty() && static_cast<int32_t>(mine.front().number - counted) <= 0) mine.pop_front();
        if (mine.empty()) return host;
        float left = host;
        for (const auto& m : mine) left -= m.amount;
        return std::max(left, std::min(host, 1.f)); // whether it dies of them is the host's to say
    }
    bool waiting() const { return !mine.empty(); }
    void clear() { mine.clear(); }
private:
    struct Hit { uint32_t number; float amount; };
    std::deque<Hit> mine;
};

// A joined player to the host: I took this much health off your enemy.
struct EnemyHit {
    uint32_t id = 0;
    float amount = 0, stagger = 0; // stagger: how much closer it is to losing its balance
    float special = 0;             // the part done with the one weapon that changes how the last fight goes
    float legs = 0, horn = 0;      // the part done to what can be broken off or made to give way
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::EnemyHit)); w.num(id); w.num(amount); w.num(stagger); w.num(special); w.num(legs); w.num(horn); return w.out; }
    static std::optional<EnemyHit> decode(Reader& r) { EnemyHit h; h.id = r.num<uint32_t>(); h.amount = r.num<float>(); h.stagger = r.num<float>(); h.special = r.num<float>(); h.legs = r.num<float>(); h.horn = r.num<float>(); for (float v : {h.amount, h.stagger, h.special, h.legs, h.horn}) if (!(v >= 0) || v > 100'000) return std::nullopt; if (!r.done() || !(h.amount + h.stagger > 0)) return std::nullopt; return h; }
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
    uint8_t by = kNobody; // the player who did it
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::WorldChange)); w.num(level); w.num(id); w.num(index); w.num(value); w.num(by); return w.out; }
    static std::optional<WorldChange> decode(Reader& r) {
        WorldChange c; c.level = r.num<uint32_t>(); c.id = r.num<uint32_t>(); c.index = r.num<int32_t>(); c.value = r.num<int32_t>(); c.by = r.num<uint8_t>();
        if (!r.done() || (c.by > 3 && c.by != kNobody) || c.index < 0 || c.index > 63) return std::nullopt;
        return c;
    }
};

// A player points something out to the others.
struct Ping {
    enum Kind : uint8_t { Spot, Enemy, Item, Chest, Last = Chest };
    Kind kind = Spot;
    uint32_t level = 0, id = 0; // id: of the enemy, item or chest
    Vec3 pos;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::Ping)); w.num(static_cast<uint8_t>(kind)); w.num(level); w.num(id); w.vec(pos); return w.out; }
    static std::optional<Ping> decode(Reader& r) {
        Ping p; const auto k = r.num<uint8_t>(); p.level = r.num<uint32_t>(); p.id = r.num<uint32_t>(); p.pos = r.vec();
        if (!r.done() || k > Last || !sane(p.pos)) return std::nullopt;
        p.kind = static_cast<Kind>(k); return p;
    }
};

// A lightning strike, a ground wave, a laser, a puddle: something an enemy made that hurts by itself and is no
// projectile. The other games make the same one with the same settings.
struct HazardSpawn {
    // One setting that differs from the class's own. kind says how to read it.
    struct Prop {
        enum Kind : uint8_t { Number, Integer, Flag, Name, Vector, Amount, Enemy, Player, Last = Player }; // Amount: the damage; Enemy: an id
        std::string name; Kind kind = Number;
        Vec3 vec;              // Number and Amount in x
        int32_t integer = 0;   // Integer, Flag, Enemy
        std::string text;      // Name
    };
    static constexpr size_t kMaxProps = 20;
    double sent = 0;
    uint32_t id = 0, level = 0, enemy = 0;
    std::string cls;
    Vec3 pos, rot, scale{1, 1, 1}; // rot: pitch, yaw, roll
    std::vector<Prop> props;
    std::vector<Effect> effects = {};
    Bytes encode() const {
        Writer w; w.num(static_cast<uint8_t>(Msg::HazardSpawn)); w.num(sent); w.num(id); w.num(level); w.num(enemy); w.str(cls, 200); w.vec(pos); w.vec(rot); w.vec(scale); writeEffects(w, effects);
        const size_t count = w.out.size(); w.num(uint8_t{0}); uint8_t n = 0;
        for (const auto& p : props) {
            if (n == kMaxProps || w.out.size() + 2 + p.name.size() + p.text.size() + 16 > 1000) break; // one packet
            w.str(p.name, 60); w.num(static_cast<uint8_t>(p.kind)); ++n;
            switch (p.kind) {
            case Prop::Number: case Prop::Amount: w.num(p.vec.x); break;
            case Prop::Integer: case Prop::Flag: case Prop::Enemy: w.num(p.integer); break;
            case Prop::Name: w.str(p.text, 60); break;
            case Prop::Vector: w.vec(p.vec); break;
            case Prop::Player: break;
            }
        }
        w.out[count] = n; return w.out;
    }
    static std::optional<HazardSpawn> decode(Reader& r) {
        HazardSpawn s; s.sent = r.num<double>(); s.id = r.num<uint32_t>(); s.level = r.num<uint32_t>(); s.enemy = r.num<uint32_t>(); s.cls = r.str(200); s.pos = r.vec(); s.rot = r.vec(); s.scale = r.vec();
        if (!readEffects(r, s.effects)) return std::nullopt;
        const size_t n = r.num<uint8_t>(); if (!r.ok || n > kMaxProps) return std::nullopt;
        for (size_t i = 0; i < n; ++i) {
            Prop p; p.name = r.str(60); const auto k = r.num<uint8_t>(); if (!r.ok || k > Prop::Last) return std::nullopt; p.kind = static_cast<Prop::Kind>(k);
            switch (p.kind) {
            case Prop::Number: case Prop::Amount: p.vec.x = r.num<float>(); if (p.kind == Prop::Amount && !(p.vec.x >= 0 && p.vec.x <= 10'000)) return std::nullopt; break;
            case Prop::Integer: case Prop::Flag: case Prop::Enemy: p.integer = r.num<int32_t>(); break;
            case Prop::Name: p.text = r.str(60); break;
            case Prop::Vector: p.vec = r.vec(); break;
            case Prop::Player: break;
            }
            s.props.push_back(std::move(p));
        }
        if (!r.done() || !sane(s.pos) || !sane(s.rot) || !(s.scale.length() < 1000) || !ShotSpawn::allowedClass(s.cls)) return std::nullopt;
        return s;
    }
};
struct HazardStates {
    struct Hazard { uint32_t id = 0; Vec3 pos, rot; };
    static constexpr size_t kMax = 35;
    double sent = 0;
    std::vector<Hazard> hazards;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::HazardStates)); w.num(sent); w.num(static_cast<uint8_t>(hazards.size())); for (const auto& s : hazards) { w.num(s.id); w.vec(s.pos); w.vec(s.rot); } return w.out; }
    static std::optional<HazardStates> decode(Reader& r) {
        HazardStates b; b.sent = r.num<double>(); const auto n = r.num<uint8_t>(); if (n > kMax) return std::nullopt;
        for (int i = 0; i < n; ++i) { Hazard s; s.id = r.num<uint32_t>(); s.pos = r.vec(); s.rot = r.vec(); if (!sane(s.pos) || !sane(s.rot)) return std::nullopt; b.hazards.push_back(s); }
        if (!r.done()) return std::nullopt;
        return b;
    }
};
struct HazardEnd {
    double sent = 0;
    uint32_t id = 0;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::HazardEnd)); w.num(sent); w.num(id); return w.out; }
    static std::optional<HazardEnd> decode(Reader& r) { HazardEnd e; e.sent = r.num<double>(); e.id = r.num<uint32_t>(); if (!r.done()) return std::nullopt; return e; }
};
// What an enemy's beam looks like: where it is, and the values the enemy sets on it.
struct BeamLook {
    enum Has : uint8_t { Start = 1, End = 2, Length = 4, Fade = 8, Height = 16, All = 31 };
    Vec3 pos, rot, scale{1, 1, 1};
    uint8_t has = 0;
    Vec3 start, end;
    float length = 0, fade = 0, height = 0;
    bool operator==(const BeamLook& o) const { auto same = [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; }; return same(pos, o.pos) && same(rot, o.rot) && same(scale, o.scale) && has == o.has && same(start, o.start) && same(end, o.end) && length == o.length && fade == o.fade && height == o.height; }
    void write(Writer& w) const {
        w.vec(pos); w.vec(rot); w.vec(scale); w.num(has);
        if (has & Start) w.vec(start);
        if (has & End) w.vec(end);
        if (has & Length) w.num(length);
        if (has & Fade) w.num(fade);
        if (has & Height) w.num(height);
    }
    bool read(Reader& r) {
        pos = r.vec(); rot = r.vec(); scale = r.vec(); has = r.num<uint8_t>();
        if (!r.ok || has > All) return false;
        if (has & Start) start = r.vec();
        if (has & End) end = r.vec();
        if (has & Length) length = r.num<float>();
        if (has & Fade) fade = r.num<float>();
        if (has & Height) height = r.num<float>();
        return r.ok && sane(pos) && sane(rot) && sane(start) && sane(end) && scale.length() < 1000 && std::abs(length) < 1e7f && std::abs(fade) < 1e6f && std::abs(height) < 1e6f;
    }
};
struct BeamBegin {
    double sent = 0;
    uint32_t id = 0, enemy = 0;
    std::string part;  // what the enemy calls it
    std::string asset; // the effect; empty for a part of the enemy that is there all the time and only shows now
    BeamLook look;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::BeamBegin)); w.num(sent); w.num(id); w.num(enemy); w.str(part, 60); w.str(asset, 200); look.write(w); return w.out; }
    static std::optional<BeamBegin> decode(Reader& r) {
        BeamBegin b; b.sent = r.num<double>(); b.id = r.num<uint32_t>(); b.enemy = r.num<uint32_t>(); b.part = r.str(60); b.asset = r.str(200);
        if (!b.look.read(r) || !r.done() || !std::isfinite(b.sent) || b.part.empty() || (!b.asset.empty() && (!b.asset.starts_with("/Game/") || b.asset.find("..") != std::string::npos))) return std::nullopt;
        return b;
    }
};
// Host to everyone: an effect that an enemy's own script let off and forgot: a charge, a splash, an explosion's look. It hurts nobody.
struct Burst {
    double sent = 0;
    uint32_t enemy = 0;
    std::string asset;
    bool attached = false; // to the enemy's body: the place is then as seen from it
    std::string socket;
    Vec3 pos, rot, scale{1, 1, 1};
    int8_t order = 0;      // which see-through things are drawn over which
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::Burst)); w.num(sent); w.num(enemy); w.str(asset, 200); w.num(static_cast<uint8_t>(attached)); w.str(socket, 60); w.vec(pos); w.vec(rot); w.vec(scale); w.num(order); return w.out; }
    static std::optional<Burst> decode(Reader& r) {
        Burst b; b.sent = r.num<double>(); b.enemy = r.num<uint32_t>(); b.asset = r.str(200); const auto a = r.num<uint8_t>(); b.attached = a != 0; b.socket = r.str(60); b.pos = r.vec(); b.rot = r.vec(); b.scale = r.vec(); b.order = r.num<int8_t>();
        if (!r.done() || a > 1 || !std::isfinite(b.sent) || !sane(b.pos) || !sane(b.rot) || !(b.scale.length() < 1000) || !b.asset.starts_with("/Game/") || b.asset.find("..") != std::string::npos) return std::nullopt;
        return b;
    }
};
struct BeamStates {
    struct Beam { uint32_t id = 0; BeamLook look; };
    static constexpr size_t kMax = 12;
    double sent = 0;
    std::vector<Beam> beams;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::BeamStates)); w.num(sent); w.num(static_cast<uint8_t>(beams.size())); for (const auto& b : beams) { w.num(b.id); b.look.write(w); } return w.out; }
    static std::optional<BeamStates> decode(Reader& r) {
        BeamStates s; s.sent = r.num<double>(); const auto n = r.num<uint8_t>(); if (!r.ok || n > kMax || !std::isfinite(s.sent)) return std::nullopt;
        for (int i = 0; i < n; ++i) { Beam b; b.id = r.num<uint32_t>(); if (!b.look.read(r)) return std::nullopt; s.beams.push_back(b); }
        if (!r.done()) return std::nullopt;
        return s;
    }
};
struct BeamEnd {
    double sent = 0;
    uint32_t id = 0;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::BeamEnd)); w.num(sent); w.num(id); return w.out; }
    static std::optional<BeamEnd> decode(Reader& r) { BeamEnd e; e.sent = r.num<double>(); e.id = r.num<uint32_t>(); if (!r.done()) return std::nullopt; return e; }
};
// The looks heard, shown at the moment of the host's game that is on the screen, as smoothly as the enemy itself.
class BeamPath {
public:
    void push(double sent, const BeamLook& l) {
        auto at = looks.end();
        while (at != looks.begin() && std::prev(at)->first > sent) --at;
        if (at != looks.begin() && std::prev(at)->first == sent) return;
        looks.insert(at, {sent, l});
        if (looks.size() > 60) looks.erase(looks.begin());
    }
    std::optional<BeamLook> at(double t) const {
        if (looks.empty()) return std::nullopt;
        size_t i = 0;
        while (i + 1 < looks.size() && looks[i + 1].first <= t) ++i;
        BeamLook l = looks[i].second;
        if (t <= looks[i].first || i + 1 == looks.size()) return l;
        const auto& [then, n] = looks[i + 1];
        const float f = static_cast<float>((t - looks[i].first) / (then - looks[i].first));
        const auto mix = [f](Vec3 a, Vec3 b) { return a + (b - a) * f; };
        const auto turn = [f](float a, float b) { return a + wrapDegrees(b - a) * f; };
        l.pos = mix(l.pos, n.pos); l.scale = mix(l.scale, n.scale);
        l.rot = {turn(l.rot.x, n.rot.x), turn(l.rot.y, n.rot.y), turn(l.rot.z, n.rot.z)};
        if (l.has & n.has & BeamLook::Start) l.start = mix(l.start, n.start);
        if (l.has & n.has & BeamLook::End) l.end = mix(l.end, n.end);
        l.length += (n.length - l.length) * f; l.fade += (n.fade - l.fade) * f; l.height += (n.height - l.height) * f;
        return l;
    }
private:
    std::vector<std::pair<double, BeamLook>> looks;
};

// An enemy that no spawner made, such as a skeleton a boss calls up. After this it is in the EnemyBatch like the rest.
struct Summon {
    uint32_t id = 0, level = 0;
    std::string cls, data; // class, and the asset with its health and attacks
    Vec3 pos;
    float yaw = 0;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::Summon)); w.num(id); w.num(level); w.str(cls, 200); w.str(data, 200); w.vec(pos); w.num(yaw); return w.out; }
    static std::optional<Summon> decode(Reader& r) {
        Summon s; s.id = r.num<uint32_t>(); s.level = r.num<uint32_t>(); s.cls = r.str(200); s.data = r.str(200); s.pos = r.vec(); s.yaw = r.num<float>();
        if (!r.done() || s.id == 0 || !sane(s.pos) || !ShotSpawn::allowedClass(s.cls) || !EnemyAnim::allowed(s.data)) return std::nullopt;
        return s;
    }
};

// Resting. A joined player asks; the host says yes to everyone, or no to the one who asked.
struct Rest {
    enum Kind : uint8_t { Ask, Granted, Refused };
    Kind kind = Ask;
    uint32_t level = 0;
    uint8_t player = 0; // who rests
    Vec3 pos;           // where: teammates close by rest too
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::Rest)); w.num(static_cast<uint8_t>(kind)); w.num(level); w.num(player); w.vec(pos); return w.out; }
    static std::optional<Rest> decode(Reader& r) {
        Rest s; const auto k = r.num<uint8_t>(); s.level = r.num<uint32_t>(); s.player = r.num<uint8_t>(); s.pos = r.vec();
        if (!r.done() || k > Refused || !sane(s.pos)) return std::nullopt;
        s.kind = static_cast<Kind>(k); return s;
    }
};

// A player set off a trap or a boss. A joined player tells the host, whose enemy has to wake up; the start of a boss
// fight goes to everyone, because doors, music and helpers belong to each game's own copy of it.
struct Wake {
    // Enemy: its spawner woke it. Spawner: that was switched on. Fight, Bridge, Book: the starts some bosses have
    // of their own. Shield: the last boss's shield was broken. Arena: a player is where this boss waits for one.
    enum Kind : uint8_t { Enemy, Spawner, Fight, Bridge, Book, Shield, Arena, Last = Arena };
    uint32_t level = 0, id = 0; // id: the spawner
    Kind kind = Enemy;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::Wake)); w.num(level); w.num(id); w.num(static_cast<uint8_t>(kind)); return w.out; }
    static std::optional<Wake> decode(Reader& r) { Wake s; s.level = r.num<uint32_t>(); s.id = r.num<uint32_t>(); const auto k = r.num<uint8_t>(); if (!r.done() || k > Last) return std::nullopt; s.kind = static_cast<Kind>(k); return s; }
};

// Host to everyone: how far a boss's fight has come. Its health alone does not say.
struct Stage {
    uint32_t id = 0;
    int32_t state = 0, part = 0;
    bool special = false; // beaten far enough with the one weapon that leads to the other ending
    bool horn = false;    // broken off
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::Stage)); w.num(id); w.num(state); w.num(part); w.num(static_cast<uint8_t>((special ? 1 : 0) + (horn ? 2 : 0))); return w.out; }
    static std::optional<Stage> decode(Reader& r) { Stage s; s.id = r.num<uint32_t>(); s.state = r.num<int32_t>(); s.part = r.num<int32_t>(); const auto f = r.num<uint8_t>(); s.special = f & 1; s.horn = f & 2; if (!r.done() || f > 3 || s.state < 0 || s.state > 20 || s.part < 0 || s.part > 20) return std::nullopt; return s; }
};

// A player began a cutscene that belongs to the story: everyone sees it. The ones after a boss begin by themselves.
struct Scene {
    enum Kind : uint8_t { Ritual, Banish, Eat, Last = Eat };
    uint32_t level = 0;
    Kind kind = Ritual;
    Bytes encode() const { Writer w; w.num(static_cast<uint8_t>(Msg::Scene)); w.num(level); w.num(static_cast<uint8_t>(kind)); return w.out; }
    static std::optional<Scene> decode(Reader& r) { Scene s; s.level = r.num<uint32_t>(); const auto k = r.num<uint8_t>(); if (!r.done() || k > Last) return std::nullopt; s.kind = static_cast<Kind>(k); return s; }
};

// How many times fewer damage a boss takes with this many players. Below the number of players, so that a party
// still wins faster than one player would.
// How much more the damage of enemies counts: times this for every further player.
inline float fierceness(int players, float perPlayer) { return std::pow(std::clamp(perPlayer, 1.f, 3.f), static_cast<float>(std::clamp(players, 1, 4) - 1)); }
// How many times the health of enemies counts: this much more for every further player.
inline float bossToughness(int players, float perPlayer) { return 1.f + std::clamp(perPlayer, 0.f, 2.f) * static_cast<float>(std::clamp(players, 1, 4) - 1); }
} // namespace qdp
