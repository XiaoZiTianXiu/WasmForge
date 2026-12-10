---
name: unreal-trim-code
description: Remove code an Unreal 5.9 game does not need from its exe or wasm - unused plugins and modules, Build.cs edges, target features, cold-code size optimisation, static destructors, the UHT reflection strip, engine feature gates and unused game features - with the checks that keep the game booting. Use after measuring code by module and plugin. Triggers on phrases such as "remove unused plugins", "strip modules", "smaller exe", "smaller wasm", "code size", "disable engine plugins".
---

# Code: plugins, modules, switches, code generation, reflection

Order of work, by value and safety: configuration (1), plugins (2), module edges (3), target switches (4), code generation
(5), reflection (6), engine feature gates (7), game features (8). Re-measure code by module after each step
([measure 8](../measure/SKILL.md)).

## 1. Configuration

- Ship **Shipping**, not Test or Development (Shipping drops test-only code, console help, named events; on a large web game
  Shipping alone was -5 MB of a 55 MB compressed wasm). Measure Test and Shipping links only against each other: UBT builds
  Test with Shipping's code settings, while Development links are a different animal.
- `UE_WITH_CVAR_HELP_TEXT=0` in Shipping (target `GlobalDefinitions`): console variables keep working, the help sentences
  leave the binary (about 2 MB on a small game).
- Logging: if nothing reads the log in Shipping, `bUseLoggingInShipping=false`; if code queries log verbosity (it often does)
  that does not compile, so use `COMPILED_IN_MINIMUM_VERBOSITY=Log` (or `Warning`) instead. Keep logging when a harness reads
  the log (web builds often do).

## 2. Plugins (the largest free code lever)

**Find the set the game needs.** Seeds: the project's own plugins; plugins whose modules the cooked content imports
(`/Script/<Module>` imports from `-Describe` or the deps CSV); game feature plugins active during a real session; plugins whose
classes the game's config names; plugins the game's code loads by name. Then the `.uplugin` dependency closure of the seeds.
Everything else is a candidate. On one large game, 1,671 of 5,037 built plugins contributed code at all, and an allowlist from
one real session took the exe from 725 to 554 MB.

**Turn the rest off, one batch at a time:**
- Source-built engine: `bAllowEnginePluginsEnabledByDefault = false;` in the game Target.cs and `EnablePlugins.AddRange(...)`
  for the engine plugins the game needs (the editor target keeps everything). In 5.9 a trim profile does this and the
  client-only switches in one line: `ApplyTrimProfile("WebMinimal");` or `ApplyTrimProfile("DesktopMinimal");` in the game
  Target.cs constructor after `Type` (profiles in `Engine/Config/TrimProfiles/*.json`, a project's
  `Config/TrimProfiles/<Name>.json` wins; each value can be overridden on the next line; see
  [snippets](../references/snippets.md)). Diff the JsonExport before and after (`scripts/trim_plugins.py diff`). The profiles' `EnablePlugins` adds the
  base set the stock templates need (EnhancedInput, ACLPlugin, GameplayStateTree): a project that needs none of them
  removes them on the next line (`EnablePlugins.RemoveAll(...)`). Plugins the `.uproject` enables stay enabled: the Third
  Person, First Person and Top Down templates list `ControlRig` and `FullBodyIK` there because their characters' animation
  Blueprints use Control Rig (the Third Person foot IK imports `/Script/ControlRig` and `/Script/PBIK`; without them the
  character stands in its reference pose or the load asserts); keep those entries. A project made from an older template,
  or content brought in later, may need plugins the profile leaves out: check 3 below finds them.
- **A Blueprint-only project has no game Target.cs** to put this in. Give it one: add `Source/<Project>.Target.cs` (game) and
  `Source/<Project>Editor.Target.cs` (editor), a stub runtime module (`Source/<Project>/<Project>.Build.cs` and one `.cpp`
  with `IMPLEMENT_PRIMARY_GAME_MODULE`) and its `"Modules"` entry in the `.uproject` (snippets 1 shows the game target; the
  editor target is the same with `Type = TargetType.Editor`). The project then builds its own targets instead of `UnrealGame`.
  `DisableEnginePluginsByDefault` in the `.uproject` applies to the editor too; switch plugins off in the game Target.cs
  instead.
