# QDParty

Our own co-op mod for Queen's Domain: a UE4SS 4.0.0 C++ mod, written from scratch. It needs no other co-op mod and
contains no code or files of one.

## Status: 0.8.0, playable by design, not yet played by two people

| | |
|---|---|
| Host and join by address and key, up to 4 players | works: tested with two copies of the game on one PC |
| An enemy killed in the host's game dies in the others | works for kills made by a test, not tried with a weapon |
| Packet loss, reordering, junk packets, wrong key, full session, different game version | covered by the core tests |
| Enemies fight every player | with player 2 beside enemies and the host 30 m away: 7 attacks and 106 damage to player 2, none to the host. There is no fair comparison run yet: with targeting off the mod makes no body and counts no attacks, so that run could only show zero. Melee enemies only so far |
| Damage from the host's enemies reaches the joined player | the amounts match in both logs; a dead teammate is left alone |
| A joined player hurts and kills the host's enemies | health falls alike in both games and the enemy dies in both. The hits were made by a test calling the game's damage function, not by swinging a weapon. Player 2's hits also count towards staggering an enemy |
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
| Bosses | one boss so far, the dragon and his rider: player 2 started the fight, it woke in both games with its health bar, attacked player 2, the rider jumped off at the right moment, both died in both games, and each player got the reward once. The blows were made by a test. Bosses have more health with more players (`BossHealthPerPlayer`, 0.6 each). Other bosses are not tried; the Whale King's breakable legs and horn count each player's hits apart |
| Boss-type attacks (fire puddles, ground attacks, fireballs) | six kinds set off by a test all appeared for player 2 |
| Enemies a boss summons | one summoned by a test appeared for player 2; an enemy missing in one game is made again |
| Resting together | one player rests at a checkpoint and the enemies return for everyone (about 410 in both games, spread over frames so that nothing stutters). Refused while a teammate fights |
| Menus and pickups do not pause the game while playing together | by design, not checked by hand |
| A co-op save apart from your own | made from your save the first time, then continued. Your own save is only written up to the moment you switch, and is the current one again at the title screen or with *Return to your own save*. Tested with dummy saves |
| Menu (F9): host, join, invite, choose the save, leave | seen in screenshots, used with real key presses. Gamepad buttons and pasting an invitation are not tried |
| Steam invitations and playing over Steam without opening a port | the mod finds Steam and lists online friends. **No invitation has been sent and no two Steam accounts have connected yet**: only tested against a pretend Steam in the core tests |
| Cutscenes, shared pickups, poison and fire from the host's enemies | not started |

Not tested: two real PCs, a real internet connection, more than two copies of the game.

## Try it

Run no other co-op mod at the same time. QDParty switches itself off if it finds QDCoop loaded.

1. Build it, and copy `build/main.dll` to `ue4ss/Mods/QDParty/dlls/main.dll`. Add an empty `enabled.txt` in `QDParty`.
2. Load your save and press **F9** for the menu. *Host a game*, then *Invite a Steam friend*, or *Copy an invitation to
   send* and let your friend choose *Join: paste a friend's invitation*.
3. Keys without the menu: **Ctrl+F5** hosts, **Ctrl+F6** joins, **Ctrl+F7** leaves, **Ctrl+F8** goes to a teammate.

Without Steam: copy `qdparty.example.ini` to `QDParty/qdparty.ini` and fill in the host's `Address` and `Key`. The host
needs UDP port 27800 reachable, and finds the key in the UE4SS console and in `qdparty.log`. That traffic is not
encrypted, so play with friends, not strangers. An invitation holds the key to your session: send it only to who may join.

All players need the same version of QDParty.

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

1. Play it with two people on two PCs over Steam, and fix what that shows.
2. Try the other bosses, one by one.
3. Poison, fire and other effects from the host's enemies.
4. Cutscenes and shared pickups.
