# HandScaleDrawFix

An SKSE64 plugin that forces the local scale of `NPC L Hand [LHnd]` and
`NPC R Hand [RHnd]` to `1.0` while a weapon is drawn, restores the pre-draw
sheathed value when the weapon is put away, and cancels XPMSSE's Proper Weapon
Scale counter-scaling on the hand's attach nodes so the drawn weapon keeps its
standard size instead of being double-scaled.

Built in the same single-DLL + INI style as LegSeatFix. It requires only SKSE64,
Address Library, and a skeleton that provides the `NPC L/R Hand` nodes (both the
vanilla skeleton and XPMSSE-based skeletons have them). No RaceMenu or SKSE
Menu Framework dependency.

## Behaviour

- Hooks `PlayerCharacter::Update` (vtable slot `0xAD`). The original Update
  (animation / skeleton update) runs first, then the plugin writes
  `node->local.scale`, making the written value the frame's final value.
- Every weapon state except `kSheathed` counts as "weapon out": `kWantToDraw`,
  `kDrawing`, `kDrawn`, `kWantToSheathe`, `kSheathing`. The correction therefore
  covers the draw animation, the drawn stance, and the sheathe animation.
- Magic-only loadouts are blacklisted: both hands hold spells, one hand holds a
  spell while the other hand is empty, or a two-handed spell is equipped -
  enforcement pauses and the hand scale is left untouched. Those frames are not
  sheathed frames, so the stored restore baseline stays frozen instead of
  picking up magic-animation values. A weapon or shield in one hand plus magic
  in the other hand still enforces both hands to `1.0`, keeping the two hands
  symmetric.
- Handles the third-person and first-person 3D trees independently; their state
  is tracked separately through `Get3D(true/false)`.
- Re-resolves nodes every frame (no cross-frame node pointer cache). A change of
  the 3D root or of a node's identity resets that tree/node's state.
- Samples the current hand scale on every sheathed frame as the restore
  baseline. If no sheathed frame was seen for a node yet (a save loaded with the
  weapon already drawn, or the 3D tree / node rebuilt while drawn), the first
  hand scale observed before the plugin corrects it becomes the baseline. On
  sheathe the baseline is restored only if the node still holds the value this
  plugin wrote (tolerance 0.0005); if an animation or another plugin wrote a
  third value, the restore is skipped and logged. If the node is missing on the
  exact sheathe frame, the restore is deferred to the first frame the node is
  visible again.
- Player only; NPCs and followers are not touched (same scope as LegSeatFix).
- Only the `local.scale` of the hand bone nodes and the four hand attach nodes
  (`WEAPON`, `PreWEAPON`, `SHIELD`, `PreSHIELD`) is written. Position, rotation
  and other bones are untouched.
- XPMSSE / XPMSE Proper Weapon Scale compatibility: PWS scales drawn items by
  setting the attach nodes under the hand bones to `1/hand-scale` (and
  over-compensates at custom hand sizes). With the hand forced to `1.0` that
  counter-scale would multiply the weapon, shield, bow and arrow on top. While
  enforcement is active, any attach node whose scale is not `1.0` is forced back
  to `1.0`, so drawn weapons/shields/bows match their standard vanilla and
  sheathed size. Attach nodes already at `1.0` (PWS absent, or the
  non-compensated sibling node) are left alone. RaceMenu weapon-size
  multipliers on these attach nodes are intentionally ignored while a weapon is
  drawn (items are fixed to 1.0). Attach nodes are normalized only while
  enforcement is active and restored to the raw PWS value on sheathe, so
  repeated draw/sheathe cycles do not accumulate scaling. Skeletons without
  them (or without a valid hand baseline) fall back to hand-bone-only
  behaviour.

## Requirements and compatibility

