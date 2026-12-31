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
- Continue on the death screen is the game instance's `Load Game` with `Death`: it ignores suspend saves and opens the level with the save of the
  last rest. `Save Game to Disk` without `Suspend` writes that same save and leaves `SavePointID` alone.
- Opening a level again while it is still loading its parts can crash the engine.

## Bosses, items and areas (2026-12-29)

- A boss fight's start works once: the spawner's `Activate`, `StartFight` or trigger is behind a "do once". Called before
  the boss itself is there, it is used up and the boss never wakes.
- Some spawners make their boss only on `Activate`; others have it waiting.
- Several bosses do not die at no health: they stay with `bDead` and `DeathIsSuspended` until a player uses them. Only
  then does the spawner record the victory.
- `FS_LevelManager` shows the parts of the map in the `FS_LevelList` of the area the player is in. All 50 parts exist all
  the time; what is in a part that is not shown is at 0,0,0. The game's own teleport calls `RunPriorityLoad` with the new
  area's list, then `ClearTriggerLevelLists`, and waits while `IsProcessingLevelChanges`. That can take over 12 s.
- The engine's object list grows by a few entries almost every frame. A search spread over frames has to start again when
  it reaches the end it had, not when it reaches the end there is now.
- Asking an enemy `CanUseAttack` while it is still being set up crashes the game.

## Beams, blows and the end of the game

- A beam is a Niagara component the enemy or its attack object keeps in a setting (`...Laser`, `...FX`, `...Beam`). Where
  it points is in the component's `OverrideParameters`.
- Effects that are let off once come from `SpawnSystemAtLocation` and `SpawnSystemAttached`. In a hook on these the frame can be the
  function's own; the script that called is then in `PreviousFrame()`.
- An enemy refuses all damage while its spawner's `DisableDamageTillTrapTriggered` is set and it is `InTrapMode` or `bIsAIDisabled`.
  The Whale King in the Aqua Ruins is one, though he lies in no trap. Joined games switch the AI off, so they have to clear the setting.
- An enemy in a trap can be hidden and without collision until its own `ActivateTrap` and the animation after it bring it out.
- To test whether something can be hurt, throw a real weapon at it. Calling `DamageHP` goes around these checks.
- A player's armour, parry and rings are all applied in the player's own `TryApplyDamage`.
- When the Queen falls, `CurrentStateIndex` and `SpecialSwordTriggerHP` (below 0 when the special sword has done enough)
  decide what follows: ending 1, her second form, ending 2, or Sipeha. The counter starts over with the second form.
- Looking a setting or function up by name goes through all of the class, one by one. Remember the answer per class.
- Enemy materials share the vector parameter `ColorChange` (0,0,0 by default), which also colours the teammates' knights.
- Not used by the game's own controls: the middle mouse button and pressing the right stick.
- An item's name is the text `Name` of the data from the pickup's `GetPickupConfigData`. It can hold a place for a number, `{Num}`.

## Characters

- Two families share bone names, so one can wear the other's animations with `SetMasterPoseComponent`: `JosamiKnight`, `King` and
  `Player_FullChar_2026` (the player's whole body, used in the intro); and `Knight_mesh` (friendly and undead knights), `Raider_Mesh`,
  `Scientist_Mesh`, `Librarian_Mesh` and `Chef_Mesh`. The second of each has no walk of its own.
- The mesh that leads has to be hidden with `SetHiddenInGame` and `VisibilityBasedAnimTickOption` 0, or it stops moving.
- The knights' helmets are modelled in place on the standing body: attach them to the body first, then to the bone `Helmet` keeping
  where they are.

## Fires and meals

- `Gargoyle_Switch` is a fire that only magic fire lights. Three of them open the library's front door, through `ActivateGem`, but only in
  `Activate`: restoring the switch from its save does not count for the door.
- A meal's pedestal grants the meal, and puts the meal ticket beside it as a pickup of its own.
- `PlayerTeleportedOutOfBossArena` on a boss's spawner opens its doors, stops its music and makes the boss anew.

## Players and arenas

- Many scripts call `EnableInput` on the player (pickups, checkpoints, scenes), so `DisableInput` does not last. The controller also moves the
  player past it, through `AddMovementInputAxes` and `AddRightAnalogueInput`.
- Damage to a player goes through `TryApplyDamage`, which asks `Get Defense Damage Mult` once for each hit.
- The two Whale Kings wait for a player to cross the edge of their arena. One who is teleported in may never cross it. The one in the Stone
  Garden falls asleep, healed, 3 s after any player leaves the arena.
- `ActivateEnemyAI` plays an enemy's whole entrance whenever its AI is off, also for one that has been fighting for a while.
