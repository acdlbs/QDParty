# How the game works

What QDParty relies on. Game build 13598, exe timestamp `6B1B3358`.

- Enemy AI is split between C++ and Blueprints. `TargetPlayer`, `bAggrod` and `GetTargetPlayer` are
  declared in the game's C++ enemy class, next to native AI helpers like `GetDistanceToPlayerForAI`,
  `GetLOSParams`, `IsAIBlocked` and `IsAttackOffCooldown`.
- `GetTargetPlayer` has no native body. It's implemented in each enemy's Blueprint, and the C++ AI calls
  it through `ProcessEvent`.
- About 660 Blueprint call sites use `GetPlayerCharacter` / `GetPlayerPawn` / `GetPlayerController`
  with index 0, meaning "the player". In co-op, that is always the player whose game it is.

## Found in the running game (2026-12-28)

From the game's own class data and test runs with two copies of the game (see [`qdparty`](../qdparty)):

- An enemy attacks only a player it *sees*. Its `EnemyLineOfSight` component checks sight and only looks for the
  first player, so an enemy given a teammate as `TargetPlayer` walks up to them and then just stands there.
- An enemy's identity is its `OwningSpawner`; the spawner's `CurrentManagedEnemy` is cleared at once on death.
- `bIsAIDisabled` on an enemy stops its AI.
- If a second player character's `Health` runs out, the game shows Game Over to the local player.
- Boss spawners start a fight through `Activate`; `ActivateEnemy` alone wakes the enemy but not the rest of the fight,
  such as a dragon's rider, the doors and the music.
- Some enemies do more after each hit in their own `TryApplyDamage`: the dragon's rider jumps off in `CheckForSplit`.
  Damage applied with `DamageHP` alone skips that, and staggering too.
- The active save slot is the console variable `FS.SaveSlot`. With Steam running, saves are in a folder named after the
  Steam account; `GetSaveSlotName` includes it.
- Opening a level again while it is still loading its parts can crash the engine.
