---
name: unreal-trim-delivery
description: Make an Unreal 5.9 build's bytes cheaper to deliver - container compression level, codec and padding, web transport (Brotli siblings, cache lists, raw vs compressed containers), chunking so only what play needs downloads first (late chunks, optional top mips, pack layout), and store behaviour - with the boot-time gates each needs. Use once the obvious cuts are made, or when the goal is bytes before play. Triggers on phrases such as "faster first play", "bytes before play", "Brotli", "late chunks", "compression level", "patch size".
---

# Delivery: compression, transport, chunking

## 1. Container compression (desktop and web)

- **Level:** the distribution level for release packages (`PackageCompressionLevel_Distribution=9`, Kraken Optimal5 on one game:
  -1.07 MB with decode slightly faster; levels change how hard the encoder searches, the decoder is the same).
- **Codec:** Kraken is the default. Leviathan stored 6-10 MB less on one game but costs 34-44 % more decode time on every read
  (texture mips, Nanite pages): a user decision with a start-up gate. Mermaid decodes faster for more bytes. For the web, the
  encoder's settings matter more than the decoder's: on one game Kraken level 7 with a 1024-byte space-speed trade-off loaded
  55 % faster in wasm for 5.2 % more bytes.
- **Block size:** bigger compression blocks compress better and multiply the cost of small isolated reads (4.5x at 256 KiB for
  isolated Nanite page reads on one game). Measure the stream-in cost.
- **Padding:** IoStore patch alignment padding (`-iostorepatchpaddingalign`) exists to help patching; a store that dedupes at any
  byte offset (Epic's BuildPatchServices) gains nothing from it: `PackageAdditionalCompressionOptions=-iostorepatchpaddingalign=0`
  saved 1.8 MB of install and 0.8 MB of download on one game. Decide the patch layout before the second release.
- Do not turn container compression off for a store (raw containers add hundreds of MB of install) and do not upload a zip or 7z
  of the build (it defeats the store's chunking and delta patching): upload the loose staged folder.

## 2. Web transport

- Every file the page fetches gets a Brotli sibling (`.br`) at quality 11 with a 24-bit window, made once at stage time (about
  12 minutes per 280 MB wasm on one core; never per request). q5 with a 22-bit window was 14 MB larger on a 280 MB wasm; UAT's
  22-bit default cost 0.6 MB on a 52 MB wasm. Re-brotli after any restage, and check sibling timestamps.
- Debug files are not fetched: the symbol map (`.js.symbols`) out of the page's cache list (about 1 MB).
- Oodle data barely shrinks under Brotli (a 185 MB container went down 12 %). Two choices for cooked containers on the web:
  Oodle Kraken inside the containers (block reads, small at rest, fast wasm decode; within 4 % of raw + Brotli on the wire for one
  game's cooked buffers) or uncompressed containers with Brotli on the wire (better on export data: material exports compressed
  to 0.28 of stored raw + Brotli against 0.54 Oodle + Brotli on one sample, but a whole-file transfer and no block decode).
  Measure both on your stage before choosing (`scripts/trim_report.py stage <stage> --raw-brotli` Brotlis each container
  decoded). Measured on one empty-project web Shipping stage, the same cook staged twice (Zlib, then `-ForceUncompressed`):
  wire 57.9 to 48.5 MB (-9.4 MB, -16 %), install 137.5 to 189.9 MB, and a cold boot at 50 Mbit/s went from 10.72 to 9.94 s
  to interactive (6 runs each, Chrome on a cloud GPU host; no decode on the main path); measure at your players' bandwidth;
  the earlier estimate from decoded blocks was: Zlib container 34.4 MB on the wire, raw + Brotli 28.2 MB, at
  +40 MB in the browser cache); WGSL shader groups stay raw either way (shaders 8).
- The pak: a `.br` sibling even when it saves only a little (one loader served it raw otherwise).

## 3. Chunking: only what play needs, first (web)

The web player waits for everything the page fetches before play. Cut what is never needed; **defer** what is needed later.

1. **Define "before play":** the marker at which the player can act. If play starts in a full level, the whole level is boot
   content; starting somewhere less is visible (an aircraft over the map, a menu scene, a small start area) moves the rest into
   the late download. On one game the boot pack was 144 MB because play started on the ground in the full map; the plan moved
   ground-level content behind a 40-second intro.
2. **Boot set:** packages first read before the marker in rendered runs, plus a margin (5 s after the marker: the read logger
   shifts loads later), plus their hard closure. Everything else cooked goes to a late chunk (chunk 1).
3. **Assign chunks:** chunk generation on for the platform (`bGenerateChunks=True` in the platform's packaging section) and a
   chunk assignment: 5.9's Asset Manager chunk list files (`[/Script/Engine.AssetManagerSettings]
   +PackageChunkListFiles=(ChunkId=1,File="Build/LateChunk.txt")`, one package per line, path relative to the project:
   a listed package goes to that chunk only; `scripts/trim_usedset.py phases --late` writes the list), or primary asset
   labels, or a project Asset Manager
   `GetPackageChunkIds` override. Only cooked packages follow chunk assignment; staged non-package files stay in chunk 0 (move
   them with pak rules `OverridePaks`, with `bOverrideChunkManifest=true`).
4. **Optional top mips:** `OptionalMaxLODSize` below `MaxLODSize` puts the top mips in optional containers; textures sharpen a
   few seconds after play. Only with a loader that defers optional containers.
5. **The loader must defer them** (the web platform's service worker: later chunks and optional containers out of the start-up
   fetch, their early reads answered by ranges) and **nothing deferred may be read before play**: one early read made boot wait
   for a whole late pack (+2.1 s on one game). Watch the mount: a late container's mount reads its shader-library header (at
   offset 0) and its container header (at the end); exact ranges cost 0.46 MB instead of 3 MB of 1 MiB windows on one game.
6. **Pack layout:** IoStore writes a container as [shader library][shaders][all exports][all bulk data][container header]: an
   order file sorts packages but cannot move texture mips or audio data ahead of exports. A relayout that places each block
   where the download reaches it in time (deadline-first, from measured need times) removed the slow-boot mode on one game:
   worst cold boot 33.3 to 28.7 s, 12 MB less fetched before play (script planned).
7. **Gate:** cold runs at a throttled network (50 Mbit/s, 40 ms), 8 per arm, interleaved: bytes before play, network reads
   before play, time to interactive median **and** worst and spread; the same cook and Brotli settings in both arms.

## 4. Stores (desktop)

- Measure the store's own transport (the Epic store's BuildPatchServices: 1 MiB chunks, zlib only where it saves 10 %; Steam's
  depots chunk and compress differently): a byte saved inside an Oodle container is a byte saved in the download; the exe and
  DLLs download at their zlib size.
- A patch downloads the new chunks: stable compression settings across versions keep patches small; measure a one-asset change.
- Install size: Windows file compression of the installed folder after the game exits (a 5.9 lossless packaging switch, when present;
  +0.18 s cold start on one game) is an install-only lever.
- Ship the release build, never Development (2x the exe, extra layers), and keep each release's PDB privately.
