# Trim traps (read before the first cut)

Every trap below cost a real project hours or shipped a broken build. Each line: what happens, then how to avoid it.

## Measuring

1. **Wrong yardstick.** xz of the folder read 22 MB below a store's real download (1 MiB chunks, zlib where it saves 10 %), and
   the lever ranking changed. Avoid: measure the store's or the browser's own transport.
2. **Wrong Brotli settings.** q5 with a 22-bit window was 14 MB larger than q11 with a 24-bit window on a 280 MB wasm. Avoid: q11,
   24-bit window, once at stage time.
3. **Stale or missing `.br` siblings.** A restaged folder served raw (69 MB instead of 28 MB); a stale `.pak.br` survived a
   restage. Avoid: re-brotli after every stage; check timestamps.
4. **Unlike builds compared.** Development links against Shipping ones; a desktop proxy cook with two shader formats against a
   web cook with one. Avoid: same configuration, same formats, both commits named.
5. **Classes guessed from names.** A name-prefix classifier was off by 2-5x on several classes. Avoid: class by each package's
   main export.
6. **Lost metadata.** Pak indexes can be encrypted; UAT's pak response files are overwritten by the next stage. Avoid: copy them
   at staging.
7. **Stale inputs.** A probe linked an old response file (a `-NoLink` build writes none): +10 MB of stale modules. A snapshot
   hard-linked objects later recompiled. A stale shader-format DLL keyed the DDC with its old version for days. Shader symbols in
   the DDC grew a release's binaries. Avoid: snapshot exe, map, PDB and response file together; check tool DLL freshness.
8. **Read sets inherit their build's gaps.** "Never read" on a build that lacked a loader proves nothing. Null-RHI runs never
   build the HUD. The read logger slows the game thread and shifts loads later. Its size column leaves out bulk data. Avoid:
   rendered runs on a full-content build; a margin after the play marker; sizes from the stage.
9. **Estimates.** Graph "freed" numbers are upper bounds; per-module compressed sizes do not add up; a size-optimisation
   estimate from function bodies was 50 % too high because the link re-inlines; an advisor's "free" list was wrong eight times.
   Avoid: every kept row is a measured build.
10. **Overlap.** RDO halved what a later texture cap saved (90 MB, not the 204 MB estimated before it). Avoid: re-measure after
    each kept row; never add savings from different baselines.
11. **Noise.** Two builds of one commit differ by 10-50 kB compressed; boot times are bimodal per launch. Avoid: a declared
    threshold; interleaved arms with an A/A arm; compare like modes.

## Plugins and modules

12. **Denied but linked.** A disabled plugin whose module a kept Build.cs links never starts; `GetModuleChecked` asserts at boot.
    It saves no bytes. Avoid: the consistency check after every list change; cut the edge first.
13. **Re-enabled at run time.** The plugin manager enables target-enabled plugins and their dependencies before applying the
    disabled list: a dependency the build never compiled is enabled and the game exits ("module ... could not be found"). At
    build time dependencies re-enable disabled plugins too. Game feature plugins resolve dependencies through their own
    subsystem. Avoid: "disabled wins" (5.9 option or a `ShouldIgnorePluginDependency` override) and the game features
    `DisabledPlugins` list.
14. **Content needs a plugin the check could not see.** Character head animation needed a facial rig plugin, all cooked
    animations needed the animation codec plugin (crash at 8 s), HUD widgets and movement components came from a game feature
    content set the check had not included. Avoid: check imports over every loadable closure, including content the local
    mirror lacks; compare script-language package loads with a baseline run.
15. **Loaded by name.** A settings call loaded an upscaler plugin's module by name and crashed after the plugin left; a renderer
    sink read an unregistered cvar of a cut module. Avoid: grep kept code for by-name module loads and cvar lookups of cut code.
16. **Rendering changes after a plugin change.** Window interiors darkened (instance seeds from name counters shifted); a
    mobile app's picture went blurry (a device-profile selector left, the wrong profile was chosen). Avoid: same-exe look
    comparisons; read the active device profile line.
17. **Stage and binary plugin sets differ.** A plugin the binary enables and the stage lacks stops the boot; the cooked game
    reads its plugin list from the manifest inside the pak. Avoid: stage from the larger list; build the binary at the stage's
    commit.
18. **`#if` around reflected members is not allowed.** An edge cannot be cut where a kept reflected type derives from the
    module's type. Avoid: body stubs, class denies, or keep it.
19. **Reflection holds unused features.** Gating every caller of eleven features freed 0.5 MB: metadata, vtables of kept
    subclasses and reflected subclassing kept them. Avoid: rank on the reference graph; stub feature class bodies; deny classes.
20. **Fix loops on stale exports.** A consistency `--fix` loop with one platform's stale export flipped 15 plugins each round.
    Avoid: fresh exports of every platform each round.
21. **Target-wide defines rebuild everything** (the asset read logger, reflection lists, compile flags). Avoid: batch them;
    scope a define to the one module that reads it.
22. **A base target overrides your switch.** A command-line switch was overridden by the base target's constructor. Avoid: read
    the target hierarchy before measuring a switch.

## Reflection strip

