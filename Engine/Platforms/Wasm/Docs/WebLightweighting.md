# Web Package Lightweighting Guide (Zero-Loss & Near-Lossless)

Large Unreal Engine 5.9 WebAssembly + WebGPU builds can shrink **45%–75% on the wire**—and drop **First-Paint boot downloads below 80 MB even for gigabyte-scale open worlds**—without sacrificing visual fidelity.

WasmForge bundles [`WasmStageAnalyzer.py`](../Build/Tools/WasmStageAnalyzer.py) alongside [`WasmSpatialChunks.py`](../Build/Tools/WasmSpatialChunks.py) to measure every byte bucket and generate ready-to-use project presets.

---

## 1. Where Web Package Bytes Actually Come From

| Payload Bucket | Typical Share | Zero-Loss Levers (0% Visual Change) | Near-Lossless Levers (<1% Perceptual Diff) |
| --- | --- | --- | --- |
| **Textures (`.ucas`)** | 55%–75% | **Oodle Leviathan `Optimal2`** (`-10%` to `-18%`), strip unused assets/maps (`bCookMapsOnly=True`) | Perceptual `TextureLODGroups` caps in `WasmDeviceProfiles.ini` (`World` 1024–2048, `WorldNormalMap` 1024, `WorldSpecular`/ORM masks 512–1024; Hero/UI/Sky kept at 2048) (`-40%` to `-60%`) |
| **`.wasm` + `.js` Binary** | 10%–25% | **`-clientconfig=Shipping` + `-WasmLTO=thin` + `-WasmSizeOpt` + `-WasmStripLinkDebugInfo`**, disable unused `.uproject` plugins, **Brotli-11** `.wasm.br` (`-65%` to `-72%` wire) | — (purely lossless) |
| **Meshes & Collision** | 10%–20% | Keep **`r.Nanite.ProjectEnabled=False`** when shipping non-Nanite web builds (avoids dual Nanite + fallback data) | Set `MinLOD=1` on distant props/background foliage while keeping hero assets at `LOD0` (`-25%` to `-45%`) |
| **Shaders** | 5%–15% | Cook **only the target WebGPU tier(s)** (`bTargetMobileDeferredTier=False` for desktop-only showcases), `bShareMaterialShaderCode=True` | Trim unused material quality permutations |
| **Audio** | 5%–12% | UE 5.9 default **RAD Audio (`RADA`)** (`-55%` vs Bink), `bStageOnlyNativeCultureWithoutICU=True` | Mono 32 kHz for ambient/3D SFX, 44.1 kHz for music/dialogue |
| **First-Paint Perceived Size** | Critical! | **`WasmSpatialChunks.py`** Morton Z-order World Partition splitting + **`-WasmRelayoutDir=`** boot container ordering + Service Worker caching (`sw.js`) | Stream distant cells on demand after player spawns |

---

## 2. Two Recommended Presets

Generate ready-to-use config files directly into your project (or print to stdout):

```bash
# Profile 1: 100% bit-exact visual quality (~35-50% smaller wire payload)
python Engine/Platforms/Wasm/Build/Tools/WasmStageAnalyzer.py --emit-preset lossless

# Profile 2: Balanced near-lossless (<1% perceptual diff at 1080p-1440p, ~55-75% smaller)
python Engine/Platforms/Wasm/Build/Tools/WasmStageAnalyzer.py --emit-preset balanced --out-dir <YourProjectDir>
```

### Recommended Shipping Build & Package Command

```bat
Engine\Build\BatchFiles\RunUAT.bat BuildCookRun ^
  -project=<MyGame>.uproject ^
  -platform=Wasm ^
  -clientconfig=Shipping ^
  -build -cook -stage -pak -iostore -package -archive ^
  -archivedirectory=<OutDir> ^
  -ubtargs="-WasmLTO=thin -WasmSizeOpt -WasmStripLinkDebugInfo" ^
  -compressed -unattended -utf8output
```

---

## 3. Analyze Any Staged Build

Point `WasmStageAnalyzer.py` at your staged `Wasm` output directory to inspect raw size, Brotli `.br` wire size, First-Paint boot payload, estimated transfer time at 20 Mbps / 100 Mbps, and prioritized savings:

```bash
python Engine/Platforms/Wasm/Build/Tools/WasmStageAnalyzer.py <StagedBuilds>/Wasm
python Engine/Platforms/Wasm/Build/Tools/WasmStageAnalyzer.py <StagedBuilds>/Wasm --json
```

Combine with [`WasmSpatialChunks.py`](../Build/Tools/WasmSpatialChunks.py) on large World Partition scenes so `pakchunk0` contains only the startup core and spawn neighborhood while distant zones stream lazily in `pakchunk1+`.

---

## 4. One-Click Instant-Play Preset & OPFS Differential Cache

In Unreal Editor (**Project Settings → Platforms → Wasm → WasmForge**), set **Instant-Play Packaging Preset** (`InstantPlayPreset`) to:
- **`InstantPlayBalanced`** or **`InstantPlayLossless`**: automatically activates `-WasmSizeOpt` and `ThinLTO` on `Test`/`Shipping` targets, enforces `BrotliQualityRelease=11`, Oodle container compression, native-only culture staging without ICU, post-package `WasmStageAnalyzer.py` reporting, and OPFS differential caching.

