# For coding agents

QDParty is a co-op mod for Queen's Domain (Steam, Unreal Engine 4.27.2, single player). It is a C++ mod for UE4SS 4.0.0, Windows only.
Every player runs their own full game; the mod keeps the games alike by sending what matters between them.

Read these first, they are short:

- [docs/HOW_IT_WORKS.md](docs/HOW_IT_WORKS.md): who decides what, the connection, lag, saves
- [docs/GAME_NOTES.md](docs/GAME_NOTES.md): how the game behaves, and its traps
- [docs/TESTED.md](docs/TESTED.md): what was tried and how, and the known gaps
- [qdparty/README.md](qdparty/README.md): settings, what each file does, build, release

## Commands

Run from the repository, on Windows with Visual Studio 2022 (C++) and Python 3.

| | |
|---|---|
| `qdparty\test.bat` | builds and runs the core tests. Needs neither the game nor the dependencies: run it after every change to `core/` |
| `bash .github/scripts/fetch-deps.sh <folder>` | fetches the public dependencies, for `QDP_DEPS` |
| `qdparty\build.bat` | builds `qdparty\build\main.dll`. Needs `QDP_DEPS`, and an installed `UE4SS.dll` (`QDP_UE4SS_DLL` if it is not in the usual Steam folder) |

The build also needs UE4SS's `deps/first/Unreal` submodule. It is only for GitHub accounts linked to Epic Games, so a person has to
arrange that. Do not look for a way around it, and never commit those headers. Without them you can still work on `core/` and its tests.

With `QDP_DEV=1` set, `build.bat` makes a test build with extra tools. Never release that one.

## Where things go

- `qdparty/core/` knows nothing about the game or UE4SS: messages, session, smoothing, targeting, going down. Logic that can live here
  should, with a test in `qdparty/tests/core_tests.cpp`.
- `qdparty/mod/` talks to the game. `main.cpp` holds the settings and the step of every frame, and joins the rest together.
- A new `.cpp` file has to be added to the `cl` line in `build.bat`, or `test.bat` for the core.

## Rules that keep it working

- **The host decides** about enemies, bosses and their health. A joined game follows. Each player's own game decides about their items,
  skills, quests and saves.
- **Never trust a message.** Check lengths, ranges, classes and who sent it, as the others in `core/messages.hpp` do.
- **Raise `kProtocol`** in `core/session.hpp` whenever a message changes. Everyone in a session then has to update.
- **Call the game by name through `Call`** and read settings through `valueOf` (`mod/reflect.hpp`). They check that the names and sizes
  fit, and remember lookups, which are slow. A name that is not there must do nothing, not crash.
- **Keep game objects in `FWeakObjectPtr`** between frames. The game destroys them at any time.
- **Look before acting on an object at 0,0,0**: its part of the map is not loaded.
- **Hooks run for every script function.** Compare names first and do nothing slow. Work that loops over all objects is spread over frames.
- **Boss fights start only once.** Starting one before the boss is there uses it up. See the game notes.
- **Saves belong to the player.** The co-op save is a slot of its own, and all saves are backed up before a session. Take great care with
  anything that writes one, and test with copies.
- **What enemies drop is each player's own**, on purpose. There is no arrow pointing to teammates, also on purpose.

## Testing in the game

The core tests cannot show whether the game itself agrees, so a change in `mod/` has to be tried in the game with two copies:

- Give each copy its own settings file through the environment variable `QDPARTY_INI`, and its own `-UserDir=<folder>`, so that real saves
  are not touched. This also turns the `Test...` settings on (listed at the top of `mod/main.cpp`).
- One copy gets `AutoStart=host`, the other `AutoStart=join` and `Address=127.0.0.1:<port>`. Both get the same `Key`, and `Steam=0`.
- `TestTrials=<seconds> <what>,<seconds> <what>` does things a player would do by hand; see `mod/trials.cpp`.
- `TestLag`, `TestJitter` and `TestLoss` make the connection bad. Try network changes with them, and with three copies.
- `-RenderOffscreen -nosound` runs a copy without a window. Four copies are about as many as one PC can take.
- Read the log beside each settings file. `qdparty/tools/desync.py` compares where enemies were in two copies.

If you cannot run the game, say so, and say what was not tried. `docs/TESTED.md` only lists what was really tried, and how.

## Commits and releases

- Code: C++20 or later, short comments that say why, in plain English. Follow the style of the file you are in.
- When behaviour changes, update `CHANGELOG.md` and the page in `docs/` that describes it.
- **Never commit** the game's files or scripts taken out of it, DLLs, zips, logs, `qdparty.ini` or `qdparty.last`. Logs can hold names, and
  `qdparty.last` lets others join a session.
- **Pushing a tag `vX.Y.Z` starts a public release** on GitHub and Nexus Mods. Only do that when the maintainer asks for it. The steps are in
  [qdparty/README.md](qdparty/README.md#releasing).
