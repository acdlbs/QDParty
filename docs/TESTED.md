# What was tested, and how

**0.15.1 was played over Steam by three people for about 90 minutes.** The log of the host shows up to 0.1 % of the packets lost, about
85 ms ping and 87 to 95 frames a second. That evening showed the faults that 0.16.0 mends: the Whale King's fight did not begin, and
players who were down could still move and heal.

**0.17.0 was played by friends too.** Dying there undid a player's items, levels and beaten boss, and left a hidden boss with its music;
meal tickets and lit fires were not shared. 0.18.0 mends these.

**0.18.0 was played by up to three people**, at 75 to 103 ms ping and up to 0.2 % of the packets lost. Only the host could hurt the Whale
King, a crowned fish was invisible to a joined player, and so was the water of its attack. 0.20.0 mends these.

**0.20.0 has not been played over the internet yet.** Everything below was tried with two to four copies of the game on one PC, mostly by
scripts that move the players and deal the blows. "Player 2" is a joined player. Some numbers are from earlier versions.

## New in 0.20.0

| | |
|---|---|
| Hurting the Whale King | in the Aqua Ruins, with axes thrown by player 2. Before: six throws, no damage. Now: his health went down by the same amount in both games. Thrown weapons only; swung ones take the same path but were not tried |
| Enemies that lie in wait | the crowned fish, sprung by the host and, in another run, by player 2: it came out in both games and lost health to player 2's axes. The spring was set off by the test, not by walking up to it. Other enemies of this kind use the same code but were not looked at one by one |
| Effects of enemies' attacks | the crowned fish's gathering water and blast, and the Whale King's splashes, were made in player 2's game too. Checked by the logs, not by eye |
| Steam names | a player without a `Name` was shown with the Steam name; one with an accent in `Name` arrived whole |

## New in 0.18.0

| | |
|---|---|
| Dying keeps what you have | a joined player took a weapon, gained a level and a boss record, went down and died. After Continue all three were still there, and the weapon could not be taken twice. The record also for the host. Continue was called by the test, not clicked. A fall into a pit uses the same path but was not tried |
| Fires lit with magic fire | lit by player 2, lit for the host. The library's front door, which needs three, was not opened this way |
| Meal tickets, when the host shares items | the host took a meal: player 2 got the meal and the ticket, also when they were dead at that moment |
| Bosses the host has already beaten | the bridge lord, the green dragon's rider, the Black Mage, the demon spider and its bat: hidden, and a fight begun by player 2 was ended after 3 s. Its music was not listened to: the test copies have no sound. The bridge lord, Black Mage and demon spider were then fought as usual by two players who both had them |

## New in 0.17.0

| | |
|---|---|
| Seeing what teammates throw and shoot | 12 kinds of throwing weapons and 14 kinds of shots, each by the host and by player 2: every one was made in the other game, in 1 ms at most, and ended without a crash. Watched on screen: axes, knives, ring blades, bombs, fireballs and hammers. A ring blade that comes back is gone once it is caught. Thrown by the game's own function for it, started by a test, not by the throw button |
| A thrown weapon hurts once | throws of 200 damage at the green dragon with two players: each one that hit took 125 (200 / 1.6), once, alike in both games, whether the host or player 2 threw |

## New in 0.16.0

| | |
|---|---|
| Down means down | for 2 s a test pushed the stick, the camera, the attack and 5 health a frame at a player who was down, with the game's input switched on again each frame: they stayed in place, faced the same way and stayed at no health. The same pushes moved a standing player |
| Raising by holding a key | done with a real press of E. The prompt names the key set in the game's options. A blow 1.5 s into it stopped it, and it began again from nothing. The gamepad button is not tried |
| Whale King (Dagoom) | began when the host arrived by *Go to a teammate* before anyone else, which did nothing before. With three players it went on, awake with the same health in all games, while one died and came back and while the host left and came back. It rose once instead of again and again. Health bar seen in both games |
| The other Whale King | stayed awake for player 2 while the host was away. On 0.15.1 it fell asleep |
| Items of your own | both players took the same weapon, each into their own save. With *shared by all* chosen by the host, each got what the other found |
| Difficulty | an enemy's blow of 40 took 52 with two players, for host and player 2 alike, and the factor was x1.69 with three. A hit of 15 took 10 from an ordinary enemy, alike in both games |
| Speed | 0.1 ms a frame more than 0.15.1 with four copies on one PC |

