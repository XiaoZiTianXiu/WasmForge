---
name: unreal-trim
description: Shrink an Unreal Engine 5.9 game's download, install and binary size for the web (wasm + WebGPU) or desktop. Measures where the bytes go on the yardstick the player downloads, then removes what the game does not need (plugins, modules, reflection, shader permutations, textures, meshes, audio, animation, fonts, data), tunes compression, and defers what is not needed before play, verifying every cut with content checks and a run that exercises the area. Use when asked to make a build or download smaller, reduce package, install, exe or wasm size, remove unused plugins, code or content, hit a size target ("under N MB", "first play under N MB"), or explain why a build is so large. Triggers on phrases such as "make the build smaller", "shrink the download", "trim the game", "reduce the wasm size", "cut unused plugins", "why is the package so big", "first play under N MB", "get the download small".
---

# Trim an Unreal build

This skill is a measured loop, not a list of switches. Every byte you remove must be measured on the yardstick the player
downloads, and every cut must be verified by a run that exercises what it touched. Projects that skipped either step shipped
broken builds that looked fine in a log (a HUD with no widgets, a player stuck in its reference pose, darker windows, a
crash at boot on a plugin "nobody used").

What it achieved on two real projects: a large shooter's web build went from 74.7 to 46.5 MB of compressed wasm and from
several GB of cooked content to about 170 MB on the wire; a small physics game's desktop store download went from about
210 MB to under 50 MB and its web first play from 50 to 28 MB. Most of the first 30-50 % cost nothing in look or speed.

Sub-skills (load the one you need):

- [Measure](measure/SKILL.md): the yardsticks, the baseline, and attributing bytes to files, containers, classes, packages,
  shaders, modules and plugins.
- [Code](code/SKILL.md): plugins, module edges, target switches, code generation, reflection strip, engine feature gates.
- [Content](content/SKILL.md): cook scope, the exact used set, textures, meshes, audio, animation, effects, UI and fonts, data,
  maps, redirects and stubs.
- [Shaders](shaders/SKILL.md): formats, project switches, quality levels, usage flags, global shader reach, library compression.
- [Delivery](delivery/SKILL.md): container compression, web transport, chunking and late download, store behaviour.
- [Validate](validate/SKILL.md): the check ladder, the checks per cut type, log scans, coverage runs, look, listening and
  performance gates.

References: [traps](references/traps.md) (read before your first cut), [config snippets](references/snippets.md),
[tools and commands](references/tools.md), [ledger and write-up](references/ledger.md). Epic-internal copies also carry
`references/evidence-internal.md` (**INTERNAL**: the source projects' names and numbers behind each rule; it is not part of
the copy installed with the engine and must not be shipped to licensees; skip the link when the file is absent).

**Where this skill lives.** The engine copy is installed at
`Engine/Extras/AgentTools/Skills/unreal-trim/`, with its scripts in `scripts/` beside this file.
Some steps name **5.9 trim features** (the minimal plugin profiles, the "disabled plugins win" option, the package-deps
export, cook list files, the reflection strip, global shader reach, the lossless packaging switches, the trim log line).
They exist only in an engine that has them: check section 3 of [tools and commands](references/tools.md) against the
engine you are working on before relying on one, and use the fallback each step gives when it is absent.

## 1. Ask first (one message, before any build)

1. **The goal and the yardstick.** What is "the download"? Web: bytes on the wire before the player can play, and the whole
   session. Desktop: which store (Epic, Steam, itch, a direct download) and whether install size matters. Mobile: the store's
   app size limits. Get a number if the user has one ("65 MB before play, 150 MB total"); never invent one.
2. **What must not change.** Default: nothing visible, audible or gameplay-relevant changes without the user's approval, and
   performance never regresses (frame time, boot time, hitches). Ask whether small, measured look or sound changes are allowed
   and who judges them.
3. **What the game is.** Maps and modes that ship; platforms; UI technology (UMG, Slate, CommonUI); animation (skeletal,
   motion matching, Control Rig); audio (SoundCues, MetaSounds); renderer features used (Lumen, Nanite, VSM, hair, Substrate,
   ray tracing); networking and online services; languages; streaming (World Partition).
4. **Constraints.** Source-built engine or installed (many code levers need a source build and a unique build environment);
   whether engine edits are allowed; build machines and time; who reviews.

## 2. Rules (non-negotiable)

1. **Measure on the yardstick.** A claim is a measured build, not an estimate. Estimates only rank the work.
2. **One lever per step.** Change one thing (or one batch of the same kind), build, measure, verify, then keep or revert by a
   threshold you wrote down before the run. Commit each kept step separately so a revert is a revert.