- SKSE64 2.0.0+. The 1.2.2 build uses the same plugin entry, hook, and runtime
  dependencies as 1.0.3, which was verified at the main menu (SKSE loads the
  plugin, `dispatch message (8)` / kDataLoaded is reached, and the plugin logs
  `hooked PlayerCharacter::Update vfunc 0xAD`) on three runtimes:
  - Skyrim SE 1.5.97 - SKSE 2.0.20 + `version-1-5-97-0.bin` (+ BEES 1.3
    `BackportedESLSupport.dll` when `Data` carries 1.71-header masters)
  - Skyrim AE 1.6.1170 - SKSE 2.2.8 + `versionlib-1-6-1170-0.bin`
  - Skyrim AE 1.7.104 - SKSE 2.3.1 + `versionlib-1-7-104-0.bin`
  Behavior was verified in-game on 1.6.1170: 1.0.0 (24 draw/sheathe cycles, 96
  hand corrections, 96 restores, no skipped restores or missing nodes) and
  1.0.2 (8 draw/sheathe cycles, 32 corrections, 32 restores, including loading
  a save with the weapon already drawn and restoring the value seen on draw).
  1.0.3 differs from 1.0.2 only in version-resource metadata and internal
  cleanup. 1.1.0 added the magic-only exception and 1.1.1 also exempts a single
  spell with an empty off-hand; both are covered by the host-side state-machine
  tests. 1.2.2 adds hand attach-node counter-scale normalization (XPMSSE PWS
  double-scale fix) by forcing compensated attach nodes to 1.0, and restores
  them to their raw PWS value on sheathe. Forcing 1.0 makes drawn weapons match
  their standard and sheathed size instead of the PWS baseline. 1.2.1 was
  verified in-game on 1.6.1170: 35 attach normalizations (`1.5655 -> 1.0000`,
  WEAPON / PreWEAPON / SHIELD) and matching restores (`1.0000 -> 1.5655`), with
  no skipped restores. 1.2.2 differs from 1.2.1 only in the target scale
  (1.0 instead of `raw x baseline`) and is covered by the host tests.
- Address Library for SKSE Plugins.
- A skeleton that provides `NPC L Hand [LHnd]` and `NPC R Hand [RHnd]` (vanilla,
  XPMSSE, 3BA, and UBE skeletons all do).
- Player only. Co-exists with LegSeatFix, which shares the
  `PlayerCharacter::Update` slot `0xAD` (tested together locally).
- Restart the game after editing the INI. No dependency on CME or RaceMenu; the
  restore baseline is whatever hand scale the running game holds (vanilla
  skeleton, XPMSSE, RaceMenu presets, or another hand-size mod).

## Installation

Copy these two files into your mod manager's mod folder:

```
<mod>/SKSE/Plugins/HandScaleDrawFix.dll
<mod>/SKSE/Plugins/HandScaleDrawFix.ini
```

Enable the mod and restart the game (SKSE loads plugin DLLs only at startup;
INI changes also require a restart).

## Configuration (HandScaleDrawFix.ini)

| Key | Default | Description |
| --- | --- | --- |
| `bEnabled` | 1 | Master switch; 0 = never write to the skeleton |
| `bDiagnosticOnly` | 0 | 1 = only write log entries, never modify the skeleton; useful to verify trigger timing and current values |

Fixed behaviour: target scale 1.0, both the third-person and first-person
skeletons are processed, the original hand scale is restored on sheathe, and
magic-only loadouts (including a single spell with an empty off-hand) are
always left untouched. Older INI files that still contain the removed keys
(`fHandScale`, `bThirdPerson`, `bFirstPerson`, `bRestoreOnSheathe`) keep
working; the extra keys are ignored.

## Log

`Documents/My Games/Skyrim Special Edition/SKSE/HandScaleDrawFix.log`
(truncated on every launch).

Common lines:

