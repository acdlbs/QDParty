# How QDCoop 0.24.0 handles enemy targets and projectiles

Notes from static analysis of `QDCoop.dll` 0.24.0 (SHA-256 `6d6ea857…`) and the game (build 13598,
exe timestamp `6B1B3358`). Addresses are Ghidra's, at the DLL's preferred base `0x180000000`. They describe
behavior, so we can work *around* QDCoop with our own mods. QDCoop's code isn't reproduced here.

## Background: the game

- Enemy AI is split between C++ and Blueprints. `TargetPlayer`, `bAggrod` and `GetTargetPlayer` are
  declared in the game's C++ enemy class, next to native AI helpers like `GetDistanceToPlayerForAI`,
  `GetLOSParams`, `IsAIBlocked` and `IsAttackOffCooldown`.
- `GetTargetPlayer` has no native body. It's implemented in each enemy's Blueprint, and the C++ AI calls
  it through `ProcessEvent`.
- About 660 Blueprint call sites use `GetPlayerCharacter` / `GetPlayerPawn` / `GetPlayerController`
  with index 0, meaning "the player". In co-op, that's always the host.

## QDCoop: who an enemy targets

1. **Target picker** (`FUN_18009d600`). It runs from QDCoop's `ProcessEvent` hook (`FUN_1800b0d70`) after
   the enemy's own `GetTargetPlayer` has returned, and replaces the answer. For each player who isn't down:
   - score = distance to the enemy;
   - `+100000` if the enemy was hit in the last **1.0 s**, isn't aggroed, and this player isn't among
     those who hit it (so only the attacker counts);
   - `×0.55` if this player hit the enemy in the last **6.0 s**;
   - `×0.8` if this player is the current target (stickiness).

   The lowest score wins. Switching is blocked for **1.5 s** after the last switch. The result is written to
   the enemy's `TargetPlayer`.
   - *Note:* while switching is blocked, it returns the value the game's `GetTargetPlayer` produced, not the
     current target. That's harmless if the Blueprint got its answer through `GetPlayerCharacter`/`GetPlayerPawn`
     (see step 2), but it could briefly snap back to the host if a Blueprint uses a cached player reference.
2. **"The player" redirect** (`FUN_180098ee0`, installed by `FUN_1800992e0`). This replaces the native
   functions of `GameplayStatics.GetPlayerCharacter` and `GetPlayerPawn`.
   - It runs the original first.
   - It takes the object running the Blueprint (`Stack.Object`) and walks up through the properties
     **`Pawn`, `ActorOwner`, `AIOwner`** (at most 3 steps) to find an enemy it tracks.
   - If that enemy's `TargetPlayer` is a valid teammate body, it returns that instead.

## Bug 1: enemy projectiles go for the host

These enemy projectile and attack Blueprints call `GetPlayerPawn`/`GetPlayerCharacter` **from the projectile
itself** (found with [`re/tools/pakgrep.py`](../re/tools/pakgrep.py)):

> Boner_Gun_LargeProjectile, WitchBoner_Projectile, Hellbat_FireSonicProjectile, Dragon_FlamebreathProjectile,
> ROS_Dragon_Vomit_Projectile, JosamiLords_HomingProjectiles, Necro_Laser_Actor, NecronomiconHomingProjectile,
> Orbiter_Spawner, Queen_FastProjectile_BP, Queen_Orb_Projectile, QueenLaser_BP, QueenLaser_GroundWave,
> Enemy_GroundWave_Projectile, Sipeha_Homing_Orb, Sipeha_LaserSweeps_Action, WaspDeer_MagicProjectile

A projectile leads back to its enemy through the standard actor **`Owner` / `Instigator`**, which QDCoop's
walk doesn't follow. So the redirect returns the default, the host:

- **On the host:** an enemy fighting Player 2 fires shots that aim or home at Player 1.
- **On a joined player's screen:** the local copy of the shot runs the same Blueprint, asks for the local
  player, and homes on *that* player. The real shot on the host goes for the host, and the host decides hits.
  That's the "projectile desync".

**Fix:** [`mods/QDTargetFix`](../mods/QDTargetFix) hooks the same two functions in UE4SS and follows
`Owner` → `Instigator` → outer object to the enemy, then answers with its `TargetPlayer`.

## Bug 2 (design limit): enemy projectile copies aren't corrected

On a joined player's game, `FUN_18012d6f0` spawns a local copy of each enemy shot:
- position = host's spawn position + velocity × min(0.5 × round trip, **0.15 s**);
- only within **25,000 units (250 m)** of you, and at most **48** copies at once;
- its velocity is set once, and nothing corrects it afterwards. **QDCoop has no homing sync at all.**

Straight shots line up. Homing, bouncing (`BombLizerProjectile`) and gravity shots can drift. With
QDTargetFix installed, homing copies should at least head for the right player, **provided** the copy has
an owner pointing at the enemy's copy. The stats will show this: if the copies log as `none`, QDCoop spawns
them without an owner. Then the next step is a `NotifyOnNewObject` hook that gives copies the nearest
enemy copy as their owner.

## Bug 3 (unconfirmed): enemies stay on the host

This could be:
- **Bug 1** above. Many attacks are projectiles, so enemies *look* like they only fight the host.
- **Aggro and perception in native C++.** If the awareness cone or line-of-sight code calls
  `UGameplayStatics::GetPlayerCharacter(this, 0)` from C++, neither QDCoop's redirect nor ours sees it
  (both hook the reflected function, which only catches Blueprint calls). Then an enemy only wakes up
  when the *host* is seen.
- **The picker's inputs:** the player list, the "hit by" bitmask, or the teammate-body check
  (`FUN_180112b80`) leaving Player 2 out.

**To find out:** press **F9** in a co-op session (QDTargetFix). It lists nearby enemies with `bAggrod`,
their `TargetPlayer` and its distance:
- If the target already shows Player 2 but the enemy still attacks the host, the AI is using something else.
- If `bAggrod` only turns on near the host, it's the native perception code.

## Found later, in the running game (2026-12-28)

From the game's own class data and test runs with two copies of the game (see [`qdparty`](../qdparty)):

- An enemy attacks only a player it *sees*. Its `EnemyLineOfSight` component checks sight and only looks for the
  first player, so an enemy given a teammate as `TargetPlayer` walks up to them and then just stands there.
- An enemy's identity is its `OwningSpawner`; the spawner's `CurrentManagedEnemy` is cleared at once on death.
- `bIsAIDisabled` on an enemy stops its AI.
- If a second player character's `Health` runs out, the game shows Game Over to the local player.

These are about the game. Whether QDCoop 0.24.0 still has "Bug 3" was not tested.

## Test plan

1. Host and join with QDCoop 0.24.0, UE4SS 4.0.0 and QDTargetFix on **both** PCs.
2. Check `UE4SS.log` for `[QDTargetFix] self-test PASSED`. If it **FAILED**, UE4SS can't replace the return
   value this way, and the fix needs a C++ UE4SS mod instead.
3. Fight a shooter enemy (Witch Boner, Queen, Sipeha, Wasp Deer) with **Player 2** drawing aggro. Then press
   **F10** to turn the fix off and compare.
4. Press **F11**, or wait 60 s, for the stats table. The rows to look at are the projectile classes:
   `owner/inst/outer` counts show the walk worked, `none` means no owner was found, and `redirected` means
   the fix changed the answer.
5. Press **F9** near enemies that ignore Player 2, and save both players' `UE4SS.log` and `QDCoop\Logs\core.log`.
