# QDParty

Our own co-op mod for Queen's Domain: a UE4SS 4.0.0 C++ mod, written from scratch. It needs no other co-op mod and
contains no code or files of one.

## Status: 0.15.0, playable by design, not yet played by people on different PCs

| | |
|---|---|
| Host and join by address and key, up to 4 players | works: tested with two, three and four copies of the game on one PC. A player who left and came back during a three-player session matched again |
| An enemy killed in the host's game dies in the others | works for kills made by a test, not tried with a weapon |
| Packet loss, reordering, junk packets, wrong key, full session, different game version | covered by the core tests |
| Enemies fight every player | with player 2 beside enemies and the host 30 m away: 7 attacks and 106 damage to player 2, none to the host. There is no fair comparison run yet: with targeting off the mod makes no body and counts no attacks, so that run could only show zero. Melee enemies only so far |
| Damage from the host's enemies reaches the joined player | the amounts match in both logs; a dead teammate is left alone |
| A joined player hurts and kills the host's enemies | health falls alike in both games and the enemy dies in both. The hits were made by a test calling the game's damage function, not by swinging a weapon. Player 2's hits also count towards staggering an enemy |
| Enemies are in the same place in both games | compared with the host at the same moment, two copies on one PC, about 80 enemies: within 30 m of a player 99 % of samples within about 10 cm, worst about 40 cm; at any distance 99 % within about 30 cm, worst about 1 m. With three copies, about 165 ms ping, jitter and 3 % loss: 99 % within 9 to 17 cm near players, worst about 45 cm (0.10.0, which showed everything later: 4 to 10 cm; 0.9.0 on the same connection: 25 cm and, for a moment, 28 m). An enemy put back in its place, as after a rest, can be shown there up to about 0.1 s late. On top of the time the news travels, joined games show the host 60 ms late on a good connection and about 90 ms on that bad one |
| Enemies have the same health in every game | three players hitting the same enemies: a difference lasts 0.2 to 0.6 s, the time the news takes. Friends' hits show while you are hitting too: the host says which of your hits its number has in it |
| Dodging in a joined game | an enemy's blow counts at the moment it is seen to land on your screen, and not if you have got away by then (over 2 m from where the host had you, and no closer to the enemy). Tried with a test that steps away in time; not judged by a person |
| A connection that stops for some seconds | tried with 4 s of nothing: enemies wait in their places and go on where they should be. After 25 s of nothing the player is out of the session |
| Traffic | host: about 25 KB/s to each player, 75 KB/s (0.6 Mbit/s) with four players; a joined player sends 3 KB/s. `qdparty.log` has ping, traffic and loss every 30 s |
| Enemy attack animations in joined games | played at the moment they belong to; no failures in the test log, not yet judged by eye |
| No hitches from the mod | about 3 ms a frame with two copies of the game sharing one PC, a third of what the same test took before 0.12.0 sped it up |
| Teammates move smoothly | over a simulated bad connection (about 155 ms ping, jitter, 3 % loss): typically 0.2 cm from where they really were, 99 % within 1.5 cm |
| Going down and being raised | at no health you go down for 30 s (10 s less each time, at least 10); a teammate within 2.5 m raises you in 3 s to 40 % health. If nobody does, or nobody stands, it is the game's own Game Over. Seen with player 2 down and the host raising them; the other way round is not tested |
| Doors, gates, levers, lifts, barricades and secret walls | opened for one, opened for all; players who join later are sent what was opened and found in the session (tested with items and a chest; before 0.13.0 it got lost). Seen for one secret wall, set off by a test; the other kinds use the same path but were not each tried. Your own save records it too. Quests, shops and boss records are never shared |
| Dying and coming back | after Game Over, Continue kept player 2 in the session; Ctrl+F8 took them back to the host, where all 102 enemies nearby matched again. Ctrl+F8 does not work within 10 s of being hurt |
| Saves are copied to `QDPartyBackups` when a session starts | tested with a dummy save |
| Teammates' names, health and prompts on screen; a knight with axe that walks and swings | seen in screenshots |
| Pointing things out | the middle mouse button, or pressing the right stick, marks the enemy, item, chest or place you look at for everyone, with a sound, for 12 s. A mark on an enemy moves with it. `PingKey` and `PingPad` in the settings change the buttons. Seen in all games with four players; pressed with a real mouse message, the gamepad button is not tried |
| Telling teammates apart | every player has a colour (gold, blue, green, violet) for the name, marks, messages and the knight's armour, and a helmet of their own |
| Choosing a character | in the menu (F9), "Teammates see you as", with a preview beside it; kept in the settings as `Look`, and can be changed while playing. 16 of the game's own characters: Dark Knight, Hero (the player's own body), King, Castle Knight, Undead Knight, Raider, Scientist, Librarian, Chef, Skeleton, Black Skeleton, Gargoyle, Dark Lord, Bone Machine, Mecha Knight, Fishman. Only the looks change. Each was looked at standing, walking, attacking, falling and down; four players with different ones saw each other's, also after a change |
| Ping and warnings | each teammate's ping beside their health, "no signal" after a second of silence, and a line when more than 8 % of the packets are lost. `ShowPing=0` hides the numbers. Seen on screen |
| The connection hangs | nobody attacks a player who has not been heard for a second, and blows from before are not dealt afterwards; characters glide back to where they are instead of jumping. Tried in a fight with 2 s without any packets, every 9 s |
| The connection breaks | after 25 s without the host the mod tries by itself to come back, for three minutes. Tried with a cut of 33 s |
| Rejoining after a crash | *Rejoin the last game* in the menu, for 12 hours, and one is put beside a teammate. A host who crashed keeps the join key, unless they chose *Stop hosting*. The invitation or key is kept in `qdparty.last` in the mod's folder: do not pass that file on. Tried without Steam |
| Messages | who found an item or opened a chest that you were given a share of. Many at once are shortened |
| Enemy shots | 8 arrows from a Mossy Archer flew at player 2, and player 2's copies were within 1 cm of the host's path at the same moment. Whether a shot hits is decided in the game of the player it hits. Arrows hurt player 2. Ground waves are passed on the same way |
| Beams and lasers | the host's beams are shown to everyone where they are aimed: the Looker's, the Wheeler's, the large rusted robot's and Sipeha's sweeping one appeared in both games. Starts within a few cm of each other; the far end of a fast sweep can be over a metre apart for a moment. Their sounds are not passed on |
| Armour, parry shield and rings | a blow from the host's enemies is worked out by the game of the player it hits, with what that player wears. Tested: a weakened player lost exactly 1.5 times as much; a held shield, a half parry and a full parry took off 20 %, 60 % and everything; a full parry staggered the enemy in the host's game |
| Bosses | player 2 started the fight, both games then had the same boss awake with the same health and stage, and it died in both: the green dragon and his rider, the red dragon, the bridge lord, the two blood lords, the fish wife and her guards, both Whale Kings, the Black Mage and his skeletons, the Necronomicon (from reading the book), the Executioner, the shrine boss, both pairs of castle robots and knights, the blood pool in the castle, the hellbat, the berserk and iron lizards, the demon spider, both forms of the Queen, and Sipeha. Of the blood pool in the depths the fight and its knights matched, but the end was not followed in both. The blows were made by a test, so no boss has been fought by hand. The dragon was also fought by three, alike in all three games. Bosses have more health with more players (`BossHealthPerPlayer`, 0.6 each) |
| The endings | both endings, and the scene that leads on to Sipeha, began for both players when the Queen fell, and both players stood in Sipeha's arena after it. The test set the condition for the special sword itself. What comes after Sipeha is not tried |
| Bosses, partly tried | the large rusted robot: woke for both, with the same health and lasers, but not fought to the end |
| Parts of bosses | everybody's blows to the Whale King's legs and horn count together: player 2 brought him down, and the horn broke in both games. The Queen's orb can catch any player: player 2 was held, hurt and let go again while she fought on with the others |
| Finishing a boss left on its knees | each player does it in their own game, and gets the reward and the record in their own save |
| Boss-type attacks (fire puddles, ground attacks, fireballs) | six kinds set off by a test all appeared for player 2 |
| Enemies a boss summons | one summoned by a test appeared for player 2; an enemy missing in one game is made again |
| Resting together | one player rests at a checkpoint and the enemies return for everyone (about 410 in both games, spread over frames so that nothing stutters). Refused while a teammate fights. With three players: host and player 3 each rested, all 415 enemies returned in all three games; refused in all when somebody fought |
| Menus and pickups do not pause the game while playing together | by design, not checked by hand |
| A co-op save apart from your own | made from your save the first time, then continued. Your own save is only written up to the moment you switch, and is the current one again at the title screen or with *Return to your own save*. Tested with dummy saves |
| Menu (F9): host, join, invite, choose the save, leave | seen in screenshots, used with real key presses. Gamepad buttons and pasting an invitation are not tried |
| Steam invitations and playing over Steam without opening a port | the mod finds Steam and lists online friends. **No invitation has been sent and no two Steam accounts have connected yet**: only tested against a pretend Steam in the core tests |
| Poison, fire and other effects | poison, heavy, weaken, disease and knockdown from an enemy's blow reached player 2 when a test applied them; in boss fights the Whale King's knockdown and the fire of the Black Mage's skulls did so by themselves. Shots and puddles carry their effects too, seen once. Frost-like binding, curses, wounds and magic poison use the same path but were not each tried |
| Items and chests | an item one player picks up from its place in the level goes to everyone who does not have it yet, once: tested both ways, and with both players taking the same one at the same moment. A chest opens for everyone, and each takes what is in it. What enemies drop is each player's own. `ShareItems=0` turns this off. A key that is used up on a chest is used up for everyone |
| Scenes | the skull ritual, begun by player 2, played for both, and each could skip it. Sipeha's arrival and both endings did too; skipping those is not tried. Only for players who are there too. Nobody watching a scene is attacked |
| Going to a teammate far away (Ctrl+F8) | loads the part of the map they are in first, and waits up to a minute for it. Tested between two areas |