- Editor-only plugins the game target should not link: in the `.uproject`, `"TargetAllowList": ["Editor"]` on the plugin entry.
- Remaining exceptions: `DisablePlugins.Add("<Name>")` in the game Target.cs.
- Game feature plugins that kept plugins list as dependencies: `[/Script/GameFeatures.GameFeaturesSubsystemSettings]
  +DisabledPlugins=<Name>` (game features resolve dependencies through the GameFeatures subsystem, not the plugin manager).

**Before a plugin leaves, all of these must hold** (script: `scripts/trim_plugins.py check`; it finds each plugin through the
module paths in the JsonExport, so run the export on the machine whose engine tree the script reads: an export made on
another machine or build host resolves no plugin and the check passes without checking anything; when it reports
"0 plugins have modules", it checked nothing):
1. No module that stays links one of its modules (module graph from JsonExport). Otherwise the plugin is "denied but linked":
   its module is compiled in but never started, and `GetModuleChecked` asserts at boot. It saves nothing anyway. Cut the
   Build.cs edge first (section 3) or keep the plugin.
2. No plugin that stays lists it as a non-optional `.uplugin` dependency, or the build re-enables it ("is being enabled but
   found in DisablePlugins list") and the run time may enable it without its module having been built ("Plugin X failed to
   load because module X could not be found"). Fix: 5.9's "disabled plugins win" target option, `bDisabledPluginsOverrideDependencies = true;` (UBT
   `-DisabledPluginsOverrideDependencies`; the trim profiles set it; the plugin manager follows the build), or override
   `ShouldIgnorePluginDependency` in the game Target.cs to return true for disabled names, or keep the plugin.