3. **Verify every cut** with the checks for its type ([validate](validate/SKILL.md)) and a run that exercises the area the cut
   touches (the HUD for UI cuts, walking for animation cuts, every map for scope cuts). "It booted" is not enough.
4. **Performance must not regress.** Any change to code generation (optimisation level, inlining, LTO, PGO, ISPC targets,
   shader group sizes, codecs) gets a performance gate, not only a byte count.
5. **Look, sound and gameplay trade-offs belong to the user.** Present before/after evidence and options; never take them
   silently. Free levers first; trade-offs only when asked.
6. **Prefer configuration over code, project code over engine code.** Engine edits are minimal, guarded, opt-in and recorded.
   Never edit or delete source assets to save bytes: use cook scope, redirects, stubs and per-platform settings.
7. **Never cut what no run has exercised** (an unread package is not an unused package until a full-content, rendered run of
   that feature says so), and never cut a plugin until its content, config and code checks pass.

## 3. The loop

| Step | Do | Output |
|---|---|---|
| 0 Baseline | Build the release configuration the player gets (Shipping, no debug files, distribution compression, staged with the same configuration as the binary); measure it | ledger row 0 ([measure](measure/SKILL.md)) |
| 1 Attribute | Break the yardstick down: by file; containers by class, folder and package; shaders by format and type; code by module and plugin; what loads before play | a "where the bytes go" table, the top 20 items |
| 2 Rank | Apply the decision rules (section 4) to the top items; write the expected saving and the check for each | a ranked list with tiers |
| 3 Cut | Apply one lever from the top of the list | one commit |
| 4 Verify | The checks for the cut's type, cheapest first; a coverage run of the area | pass, or revert and note why |
| 5 Measure | Rebuild, measure, compare with the previous kept row | ledger row; keep or revert |
| 6 Repeat | Back to 2 (the ranking changes as bytes move); checkpoint write-up every few rows | write-up ([format](references/ledger.md)) |

## 4. Decision rules

- **Rank by bytes saved on the yardstick per hour of work, adjusted for risk.** Measure the top five candidates before
  trusting any estimate; levers overlap (a texture cap saves less after RDO), so re-rank after every kept row.
- **Tier 0, free (no look, sound, gameplay or speed change):** files the game never opens; editor-only content and plugins;
  plugins and modules nothing uses; target features the game does not use; shader permutations for features no content uses;
  debug data; cultures, fonts and movies the game never shows; container settings that cost no decode time; transport
  compression settings; deferring content needed only after play starts. Do these first.
- **Tier 1, tiny trade-offs:** lossy encoding steps with a declared gate (texture RDO, caps on surfaces never seen up close,
  variation trimming in sound sets). Only if the user allowed small changes; each with a sheet.
- **Tier 2, user decisions:** visible or audible changes (hero texture caps, audio quality, LOD, lighting features), and
  speed-for-bytes trades (a slower codec, bigger shader groups). Prepare options with numbers and evidence; ask.
- **Never (without a new decision):** size code generation on per-frame code; turning off a feature content uses; cuts that
  need a run nobody can do.
- **Cut or defer (web).** If content is needed later in the session, defer it (late chunk, optional top mips) instead of
  cutting; if it is never needed, cut it. Deferred data must not be read before play starts, or the boot waits for it.
- **Keep threshold.** A lever whose measured saving is below your declared threshold (above build-to-build noise, which is
  10-50 kB for a deterministic package) claims nothing and is reverted.
- **Stop and ask** when the remaining large items need engine surgery (dozens of call sites), a look or sound change, or a
  decision about features.

## 5. The first pass: free levers that usually pay (in this order)

Each line names the sub-skill section with the how, the check and the trap. Measure after each. The numbers in brackets are
one measured run of each lever on the stock Blank C++ template (TP_Blank, Wasm Shipping, Brotli quality 11 / 24-bit window,
MB = 10^6 bytes; baseline 63.72 MB wire, 274.15 MB install, final 42.72 / 163.82, every kept row booted with an unchanged
frame): they show the order of size, not what your project will get. The Third Person C++ template, trimmed the same way
with its own plugin list and closure, went from 63.40 to 44.01 MB wire (plugins 8.79, switches 0.25, packaging 4.18, cook
scope 4.55, tier textures 1.62).

1. **Release packaging, staged consistently:** Shipping, no debug files (`-nodebuginfo`), distribution compression level,
   editor content skipped, and the content staged with the Shipping pak rules (a Development-rules pak with a Shipping binary
   was 18 MB instead of 3 MB in one web build). [measure 2](measure/SKILL.md), [delivery 1](delivery/SKILL.md).