## Everything else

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
| Going down and being raised | at no health you go down for 30 s (10 s less each time, at least 10); a teammate within 2.5 m who holds the interact key raises you in 3 s to 40 % health. If nobody does, or nobody stands, it is the game's own Game Over. Tested with player 2 down and the host raising them |
| Doors, gates, levers, lifts, barricades and secret walls | opened for one, opened for all; players who join later are sent what was opened and found in the session (tested with items and a chest; before 0.13.0 it got lost). Seen for one secret wall, set off by a test; the other kinds use the same path but were not each tried. Your own save records it too. Quests, shops and boss records are never shared |
| Dying and coming back | after Game Over, Continue kept player 2 in the session; Ctrl+F8 took them back to the host, where all 102 enemies nearby matched again. Ctrl+F8 does not work within 10 s of being hurt |
| Saves are copied to `QDPartyBackups` when a session starts | tested with a dummy save |
| Teammates' names, health and prompts on screen; a knight with axe that walks and swings | seen in screenshots |
| Pointing things out | the middle mouse button, or pressing the right stick, marks the enemy, item, chest or place you look at for everyone, with a sound, for 12 s. A mark on an enemy moves with it. `PingKey` and `PingPad` in the settings change the buttons. Seen in all games with four players; pressed with a real mouse message, the gamepad button is not tried |
| Steam names | with no `Name` set, the other player got the host's name from Steam; a typed name with an accented letter arrived whole. Letters the game's font does not have are not tried |
| Telling teammates apart | every player has a colour (gold, blue, green, violet) for the name, marks, messages and the knight's armour, and a helmet of their own |
| Choosing a character | in the menu (F9), "Teammates see you as", with a preview beside it; kept in the settings as `Look`, and can be changed while playing. 16 of the game's own characters: Dark Knight, Hero (the player's own body), King, Castle Knight, Undead Knight, Raider, Scientist, Librarian, Chef, Skeleton, Black Skeleton, Gargoyle, Dark Lord, Bone Machine, Mecha Knight, Fishman. Only the looks change. Each was looked at standing, walking, attacking, falling and down; four players with different ones saw each other's, also after a change |
| Ping and warnings | each teammate's ping beside their health, "no signal" after a second of silence, and a line when more than 8 % of the packets are lost. `ShowPing=0` hides the numbers. Seen on screen |
| The connection hangs | nobody attacks a player who has not been heard for a second, and blows from before are not dealt afterwards; characters glide back to where they are instead of jumping. Tried in fights with 2 s without any packets, every 7 s: single blows still landed as usual, and seven old ones were left out |
| The connection breaks | after 25 s without the host the mod tries by itself to come back, for three minutes. Tried with a cut of 33 s |
| Coming back in the middle of a boss fight | player 2 left the fight with the two blood lords and came back: the boss was in the same stage with the same health in both games |
| Rejoining after a crash | *Rejoin the last game* in the menu, for 12 hours, and one is put beside a teammate. A host who crashed keeps the join key, unless they chose *Stop hosting*. The invitation or key is kept in `qdparty.last` in the mod's folder: do not pass that file on. Tried without Steam |
| Messages | who found an item or opened a chest that you were given a share of. Many at once are shortened |
| Enemy shots | 8 arrows from a Mossy Archer flew at player 2, and player 2's copies were within 1 cm of the host's path at the same moment. Whether a shot hits is decided in the game of the player it hits. Arrows hurt player 2. Ground waves are passed on the same way |
| Beams and lasers | the host's beams are shown to everyone where they are aimed: the Looker's, the Wheeler's, the large rusted robot's and Sipeha's sweeping one appeared in both games. Starts within a few cm of each other; the far end of a fast sweep can be over a metre apart for a moment. Their sounds are not passed on |
| Armour, parry shield and rings | a blow from the host's enemies is worked out by the game of the player it hits, with what that player wears. Tested: a weakened player lost exactly 1.5 times as much; a held shield, a half parry and a full parry took off 20 %, 60 % and everything; a full parry staggered the enemy in the host's game |
| Bosses | player 2 started the fight, both games then had the same boss awake with the same health and stage, and it died in both: the green dragon and his rider, the red dragon, the bridge lord, the two blood lords, the fish wife and her guards, both Whale Kings, the Black Mage and his skeletons, the Necronomicon (from reading the book), the Executioner, the shrine boss, both pairs of castle robots and knights, the blood pool in the castle, the hellbat, the berserk and iron lizards, the demon spider, both forms of the Queen, and Sipeha. Of the blood pool in the depths the fight and its knights matched, but the end was not followed in both. The blows were made by a test, so no boss has been fought by hand. Played again on 0.15.1: the green dragon and his rider, the Black Mage, and the start and middle of the fights with the Whale King, the blood lords and the Queen. The others were last tried on earlier versions. The dragon was also fought by three, alike in all three games. Bosses have more health with more players (`BossHealthPerPlayer`, 0.6 each) |
| The endings | both endings, and the scene that leads on to Sipeha, began for both players when the Queen fell, and both players stood in Sipeha's arena after it. The test set the condition for the special sword itself. What comes after Sipeha is not tried |
| Bosses, partly tried | the large rusted robot: woke for both, with the same health and lasers, but not fought to the end |
| Parts of bosses | everybody's blows to the Whale King's legs and horn count together: player 2 brought him down, and the horn broke in both games. The Queen's orb can catch any player: player 2 was held, hurt and let go again while she fought on with the others |
| Finishing a boss left on its knees | each player does it in their own game, and gets the reward and the record in their own save |
| Boss-type attacks (fire puddles, ground attacks, fireballs) | six kinds set off by a test all appeared for player 2 |
| Enemies a boss summons | one summoned by a test appeared for player 2; an enemy missing in one game is made again |
| Resting together | one player rests at a checkpoint and the enemies return for everyone (about 410 in both games, spread over frames so that nothing stutters). Refused while a teammate fights. With three players: host and player 3 each rested, all 415 enemies returned in all three games; refused in all when somebody fought |
| What stops a rest | three copies: refused with an enemy 1 to 2 m from player 2, granted with one 21 m away that did not see them, refused in a boss fight at the other end of the map; asked by player 3, and by the host in the two refused cases |
| Menus and pickups do not pause the game while playing together | by design, not checked by hand |
| A co-op save apart from your own | made from your save the first time, then continued. Your own save is only written up to the moment you switch, and is the current one again at the title screen or with *Return to your own save*. Tested with dummy saves |
| Menu (F9): host, join, invite, choose the save, leave | seen in screenshots, used with real key presses. Gamepad buttons and pasting an invitation are not tried |
| Steam invitations and playing over Steam without opening a port | used for the evening with 0.15.1, by three players |
| Poison, fire and other effects | poison, heavy, weaken, disease and knockdown from an enemy's blow reached player 2 when a test applied them; in boss fights the Whale King's knockdown and the fire of the Black Mage's skulls did so by themselves. Shots and puddles carry their effects too, seen once. Frost-like binding, curses, wounds and magic poison use the same path but were not each tried |
| Items and chests, when the host shares them | an item one player picks up from its place in the level goes to everyone who does not have it yet, once: tested both ways, and with both players taking the same one at the same moment. A chest opens for everyone, and each takes what is in it. What enemies drop is each player's own. A key that is used up on a chest is used up for everyone |
| Scenes | the skull ritual, begun by player 2, played for both, and each could skip it. Sipeha's arrival and both endings did too; skipping those is not tried. Only for players who are there too. Nobody watching a scene is attacked |
| Going to a teammate far away (Ctrl+F8) | loads the part of the map they are in first, and waits up to a minute for it. Tested between two areas. If the teammate is gone before one gets there, one is put back where one was: tested by leaving on the way |

## Not tested

- 0.20.0 over the internet.
- A play-through to the end.
- Four players against bosses: with four, only ordinary enemies were tried.
- The gamepad button for marks, and gamepad buttons in the menu.

## Known gaps

- The sounds of beams are not passed on.
- What enemies drop is each player's own, on purpose.
- If the host closes the game, everybody is out. Nobody else takes over.
- Items and doors that somebody finds while disconnected are not passed on to the others afterwards.
