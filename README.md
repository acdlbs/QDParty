# QDParty

Co-op for Queen's Domain, for up to four players. Our own mod, written from scratch: it **needs no other co-op mod**.
The download also holds [UE4SS 4.0.0](https://github.com/UE4SS-RE/RE-UE4SS/releases/tag/v4.0.0) (MIT License), the loader
that lets the game run mods, so there is nothing else to install.

**Version 0.15.1.** Tested with two to four copies of the game on one PC, **not yet by people on different PCs or over
Steam**. [What was tested](docs/TESTED.md) has the details.

## What you get

- **The same fight for everyone.** Enemies and bosses are in the same place with the same health, and go after any player.
  Bosses have more health with more players.
- **Going down instead of dying.** A teammate who stays close for 3 seconds raises you.
- **One world.** Doors, levers, chests and items found in the level are shared. What enemies drop is your own.
- **Resting together.** Enemies return for everyone, but not while a teammate is fighting.
- **A co-op save of its own**, made from yours the first time. Your own save is left as it was.
- **16 characters** to choose from, a colour for each player, and marks to point things out.
- **Made for lag.** Movement is smoothed, your ping is shown, and a lost connection comes back by itself.

## Install

Every player does this, with the same version:

1. Download `QDParty-<version>.zip` from the [latest release](https://github.com/acdlbs/QueensDomainCoop-Mod/releases/latest).
2. In Steam, right-click Queen's Domain, then *Manage*, *Browse local files*. Unzip everything into the folder that opens.
3. Start the game from Steam and load your save.

**Updating:** close the game and unzip the new version over the old one. Your settings are kept.

**Already have UE4SS there**, set up your own way? Then copy only `ue4ss\Mods\QDParty` from the zip.

**Switching mods off:** rename `dwmapi.dll` in `QueensDomain\Binaries\Win64` to `dwmapi.dll.off`. Close the game before you
start another one that has anti-cheat.

## Play

Press **F9** for the menu.

- **Host:** *Host a game*, then *Invite a Steam friend*. Or *Copy an invitation to send*.
- **Join:** accept the Steam invitation. Or copy the one your friend sent, and choose *Join: paste a friend's invitation*.

| Key | |
|---|---|
| F9 | menu: host, join, invite, choose your character and your save |
| Middle mouse button, or press the right stick | mark the enemy, item, chest or place you look at for everyone |
| Ctrl+F8 | go to a teammate. Not within 10 seconds of being hurt |
| Ctrl+F5 / Ctrl+F6 / Ctrl+F7 | host / join the address in `qdparty.ini` / leave |

The player with the best connection should host, by cable if possible: everything goes through the host.

### Without Steam

The host sets a `Key` of 4 to 32 letters and numbers in `qdparty.ini` and needs UDP port 27800 reachable. The others set the host's
`Address` and the same `Key`. Copy `qdparty.example.ini` in the `QDParty` mod folder to `qdparty.ini` to begin. This way the traffic
is not encrypted, so only play with friends.

## When something goes wrong

| | |
|---|---|
| "No signal", then "Reconnecting" | wait: the mod tries for three minutes |
| The game crashed, or it gave up | F9, *Rejoin the last game*. It works for 12 hours. A host who crashed hosts again, and the old invitations still work |
| "The host has a different version of the mod" | everyone installs the same version |
| "No answer from the host" | is the host still hosting? Without Steam: check the address, the key and the firewall |
| "Bad connection" | packets are getting lost: use a cable, stop downloads, or let somebody else host |
| Nothing happens on F9 | load a save first. If it still does nothing, `dwmapi.dll` is not in `QueensDomain\Binaries\Win64` |
| You want your own save back | F9, *Return to your own save*, after leaving. Copies of your saves are in `QDPartyBackups` |

`qdparty.log` in the `QDParty` mod folder says what the mod did. Save it before you start the game again: each start begins a
new one. **Do not post it in public**, as it can hold names and a join key, and never pass on `qdparty.last`, which holds the key to
your session. Run no other co-op mod at the same time.

## What is here

| | |
|---|---|
| [`docs/TESTED.md`](docs/TESTED.md) | What was tested, what was not, and known gaps |
| [`docs/HOW_IT_WORKS.md`](docs/HOW_IT_WORKS.md) | Who decides what, the network code, and lag |
| [`qdparty`](qdparty) | The mod: source, settings, tests and build |
| [`docs/GAME_NOTES.md`](docs/GAME_NOTES.md) | How the game itself works, as far as the mod needs it |
| [`re`](re) | Tools for building the mod and studying the game |
