# Wasm platform: third-party components

What the Wasm (web) platform adds to UE 5.9 that is not Epic code, under which licence, where it lives and what ships to
players. The kit's per-file list with sha1s is `Engine/Platforms/Wasm/KIT.md`; this file is the licence view of it plus the
pieces that are not kit files (code that emscripten links into every web build).

**Status: records for Epic's third-party review.** The `.tps` files of this platform leave `RedistributeTo` empty until that
review has run; the engine components below are covered by their existing engine records.

## Components

| Component | Version / source | Where in the tree | Licence | Ships in | TPS record |
|---|---|---|---|---|---|
| Dawn (`webgpu_dawn.dll`, `webgpu_dawn.lib`) | dawn.googlesource.com chromium/8059 (`42d0e90fe355`) | `Source/ThirdParty/WebGPU/lib/Win64/` | BSD-3-Clause ("The Dawn & Tint Authors") | Win64 editor and tools (native Dawn RHI); not in web builds | `Source/ThirdParty/WebGPU/WebGPU.tps` |
| Tint library (`ue_tint`: `libue_tint.a`, `ue_tint.lib`) | Dawn chromium/8059 with the Epic patches `Build/ThirdPartySource/dawn-tint-*.patch`; bundles SPIRV-Tools (with `dawn-spirv-tools-0001-*.patch`) and abseil-cpp, SPIRV-Headers at build time | `Source/ThirdParty/Tint/chromium-8059/lib/` (Win64, Mac, Linux) | BSD-3-Clause (Dawn & Tint); Apache-2.0 (SPIRV-Tools, abseil-cpp); MIT-style Khronos (SPIRV-Headers) | Linked into ShaderFormatWGSL (editor and ShaderCompileWorker); not in web builds | `Source/ThirdParty/Tint/Tint-chromium-8059.tps` |
| webgpu.h headers | Dawn chromium/8059 (webgpu-native headers) | `Source/ThirdParty/WebGPU/include/Win64/` | BSD-3-Clause | compile time only | `Source/ThirdParty/WebGPU/WebGPU.tps` |
| emdawnwebgpu (Emscripten port package: `webgpu.cpp`, `library_webgpu*.js`, `webgpu-externs.js`, headers, `emdawnwebgpu.port.py`) and its kit archive `wasm64/libemdawnwebgpu.a` | Dawn chromium/8059 emdawnwebgpu package; `emdawnwebgpu.port.py` and `webgpu/src/library_webgpu.js` carry marked UE 5.9 changes, listed (one row each, with their upstream status) in `Build/ThirdParty/emdawnwebgpu/UE-PATCHES.md` | `Build/ThirdParty/emdawnwebgpu/` | BSD-3-Clause (`webgpu_cpp/LICENSE`); `webgpu/src/` is a fork of Emscripten's WebGPU bindings, MIT / University of Illinois NCSA dual (`webgpu/src/LICENSE`) | **every web build** (compiled and linked into the wasm and JS) | `Build/ThirdParty/emdawnwebgpu.tps` |
| Emscripten runtime and system libraries (JS runtime, musl libc, libc++/libc++abi, compiler-rt, dlmalloc/mimalloc, wasmfs) | emscripten 6.0.10 (`d6c521a7f054`), from the emsdk named in `Config/Wasm_SDK.json` | not in the tree (the emsdk) | emscripten MIT / UIUC; musl MIT; LLVM libc++/compiler-rt Apache-2.0 with LLVM exception | **every web build** | `Build/Emscripten.tps` |
| WasmFS fetch backend (`Build/Link/wasmfs_fetch.js`) | emscripten 6.0.10 `src/lib/libwasmfs_fetch.js`, modified by Epic (the changes are listed in the file's header) | `Build/Link/` | MIT (Emscripten Authors; notice kept in the file) | **every web build** that uses the fetch backend | `Build/Emscripten.tps` |
| zlib 1.3 (`wasm64/libz.a`); the emscripten 6.0.10 `zlib` port only where `Build/BuildThirdParty.py` compiles FreeType2 and libPNG against it | the engine's `Engine/Source/ThirdParty/zlib` sources, prebuilt for the web | `Build/ThirdParty/zlib/` (linked by `Source/ThirdParty/zlib/zlib_Wasm.Build.cs`) | zlib licence | web builds that use zlib | already covered: `Engine/Source/ThirdParty/zlib/zlib.tps`; the port: `Build/Emscripten.tps` (ports row) |
| libOpus 1.1 (`wasm64/liblibOpus.a`) | the engine's `Engine/Source/ThirdParty/libOpus/opus-1.1` sources, rebuilt for the web by `Build/BuildThirdParty.py libOpus` (the float source list of the engine's Opus CMake build); no source changes | `Build/ThirdParty/libOpus/`, `Source/ThirdParty/libOpus/libOpus_Wasm.Build.cs` | BSD-3-Clause (Opus) | web builds that link Voice | already covered: `Engine/Source/ThirdParty/libOpus/LibOpus.tps` |
| FreeType 2.14.1, libPNG 1.6.44, BLAKE3 1.3.1 | engine sources, rebuilt for the web by `Build/BuildThirdParty.py` | `Build/ThirdParty/{FreeType2,libPNG,BLAKE3}/` | as the engine's own records | web builds | already covered: `Engine/Source/ThirdParty/FreeType2/Freetype2.tps`, `libPNG/LibPNG_v1.6.44.tps`, `BLAKE3/Blake3.tps` |
| ICU 78.1 (`wasm64/libicu.a`) | the engine's `Engine/Source/ThirdParty/ICU/icu4c-78_1` sources, rebuilt for the web by `Build/BuildThirdParty.py ICU` (the stub data, common and i18n source lists and defines of its BuildForUE CMake build, -Os); no source changes | `Build/ThirdParty/ICU/`, `Source/ThirdParty/ICU/ICU_Wasm.Build.cs` | Unicode License v3 (ICU) | web builds of targets built with `-WasmICU` (`WasmTargetRules.bICU`); not in default web builds | already covered: `Engine/Source/ThirdParty/ICU/ICU_v78.1.tps` |
| Bink Audio decoder | engine sources (RAD Game Tools, part of Epic), rebuilt for the web | `Build/ThirdParty/BinkAudio/` | Epic proprietary (Unreal Engine EULA) | web builds | engine records |
| RAD Audio decoder and RADA container (`libradaudio_decoder_wasm64.a`) | **Epic first-party** (Epic Games Tools): the engine's RAD Audio SDK source (`Engine/Source/Runtime/RadAudioCodec/SDK/Src`), rebuilt for the web by `Build/BuildThirdParty.py RadAudio` on the SDK's scalar paths, with the SDK file `radaudio_interleave_scalar.c` (Epic Games Tools header) for the interleave routine the SDK source lacks | `Engine/Source/Runtime/RadAudioCodec/SDK/Lib/` (beside the other platforms' RAD Audio libraries), linked by `Source/Runtime/RadAudioCodec/Module/RadAudioDecoder_Wasm.Build.cs` | Epic proprietary (Unreal Engine EULA) | web builds that play waves set to RAD compression | engine records (Epic first-party; no third-party TPS) |
| Oodle Data 2.9.16 for the web (`wasm64/libOodleData.a`) | the engine's Oodle source (`Engine/Source/Runtime/OodleDataCompression/Sdks/2.9.16/src`), rebuilt for the web by `Build/BuildThirdParty.py OodleData`, with Epic's SIMD128 decoder overlay `Build/ThirdPartySource/OodleData/2.9.16` (`wasm.diff` lists the changes) and `kde_profile_stub.cpp` | `Build/ThirdParty/OodleData/`, `Build/ThirdPartySource/OodleData/` | Epic proprietary (Oodle is RAD Game Tools, part of Epic; Unreal Engine EULA); the overlay is Epic's modification of that source | web builds that decode Oodle-compressed paks and IoStore containers | engine records (Oodle ships with the engine; no third-party TPS) |
| Oodle stub and Oodle Network stub | Epic code (`Build/ThirdPartySource/OodleStub`, `Build/ThirdPartySource/OodleNetStub`) | `Build/ThirdParty/OodleStub/`, `Build/ThirdParty/OodleNetStub/` | Epic proprietary (Unreal Engine EULA) | web builds | none needed (Epic code) |

## Provenance rules (what may come into this platform)

- Ports of Epic engine code into `Engine/Platforms/Wasm` record their source changelist and method.
- **Game code is never copied**: nothing from a game project's sources, its runtime plugins or its link-stub groups.
- **`Engine/Platforms/Wasm`** and anything under `Engine/Restricted` are never copied into the Wasm platform.
- **Earlier Wasm forks** were read only through their public docs (Unreal Engine EULA); no code was copied from them.
- New third-party code needs a row here and a `.tps` beside it before it is committed; the check below fails otherwise.

## Licences

All third-party licences above are permissive (BSD-3-Clause, MIT, UIUC, Apache-2.0 with LLVM exception, zlib, FTL, Unicode); none is
copyleft for the pieces that ship (FreeType is used under the FTL, as the engine does). Epic components (Oodle, Bink Audio,
RAD Audio) are under the Unreal Engine EULA like the rest of the engine. A web build that ships to players must carry the
notices of the components marked **every web build**, plus those of the optional ones it links.

## Check

The licence check lists every file in `kit-manifest.sha1` and fails when one has no licence row in KIT.md or its folder has
no TPS record listed here.
