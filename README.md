# QDParty: multiplayer co-op mod for Queen's Domain

Play Queen's Domain in online co-op with up to three friends. Fight the same enemies, take on bosses side by side, and raise each other when it goes
wrong. One download, and Steam invites: no port forwarding.

**[Download the latest release](https://github.com/acdlbs/QDParty/releases/latest)** · [Nexus Mods](https://www.nexusmods.com/queensdomain/mods/207) · [Install](#install) ·
[How to play](#how-to-play) · [Something wrong?](#something-wrong)

![Two players fighting a dragon in Queen's Domain multiplayer](docs/images/dragon.jpg)

## Features

- **One shared fight.** Enemies and bosses are in the same place with the same health for everyone, and go after any of you.
- **Down, not out.** At zero health you go down. A teammate holds the interact key beside you to raise you, and has to start over if an
  enemy hits them.
- **See everything your friends do.** Swings, thrown knives, axes, bombs and fireballs, gun shots: all of it shows up in your game too.
- **Loot of your own.** Items, chests, upgrades, skills and enemy drops are yours: nobody can take them from you. Doors, levers, lifts
  and shortcuts open for the whole party.
- **Harder together.** Enemies hit harder and last longer for each extra player. The host can change by how much.
- **Dying costs you the walk, not the loot.** You wake at your last checkpoint with everything you had: items, levels, beaten bosses.
- **Rest together.** Enemies return for everyone, but not in the middle of a teammate's fight.
- **Your save is safe.** Co-op uses its own copy of your save, and your saves are backed up before each session.
- **16 characters** to play as, with a colour for each player and markers to point things out.
- **Made for real connections.** Smoothed movement, visible ping, and automatic reconnecting.

| | |
|---|---|
| ![A bomb goes off around the Queen](docs/images/queen.jpg) | ![Raising a teammate in front of the dragon](docs/images/raise.jpg) |
| ![Throwing a fireball under the dragon](docs/images/fireball.jpg) | ![The bridge lord caught in an explosion](docs/images/lord.jpg) |
| ![The Whale King stepping on a bomb](docs/images/whale.jpg) | ![Dodging the Queen's beams](docs/images/beams.jpg) |

**Pick who you are.** Your friends see you as one of these:

![The 16 characters](docs/images/characters.jpg)

## Install

Everyone who plays needs the same version.

1. Download `QDParty-<version>.zip` from the [latest release](https://github.com/acdlbs/QDParty/releases/latest).
2. In Steam, right-click Queen's Domain, then *Manage*, *Browse local files*.
3. Close the game and unzip everything into the folder that opened.
4. Start the game from Steam, load your save and press **F9**.

**Update:** unzip the new version over the old one. Your settings are kept.

**Turn it off:** rename `dwmapi.dll` in `QueensDomain\Binaries\Win64` to `dwmapi.dll.off`. To remove it, delete that file and the
`ue4ss` folder beside it.

<details>
<summary>What is in the zip, and is it safe?</summary>

The mod, and [UE4SS 4.0.0](https://github.com/UE4SS-RE/RE-UE4SS/releases/tag/v4.0.0), the common mod loader for Unreal Engine games (MIT
License), unchanged. The mod's whole source is here, and you can [build it yourself](qdparty/README.md#build).

An antivirus may be suspicious of `dwmapi.dll` or `UE4SS.dll`, because loading code into a game is what they do. They only load into
Queen's Domain, which has no anti-cheat. Close it before you start a game that has.

If you have set up UE4SS yourself, copy only `ue4ss\Mods\QDParty` from the zip.
</details>

## How to play

**Host:** F9, *Host a game*, *Invite a Steam friend*.
**Join:** accept the invitation. Or copy the one your friend sent you, then F9, *Join: paste a friend's invitation*.

The player with the best connection should host. If the host closes the game, the session ends.

| Key | |
|---|---|
| F9 | menu: host, join, invite, character, save, items |
| Your interact key (E), held | raise a teammate who is down |
| Middle mouse button, or press the right stick | mark what you look at for everyone |
| Ctrl+F8 | go to a teammate. Not within 10 seconds of being hurt |
| Ctrl+F7 | leave |

### What is shared, and what is yours

| Everyone's | Your own |
|---|---|
| Enemies, bosses and their health | Items, weapons, chests and enemy drops |
| Doors, levers, lifts, bridges, secret walls, fires you light | Upgrades, skills and experience |
| Resting at a checkpoint | Quests, shops, and which bosses your save counts as beaten |

Prefer to share finds? The host can set *Items when you host* to *shared by all* in the menu: what one player finds, everyone gets.
What enemies drop always stays each player's own.

### Difficulty

| Players | Enemy damage | Enemy health | Boss health |
|---|---|---|---|
| 2 | x1.3 | x1.5 | x1.6 |
| 3 | x1.69 | x2 | x2.2 |
| 4 | x2.2 | x2.5 | x2.8 |

The host can change these in [`qdparty.ini`](qdparty/README.md#settings).

## Questions

**Does Queen's Domain have multiplayer?** The game itself is single-player. This mod adds online co-op for 2 to 4 players.

**Which version of the game does it need?** The PC version on Steam. Everyone needs their own copy of the game and the same version of the mod.

**Do I have to open ports or run a server?** No. One of you hosts and invites the others through Steam.

**Is it free?** Yes, and the source is here.

**Can I use my own character and save?** Yes. Co-op starts from a copy of your save, so your own stays as it is.

## Something wrong?

| | |
|---|---|
| Nothing happens on F9 | load a save first. Still nothing: is `dwmapi.dll` in `QueensDomain\Binaries\Win64`? |
| "The host has a different version of the mod" | everyone installs the same version |
| "No signal", then "Reconnecting" | wait: the mod tries for three minutes |
| The game crashed | start it again, then F9, *Rejoin the last game* |
| "Bad connection" | use a cable, stop downloads, or let somebody else host |
| You want your own save back | F9, *Return to your own save*, after leaving. Backups are in `QDPartyBackups` |

Found a bug? [Open an issue](https://github.com/acdlbs/QDParty/issues) and say what happened, how many of you played and who
hosted. `qdparty.log` in `ue4ss\Mods\QDParty` helps, but can hold names and a join key: take those out before you post it, and never share
`qdparty.last`. Each start of the game begins a new log.

<details>
<summary>Playing without Steam</summary>

The host sets a `Key` of 4 to 32 letters and numbers in `qdparty.ini` and needs UDP port 27800 reachable. The others set the host's
`Address` and the same `Key`, and choose *Join the address in qdparty.ini*. Copy `qdparty.example.ini` to `qdparty.ini` to begin. This
traffic is not encrypted, so only play this way with friends.
</details>

## How finished is it?

Version 0.19.0. Playable, and still young: expect some rough edges.
[What was tested, and known gaps](docs/TESTED.md).

## For developers

[The mod: source, settings and build](qdparty) · [How it works](docs/HOW_IT_WORKS.md) · [Notes about the game](docs/GAME_NOTES.md) ·
[Tools](re)

An unofficial fan project, not made or endorsed by the developers of Queen's Domain. You need your own copy of the game.