| Line | Meaning |
| --- | --- |
| `HandScaleDrawFix 1.2.2 loaded` | Plugin loaded |
| `config: ... enabled=true diag=false` | Parsed INI values |
| `hooked PlayerCharacter::Update vfunc 0xAD` | Hook installed |
| `weapon out (3P tree): enforcing hand scale 1.000` | Draw state detected; started managing that tree |
| `dual-wield magic readied (3P tree): hand scale left untouched` | Magic-only loadout (both hands spells, a two-handed spell, or one spell with an empty off-hand); enforcement paused and the baseline kept frozen |
| `... no sheathed sample yet; using hand scale 0.8300 seen on draw as the restore value` | No sheathed frame was sampled for this node yet (save loaded while drawn, or the 3D tree / node rebuilt while drawn); the value seen before the first correction becomes the restore baseline |
| `NPC R Hand [RHnd] (3P): hand scale 0.8300 -> 1.0000 while weapon is out` | First actual correction (logged once per node per draw episode; 0.8300 is a measured example, while the XPMSSE female skeleton file commonly stores 0.852) |
| `attach node WEAPON (3P): counter-scale 1.5655 -> 1.0000` | XPMSSE PWS counter-scale on a hand attach node was forced back to 1.0; logged once per attach node per draw episode |
| `attach node WEAPON (3P): restored counter-scale 1.0000 -> 1.5655` | On sheathe the attach node was put back to the raw PWS value, so the next draw does not scale it a second time |
| `[DIAG] attach node ... counter-scale X would be reset to Y` | With `bDiagnosticOnly=1`, a PWS counter-scale that would be cancelled |
| `... tree: WEAPON/PreWEAPON/SHIELD/PreSHIELD nodes not found` | Skeleton has no attach nodes; weapon normalization skipped, hand-bone enforcement still runs (warned once per tree) |
| `NPC R Hand [RHnd] (3P): corrected hand scale 47 time(s) while the weapon was out` | Summary logged on sheathe; a count > 1 means an animation or another plugin rewrote the value while drawn and this plugin overrode it every frame |
| `NPC R Hand [RHnd] (3P): restored sheathed hand scale 1.0000 -> 0.8300` | Restored the baseline sampled before the draw (or captured from the value seen on draw) |
| `restore skipped; node holds X, ours was Y` | On sheathe another writer had already set a third value; left untouched |
| `no sheathed baseline; leaving hand scale at 1.0000` | Only when the value seen on draw is unusable (non-finite or non-positive); nothing is restored on sheathe |
| `3P 3D root changed; hand state reset` | 3D tree rebuilt (load, equipment change, view switch); old baselines discarded |
| `... node identity changed; hand state reset` | A node was recreated under the same 3D root; that node's old baseline discarded |
| `[DIAG] ... hand scale X on draw (target Y)` | With `bDiagnosticOnly=1`, first time a node is visible while drawn |
| `[DIAG] ... hand scale X would be reset to Y` | With `bDiagnosticOnly=1`, a mismatch that would be corrected |
| `hand node not found: ...` | Skeleton has no node with that name (incompatible skeleton); warned once per 3D lifetime |

## Tests

`src/Core.h` is an SKSE-free state machine and `src/StateLogic.h` holds the pure
decision helpers; `Main.cpp` only samples nodes, applies the writes returned by
Core, and formats log events. `tests/StateLogicTests.cpp` covers 21 scenarios
(basic draw/sheathe, third value on sheathe, draw-at-load and
rebuild-while-drawn baseline capture, missing nodes, unusable (NaN) baseline
guard, warning de-duplication, diagnostic mode, independent 1P/3P trees,
tolerance, magic-only suppression and baseline freeze, PWS attach-node
normalization for weapons/shields/bows, attach-node restore on sheathe with no
cumulative decay across repeated draws, and its fallbacks, etc.) plus a
randomized fault-injection stress test: 2 configs x 20,000 frames each with
random draw/sheathe, magic-only suppression, skeleton rebuilds, missing
nodes, per-frame animation rewrites, external values, and diagnostic mode -
about 277,971 assertions in total. Both Debug and Release configurations pass.

## Build

Toolchain: VS 2022 Build Tools (MSVC 14.44) + CMake 3.31 + `C:/dev/vcpkg`
(static triplet). `extern/CommonLibSSE-NG` is vendored in the repository.

```bat
set VCPKG_ROOT=C:\dev\vcpkg
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DBUILD_PLUGIN_TESTS=ON -DENABLE_SKYRIM_VR=OFF
cmake --build build --config Release --parallel
ctest --test-dir build -C Release
```

Output: `build\Release\HandScaleDrawFix.dll`; test executable:
`build\Release\HandScaleDrawFixTests.exe`.

Dependency check:

```bat
dumpbin /DEPENDENTS build\Release\HandScaleDrawFix.dll
```

Only system DLLs (`KERNEL32.dll`, `ole32.dll`, `VERSION.dll`, `USER32.dll`,
`SHELL32.dll`) should appear; `MSVCP140.dll`, `VCRUNTIME140.dll`, `spdlog.dll`,
and `fmt.dll` must not.

## License

GPL-3.0, see `LICENSE.txt` (same as LegSeatFix; statically links
CommonLibSSE-NG).
