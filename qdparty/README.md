# The mod: source, settings and build

A UE4SS 4.0.0 C++ mod. To install and play, see
the [main page](../README.md). See also [how it works](../docs/HOW_IT_WORKS.md) and [what was tested](../docs/TESTED.md).

## Settings

All optional. Copy [`qdparty.example.ini`](qdparty.example.ini) to `qdparty.ini` in the `QDParty` mod folder.

| | |
|---|---|
| `Name` | what teammates see. Empty: your Steam name |
| `Look` | your character. Easier to choose in the menu |
| `Save` | what the menu begins with: `continue` the co-op save, a `fresh` copy of yours, or the `same` save |
| `BossHealthPerPlayer` | how much more health a boss has for each further player: `0.6` is 60 %. The host's number counts, as for the next three |
| `EnemyHealthPerPlayer` | the same for every other enemy: `0.5` |
| `EnemyDamagePerPlayer` | how many times harder enemies hit for each further player: `1.3` is x1.3 for two players, x1.69 for three, x2.2 for four. `1` turns it off |
| `ShareItems` | `0`: everyone finds their own items and opens their own chests. `1`: what one finds, everyone gets. Also in the menu |
| `ShowPing` | `0` hides the ping numbers |
| `PingKey`, `PingPad` | the buttons for marks, by the engine's names |
| `Steam` | `0` turns Steam off |
| `Address`, `Key`, `Port` | for playing without Steam |

## Layout

| | |
|---|---|
| `core/` | knows nothing about the game, so it can be tested alone |
| `core/session.*` | host and join, reliable and unreliable messages, ping, relaying |
| `core/udp.*`, `core/steam.hpp` | how packets travel; a bad connection for tests; invitations |
| `core/messages.hpp`, `core/wire.hpp` | every message, and the checks on what arrives |
| `core/motion.hpp` | the other PC's clock, and smooth movement |
| `core/threat.hpp`, `laststand.hpp`, `marks.hpp` | whom an enemy fights; going down; marks and messages on screen |
| `mod/main.cpp` | settings, keys, menu, and the step of every frame |
| `mod/game.*` | the player, teammates' bodies, enemies, shots, the world, targeting |
| `mod/bosses.*`, `beams.*`, `effects.cpp` | hazards and the rules of shared fights; beams; poison, fire and the like |
| `mod/party.*`, `looks.hpp` | the screen, going down; the characters |
| `mod/saves.*`, `steam.*`, `reflect.hpp` | the co-op save; Steam; calling the game by name |
| `mod/trials.cpp`, `dissect.cpp` | for tests and for studying the game |

## Build

Visual Studio 2022 with C++, and Python 3.

- `test.bat` builds and runs the core tests. No game needed.
- `build.bat` builds `build/main.dll`. Copy it to `ue4ss/Mods/QDParty/dlls/main.dll`, and add an empty `enabled.txt` in `QDParty`.
  It links against your installed `UE4SS.dll`, so UE4SS itself (and Rust) need not be built. `QDP_DEPS` must hold `RE-UE4SS` (tag
  v4.0.0, with the `deps/first/Unreal` submodule, which needs a GitHub account linked to Epic Games) and `probe/` with: fmt 11.2.0,
  imgui v1.92.1, ImGuiColorTextEdit v1.2.0 (UE4SS-RE), IconFontCppHeaders, glaze v6.4.0, zydis v4.1.1 with submodules, and
  PolyHook_2_0 at the commit UE4SS names.
- `package.ps1` makes the zip for players, with UE4SS inside. It only takes UE4SS's official zip.

### Releasing

1. Add a `## 0.18.0` section to [`CHANGELOG.md`](../CHANGELOG.md), and change "Version ..." in the main README.
2. Commit, then `git tag v0.18.0` and `git push origin main v0.18.0`.
3. [The workflow](../.github/workflows/release.yml) tests, builds and packs it, and publishes the zip on GitHub and Nexus Mods.

Whenever a message changes, raise `kProtocol` in `core/session.hpp`, or games of different versions will misread each other.

## Testing with several copies on one PC

`QDPARTY_INI` points a copy of the game at its own settings file and turns the `Test...` settings on, all listed at the top of
`mod/main.cpp`. The most useful: `AutoStart=host|join`, `TestLevel=<map>`, `TestStep=<cm>`, `TestLag`, `TestJitter` (ms) and `TestLoss`
(%) for a bad connection, and `TestCut` with `TestCutFor` for one that stops every so many seconds. Each copy then also writes where
everything was; `tools/desync.py` compares two of those files.

## Roadmap

1. Play 0.17 over Steam, and fix what that shows.
2. A play-through to the end, with every boss fought by hand.