### OPFS Content-Addressed Differential Cache (`wasm-opfs-cache.js`)
- Enabled by default (`bEnableOpfsCache=True`, `<meta name="ue-opfs-cache" content="1">`; bypass with `?opfs=0`).
- Reconciles against `wasm-cache.json` `sha1` hashes under `wasmforge-opfs-v1/<scopeHash>/blobs/<sha1>.bin`.
- **Differential updates**: when you ship a new build, unchanged `.wasm`/`.json`/`.utoc` hashes remain warm on disk while only obsolete hashes are pruned.
- **Zero cold-boot RAM overhead**: cold visits stream normally, then idle-mirror core startup blobs to OPFS after `ue-ready` with quota headroom checks; subsequent visits stream directly from OPFS via `WebAssembly.compileStreaming`.
- Inspect live cache telemetry anytime at `window.ueOpfsStats` or reset via `window.ueOpfsCache.clear()`.

---

## 5. One-Click WebGPU PSO Prewarm Capture, WGSL Minification & Auto `wgsl-lint`

When **Include One-Click Prewarm Capture Launcher In Archive** (`bIncludePrewarmCaptureLauncher=True`) is enabled, archiving a package writes `Capture_Prewarm_<Game>.bat` / `capture-prewarm-<game>.sh` alongside `Play_<Game>.bat`:

```bash
# Preferred (zero-Python Rust toolchain, includes naga-verified WGSL minification by default):
wasmforge-cli prewarm capture --stage <Project>/Saved/StagedBuilds/Wasm --project-dir <Project>

# Python fallback:
python Engine/Platforms/Wasm/Build/Tools/web/WasmPrewarmCapture.py \
  --stage <Project>/Saved/StagedBuilds/Wasm \
  --project-dir <Project>
```

Explore your level for 10–20 seconds (or click the floating **Save & Pack Prewarm** button in the top-right corner). `wasmforge-cli prewarm` (or `WasmPrewarmCapture.py`) receives `POST /__wasmforge/prewarm-save`, strips comments & whitespace from every WGSL module and validates each output with `naga` (`--no-minify-wgsl` to opt out), installs the packed `WebGPUPrewarm-<ShaderFormat>.json` into the stage (`wasm-manifest.json` + `wasm-cache.json` + `.br`), and writes it back into `<Project>/Build/Wasm/PipelinePrewarm/` so every future packaging run includes it. During UAT `Package()`, WasmForge also runs `wasmforge-cli wgsl-lint` automatically across any staged prewarm packs to catch WebGPU / domestic GPU shader portability regressions at build time.

---

## 6. UAT Rust Parallel Brotli, OPFS Binary Delta Hot Updates (`WFDP`) & IoStore Boot Relayout

### Multi-Core Rust Brotli Directly Inside UAT `Package()`
When `wasmforge-cli` is built (`Engine/Platforms/Wasm/Programs/wasmforge-cli/target/release/`), `WasmPlatform.Automation.cs` (`WriteBrotliSiblings`) automatically invokes `wasmforge-cli compress --skip-containers --no-refresh-cache --min-savings 0.25 --force` across all CPU cores (with transparent fallback to C# `BrotliStream` when `wasmforge-cli` is not built). On the 550.76 MiB Lyra stage, parallel Rust Brotli cuts packaging compression time from ~45–60 s down to **`3.91 s`** (`5.64 s` total UAT `Package()` time).

### OPFS Binary Delta Hot Updates (`WFDP` v1)
When shipping incremental updates (e.g., code fixes or shader tweaks), returning players already have the previous `.wasm` and `.utoc` blobs warm in OPFS. Generate compact rolling-hash binary delta patches between releases:

```bash
wasmforge-cli diff --old Release_v1/Wasm --new Release_v2/Wasm --quality 11
```

This writes `patches/<base12>-<target12>.wfdelta` (plus `.br` sidecars) and `wasm-delta.json` into `Release_v2/Wasm`. On the next visit, `wasm-opfs-cache.js` fetches `wasm-delta.json` **before** pruning obsolete hashes, applies the `WFDP` patch directly against the warm OPFS `baseSha1` blob, verifies `SHA-1` via WebCrypto (`crypto.subtle.digest`), saves the reconstructed `targetSha1.bin`, and only then prunes obsolete blobs — turning a 40+ MiB `.wasm` re-download into a few hundred KiB patch. A standalone zero-dependency `wasm32` Rust decoder crate is also included at `Engine/Platforms/Wasm/Programs/wasmforge-delta-wasm/`.

### Automated UE 5.9 IoStore (`.utoc`/`.ucas`) Boot Hot-Zone Relayout
To eliminate mid-file HTTP Range seeks during cold startup, record a live boot byte-range trace and physically reorder hot compressed IoStore blocks to byte offset `0`:

```bash
# 1. Serve with NDJSON Range trace logging and boot once in Chrome:
wasmforge-cli serve --root Saved/StagedBuilds/Wasm --log-json boot-trace.ndjson

# 2. Relayout all .utoc/.ucas containers (preserves exact .ucas byte length):
wasmforge-cli relayout --stage Saved/StagedBuilds/Wasm --trace boot-trace.ndjson --out Saved/RelayoutWasm

# 3. Feed into UAT packaging via -WasmRelayoutDir=Saved/RelayoutWasm
```

---

## 7. Automatic Windows Proxy / IPv6 `[::1]` ZenServer Bypass

On Windows workstations running local HTTP proxies (e.g. Clash/v2ray where WinINET bypass lists omit IPv6 `[::1]`), stock UE 5.9 UAT fails to reach local ZenServer at `http://[::1]:8558`. WasmForge patches `ZenUtils.cs` (`IsLoopbackHost`) and `WasmPlatform.Automation.cs` so all loopback HTTP requests (`localhost`, `127.*`, `[::1]`, `::1`) automatically set `SocketsHttpHandler { UseProxy = false }` with zero manual `ue.projectstore` edits.