Not tested: two real PCs, a real internet connection. With four players only fighting ordinary enemies was tried.

Known gaps: the sounds of beams, and what enemies drop is each player's own.

## Try it

Run no other co-op mod at the same time. QDParty switches itself off if it finds QDCoop loaded.

To play, take the [release](https://github.com/acdlbs/QueensDomainCoop-Mod/releases/latest). To try your own build:

1. Build it, and copy `build/main.dll` to `ue4ss/Mods/QDParty/dlls/main.dll`. Add an empty `enabled.txt` in `QDParty`.
2. Load your save and press **F9** for the menu. *Host a game*, then *Invite a Steam friend*, or *Copy an invitation to
   send* and let your friend choose *Join: paste a friend's invitation*.
3. Keys without the menu: **Ctrl+F5** hosts, **Ctrl+F6** joins, **Ctrl+F7** leaves, **Ctrl+F8** goes to a teammate.

Without Steam: copy `qdparty.example.ini` to `QDParty/qdparty.ini` and fill in the host's `Address` and `Key`. The host
needs UDP port 27800 reachable, and finds the key in `qdparty.log`. That traffic is not
encrypted, so play with friends, not strangers. An invitation holds the key to your session: send it only to who may join.

All players need the same version of QDParty.

## Build

Visual Studio 2022 with C++, and Python 3.

- `package.ps1` makes the zip for players, with UE4SS inside. It only takes UE4SS's official zip.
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
2. A real play-through to the end, with bosses fought by hand.
