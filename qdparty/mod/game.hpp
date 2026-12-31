// Everything that touches the game. All of it must run on the game thread.
#pragma once
#include <windows.h>
#include <DynamicOutput/DynamicOutput.hpp>
#include "../core/messages.hpp"
#include "../core/marks.hpp"
#include "../core/motion.hpp"
#include "../core/session.hpp"
#include "../core/threat.hpp"
#include <Unreal/AActor.hpp>
#include <Unreal/FWeakObjectPtr.hpp>
#include <filesystem>
#include <array>
#include <map>
#include <unordered_map>
#include <optional>

namespace qdp {
struct LocalPlayer { Vec3 pos, vel; float yaw = 0, health = 0, maxHealth = 100; uint32_t level = 0; bool falling = false; float lastAttack = 0; bool watching = false; }; // watching: a cutscene

uint32_t hashOf(RC::Unreal::UObject* o); // the same in every game for what the level itself holds

class Game {
public:
    std::optional<Aim> aim(double now);           // where the player looks, and how far until something solid
    void sound(double now, const TCHAR* path);    // for this player only
    struct Tint { float r, g, b; };
    static Tint tint(int player);                 // each player's own colour, the same in every game
    RC::Unreal::AActor* pawn(double now);
    std::optional<LocalPlayer> localPlayer(double now); // nothing while there is no pawn (loading)
    enum class Took { Nothing, Blocked, Hurt };
    Took hurtLocalPlayer(double now, const Hurt& hurt, RC::Unreal::UObject* by, float& lost); // by: this game's copy of the enemy
    std::string levelName(double now);  // "" while loading
    bool pressed(double now, const wchar_t* key); // by the person at this PC, this frame; also a gamepad's
    // The game's own action, on whatever key the player has it; and what that key is called.
    bool holding(double now, const TCHAR* action, bool& pad);
    std::string keyFor(double now, const TCHAR* action, bool pad);
    void takeInput(double now, bool on); // on: the player's character ignores keys
    void refresh(double now);      // what resting does for the player
    void keepRunning(double now);  // no pausing while others play
    void openLevel(double now, const std::string& name); // for tests
    void skipIntro(double now);                              // for tests
    void describe(double now, const std::filesystem::path& to); // for tests: the game classes the mod works with
    void walk(double now, Vec3 way);  // for tests
    void look(double now, Vec3 at);   // for tests
    void moveTo(double now, Vec3 at);
    // The game keeps only the parts of the map around the player loaded, so a long way needs the other area first.
    uint32_t area(double now);                 // hash of the name of the one here; 0 if unknown
    bool enterArea(double now, uint32_t area); // begins loading it; false if there is no such area
    bool loadingArea(double now);
    void setHealth(double now, float health); // for tests
    void stepForward(double now, float distance);            // for tests
    // Copies the save files aside. Returns the folder, or nothing if there was nothing to copy.
    std::optional<std::filesystem::path> backUpSaves();
    int dissect(const std::filesystem::path& to, const std::vector<std::string>& load); // developer builds only
    static std::string build();                         // identifies the game version
private:
    RC::Unreal::FWeakObjectPtr controller, areas;
    double nextSearch = 0;
    RC::Unreal::UObject* areaManager(double now);
    friend class TeammateBody;
    friend class Targeting;
    friend class Shots;
    friend class Mortality;
    friend class Hud;
};

// The knight that stands for a teammate. Only a picture: no collision, and enemies do not see it.
class TeammateBody {
public:
    // What the teammate is doing, for the animation.
    struct Pose { Vec3 vel; bool down = false, falling = false; uint32_t attacks = 0; };
    void show(Game& game, double now, Vec3 pos, float yaw, const Pose& pose);
    void remove();
    bool shown() const { return actor.Get() != nullptr; }
    int player = 0; // for the colour and the helmet
    int look = 0;   // which of kLooks
    void colour(float much);
private:
    RC::Unreal::FWeakObjectPtr actor;
    std::array<RC::Unreal::FWeakObjectPtr, 4> worn; // up to three pieces, and the mesh that is seen if the other only moves it
    int lookShown = -1, playerShown = -1;
    double nextTry = 0, clipUntil = 0;
    const wchar_t* clip = nullptr;
    uint32_t attacksShown = 0;
    static constexpr float kTint = 1;
    void play(const wchar_t* name, bool loop, float rate);
    void wear(size_t slot, RC::Unreal::AActor* beside, const wchar_t* mesh, const wchar_t* bone, bool fitted = false);
    void dress(RC::Unreal::AActor* beside, const wchar_t* skin);
    bool spawn(RC::Unreal::AActor* beside, Vec3 pos, float yaw);
};

// Enemies follow the host: the host reports its own, a joined game moves its copies of the same ones.
class Enemies {
public:
    std::vector<EnemyBatch> report(double now, uint32_t level, const std::vector<Vec3>& players, bool all = true); // host; not all: those that move near a player
    std::array<uint32_t, kMaxPlayers> counted{};           // host: hits heard from each player
    int self = 0;                                          // joined: which player this is
    // Host: enemies that died since the last call. Send these reliably; report() no longer lists them.
    EnemyBatch deaths(uint32_t level);
    std::vector<EnemyAnim> animations(double now);  // host: what began or stopped since the last call
    void receive(const EnemyAnim& anim);            // joined
    void receive(const EnemyBatch& batch, double now);                                            // joined
    void follow(double now, uint32_t level, Vec3 me);                                                      // joined, every frame
    std::function<void(const EnemyHit& hit)> onHit; // joined: this player hurt an enemy
    // Host: applies a joined player's hit. Returns the enemy and the share of its health, or null if refused.
    void hitSteps(RC::Unreal::UObject* enemy);
    // Whoever listens for hits on this enemy (its health bar, its helpers) hears of one made in another game.
    static void tellOfHit(RC::Unreal::UObject* enemy, float amount);
    static inline bool telling = false; // while doing so
    std::vector<Stage> stages();                     // host: bosses whose fight has moved on since the last call
    void stagesAgain() { told.clear(); }             // someone new has to hear them all
    void receive(const Stage& s) { stage[s.id] = s; } // joined
    int staggers = 0;
    std::pair<RC::Unreal::UObject*, float> takeHit(const EnemyHit& hit, Vec3 player);
    std::function<void(RC::Unreal::UObject*, uint32_t id)> onSavable; // scan came across a door, a lever, ...
    void began(RC::Unreal::UObject* enemy);          // one was just made
    std::vector<Summon> summons(double now, uint32_t level); // host: enemies without a spawner, for the others to make
    void receive(const Summon& s, double now);       // joined
    std::vector<EnemyBatch> missing(double now, uint32_t level, Vec3 host); // host: the ones that do not exist here
    static bool isSpawner(RC::Unreal::UObject* o);
    bool absent(RC::Unreal::UObject* spawner) const; // joined: a boss that is alive in this player's save, but not in the host's game
    std::function<void(RC::Unreal::UObject* spawner, bool awake)> onGone; // it was just taken out of sight
    static bool isBoss(RC::Unreal::UObject* spawner);
    bool wake(const Wake& w, RC::Unreal::AActor* me);
    // Joined: a boss's fight has begun. It begins here too once this player is close.
    void receive(const Wake& w, double now) { if (starts.size() < 20) starts.push_back({w, now}); }
    // The starts of boss fights that could not happen here yet. near_: where the players are, this one first.
    void begin(double now, const std::vector<Vec3>& near_, RC::Unreal::AActor* me, bool joined);
    int begunHere = 0;
    std::function<void(RC::Unreal::UObject* spawner)> onArena; // host: such a fight began
    std::string trial(const std::string& what, RC::Unreal::AActor* me, Vec3 at); // for tests
    std::string wakeNearest(Vec3 to);                // for tests
    static bool inBossFight(RC::Unreal::UObject* enemy);
    std::optional<Vec3> bossFight(uint32_t level);   // where a boss is awake, if one is
    void bringBack();                                // every enemy returns, as after resting: a few each frame
    bool bringSome();
    float toughness = 1, sturdy = 1, fierce = 1; // for the size of the party: health of bosses, of the others, and the damage they do
    bool sharing = false;
    // Bosses that wait for a player to walk into their arena. The game notices that by the edge being crossed, which a player who
    // arrives by going to a teammate never does, and takes one player leaving for everybody leaving. Here it goes by who is inside.
    enum class Arena { None, Whale, StoneWhale, Mage };
    static Arena arenaOf(RC::Unreal::UObject* spawner);
    void arenas(double now, const std::vector<Vec3>& players, bool joined);
    bool startArena(RC::Unreal::UObject* spawner);
    void showBars(double now, Vec3 me, RC::Unreal::AActor* pawn); // the health bars of bosses being fought, again after this player died
    bool follows(RC::Unreal::UObject* spawner);  // joined: is its enemy moved by the host?
    int made = 0, returned = 0, hiddenNow = 0, removed = 0;
    void scan(uint32_t level);                      // every frame: looks through a few of the game's objects
    std::vector<RC::Unreal::UObject*> all();        // every enemy known
    void release();                                                                               // gives the enemies back to this game's AI
    std::optional<Vec3> placeOf(uint32_t id);                   // joined: where the host's enemy is shown
    uint32_t idOf(RC::Unreal::UObject* enemy);                 // 0 if it is not synced
    RC::Unreal::UObject* synced(uint32_t id);                  // joined: the enemy that follows the host's
    std::string describe(uint32_t id);  // for tests
    void record(std::ostream& out, double at);  // for tests: where every synced enemy really is
    std::optional<std::pair<uint32_t, Vec3>> aimedAt(const Aim& aim); // the living enemy looked at, and its place
    std::optional<Vec3> above(uint32_t id);                           // just over the head of this one, if it lives and is here
    RC::Unreal::UObject* nearestTo(Vec3 at);  // for tests
    std::optional<Vec3> nearest(Vec3 to); // for tests
    std::optional<Vec3> home(Vec3 near_, const std::string& kind); // for tests: where such an enemy lives
    uint32_t hurtNearest(Vec3 to, float amount); // for tests
    uint32_t killNearest(Vec3 to);      // for tests
    int kills = 0; uint32_t lastKill = 0; // enemies that died here because they died in the host's game
    int ghosts = 0; // told to die, but would not
    int animsSent = 0, animsPlayed = 0, animsFailed = 0;
    double delay() const { return clock.delay(); }
    double showing() const { return shownNow; } // joined: the moment of the host's game now shown
    struct Stats { int fromHost = 0, matched = 0, unplaced = 0; float firstGap = 0, gap = 0, farthest = 0; uint32_t which = 0; } stats;           // gaps in cm, averages
private:
    static constexpr float kParts = 90'000; // more than any hit takes
    struct Track { bool parts = false; Interpolator motion; double heard = 0; double diedAt = -1e9; bool dead = false, killed = false, driven = false; float firstGap = -1, hostHp = 0, hp = -1; HealthView health; uint32_t counted = 0; double sent = 0; std::string hold; float holdRate = 1; int killTries = 0; double nextKill = 0; bool awake = false, boss = false, shownAwake = false; Vec3 at; double lacking = 0, nextSpawn = 0, nextStage = 0; std::optional<float> sword; int spawnTries = 0; bool hidden = false, trap = false, guarded = false, untouchable = false, unguarded = false; double hiddenSince = 0, nextTouch = 0; RC::Unreal::FWeakObjectPtr enemy; };
    std::map<uint32_t, RC::Unreal::FWeakObjectPtr> spawners; // and enemies placed in the level without one
    std::map<uint32_t, Track> tracks;
    struct Seen { RC::Unreal::FWeakObjectPtr enemy; Vec3 pos; std::string montage; float position = 0; bool holding = false; int repeats = 0; double began = 0, told = 0; Vec3 sentAt; float sentYaw = 0, sentHp = -1; double sent = 0, changed = 0; int state = 0; };
    RemoteClock clock{1.0 / 30};
    std::vector<EnemyAnim> waiting; // joined: animations whose moment has not come yet
    std::map<uint32_t, Stage> stage, told; // joined: as heard; host: as sent
    std::vector<std::pair<Wake, double>> starts;
    double scanTook = 0, scanBegan = 0; int objectsSeen = 0; // for the log
    std::map<uint32_t, double> shownSince; // spawners whose part of the map is there, and since when
    std::map<uint32_t, Seen> seen; // host: the enemies reported last
    uint32_t indexedLevel = 0;
    double hostHeard = 0, resumed = 0; // joined: when anything came last, and when it began to after a silence
    double shownNow = 0, newest = 0; // newest: sent with the newest batch heard
    uint32_t hits = 0;                // joined: this player's hits so far; the host counts the same ones
    int32_t cursor = 0;
    RC::Unreal::UClass* spawnerClass = nullptr;
    RC::Unreal::UClass* savableClass = nullptr;
    struct Hidden { double heard = 0, since = 0; RC::Unreal::FWeakObjectPtr enemy; double at = 0; bool boss = false, awake = false, told = false; }; // at: when it was hidden
    std::map<uint32_t, Hidden> hidden;   // joined: enemies here that the host's game does not have
    struct Made { Summon what; double heard = 0; RC::Unreal::FWeakObjectPtr enemy; };
    std::map<uint32_t, Made> makes;      // joined: summoned enemies made on the host's word
    std::vector<RC::Unreal::FWeakObjectPtr> newcomers, returning;
    bool making = false;
    double nextSummons = 0, nextMissing = 0, nextArenas = 0;
    struct Waiting { RC::Unreal::FWeakObjectPtr enemy; double since = 0, tried = -1e9; bool begun = false; };
    std::map<uint32_t, Waiting> arenaBosses;
    std::map<uint32_t, std::pair<RC::Unreal::FWeakObjectPtr, RC::Unreal::FWeakObjectPtr>> bars; // boss, and the player whose screen has its bar
    void hide(uint32_t id, Hidden& h, bool on);
    void settle(RC::Unreal::AActor* e, Track& t, double now); // joined: seen, touched and hurt here just as in the host's game
    static void guardAgain(RC::Unreal::UObject* spawner, Track& t);
    std::map<uint32_t, RC::Unreal::FWeakObjectPtr> summoned; // made while playing without a spawner: only for choosing targets
};

// Enemy shots. The host's fly as the game made them. In a joined game a copy of the same class follows the same path,
// shown together with the enemy that fired it, and uses the game's own hit check on that player: whether a shot hits
// you is decided by what you saw. The host therefore ignores what shots do to teammates' bodies.
class Shots {
public:
    ~Shots() { if (active == this) active = nullptr; }
    void start(bool host);
    void stop();
    struct Report { std::vector<ShotSpawn> began; std::vector<ShotStates> states; std::vector<ShotEnd> ended; };
    Report report(double now, uint32_t level, Enemies& enemies);    // host, every frame
    void receive(const ShotSpawn& s);                               // joined
    void receive(const ShotStates& s);
    void receive(const ShotEnd& e);
    void follow(Game& game, double now, double show, uint32_t level, Enemies& enemies); // joined, every frame
    void record(std::ostream& out, double at) const;                // for tests
    static const std::vector<Effect>* effectsOf(RC::Unreal::UObject* copy); // what the host's one does to whom it hits
    bool trace = false; // for tests: log what becomes of each
    int count = 0, failed = 0, removed = 0;
    float worst = 0;
private:
    struct Shot { RC::Unreal::FWeakObjectPtr actor; uint32_t id = 0; Vec3 pos, vel; };
    struct Copy { Copy() { motion.fastest = 1e6f; } ShotSpawn spawn; Interpolator motion; double end = 0; bool made = false; double released = 0; float nearest = 1e9f; RC::Unreal::FWeakObjectPtr actor; };
public:
    std::function<void(RC::Unreal::UObject*)> onEnemy; // an enemy was made
    std::function<void(RC::Unreal::UObject*)> onOther; // something else was, that is no enemy's shot
private:
    static inline Shots* active = nullptr;
    bool hosting = false, making = false, hooked = false;
    std::vector<RC::Unreal::FWeakObjectPtr> begun;
    std::vector<Shot> flying;
    std::map<uint32_t, Copy> copies;
    uint32_t nextId = 1;
    double nextStates = 0;
    void begin(RC::Unreal::UObject* o);
};

// Doors, levers, lifts and barricades. The game records what happens to them through one function of their common base
// class; the same change is recorded in the other games, and the object is then told to look like its record.
// Chests, and what lies in the level to be picked up, are each player's own, unless the host has chosen to share them:
// then a chest opens for everyone, and everyone gets what one of them finds, once. What enemies drop is always each player's own.
class World {
public:
    ~World() { if (active == this) active = nullptr; }
    void start();
    void stop();
    void found(RC::Unreal::UObject* o, uint32_t id);             // from Enemies::scan
    std::vector<WorldChange> changes(uint32_t level, int self);  // made in this game since the last call
    void receive(const WorldChange& c);
    void apply(uint32_t level);                                  // every frame
    std::function<void(const WorldChange& c, const std::string& item)> onShared; // this player got what another found; item is empty for a chest
    struct Thing { uint32_t id; Vec3 pos; bool chest; };
    std::optional<Thing> aimedAt(const Aim& aim);                // the item or chest looked at, if it still holds something
    void left(int player) { for (auto& c : all) if (c.by == player) c.by = kNobody; } // their number may go to somebody else
    const std::vector<WorldChange>& history() const { return all; } // for players who join later
    std::optional<Vec3> nearest(Vec3 to);                        // for tests: an item or chest
    std::string test(Vec3 near_);                                // for tests: changes the nearest object; its name
    std::string look(uint32_t id);                               // for tests
    std::string census();                                        // for tests
    int sent = 0, applied = 0, items = 0, owned = 0, unread = 0; // owned: a shared item this player already had
    void again();                                                // this player's level was loaded anew: what was opened is opened again
    size_t later() const { return waiting.size(); } // changes to things that are not loaded here yet
    bool shareItems = false;
    uint32_t last = 0;
    static RC::Unreal::UClass* base();
private:
    struct Made { RC::Unreal::FWeakObjectPtr who; int32_t index, value; };
    static inline World* active = nullptr;
    bool hooked = false, applying = false;
    std::map<uint32_t, RC::Unreal::FWeakObjectPtr> objects;
    std::vector<Made> made;
    std::vector<WorldChange> waiting, all;
    void remember(const WorldChange& c);
    enum class Kind { Own, Way, Item, Chest }; // Own: never shared
    static Kind kindOf(RC::Unreal::UObject* o);
    bool shared(RC::Unreal::UObject* o) const { const Kind k = kindOf(o); return k == Kind::Way || (k != Kind::Own && shareItems); }
};

// Host only: makes enemies fight every player. Each teammate gets an unseen player body for enemies to aim at,
// and the game's questions "who do I fight?" and "where is the player?" are answered per enemy.
class Targeting {
public:
    ~Targeting() { active = nullptr; }
    struct Player { bool present = false; Vec3 pos; float yaw = 0, health = 0; };
    struct Chase { float distance = 1e9f; std::string enemy; bool fight = false; };
    Chase chase(int player) const; // the nearest enemy that is awake and after this player, and whether any of them makes it a fight
    std::function<void(int player, const Hurt& hurt)> onHurt; // an enemy hurt a teammate's body
    void update(Game& game, double now, const std::array<Player, kMaxPlayers>& players, Enemies& enemies, bool choose); // [0] is the host
    void hit(RC::Unreal::UObject* enemy, int player, float share, double now);
    void affect(RC::Unreal::UObject* body, const std::vector<Effect>& effects, RC::Unreal::UObject* by); // a hit on a teammate's body does this
    void strike(RC::Unreal::UObject* body, RC::Unreal::UObject* by, float amount, uint8_t flags, Vec3 from); // before that
    void stop();
    std::string status() const; // for the log
    std::string awake() const;  // for tests: the state of every enemy that is fighting
private:
    struct Choice { RC::Unreal::FWeakObjectPtr enemy; Threat threat; int player = 0; double seen = 0; bool attacking = false, sightOurs = false; };
    std::array<RC::Unreal::FWeakObjectPtr, kMaxPlayers> bodies;
    struct Blow { RC::Unreal::FWeakObjectPtr by; float amount = 0; uint8_t flags = 0; Vec3 from; std::vector<Effect> effects; };
    std::array<std::vector<Blow>, kMaxPlayers> struck; // since the last frame
    std::unordered_map<RC::Unreal::UObject*, Choice> choices;
    RC::Unreal::FWeakObjectPtr hostPawn;
    double nextSpawn = 0;
    bool hooked = false;
    int answered = 0, answeredForShots = 0, attacks = 0, attacksOnHost = 0;
    std::array<float, kMaxPlayers> given{}; // the health each body was last given
    static inline Targeting* active = nullptr;
    void hook();
    void see(RC::Unreal::UObject* enemy, Choice& c, RC::Unreal::UObject* body, float distance);
    RC::Unreal::UObject* targetFor(RC::Unreal::UObject* asking, bool& shot);
    void answer(RC::Unreal::UObject* asking, void* result);
};
} // namespace qdp
