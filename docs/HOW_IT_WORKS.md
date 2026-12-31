# How QDParty works

Each player runs their own full game. The mod keeps the games alike by sending what matters between them.

## Who decides what

| | Decided by |
|---|---|
| Where enemies are, whom they attack, their health, when they die | the host's game |
| Blows an enemy strikes with its own body | the host's game says that one was struck. The game of the player it hits applies armour, parry and rings, and leaves it out if that player had got away on their own screen |
| Shots, puddles, ground waves | the game of the player they reach, by what that player saw |
| Your hits on enemies | your game shows them at once and tells the host, who counts everybody's |
| Going down, being raised | the game of the player who is down. It counts how long a teammate has held the key beside them, and starts again when that stops. The helper's own game decides whether a blow interrupted them |
| What a player throws or shoots | that player's own game: whom it hits, and what it does. The others are sent its path and make the same object, only for show. Every script of that object that is not known to be only for looks is refused, and so is any damage by it |
| How hard and tough enemies are | the host, by the number of players and its settings |
| When a boss waiting in an arena begins | the host, by whether any player is inside |
| Resting | the host allows or refuses it: not while a boss is fought, or an enemy is within 12 m of a teammate it is after, or sees them within 30 m |
| Whether a boss is there at all | the host's game. One that only a joined player's save still has alive is hidden, stays hidden while the host is far away, and its fight does not begin |
| Doors, levers, lifts, fires to light and targets to hit | whoever opens one tells the others. Something opened is never shut again by a message |
| Items and chests in the level | each game for itself, or like doors if the host shares items |
| Drops, skills, quests, shops, records of bosses | each game for itself |

A joined game switches off the AI of its own copies of the host's enemies and moves them as the host says. It keeps running
the enemies the host is too far away to report. An enemy is known by the name of its spawner, which is the same in every game.

On the host, each teammate has an unseen player body that enemies can see and hit.

## The connection

All traffic goes through the host. It uses Steam's relays, so nobody opens a port, or plain UDP.

- **Unreliable messages** carry what is soon out of date: players 30 times a second; enemies 30 times a second near players and up to
  15 times further away; shots, hazards and beams. A lost one is not sent again.
- **Reliable messages** carry what happens once: blows, deaths, animations, effects of attacks, doors, items, stages of a boss. They arrive once and in order.
- **Joining** needs the join key, the same version of the network protocol (now 12) and the same build of the game. A wrong key gets no answer.
- **Every message is checked** before it is used: length, ranges, and that classes are the game's own enemy assets. Only the host's word
  counts for enemies, and a player cannot speak for another.

## Lag

- **Other players and the host's enemies are shown slightly late**, 0.06 to 0.35 s depending on how unevenly packets arrive. That is what
  makes movement even. Blows, animations and shots appear at the moment they belong to, together with the enemy.
- **After a gap**, movement goes on for up to 0.15 s and then waits. When the truth arrives, whatever is up to 3 m off glides there in
  about a quarter of a second. Shots are always exact.
- **When a player is silent for 1 s**, enemies leave them alone. Blows older than 1 s are left out when they arrive.
- **After 25 s of silence** the session ends for that player. The mod then tries to come back for 3 minutes.
- **Health** is the host's number less your own hits it does not have yet, so it does not jump back.

## Saves

The game keeps its saves in numbered slots. The co-op save of slot *n* is slot *n* + 100, which the title screen does not show.
Starting or joining a session first copies all saves to `QDPartyBackups`, writes your own save up to that moment, and then switches.

**Dying.** The game's Continue goes back to the save written at the last checkpoint. Alone that undoes everything since; together the others'
games go on. So the mod writes the player's save just before their death, without changing where they wake up. They keep items, experience and
records of bosses, and cannot pick the same thing up twice. What they used up stays used up. Afterwards everything the party opened in the
session is checked again in their game.

## Files the mod writes

In the `QDParty` mod folder: `qdparty.log`, `qdparty.last` (the last invitation or host key, for coming back after a crash; deleted when
the host chooses *Stop hosting*), and `qdparty.ini` when you choose a character. In the game's `Saved` folder: `QDPartyBackups`.
