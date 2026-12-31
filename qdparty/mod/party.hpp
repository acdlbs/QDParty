// What players of a party share on top of the game: going down instead of dying, and seeing how the others are doing.
#pragma once
#include "../core/laststand.hpp"
#include "../core/marks.hpp"
#include "game.hpp"

namespace qdp {
// Holds back the game's own player death while a teammate can still help.
class Mortality {
public:
    LastStand rule;
    ~Mortality() { if (active == this) active = nullptr; }
    void start();
    void stop();
    void watch(RC::Unreal::UObject* pawn); // for the menu, also without a session
    LastStand::Event update(Game& game, double now, bool anyoneStanding, int helpers); // every frame
    // What this player can do now. Down: nothing at all. Busy: only look around, while raising someone.
    bool busy = false, menu = false;
    bool raiseHere = false; // someone lies here: the key for using things raises them instead
    int held = 0; // deaths held back
    std::function<void()> onDeath; // just before the game's own death: what this player has can still be written down
    std::function<void()> onLife;  // a new body: after a death, or when a level was loaded
    std::string push(RC::Unreal::UObject* pawn, bool fall); // for tests: what keys, mouse and pad would do; or the end of this player's health
    int refused = 0; // key presses and movements that did nothing because of that
private:
    static inline Mortality* active = nullptr;
    bool hooked = false, playing = false, standing = false, letDie = false, still = false, dying = false;
    double clock = 0;
    RC::Unreal::FWeakObjectPtr player;
    RC::Unreal::UFunction* kill = nullptr;
    bool holdBack(RC::Unreal::UObject* who);
    bool die();
    enum class Input { Other, Look, Move, Act, Use };
    static Input kindOf(RC::Unreal::UFunction* f);
    bool refuses(RC::Unreal::UObject* who, RC::Unreal::UFunction* f) const;
    void stand(RC::Unreal::UObject* who);
};

// Names, health and prompts, drawn with the game's own HUD.
class Hud {
public:
    struct Mate { std::string name; int player = 0; Vec3 pos; float health = 0, maxHealth = 100, distance = 0; bool down = false, here = false; int ping = -1; bool silent = false; }; // ping: milliseconds, not shown below 0; silent: nothing heard for a moment
    struct Line { std::string text, value; bool title = false; }; // value: what can be changed with left and right
    std::vector<Line> menu; // open while there are lines
    int chosen = 0;
    std::string hint;
    std::vector<Mate> mates;
    struct Mark { std::string text; Vec3 pos; int player = 0; };
    std::vector<Mark> marks; // what players point out
    Feed feed;
    std::string warning;        // about the connection, below the teammates
    std::string message, small; // middle of the screen
    float progress = -1;        // bar under the message, 0 to 1; none below 0
    ~Hud() { if (active == this) active = nullptr; }
    void start();
    void clear() { mates.clear(); marks.clear(); feed.clear(); warning.clear(); message.clear(); small.clear(); progress = -1; }
    int drawn = 0;
private:
    static inline Hud* active = nullptr;
    bool hooked = false;
    void draw(RC::Unreal::UObject* hud, int width, int height);
};
} // namespace qdp
