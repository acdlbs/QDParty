# QDParty

Our own co-op mod for Queen's Domain, for up to four players. It is one mod, written from scratch, and **needs no
other co-op mod**: only the game and [UE4SS 4.0.0](https://github.com/UE4SS-RE/RE-UE4SS/releases/tag/v4.0.0), the
loader that lets the game run mods.

What it does now (version 0.9.0): players see each other, fight the same enemies and bosses in the same places, raise
each other when one goes down, rest together, watch the big scenes together, and share doors, chests and items, on a
co-op save of its own. It has been tested with two copies of the game on one PC, not yet by two people on two PCs. [`qdparty/README.md`](qdparty/README.md) says exactly what was tested and what is missing.

## Install

Every player does this:

1. Install UE4SS 4.0.0 into `Queen's Domain\QueensDomain\Binaries\Win64\`.
2. Put the `QDParty` folder into `ue4ss\Mods\` there. It holds `dlls\main.dll`, an empty `enabled.txt` and
   `qdparty.ini`. There is no download yet: see [how to build it](qdparty/README.md#build).
3. Load your save and press **F9**: host, invite a Steam friend, or join with a friend's invitation.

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
