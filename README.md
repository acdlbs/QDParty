# QDParty

Our own co-op mod for Queen's Domain, for up to four players. It is one mod, written from scratch, and **needs no
other co-op mod**. The download also holds [UE4SS 4.0.0](https://github.com/UE4SS-RE/RE-UE4SS/releases/tag/v4.0.0)
(MIT License), the loader that lets the game run mods, so there is nothing else to install.

What it does now (version 0.13.0): players see each other, fight the same enemies and bosses in the same places, raise
each other when one goes down, rest together, watch the big scenes together, point things out to each other, and share doors, chests and items, on a
co-op save of its own. It has been tested with two to four copies of the game on one PC, not yet by
people on different PCs. [`qdparty/README.md`](qdparty/README.md) says exactly what was tested and what is missing.

## Install

Every player does this:

1. Download `QDParty-<version>.zip` from the [latest release](https://github.com/acdlbs/QueensDomainCoop-Mod/releases/latest).
2. In Steam, right-click Queen's Domain, then *Manage*, *Browse local files*. Unzip everything into the folder that opens.
3. Start the game from Steam, load your save and press **F9**: host, invite a Steam friend, or join with a friend's
   invitation.

Already have UE4SS there, set up your own way? Then copy only `ue4ss\Mods\QDParty` from the zip. To switch all mods off,
rename `dwmapi.dll` in `QueensDomain\Binaries\Win64` to `dwmapi.dll.off`. Close the game before you start another one that
has anti-cheat.

Steam invitations have not been tried between two people yet. If they fail, play without Steam: the host's `Address` and
`Key` go into `qdparty.ini`, and the host needs UDP port 27800 reachable. Everyone needs the same version.
Run no other co-op mod at the same time.

## What is here

| | |
|---|---|
| [`qdparty`](qdparty) | The mod: source, tests and build |
| [`docs/GAME_NOTES.md`](docs/GAME_NOTES.md) | How the game itself works, as far as the mod needs it |
| [`re`](re) | Tools for building the mod and studying the game |
| [`docs/SECURITY_AUDIT.md`](docs/SECURITY_AUDIT.md) | Background: a safety check of another co-op mod, QDCoop. Not part of QDParty |
