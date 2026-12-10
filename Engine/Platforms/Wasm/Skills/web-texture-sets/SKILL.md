---
name: web-texture-sets
description: Package an Unreal Engine 5.9 project for the web (Wasm) with BOTH texture formats in one site, BC for desktop GPUs and ASTC for phones and Apple GPUs, so each player downloads only the set their GPU supports. Use when asked for a "dual texture", "BC + ASTC", "two texture sets" or "phone and desktop textures in one" web build, or when an ASTC-only or BC-only web build does not run on some devices. The editor has no menu entry for this yet; this skill is the command-line recipe.
---

# web-texture-sets: one web site with BC and ASTC textures

A web build's textures are cooked for one GPU compression family. Desktop GPUs have BC (`texture-compression-bc`); phones and
Apple GPUs have ASTC (`texture-compression-astc`), and some have both. A **dual stage** carries both sets: the files the two
cooks share are stored once, each set's own containers sit apart, and the page (`wasm-compat.js`) picks a set from what the
browser's GPU adapter supports, then mounts and downloads only that set. Read `Engine/Platforms/Wasm/Docs/README.md` and the
`web-deploy` skill first; this skill only adds the texture-set steps. Paths are relative to the engine root.

**Rules.** Same as `web-deploy`: never upload or publish; run every step headless; a Development build is not for the public.

## 1. What has to match

`-WasmAddTextureSet` merges two finished stages and refuses anything that isn't a pure texture-set difference:
- **Same binaries.** Both stages come from the same `LyraGame.wasm` / `.js`: build once, then cook both with `-skipbuild`.
- **Fresh cooks of the same content and settings.** Only containers (`Content/Paks/*.pak|.ucas|.utoc`) may differ. A loose
  file that differs (a shader library, the global shader cache, `wasm-tiers.json`), or exists in only one stage, is an error.
  So both cooks must use the same renderer tiers and config. After a config change (renderer tier, audio format, shading path),
  cook both **without** `-cookincremental`: an incremental cook can keep files from the old settings.

## 2. The three commands

Replace `<Project>`, `<Proj>` and `<out>`; add the project's usual `-clientconfig` and options to all three.

```bat
rem 1. Build once and package the BC stage (the default texture set): <out>\Bc\Wasm
Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project=<Project>.uproject -platform=Wasm -clientconfig=Development -build -cook -stage -pak -package -stagingdirectory=<out>\Bc

rem 2. Cook and package the ASTC set from the same binaries: <out>\Astc\Wasm_ASTC
Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project=<Project>.uproject -platform=Wasm -cookflavor=ASTC -clientconfig=Development -skipbuild -cook -stage -pak -package -stagingdirectory=<out>\Astc

rem 3. Re-package the BC stage with the ASTC set merged in (no cook)
Engine\Build\BatchFiles\RunUAT.bat BuildCookRun -project=<Project>.uproject -platform=Wasm -clientconfig=Development -skipbuild -skipcook -stage -pak -package -stagingdirectory=<out>\Bc -WasmAddTextureSet=<out>\Astc\Wasm_ASTC
```

`-WasmAddTextureSet` can also come in `-AdditionalPackageOptions` (a UAT profile, a BuildGraph BuildCookRun): the options are split
like a command line, so a path with spaces needs double quotes (`"-WasmAddTextureSet=C:/My Builds/Astc"`). The page template's
`<!--UE_HEAD_INJECT-->` marker must sit on its own line inside `<head>` (a project's own `Build/Wasm/Template/index.html` too).

`-cookflavor=+ASTC` (or any list with an empty entry) does **not** cook both: UAT drops empty flavor names, so it cooks
`Wasm_ASTC` only. Step 1 and step 2 are separate cooks.

The site to host is `<out>\Bc\Wasm` (serve the folder holding `index.html`). `<out>\Astc` is only an input to step 3.

## 3. Check the result

Step 3 logs one line, for example:

```
Wasm: texture set astc added from <out>\Astc\Wasm_ASTC: 12 files (593.6 MB) of its own in Paks/ASTC, 24 files (55.3 MB) shared, 12 bc-only
```

and the stage then has:
- `index.html` with `<meta name="ue-texture-sets" content="bc=texture-compression-bc;astc=texture-compression-astc">`
  (the order is the preference: the first set the GPU supports wins);
- `wasm-texture-sets.json` listing each set's own files;
- the ASTC containers under `<Proj>/Content/Paks/ASTC/`.

In a browser:
- The page's console logs `WEB_COMPAT texture set <name>` and `PAGE TEXTURE_SET <name>: ...`, and the "Picking the settings"
  step on the loading screen ends with the format (`..., BC textures` or `..., ASTC textures`).
- `?textures=astc` or `?textures=bc` forces a set (where the GPU supports it); a GPU with neither gets a clear message.
- Serve it locally with `python Engine\Platforms\Wasm\Build\Tools\web\serve.py --root <out>\Bc\Wasm` (add `--bind 0.0.0.0`
  and a TLS certificate to open it from a phone; see `web-deploy`).

## 4. Size

Each player downloads one set, but the host stores both. Plan hosting for the BC stage plus the ASTC containers (Lyra: about
600 MB more with 4x4 ASTC blocks). The ASTC block size decides most of that: larger blocks (the cooker's ASTC
quality-by-size settings, `-astcqualitybysize`) make the set much smaller at some quality cost; check what the engine's
`WasmPlatform.Automation.cs` passes for `-cookflavor=ASTC` in your version before relying on a default.

## 5. When it fails

| Error from step 3 | Cause and fix |
|---|---|
| `... is not a packaged Wasm stage` | Point `-WasmAddTextureSet` at the ASTC stage's root or its `Wasm_ASTC` folder, after step 2 finished. |
| `... has the same texture set as this stage` | Both stages are BC (step 2 missed `-cookflavor=ASTC`) or both ASTC. |
| `... is not staged from this build` | The binaries differ: rebuild nothing between step 1 and step 2 (`-skipbuild` on step 2). |
| `... differs between the texture sets and is not a container` | The two cooks had different settings, or one was incremental and kept old files. Re-cook both fully with the same config. |
| `... is only in this stage and is not a container` | Same cause: a loose file (often a shader library of a renderer tier) exists in one cook only. |

A later package of the BC stage **without** `-WasmAddTextureSet` drops the added set; repeat step 3 after every re-package.
