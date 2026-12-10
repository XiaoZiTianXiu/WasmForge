# Wasm support matrix

What the page checks before it downloads anything (`wasm-compat.js`): WebGPU, a cross-origin isolated page
(`SharedArrayBuffer`), 64-bit WebAssembly memory (Memory64), the texture formats the cook needs
(`texture-compression-bc` by default), and the CPU and memory minimums of the project's settings. A player whose browser
fails gets a message, not a broken page.

| Browser | Status | Notes |
|---|---|---|
| Chrome (Windows, desktop) | supported; the reference | both preview tiers (forward and deferred) |
| Edge (Windows) | supported | Chromium; same as Chrome |
| Chrome (Linux) | works with Vulkan WebGPU | stock Chrome on Linux gives no WebGPU adapter unless started with `--enable-features=Vulkan --use-angle=vulkan` (Linux cloud test hosts run it that way, NVIDIA L4/L40S) |
| Chrome (macOS) | supported and tested | |
| Firefox (Windows, 141 and later) | runs, slower start | WebGPU on Windows only; the forward tier; shaders compile one at a time, so the first start takes longer; the page advises Chrome |
| Safari (macOS) | supported and tested | under investigation: Safari 26.6 does not load a large project's Test build (the JavaScript engine's memory passes about 5 GB and the tab is closed) |
| Safari (iOS) | a phone browser | see Phones and tablets; use a Shipping build (a Development build's code alone holds about 913 MiB and the tab is closed; the installed engine builds no Test, a source build's Test works too for testing on your own devices; release only Shipping); under investigation: the 3D scene draws black with no WebGPU errors |
| Phones and tablets | `warn` by default | the forward tier; the setting `MobileDevices` (`ue-mobile`) can `block` before the download or `allow` |

| GPU class | Tier the page picks |
|---|---|
| Desktop-class GPUs that pass the GPU check (both tiers are cooked by default) | mobile deferred (`SP_WEBGPU_ES3_1_DEFERRED`) |
| Phones, low-end GPUs, and any GPU on a stage cooked without the deferred tier | mobile forward (`SP_WEBGPU_ES3_1`) |

`?tier=forward|deferred` (`mobile` is an alias of `forward`) overrides the pick for a test; the deferred tier still needs
a stage cooked for it and a device that can run it. Thresholds come from the GPU check's milliseconds per draw and are
placeholders until more hardware is measured.

The desktop tier (`SP_WEBGPU_SM5`, with Lumen) is experimental and not part of this preview: the page never picks it, and
`?tier=desktop` runs it only on a stage cooked with `bTargetDesktopTier=True` and a GPU with subgroups, clip distances,
texture-formats-tier2 and dual-source-blending. In a Linux browser it does not run: Chrome on Linux (NVIDIA L4, Vulkan) spent about 1.3 ms of
its GPU process on each indirect compute dispatch, which halved the tier's frame rate, so Linux gets a mobile tier. Only a
test that passes `-WebGPUSM5` in a Development `?args=` runs it there.

| Rendering feature | Web (every tier) |
|---|---|
| Nanite | not supported (`bSupportsNanite=false`); meshes render their fallback |
| Virtual shadow maps | not supported: they need Nanite, so shadows render with cascaded shadow maps whatever `r.Shadow.Virtual.Enable` says |
| Hardware ray tracing | not supported |
| Wireframe fill (`FM_Wireframe`) | not supported: WebGPU has no polygon fill mode, so its triangles are filled instead; a triangle with no area draws nothing, so debug lines with a depth bias and no thickness, which are batched as zero-area wireframe triangles (the skeleton's bones are drawn this way), do not show; lines with no depth bias and no thickness are drawn as a line list, and lines with a thickness (with or without a depth bias) as solid triangles, and both show. The RHI logs one line the first time a draw asks for a wireframe fill on triangles. Point fill (`FM_Point`) renders solid, as on D3D12 and Metal |

Known issue on phones (the ASTC texture set, `-cookflavor=ASTC`): colour and packed mask textures use 8x8 ASTC blocks where
they fit (2 bits a texel): softer detail, slight bleed at mask edges and rougher alpha-tested edges. Point-sampled art, such
as Pixels2D sprites, does too, and shows block edges texel for texel. Alpha textures (`TC_Alpha`), textures in the UI
texture group (`TEXTUREGROUP_UI`; HDR and UserInterface2D textures excepted), normal maps and BC7 textures use 4x4 blocks
where they fit. A texture's own ASTC Compression Quality is kept only where its block size (8x8 or 4x4) fits; otherwise the
texture is uncompressed. UserInterface2D and grayscale textures stay uncompressed, and a DXT5n normal map
(`Compat.UseDXT5NormalMaps`) uses 6x6 blocks where its size is whole 6x6 blocks, else is uncompressed. A long, streamed,
mipped texture whose first resident mip is narrower than 4 texels is uncompressed.

When these texture rules change in an engine update, the first incremental cook (`-iterativecooking`, `-iterate` or
`-cookincremental`) of an ASTC stage made by the earlier build cooks the whole stage again; a `-diffonly` cook keeps the
stage's recorded rules. Two kinds of cook do not notice the change: legacy iterative cooks (zen store off, or
`LegacyIterative=true` in the editor's `[CookSettings]`) and cook-on-the-fly cooks. A stage cooked that way can keep
textures that the web GPU API rejects on ASTC-only browsers (a WebGPU texture validation error, and the texture is missing):
cook it once with `-forcerecook` (BuildCookRun `-AdditionalCookerOptions=-forcerecook`), or delete its
`Saved/Cooked/Wasm_ASTC` folder. Leaving out `-iterate` is not enough where the project sets
`CookIncrementalDefaultIncremental=true`.

The web needs an engine that has the web libraries: the installed (Launcher) build from this preview on (it ships the
Wasm prebuilt libraries and headers), or a source build. A content-only (Blueprint-only) project runs the engine's
UnrealGame; no C++ class is needed. Every project needs emscripten installed, content-only projects included. An agent does the work through the shipped skills.
