// A separate save for playing together. The game keeps its saves in numbered slots; the co-op save of slot n is n + 100,
// which the game's title screen never shows.
#pragma once
#include "game.hpp"

namespace qdp {
enum class SaveChoice { Continue, Fresh, Same }; // the co-op save so far; a new copy of the own save; the own save itself

class Saves {
public:
    static constexpr int kApart = 100;
    enum class Result { Ready, Loading, Failed };
    // Before playing together. Loading: the level is being opened again with the co-op save.
    Result enter(Game& game, double now, SaveChoice choice);
    Result back(Game& game, double now); // to the player's own save
    bool keep(Game& game, double now);   // before a death: the game goes back to what was last written, but the others' games do not
    void watch(Game& game, double now);  // at the title screen the own save is the current one again
    bool shared(Game& game, double now); // is the co-op save in use?
    std::string said;                    // what happened, for the player
    int slot(Game& game, double now);
    bool setSlot(int slot);
    std::string nameOf(int slot, bool suspend);
private:
    double nextLook = 0;
    bool write(Game& game, double now, bool suspend);
    bool load(Game& game, double now);
    bool onDisk(int slot);
};
} // namespace qdp
