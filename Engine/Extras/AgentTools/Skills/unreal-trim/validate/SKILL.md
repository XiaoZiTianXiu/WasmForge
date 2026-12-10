---
name: unreal-trim-validate
description: Verify every Unreal 5.9 trim step before keeping it - the cheapest-first check ladder, the checks required per cut type (target and Build.cs edits, plugin sets, defines, reflection lists, shader switches, cook scope, redirects, textures, audio, compression, chunking), log scan patterns, coverage run design, and the look, listening and performance gates with their noise floors. Use after every cut. Triggers on phrases such as "did the cut break anything", "verify the trim", "log scan", "look gate".
---

# Validate

A cut is kept only when its checks pass and its measured saving beats the threshold declared before the run. Run the
cheapest check that can decide first; climb only for what the lower rung cannot see.

## 1. The ladder (cheapest first)

1. Static read (the code, the config hierarchy, the target and its base classes).
2. UBT JsonExport for every shipped platform (about a minute): module set and plugin consistency.
3. One file compiled with the module's response file (a define, a header).
4. One module (`-NoLink`): a header many modules include.
5. The link: unresolved symbols are the safe failure of a missed reference.
6. A cook dry run (`-CookList -showrejected -cookshowinstigators`), then a fresh cook.
7. A native boot of a staged build, then a native coverage run.
8. A browser run (web), local first, then the test farm.
9. Look, listening and performance gates.

## 2. Checks per cut type

| Cut | Required checks |
|---|---|
| Target.cs or Build.cs edit | JsonExport per platform; module diff matches the intent; then compile the module that reads any new define |
| Plugin set change | JsonExport per platform; plugin consistency (no plugin disabled while its module is linked; no enabled plugin whose module is unbuilt; no denied plugin re-enabled by a dependency); content imports over every loadable closure; config names; by-name loads in kept code; native boot of a stage that carries at least the binary's plugin set, log diffed against the baseline run of the same stage; rendered coverage run with audio; the "active device profile" line unchanged |
| Target-wide define | one compile of a file that reads it; then the full build (it rebuilds everything: batch such changes) |
| Code generation (opt levels, LTO, ISPC, PGO) | link; boot; **performance gate**; bytes |
| Reflection lists (deny, strip) | UHT reruns on the list change; link; native coverage run with **0 stub hits** and no missing class, struct or function lines; regenerate lists when content changes |
| Engine feature switch | JsonExport; link (unresolved symbols mean code still uses the feature); a build of a project that uses the feature with the switch off; coverage run with it on |
| Shader switch | stable-key diff inside the declared family, no key added; Development log scan (default material, missing usage flag, missing shader, PSO error); look gate; smoke |
| Cook scope, used set, never-cook | dry run (predicted bytes, instigators of the surprises); fresh cook; boot and coverage run with no failed package loads, no "Missing Dependency", no failed ensures on missing assets; a visual check of every area the cut touched |
| Redirects and stubs | static check (no removed target hard-imported by kept content, stub class matches); the referencer imports the stub in the cooked data; coverage run |
| Textures (caps, RDO, LOD bias) | texture-space comparison on the cooked blocks first; then the look gate with near-camera views of capped surfaces |
| Meshes (MinLOD, DF, fallback, collision) | look gate; for collision a gameplay check (traces, movement, AI navigation) |
| Audio (codec, quality, variations) | the game plays the platform's format without decode errors in the console; a 60 s capture and a listening check |
| Animation | a shot (or a short capture) of each character moving on the ground, not only a pass/fail gate |
| Container compression, codec, block size | deterministic bytes; start-up gate (decode time on the slowest target device) |
| Chunking, deferral, layout | cold throttled runs: bytes and network reads before play, time to interactive median, worst and spread |
| Pak rules | the stage's pak listing shows exactly the intended entries gone; the Development stage does not test Shipping-only rules |

## 3. Log scan

Diff the run's log against a baseline run of the same stage and fixture; new lines of these kinds fail the row (script:
`scripts/validate/trim_logscan.py`):

- `failed to load because module .* could not be found`, `Plugin '.*' failed to load`
- `Couldn't find file for package`, `Missing Dependency`, `Failed to load`, `Unable to load package`
- `Missing script class`, `Struct type unknown`, `Class .* not found`, `Can't find`
- `Default Material will be used`, `missing usage flag`, `Missing global shader`, `GlobalShaderRequest MISSING`
- `Could not find file for Slate resource`
- `Ensure condition failed`, `Assertion failed`, `Fatal error`
- stripped-native stub hits (the reflection strip's log tag), and the trim summary line of a 5.9 build run with `-TrimSummary`
- the `active device profile` line (`LogInit: Selected Device Profile: [<name>]`; it logs at Log verbosity, so on a console
  that shows Display and above, such as the web page's, add `-LogCmds="LogInit Log"`), the selected scalability levels,
  the selected audio and texture formats (must not change)

Shipping writes no log unless logging is kept: run the scan on a Development stage of the same cook, and remember that a
Shipping-only pak rule is not in that stage.

## 4. Coverage runs

A run must exercise what the cut touched, rendered, with audio:
- every shipped map and mode; start, play, win, lose, restart;
- every menu and HUD state (pause, settings, map, inventory, notifications, end screens);
- movement on the ground, in the air, in water; every weapon, tool or interaction; vehicles if any;
- every input device the game supports;
- for web, the browser harness's markers (boot, first frame, interactive, end) and its counters (failed loads, stub hits).
Scripted fixtures make this repeatable; a short session that never builds the HUD says nothing about UI cuts.

## 5. Look gate

- Fixed cameras (10-20 views, including near-camera views of surfaces a cap touches), the same resolution as the target.
- A floor: three runs of the previous kept build in the same session give each shot's run-to-run spread.
- A shot passes when its PSNR is no more than 1 dB below the floor's and its high-frequency energy is within the floor's spread
  (plus 2 %); a shot outside is rerun once and the rerun decides.
- **Same executable for content rows.** Anything seeded from object names or the startup set (per-instance random values on
  instanced meshes) changes when the binary or the plugin set changes: compare content rows against a run of the same exe;
  judge exe rows on shots those seeds do not dominate.
- For the user: a sheet with full frames, 1:1 crops where the change stands out, a magnified difference, and the numbers.

## 6. Listening check

A 60-second capture of the same scripted moment before and after; loudness within 1 LU; no decode errors; the user (or the
audio owner) listens to any codec, quality or variation change.

## 7. Performance gate

- Interleave the arms (A, B, A, B), at least 5 runs per arm, plus an A/A arm of the baseline to learn the noise.
- Launches can be bimodal (fast and slow modes independent of the build): compare medians of like modes, or fastest runs when
  every arm has both modes; never compare a slow-mode run with a fast-mode one.
- Pass: per-frame phases within 3 % of the baseline (or the A/A spread if wider), noisy phases within 8 %; start-up milestones
  within the baseline's range. The rule for size work: performance must not regress.

## 8. Keep or revert

Keep when every check passed and the saving beats the threshold (declared before the run, above the build-to-build noise).
Revert otherwise, and write down why (the next agent will propose the same lever). Commit each kept row on its own.
