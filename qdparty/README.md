# QDParty

Our own co-op mod for Queen's Domain: a UE4SS 4.0.0 C++ mod, written from scratch. QDCoop served as a reference
for *what* a co-op mod for this game has to do (its README, and the behavior notes in
[`docs/RE_NOTES.md`](../docs/RE_NOTES.md)). None of its code or files are used here.

## Status: 0.7.0, playable by design, not yet played by two people

| | |
|---|---|
| Host and join by address and key, up to 4 players | works: tested with two copies of the game on one PC |
| An enemy killed in the host's game dies in the others | works for kills made by a test, not tried with a weapon |
| Packet loss, reordering, junk packets, wrong key, full session, different game version | covered by the core tests |
| Enemies fight every player | with player 2 beside enemies and the host 30 m away: 7 attacks and 106 damage to player 2, none to the host. There is no fair comparison run yet: with targeting off the mod makes no body and counts no attacks, so that run could only show zero. Melee enemies only so far |
| Damage from the host's enemies reaches the joined player | the amounts match in both logs; a dead teammate is left alone |
| A joined player hurts and kills the host's enemies | health falls alike in both games and the enemy dies in both. The hits were made by a test calling the game's damage function, not by swinging a weapon. Kill rewards are meant to go to everyone: not checked |
| Enemies are in the same place in both games | compared with the host at the same moment, two copies on one PC, about 80 enemies: within 30 m of a player 99 % of samples within about 10 cm, worst about 40 cm; at any distance 99 % within about 30 cm, worst about 1 m. With 155 ms ping and 3 % loss: 99 % within 25 cm near players, worst 1.8 m. Joined games show the host about 0.1-0.2 s late |
| Enemy attack animations in joined games | played at the moment they belong to; no failures in the test log, not yet judged by eye |
| No hitches from the mod | 1-2 ms a frame; longest frame 17 ms at 110-140 frames a second |
| Teammates move smoothly | over a simulated bad connection (about 155 ms ping, jitter, 3 % loss): typically 0.2 cm from where they really were, 99 % within 1.5 cm |
| Going down and being raised | at no health you go down for 30 s (10 s less each time, at least 10); a teammate within 2.5 m raises you in 3 s to 40 % health. If nobody does, or nobody stands, it is the game's own Game Over. Seen with player 2 down and the host raising them; the other way round is not tested |
| Doors, gates, levers, lifts, barricades and secret walls | opened for one, opened for all; players who join later are sent what was opened in the session (not tested). Seen for one secret wall, set off by a test; the other kinds use the same path but were not each tried. Your own save records it too. Keys, quests, shops, chests and boss records are never shared |
| Dying and coming back | after Game Over, Continue kept player 2 in the session; Ctrl+F8 took them back to the host, where all 102 enemies nearby matched again. Ctrl+F8 does not work within 10 s of being hurt |
| Saves are copied to `QDPartyBackups` when a session starts | tested with a dummy save |
| Teammates' names, health and prompts on screen; a knight with helmet and axe that walks and swings | seen in screenshots |
| Enemy shots | 8 arrows from a Mossy Archer flew at player 2, and player 2's copies were within 1 cm of the host's path at the same moment. Whether a shot hits is decided in the game of the player it hits. Arrows hurt player 2; effects such as poison or fire are not passed on yet. Lasers, ground waves and boss attacks are not covered |
| Bosses, cutscenes, resting together, shared pickups, separate co-op saves, a menu, Steam invites | not started or not tested |

Not tested: two real PCs, a real internet connection, more than two copies of the game.

## Try it

Do not run it together with QDCoop: QDParty switches itself off if QDCoop is loaded.

1. Build it, and copy `build/main.dll` to `ue4ss/Mods/QDParty/dlls/main.dll`. Add an empty `enabled.txt` in `QDParty`.
2. Copy `qdparty.example.ini` to `QDParty/qdparty.ini`. To join, fill in the host's `Address` and `Key`.
3. In a level: **Ctrl+F5** hosts, **Ctrl+F6** joins, **Ctrl+F7** leaves, **Ctrl+F8** goes to a teammate. The host's key is in the UE4SS console and
   in `qdparty.log`.

The host needs UDP port 27800 reachable. Traffic is not encrypted, so play with friends, not strangers.

## Build

Visual Studio 2022 with C++, and Python 3.

- `test.bat` builds and runs the core tests. No game needed.
- `build.bat` builds the mod. It links against your installed `UE4SS.dll`, so UE4SS itself (and Rust) need not be
  built. `QDP_DEPS` must hold `RE-UE4SS` (tag v4.0.0, with the `deps/first/Unreal` submodule, which needs a GitHub
  account linked to Epic Games) and `probe/` with: fmt 11.2.0, imgui v1.92.1, ImGuiColorTextEdit v1.2.0 (UE4SS-RE),
  IconFontCppHeaders, glaze v6.4.0, zydis v4.1.1 with submodules, and PolyHook_2_0 at the commit UE4SS names.

## Layout

- `core/`: networking, messages, smoothing, targeting. Knows nothing about the game, so it can be tested alone.
- `mod/game.*`: everything that touches the game. `mod/main.cpp`: settings, keys, and the per-frame step.

For tests, `QDPARTY_INI` points a copy of the game at its own settings, which may add `AutoStart=host|join`,
`TestLevel=<map>` and `TestStep=<cm>`.

## Roadmap

1. Play it with two people on two PCs, and fix what that shows.
2. Bosses: do they start, fight and end for everyone? Their lasers, ground waves and arena effects.
3. Rests and checkpoints together, so that enemies come back for everyone at once.
4. A co-op save kept apart from solo saves.
5. Poison, fire and other effects from the host's enemies; enemies stronger with more players.
6. A menu instead of an ini file, and Steam invites instead of addresses.