3. No cooked package the game can load imports its modules. Check every closure the game can load: all maps, game feature
   content, content the source control mirror may lack (cosmetics, DLC), and content referenced only through soft paths.
   Search the content for `/Script/<Module>` names (the cooked packages' imports, measure 6) and map each module to its
   plugin (the `.uplugin` "Modules" lists); every runtime module's plugin must be enabled for the game target, not only
   built (the receipt's `BuildPlugins` can also hold plugins that are built but not enabled). The editor cooks with every
   plugin, so nothing warns at cook time: the game drops objects whose class is missing, and asserts at load when a kept
   class has a property of a missing struct (an Animation Blueprint with a Control Rig node: "SchemaIt != SchemaEnd").
4. No config the game reads names its classes (`/Script/<Module>.<Class>` in values; redirects and the plugin's own settings
   do not count).
5. No kept code loads its modules or classes by name (`LoadModuleChecked`, `GetModuleChecked`, `FModuleManager::LoadModule`,
   `FindObject`/`StaticLoadClass` with strings, `FindConsoleVariable` of its cvars). A game-settings call to
   `LoadModuleChecked` of an upscaler plugin crashed one boot after the plugin left.
6. Script-language modules (anything that registers types outside `/Script/` imports) are compared with a baseline run
   (their package loads), not with import maps.
7. A rendered run with audio of the areas the plugin could touch passes the log scan ([validate](../validate/SKILL.md)),
   and the "active device profile" line is unchanged (a removed device-profile selector changed the resolution scale on one
   mobile app and looked like a quality loss).

**Batch procedure:** candidates, then the filters above, then rank by code freed per edge you would have to cut (a backward
greedy from "all out" works well), then JsonExport for every platform, the consistency check (denied-but-linked and
enabled-but-unbuilt must both be empty; iterate with fresh exports of every platform, never a stale one), build, native boot,
coverage run, measure. A cooked stage must carry at least the binary's plugin set (the cooked game reads its plugin list from
the manifest inside the pak); extra plugins in the stage are harmless.

## 3. Module edges (Build.cs)

When a kept module links a plugin only for code paths the game never runs, cut the edge for the game target only and guard
the user's includes and calls:

```csharp
// in the kept module's Build.cs
bool bTrimmedGame = Target.Type != TargetType.Editor && Target.GlobalDefinitions.Contains("MYGAME_TRIM=1");
if (!bTrimmedGame) { PrivateDependencyModuleNames.Add("SomePluginModule"); }
PublicDefinitions.Add("WITH_SOMEPLUGIN=" + (bTrimmedGame ? "0" : "1"));
```

- UHT allows no custom `#if` around reflected members: if a kept reflected type derives from, or has a `UPROPERTY` of, a type
  of that module, the edge cannot be cut this way (stub bodies or keep the module).
- Cost of an edge = the include lines and call sites you must guard; rank edges by bytes freed per line changed. A few
  hundred lines for one MB is where it stops paying.
- After every edit: JsonExport (a minute), then one compile of a file that reads the define, then the module, then the link.

## 4. Target switches (client-only games)

Set in the game Target.cs for Shipping (they need `BuildEnvironment = TargetBuildEnvironment.Unique` on a source engine):

| Switch | Off when | Note |
|---|---|---|
| `bCompileICU = false` | the game shows only languages the legacy text backend handles (English) | also drop ICU data from the pak |
| `bCompileCEF3 = false` | no embedded browser | |
| `bWithServerCode = false` | client-only game (no dedicated server, no listen server) | |
| `bCompileRecast = false`, `bCompileNavmeshSegmentLinks/ClusterLinks = false` | no navmesh at run time | AI that uses navigation needs Recast |
| `bCompileChaosVisualDebuggerSupport = false`, `bCompileRewindDebuggerSupport = false` | no recording from a release | |
| `bWithPerfCounters = false`, `bUseGameplayDebugger(Core) = false` | release builds | |
| `bCompileAsioSSLSupport = false`, `bEnableTraceSecureConnection = false` | no TLS sockets, no trace TLS | |
| `bCompileIoStoreOnDemand = false` | no on-demand content | |
| `bCompileWithAccessibilitySupport = false` | the game does not use platform accessibility | |
| `bUseAdaptiveUnityBuild = false` | always for size work | the same unity files whatever the source control state |

Measure each: on one game, server code and Recast together were 32 kB (the linker had already dropped them) and the row was
reverted under its 1 MB rule.

## 5. Code generation

- **Size optimisation for cold modules only.** `OptimizeForSizeModules` in Target.cs (MSVC `/Os`, clang `-Oz`) for modules that
  do not run per frame: loading, assets, config, settings, online, networking when there is none, UI frameworks the game uses
  little, editor-ish code. Pick them from instruction counts (a profiler or PGO counts) or from a per-frame hot set; never by
  guess. Never for the whole engine: engine-wide `/Os` made physics 15 % and the game thread 31-59 % slower on one game, and
  `-Oz` everywhere slowed a large web game's start-up by about 7 %; a cold list passed the same gates. Every code-generation
  row needs the performance gate ([validate](../validate/SKILL.md)).
- **wasm:** compile with `-fc++-static-destructors=thread-local` (no destructor stub and `atexit` registration per global:
  50,001 stubs and 3 MB of code in one game; `-fno-c++-static-destructors` also drops `thread_local` ones, so do not use it).
  Keep duplicate-function elimination on non-Shipping links (a -O1 link had 1.39 M functions, over the browser's 1,000,000
  limit; DFE took it to 0.90 M). Post-link `wasm-opt -Oz` barely moves the compressed size (-1 %); the lever is code generation
  and fewer functions. ConstInit UObjects (`bEnableConstInitUObject`) on web: +9.5 MB raw but -1.5 MB compressed and about
  0.4 s faster engine pre-init on one game. LTO: try only after everything else, with a long link timeout (full LTO on a large
  game took over 90 minutes) and the performance gate.
- **MSVC:** LTCG made one exe larger; PGO cost frame time; ISPC kernels off cost 46 % in a physics-heavy phase. ISPC objects have
  no per-function sections, so unused kernels stay linked: per-file target overrides and stub objects (5.9 trim switches).
- Not worth it: `/FIXED` (removes ASLR), exe packers (antivirus, store manifest still holds the packed file).

## 6. Reflection strip (UHT) (a 5.9 trim feature, when present; opt-in)

Every `UCLASS`, `USTRUCT` and `UFUNCTION` is linked with its registration, constructor, vtable and exec thunk whether or not
anything uses it. On a large game, reflection was about 15 % of the compressed wasm; on a small one, 4,313 UHT registrations
among 17,670 static initializers.

1. **Class and struct deny list:** a type gets no compiled-in registration when nothing can ask for it by name and no live
   code names it. Keep a type when: its name (with or without the U/A/F prefix) appears in any cooked package's imports or
   names; any config value names it; linked source names it in a string literal or `/Script/Module.Name` (not in `meta=`,
   comments, stat names or redirects); it derives from a base the engine finds by class iteration (subsystems, developer
   settings, every base used with `GetDerivedClasses` or `TObjectIterator<UClass>` + `IsChildOf`; not UObject, AActor, UClass
   or UInterface themselves); its CDO registers it; it is the last class of its script package; the other platform's link
   still links it; or a reachable node still references it after the others are gone (iterate to a fixpoint). Build the
   reference graph from the link's relocations (not by decoding bytes: that over-keeps). Script: planned; until then build the graph
   by hand from `llvm-nm` over the link inputs or the linker map.
2. **Exec-thunk strip:** a `UFUNCTION` that no blueprint, binding, timer, RPC, exec command, delegate, notify or property
   accessor can call by name gets a stub instead of its thunk, and the linker drops the thunk and what only it reached. Use a
   **strip list** (only listed names can lose their thunk; new functions keep theirs). Keep by rule: events, RPCs, exec,
   delegate signatures, `OnRep_`, `AnimNotify_`, getters and setters named by properties, `Set<Property>` for interp and
   blueprint-visible properties; by name: every name in cooked packages' name maps, every name a binding macro or string in
   the source names, every identifier in config. The stub logs once and returns zero, so a miss degrades instead of crashing.
3. **No UFunction for a stripped native** (registration, parameter tables): only after the strip has run clean (0 stub hits)
   through coverage runs: a by-name lookup of a removed function returns null.
4. **Regenerate the lists whenever content or code changes**: the editor cooks with every class, so new content that uses a
   denied type cooks fine and fails only in the game.
5. Validation: coverage run with 0 stub hits and no missing class or struct lines; turning the strip off later needs a UHT
   rerun (the lists are build inputs).

## 7. Engine feature gates (5.9 trim switches; opt-in, each with its content check)

An engine with the 5.9 trim switches (when present) exposes engine cuts as named switches: no hair strands, Substrate, MegaLights or heterogeneous
volumes compiled in; one scene renderer (mobile or deferred) when the game uses only one; UMG, sequencer or landscape as
headers-only modules; only the MetaSound nodes the game's MetaSounds use; unreachable ISPC files as stubs; HTTP without
libcurl and OpenSSL; Slate without HarfBuzz; console objects with trivial destructors; only the audio codecs the game cooks.
**Each switch encodes an assumption about the game's content.** Before turning one on, prove the assumption: no cooked import
of the module's classes, no code use, no config use; a link error (unresolved symbol) is the expected failure when code still
uses it, which is safe; a silent missing feature is not, so run the coverage pass.

## 8. Unused features inside the game's own modules

When a feature lives inside a big game module (front end, shop, replay, creative tools, tests), caller gates alone free little:
reflection metadata, vtables of kept subclasses and reflected subclassing keep it linked (on one game, gating every caller of
eleven features freed 0.5 MB compressed). What works: stub the feature classes' member bodies under a game-target define
(keep constructors, destructors, `Super::` calls, functions returning references or shared refs, accessors returning the
class itself, `ShouldCreateSubsystem`), then regenerate the deny list so the classes leave too. Rank features on the reference
graph first (what leaves if nothing outside references the feature), and stub only classes no content names.
