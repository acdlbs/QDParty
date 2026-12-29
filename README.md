# QueensDomainCoop-Mod

Fixes and tooling for the [Queen's Domain Co-op mod (QDCoop)](https://github.com/MIZO-GAKI/QueensDomainCoop)
by MIZO-GAKI. QDCoop is closed source, so nothing here changes or includes its DLLs. These are separate
[UE4SS](https://github.com/UE4SS-RE/RE-UE4SS) mods that run next to it, plus the analysis behind them.

| | |
|---|---|
| [`docs/SECURITY_AUDIT.md`](docs/SECURITY_AUDIT.md) | Static security audit of QDCoop 0.24.0. **No sign of malware**; see the report for what it covered and its limits. |
| [`docs/RE_NOTES.md`](docs/RE_NOTES.md) | How QDCoop picks enemy targets and copies enemy projectiles, and the bugs found. |
| [`qdparty`](qdparty) | **Our own co-op mod**, written from scratch. Early: two games connect, see each other move, share enemies, shots and opened doors, enemies fight every player, and a fallen player can be raised. |
| [`mods/QDTargetFix`](mods/QDTargetFix) | UE4SS Lua mod: enemy projectiles aim at the player their enemy is fighting, not always the host. |
| [`tests/`](tests) | Runs QDTargetFix's logic against a stand-in for the UE4SS API (`lua tests/test_qdtargetfix.lua`). |
| [`re/`](re) | Ghidra headless scripts and Python tools used for the analysis (pak listing and search, PE audit). |

## Status

**QDTargetFix hasn't been tested in game yet.** It was written from static analysis, and its logic passes
the offline tests. It checks at startup whether UE4SS can replace a function's return value, and logs what
it does so a test session shows whether it works. See the test plan in [`docs/RE_NOTES.md`](docs/RE_NOTES.md#test-plan).

## Install QDTargetFix

Requirements: Queen's Domain (Steam), [QDCoop 0.24.0](https://github.com/MIZO-GAKI/QueensDomainCoop/releases),
and [UE4SS 4.0.0](https://github.com/UE4SS-RE/RE-UE4SS/releases/tag/v4.0.0). **Every player** in the party
installs it: the host's copy fixes the real shots, and each joined player's copy fixes their on-screen copies.
QDCoop warns when players' UE4SS mod lists differ.

1. Copy `mods/QDTargetFix` into `Queen's Domain\QueensDomain\Binaries\Win64\ue4ss\Mods\`.
   The included empty `enabled.txt` turns it on.
2. Start the game. `ue4ss\UE4SS.log` should show `[QDTargetFix] loaded` and, once you're in a level,
   `[QDTargetFix] self-test PASSED`.

In game: **F9** lists nearby enemies and who they're targeting, **F10** turns the fix off and on, and
**F11** prints the statistics.

To uninstall, delete the `QDTargetFix` folder.