23. **Keep lists fail unsafe**: new functions lose their thunks. Use strip lists.
24. **Calls that bypass the stub's bookkeeping**: math-library calls from blueprint bytecode, names built at run time
    (`Set<Property>`, timers by string), member-function pointers inside nested calls. Keep them by rule.
25. **Two registration formats** (per-header tables and constant-initialized objects) must agree, or `Bind()` asserts.
26. **Turning it off needs a UHT rerun**; the lists must be build inputs.
27. **Deny rules that over- or under-keep**: base classes found by class iteration (but not UObject itself), CDO
    self-registration, a package's last class, types the other platform links, false references from byte decoding.
28. **Content added later fails only in the game** (the editor cooks with every class). Regenerate the lists with content.

## Code generation

29. **Size optimisation costs speed.** Engine-wide /Os: physics +15 %, game thread +31-59 %; -Oz everywhere: start-up +7 %.
    Cold modules only, with a performance gate.
30. **LTCG grew an exe; PGO cost frame time; ISPC off cost 46 % in a physics phase.**
31. **The wasm function limit is a -O1 artefact.** Keep duplicate-function elimination on.
32. **Post-link wasm-opt barely moves the wire.** The lever is code generation and fewer functions.
33. **Static destructors on wasm**: use the thread-local form; the "no" form also drops thread_local destructors.
34. **Shipping without logging may not compile**: use the compiled-in minimum verbosity.
35. **wasm64 data is mostly zero bytes** (pointer upper halves): a memory cost, not a wire cost.

## Shaders

36. **A dropped global shader the renderer asks for is fatal**; only read-only-gated dimensions; record usage first.
37. **Platform exemptions of a cook mask** broke a permutation read at a dozen sites.
38. **Side effects:** static lighting off darkens (material AO reaches Lumen); skin cache off is fatal with ray tracing.
39. **Missing usage flags draw the default material**, logged only in Development.
40. **Bigger shader groups cost decode CPU.** `-SkipCook` is invalid after a global shader change.

## Content

41. **Cook scope:** never a plugin root in never-cook; trailing slash on plugin mounts; plugins that always cook their content
    leave only when disabled; management assets pull catalogues.
42. **Incremental cooks hide config cuts** (and once lost all script-language packages): cook fresh.
43. **Redirects:** an object redirect alone still cooks the original; `Removed=true` does nothing for soft references; never
    redirect engine content to project stubs.
44. **Skip-soft-references needs complete roots**, or soft-only targets and World Partition actor content drop silently: grep
    for "Missing Dependency" even when counters say 0.
45. **A cut needs a run that exercises its area** (a UI never-cook broke the HUD root; a never-cooked locomotion feature left the
    player in the reference pose; config objects added as roots switched the HUD to a path whose pieces were not cooked).
46. **Textures:** per-quality caps do not act at cook; caps skip single-mip textures; `MaxTextureSize` resamples, `LODBias`
    keeps mips; group LOD bias halves engine textures; LOD changes re-encode everything; BC is 1.7x ASTC; RDO steps smooth
    gradients.
47. **Deferred data read before play** makes the boot wait for the whole deferred pack; an order file cannot move bulk data
    ahead of exports.
48. **Audio:** 24 kHz RAD is not smaller than 32 kHz; channels cannot change at cook; re-encoding decoded audio reads low;
    loaded is not played; keep identity sounds.
49. **Meshes:** collision can be gameplay; dynamic navmesh needs NavCollision; MinLOD is a look change; the Nanite fallback is
    what hardware Lumen traces.
50. **Pak rules:** `bOverrideChunkManifest=true` on every exclusion in a chunked build; `*` vs `...`; source paths; first match
    wins; Shipping-only rules are absent from Development stages; non-package files keep chunk 0.
51. **Fonts:** removing fallback faces draws boxes for those scripts; some faces exist twice.
52. **Stage and binary configuration differ**: a Development-rules pak with a Shipping binary (18 MB instead of 3 MB).

## Process

53. One lever per row, gates declared before the run, a keep or revert threshold, one commit per kept row.
54. Every look, sound or gameplay trade-off goes to the user with evidence and options.
55. Dry-run every changed script before a long queue (a one-element array unwrap made every cook exit in 6 s after a 2-hour wait;
    a watcher read an old log and killed a new cook).
56. Cap parallel heavy jobs (two builds in one job declared 20 GB, peaked at 89 GB of commit and took the build machine down).
57. Shells: Git Bash rewrites `/Game/...` arguments into Windows paths (`MSYS_NO_PATHCONV=1`), heredocs collapse backslashes,
    `sed -i` and PowerShell pipes change line endings and add BOMs. Edit with an editor or byte-exact scripts.
58. Shipping writes no log: validate on a Development stage of the same cook.
59. A stock template does not link for Wasm in 5.9 until libOpus has an Wasm build: Voice, linked by OnlineSubsystemUtils
    and OnlineSubsystemNull, needs it. The baseline row disables those two plugins for Wasm only (`DisablePlugins` and
    `bDisabledPluginsOverrideDependencies` in the game target); say so in the ledger, since the "stock" number is then not stock.
60. A template copied by hand is not what New Project makes: the shared content packs named in `Config/TemplateDefs.ini`
    (`SharedContentPacks`, e.g. Characters, Input, LevelPrototyping) go into `Content/<MountName>`, or the maps cook with
    missing references. Measure a project made the way users make it.