2. **Web transport:** every staged file has a Brotli sibling at quality 11 with a 24-bit window (quality 5 with a 22-bit
   window was 14 MB larger on a 280 MB wasm); debug files are not in the page's cache list. [delivery 2](delivery/SKILL.md).
3. **Plugins:** engine plugins off by default with an explicit list (or editor-only plugins marked editor-only), each removed
   plugin passing the content, config, edge and run checks. [code 2](code/SKILL.md). (Blank: -10.24 MB wire, -57 MB install;
   350 to 177 modules; kept EnhancedInput and ACLPlugin, the two the map's config closure names.)
4. **Target switches** for features a client-only game does not use (ICU for English-only, the embedded browser, server code,
   navmesh generation, debuggers, perf counters, on-demand IoStore). [code 4](code/SKILL.md). (Blank: -0.26 MB wire after
   plugins; small alone, but it is what lets the ICU data go in the next step.)
5. **Packaging:** no movies the game does not play, only the shipped cultures, no fallback font faces for scripts the game
   never shows, no editor Slate styles, no data files the game never opens. [content 10-11](content/SKILL.md). (Blank: -4.14
   MB wire.) **A project check, not a default:** the fallback fonts stay when any on-screen text can be CJK, Arabic or Thai, and
   the ICU data stays unless ICU is compiled out.
6. **Cook scope:** only the maps that ship, never-cook folders for test and editor content, plugins that always cook their
   own content disabled (a denoiser plugin cooked 100 MB of models in two projects). [content 1](content/SKILL.md). (Blank:
   -4.71 MB wire from 21 never-cook folders outside the map's hard closure, found with `trim_closure.py` and a `-CookList` dry
   run. One folder, `/Paper2D/PlaceholderTextures/`, failed the cook with "Content is missing from cook" because kept content
   references it: run the cook after each never-cook list, and never never-cook a plugin root. Keep material-function
   folders off never-cook lists: material functions are compiled into the materials that use them, so the cooked import
   graph shows no edge to them, `trim_closure.py` lists them as outside the closure, and never-cooking them fails the cook
   with "Content is missing from cook".)
   **Engine textures a tier never reads** (web, mobile tier only): DefaultBloomKernel, the calibration textures and
   materials, the Substrate glint arrays, excluded in the Wasm Shipping pak rules (the engine's own ExcludeContentForMobile
   list plus the glints). (Blank: -1.65 MB wire.) **Only with the desktop tier off** (`bTargetDesktopTier` false): the
   SM5 web tier can read convolution bloom and glints. Editor startup packages (billboard sprites, flatten virtual
   textures) saved 4.1 MB of install but 0.01 MB of wire: not worth a rule for the web, and a Shipping game that spawns
   billboard components loads the sprites.
7. **Shader switches** for features no content uses (path tracer, MegaLights, hair, Nanite spline and skinned meshes,
   ray-tracing pipelines when only inline tracing is used), unused material quality levels discarded, no debug-view shaders
   in the release cook. [shaders 3-6](shaders/SKILL.md).
8. **Code generation (web):** Shipping, size optimisation for cold modules only, no static destructors, duplicate-function
   elimination on non-Shipping links. [code 5](code/SKILL.md) (performance gate required).

Then attribute again: what is left is usually textures, audio, shader code, the map and the engine's code. The deeper levers
are in the sub-skills: the exact used set ([content 2](content/SKILL.md)), reflection strip ([code 6](code/SKILL.md)),
global shader reach ([shaders 7](shaders/SKILL.md)), late download ([delivery 3](delivery/SKILL.md)).

## 6. What goes wrong most (read [traps](references/traps.md) for all of them)

- A plugin removed from the list while a kept module still links it: the game asserts at boot. Check the module graph first.
- Run time re-enables a plugin's dependency that the build never compiled: "Plugin X failed to load because module X could not
  be found". Make the disabled list win over dependencies, or keep the dependency.
- A cut judged by "never loaded" in runs that never showed the HUD, never walked, or ran on a build that already lacked the
  content: the cut removes something the game needs. Use rendered, full-content runs that exercise the area.
- Comparing look across builds whose random seeds depend on object names: a plugin change reshuffles them and looks like a
  regression. Compare content changes with the same executable.
- Measuring xz or zip when the store uses 1 MiB chunks with zlib (or the web uses Brotli per file): the ranking is wrong.
- Size optimisation on all code: smaller, and 5-60 % slower in the places that matter.
- Deferred content read before play starts: the boot waits for the whole deferred pack.

## 7. Report

Keep a ledger (one row per measured build) and finish with a report: the yardstick and the goal, baseline and final numbers,
a table of every row kept or reverted with its saving and its checks, the trade-offs taken with the user's decision, what is
left (top items with their levers and costs), and what the user must decide. Format: [ledger and write-up](references/ledger.md).
