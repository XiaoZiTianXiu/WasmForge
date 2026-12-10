# Wasm web kit

The binaries the Wasm platform needs that are not built by UBT, checked in so every workspace, build machine and user gets the same bytes. `kit-manifest.sha1` beside this file is the machine-readable list, checked by `Build/CheckKit.py` (see Checks). One line-ending rule for both files: a binary file's sha1 and Bytes are of its raw bytes (manifest rows with `*`, sha1sum's binary mode); a text file's are of its content with LF line endings, the depot's form (rows with two spaces, sha1sum's text mode), so a Windows workspace's CRLF copy gives the same sha1 and size once CRLF is read as LF.

## Provenance

- First committed 2026-10-31 from the Wasm platform's kit, whose files had no local changes; every file was checked against that kit's manifest: 27 of 27 sha1s match.
- Dawn: chromium/8059 (`42d0e90fe355`). UE 5.9 (UE-412145): the kit has no Tint executable; ShaderFormatWGSL runs only the in-process translator (ue_tint, below). The executables earlier kits tracked (Win64 `tint.exe` and `tint-sm5.exe`, Mac and Linux `tint` and `tint-sm5`) were removed.
- wasm archives: built by `Build/BuildThirdParty.py` with emscripten 6.0.10 from engine sources; `obj/` intermediates are not tracked. Rebuild: `python Engine/Platforms/Wasm/Build/BuildThirdParty.py` (the emsdk path is a parameter).
- Not taken: an older Tint build, `__pycache__/`, `obj/`.
- Dawn rebuild recipe: `Build/BuildDawn.ps1` (stages Patch, Configure, PatchDeps, Build, ConfigureWasm, BuildWasm, Stage; MSVC
  14.50.35739 from AutoSDK, every path a parameter) with the Tint patches `Build/ThirdPartySource/dawn-tint-000{1,2,3}-*.patch`
  (1-2 are rev b, 3 adds `--allow-non-uniform-subgroups`), `dawn-tint-0004`-`0016`, which make the translator cheaper
  without changing its output: a cached premerge search order, three upstream Dawn changes (hasher, operator lookup cache,
  lexer), overload-resolution caching, a single SPIR-V parse, skipping no-op SPIRV-Tools passes and empty uniformity
  graphs, fewer allocations in the IR validator and intrinsic table, float formatting without iostreams and skipping IR
  transforms that have nothing to change, and `dawn-tint-0017`-`0018`, which make the WGSL output smaller: a struct's
  leading padding is one `@size(N)` member, and `--short-internal-names` (off by default; ShaderFormatWGSL passes it when
  the Tint lists it) gives parameters, locals and private helpers the shortest free names. `dawn-spirv-tools-0001` (DefUseManager builds its
  user entries on first use) is applied inside `third_party/spirv-tools/src` after the dependencies are fetched; Dawn's
  configure with `DAWN_FETCH_DEPENDENCIES=ON` checks dependencies out to their DEPS revision, which reverts it, so
  BuildDawn.ps1 applies it in its PatchDeps stage after Configure, the Mac and Linux recipes configure without fetching, and
  every build stops if the patch is missing. The Patch stage applies every `dawn-tint-*.patch`. Tint recurses per nesting
  level, and deeply nested shaders overflowed a 1 MB stack: ShaderFormatWGSL calls the library on a thread with at least
  8 MB. Dawn's sources, its fetched dependencies, CMake and Ninja are
  downloads the recipe fetches.
- Mac recipe: `Source/ThirdParty/Tint/chromium-8059/BuildForUE/Mac/BuildForMac.sh` builds the Mac ue_tint (below; Dawn
  chromium/8059, Tint targets only, every `dawn-tint` patch and the SPIRV-Tools patch) through UAT's BuildCMakeLib, with
  clang and `-ffile-prefix-map` in place of `/d1trimfile`, so the binaries hold no machine paths. `BuildForUE/Mac/TintBuild.cmake`
  (a CMake project include) adds the prefix map and points the build's tint command (the gate harness's reference and
  `BuildForMac.sh library-train`'s instrumented build) at `Saved/ue_tint`: the engine's Mac toolchain file sets the compile
  flags with FORCE, and Dawn puts executables in its build tree, which BuildCMakeLib deletes. It also links with `-Wl,-S`: the toolchain
  compiles with -g, and ld64's debug map would name the build tree's objects by absolute path. Set
  `DEVELOPER_DIR` to the Xcode that builds the engine's Mac libraries; its SDK is passed as the sysroot. Dawn's static
  libraries go to `Intermediate/lib` (deleted with the build tree), not `lib/`, which holds the kit's ue_tint libraries.
- Linux: the Linux ue_tint is cross-built by `Build/BuildDawn.ps1` (below); there is no Linux build script.
- UE 5.9 kit rebuild: no machine paths in what the kit puts into a wasm.
  `BuildThirdParty.py` gives every library prefix maps (engine folder to `Engine`, emsdk to `/emsdk`); BLAKE3 is rebuilt with
  NDEBUG (the old archives held an absolute build-machine path to `blake3.c`). `BuildThirdParty.py emdawnwebgpu`
  builds the port's `webgpu.cpp` as a kit archive (-O2, NDEBUG, shared memory, prefix maps) and `emdawnwebgpu.port.py` (a UE
  change to Dawn's file, marked `UE 5.9`) links it when it exists for the link's arch; before, every link used the
  emsdk cache's `libemdawnwebgpu-<hash>-O0/O2`, built on another machine (an absolute path to `webgpu.cpp`; the -O0 copy
  with asserts in Development). `BuildDawn.ps1` adds `/d1trimfile` (MSVC) and `-ffile-prefix-map` (wasm).
  Every other tracked archive was checked: no machine paths.
- In-process shader translator (UE 5.9, Win64): `Source/ThirdParty/Tint/chromium-8059/lib/Win64/x64/Release/ue_tint.lib`
  and its C API header `Source/ThirdParty/Tint/chromium-8059/include/ue_tint.h`. ShaderFormatWGSL links the library on
  Win64 and translates in its own process; Mac and Linux link their own
  libraries (below). Built by `Build/BuildDawn.ps1 -UeLibrary -Prelink` (the recipe is at the head of
  the script) from Dawn chromium/8059 with `dawn-tint-0001`-`0032` and `dawn-spirv-tools-0001`: `0019` indexes the SPIR-V
  reader's blocks by id (faster, same output); `0020` links mimalloc into the tint command only when
  `TINT_MIMALLOC_DIR` is set at configure time, which BuildDawn.ps1 never does, so it changes nothing in this kit;
  `0021` makes `--short-internal-names` cheaper; `0026`-`0030` cut allocations in the WGSL lexer, the text writer, the SPIR-V
  reader and the IR evaluator; `0031` builds the gate harness on Linux; `0032` adds `UETINT_FLAG_SKIP_REDUNDANT_IR_VALIDATION`
  (C API version 3), which ShaderFormatWGSL passes when it translates: the WGSL writer does not validate again the IR the SPIR-V
  reader has already validated (all of these leave the output unchanged);
  `0022` adds the C API (`ue_tint.h`) and its gate harness; `0023` builds it as one static library; `0024` and `0025` are its Mac and Linux forms (they change only those branches of its CMake, so the Win64 library is the same code). The compiler is
  clang-cl (AutoSDK LLVM 20.1.8) with the MSVC 14.44 headers and libraries (the oldest MSVC UE 5.9 accepts: the library
  then links with 14.44 and 14.50), /MD, full LTO and the profile `Build/ThirdPartySource/tint-pgo/Win64/tint.profdata`
  (with `tint.profdata.root`, the checkout path it was trained in, `T:\dawn-8059`), trained on an instrumented tint.exe built from the kit's sources (not shipped) over
  the request lists of a full shader compile (1 translation unit out of date; the build fails above 4). `-Prelink` merges ue_tint.cc and every
  Tint, SPIRV-Tools and abseil object it needs into one object (`lld-link /lldemit:llvm` exporting only `UETint_*`, then
  clang-cl), so only the six `UETint_*` functions are external: nothing collides with, or is exported from, the module it
  is linked into (on Win64; the Mac and Linux modules export the six `UETint_*` C functions as default-visibility
  symbols, which their unique prefix keeps from colliding with anything: known and harmless). Gate: library vs executable over 12,850 modules (translate with and without IR validation asserts,
  validate, validate-only, translate with the skip flag), 0 mismatches; two clean builds give the same bytes; no machine paths.
  In process over the corpus at 16 threads (translate and validate per module): -9.2% wall and -13.4% CPU against the previous kit.
  `UETINT_KIT_VERSION` in `ue_tint.h` names the patch sets: any change to the patch set or the build flags edits it, so
  ShaderFormatWGSL recompiles against the new library.
- In-process shader translator (UE 5.9, Win64 arm64): `Source/ThirdParty/Tint/chromium-8059/lib/Win64/arm64/Release/ue_tint.lib`
  with the same `ue_tint.h`; ShaderFormatWGSL links it in Win64 arm64 builds (`lib/Win64/<architecture>/Release`). The
  x64 library's sources and recipe (`-Compiler clang-cl -UeLibrary -Prelink`), cross-compiled on Win64 x64: clang-cl
  (AutoSDK LLVM 20.1.8) with `--target=aarch64-pc-windows-msvc` (CMAKE_SYSTEM_PROCESSOR ARM64), the MSVC 14.44 headers
  with the MSVC 14.52 arm64 runtime libraries and Windows SDK 10.0.26100.0, /MD, full LTO, prelinked to the six `UETint_*`
  functions. No profile: the kit profile was trained on x64. Its external symbols are the x64 library's; a DLL referencing
  every `UETint_*` function links for arm64 against the MSVC 14.50 runtime libraries.
- In-process shader translator (UE 5.9, Mac, universal: arm64 and x86_64): `Source/ThirdParty/Tint/chromium-8059/lib/Mac/arm64/Release/libue_tint.a`
  with the same `ue_tint.h`. ShaderFormatWGSL links it on Mac (`WITH_UE_TINT=1`; no `UETINT_STATIC`: the header's
  non-Windows declarations link against the archive as they are). Built by `BuildForMac.sh library` (BuildCMakeLib,
  Xcode 26.1.1's Apple clang 17, macOS SDK 26.1, deployment target 14.0) from the same sources as ue_tint.lib (Dawn
  chromium/8059 with every `dawn-tint` patch, `0001`-`0032`, and `dawn-spirv-tools-0001`; the same
  Dawn tree). `0024` compiles with ThinLTO and the profile `Build/ThirdPartySource/tint-pgo/Mac/tint.profdata`, and
  the partial link (`ld -r`) of `0023` runs the LTO code generator, so the archive is one native object in which only
  the six `_UETint_*` functions are global; hidden visibility, `libtool -D`. The Mac profile has no `.root` file: Apple
  clang names a local function after its source file's base name, not its path, so the profile fits a checkout
  anywhere (two clean builds from two checkout paths give the same bytes). It was trained with this kit's instrumented Mac
  tint over the request lists of a full shader compile; against the library's sources 3 translation units warn that it is
  out of date (3 functions; the build fails above 8). `SOURCE_DATE_EPOCH` is the
  commit time of chromium/8059. Gate: library vs the same build's tint over 12,850 modules (translate with and without
  IR validation asserts, validate, validate-only), 0 mismatches; no machine paths. The archive is universal: BuildForMac.sh library builds the
  arm64 and x86_64 archives the same way with the same profile (x86_64: 4 translation units out of date, 7 functions) and
  combines them with lipo, so Mac x86_64 and universal targets link it too (arm64 archive sha1 8f2814e6, x86_64 archive
  sha1 1e712a02). In process over the corpus on arm64 (translate and validate per module): -13.5% wall at 1 thread and
  -12.8% at 8 threads against the previous kit. Gate of the x86_64 library vs the x86_64 tint under Rosetta: 0
  mismatches, results identical to arm64's.
- In-process shader translator (UE 5.9, Linux x86_64): `Source/ThirdParty/Tint/chromium-8059/lib/Linux/x86_64/Release/libue_tint.a`
  (15,053,574 bytes, `b8f0afb3601c224d82f471e6eb620c0e1e82eb87`), with the same `ue_tint.h`; ShaderFormatWGSL links it on
  Linux (`WITH_UE_TINT=1`). Cross-built on Win64 by `Build/BuildDawn.ps1 -Stage ConfigureLinux`, `-Stage BuildLinux` and
  `-Stage StageLinux` (after `-Stage Patch`: the same patch set and Dawn tree as Win64 and Mac) with UE 5.9's Linux toolchain
  from AutoSDK (`v26_clang-20.1.8-rockylinux8`, `-LinuxRoot` or `LINUX_MULTIARCH_ROOT`; the toolchain file is generated at
  build time) and UE's Linux module flags (the toolchain's libc++, `-fPIC`, hidden visibility). Full LTO and the same prelink
  as Win64 (`0025`: `ld.lld` with only `UETint_*` exported, one object); no profile (one would have to be trained on Linux).
  Two clean builds give the same bytes, and the recipe reproduces the tracked archive exactly. Gate on a Linux x86_64 host
  (glibc 2.39): this archive vs the same tree's native tint over 12,850 modules (translate with and without IR validation
  asserts and with the skip flag, validate, validate-only), 0 mismatches; crossgate 25,680 same, 10 failing in both, 0
  mismatches.

## Files (40: the 27 of the first kit commit, 18,981,350 bytes, less its tint.exe, plus the two Oodle Network stub archives, the two Oodle Data archives, the two libOpus archives, the ICU archive, the two emdawnwebgpu archives, and the Win64 (x64 and arm64), Mac and Linux in-process shader translator libraries and their header; BLAKE3 and the emdawnwebgpu port file changed in the UE 5.9 kit rebuild; the Tint executables were removed in UE 5.9)

| Path (under `Engine/Platforms/Wasm`) | Bytes | sha1 | What | Licence |
|---|---|---|---|---|
| `Source/ThirdParty/WebGPU/lib/Win64/webgpu_dawn.dll` | 9,519,616 | `924f27cecf6b4352f56115b1b342034528984492` | Dawn chromium/8059 (42d0e90fe355), webgpu_dawn shared library (native Dawn for the editor and Win64 tools) | BSD-3-Clause (Dawn) |
| `Source/ThirdParty/WebGPU/lib/Win64/webgpu_dawn.lib` | 118,034 | `0033300d26df83fd9f93389c6fc3ae82efd036d2` | import library of webgpu_dawn.dll | BSD-3-Clause (Dawn) |
| `Source/ThirdParty/Tint/chromium-8059/lib/Win64/x64/Release/ue_tint.lib` | 28,959,960 | `776a0ab3e09f938cabfddaff2a40d594acbd4280` | ue_tint, the in-process shader translator for Win64 (Dawn chromium/8059 + Tint patches 1-32 + the SPIRV-Tools patch, BuildDawn.ps1 -UeLibrary -Prelink: clang-cl, MSVC 14.44, /MD, full LTO with the kit profile): one prelinked object, only the UETint_* C API external; ShaderFormatWGSL links it | BSD-3-Clause (Dawn/Tint); Apache-2.0 (SPIRV-Tools, abseil) |
| `Source/ThirdParty/Tint/chromium-8059/lib/Win64/arm64/Release/ue_tint.lib` | 20,295,038 | `6f9dcf1c37bbcd72c603ada6276cb607626ae8d8` | ue_tint, the in-process shader translator for Win64 arm64 (Dawn chromium/8059 + Tint patches 1-32 + the SPIRV-Tools patch, the BuildDawn.ps1 -UeLibrary -Prelink recipe cross-compiled to aarch64: clang-cl 20.1.8, MSVC 14.44 headers, /MD, full LTO, no profile): one prelinked object, only the UETint_* C API external; ShaderFormatWGSL links it in arm64 builds | BSD-3-Clause (Dawn/Tint); Apache-2.0 (SPIRV-Tools, abseil) |
| `Source/ThirdParty/Tint/chromium-8059/lib/Mac/arm64/Release/libue_tint.a` | 25,993,856 | `928156e391ffbdb7f209ee920bf5980368e56237` | ue_tint, the in-process shader translator for Mac, universal (arm64 and x86_64) (Dawn chromium/8059 + Tint patches 1-32 + the SPIRV-Tools patch, BuildForMac.sh library: Apple clang 17, ThinLTO with the kit profile, code generation in the partial link): one object, only the UETint_* C API global; ShaderFormatWGSL links it | BSD-3-Clause (Dawn/Tint); Apache-2.0 (SPIRV-Tools, abseil) |
| `Source/ThirdParty/Tint/chromium-8059/lib/Linux/x86_64/Release/libue_tint.a` | 15,053,574 | `b8f0afb3601c224d82f471e6eb620c0e1e82eb87` | ue_tint, the in-process shader translator for Linux x86_64 (Dawn chromium/8059 + Tint patches 1-32 + the SPIRV-Tools patch, BuildDawn.ps1 -Stage ConfigureLinux/BuildLinux: AutoSDK v26 clang 20.1.8, full LTO, no profile): one object, only the UETint_* C API global; ShaderFormatWGSL links it | BSD-3-Clause (Dawn/Tint); Apache-2.0 (SPIRV-Tools, abseil) |
| `Source/ThirdParty/Tint/chromium-8059/include/ue_tint.h` | 7,878 | `5eece83e4b74cf70fe456b7d82f4d4f36973a961` | the C API of ue_tint.lib and the libue_tint.a archives (dawn-tint-0022-0025, 0032) | BSD-3-Clause (Dawn/Tint) |
| `Build/ThirdParty/BLAKE3/wasm64/libBLAKE3.a` | 17,290 | `863a09c1f3aec85df234276bf0eae3f129b9ab05` | BLAKE3 1.3.1 (engine source), BuildThirdParty.py, emscripten 6.0.10 (frozen cache), NDEBUG and prefix maps (no machine paths), wasm64 | CC0-1.0 / Apache-2.0 (engine TPS) |
| `Build/ThirdParty/emdawnwebgpu/wasm64/libemdawnwebgpu.a` | 80,640 | `7912bca84cbd644fd0446b6503b5e1d011cbbfc0` | emdawnwebgpu's webgpu.cpp (Dawn chromium/8059 package) as a kit archive: `BuildThirdParty.py emdawnwebgpu`, the port's -O2 with NDEBUG, shared memory, prefix maps (no machine paths), emscripten 6.0.10 (frozen cache), wasm64; `emdawnwebgpu.port.py` links it instead of compiling the port into the emsdk cache | BSD-3-Clause (Dawn) |
| `Build/ThirdParty/BinkAudio/wasm64/libBinkAudio.a` | 50,926 | `48fbd1cc06e3f9736865602a07de68d93fe4c501` | Bink Audio decoder (engine source), wasm64 | Epic/RAD (engine) |
| `Build/ThirdParty/FreeType2/wasm64/libFreeType2.a` | 900,736 | `065d7aefd5f982d47b553f3a46cc1af50a30f273` | FreeType 2.14.1 (engine source), wasm64 | FTL / GPLv2 choice (engine TPS) |
| `Build/ThirdParty/OodleStub/wasm64/libOodleStub.a` | 5,558 | `f7eca9616bdbe3804e3b4bf9a5ca5f9cb5201a1f` | Oodle stub (Build/ThirdPartySource/OodleStub), wasm64 | Epic (engine) |
| `Build/ThirdParty/OodleData/wasm64/libOodleData.a` | 836,486 | `73de00ff1f7b8c8e07595803b9c74b738d39da9f` | Oodle Data 2.9.16: the engine's `Sdks/2.9.16/src` zip with the SIMD128 overlay `Build/ThirdPartySource/OodleData/2.9.16`, `BuildThirdParty.py OodleData`, emscripten 6.0.10 (frozen cache), CDEP, prefix maps (no machine paths), wasm64; decodes the official Win64 encoder's Kraken 4/7 blocks byte-exact in Node at 1,535 MB/s | Epic/RAD (engine; overlay is Epic's modification) |
| `Build/ThirdParty/libPNG/wasm64/liblibPNG.a` | 274,702 | `a94a5fb7f9b20326035677b96d5b07246c66f284` | libPNG 1.6.44 (engine source; zlib from the emscripten port), wasm64 | libpng licence (engine TPS) |
| `Build/ThirdParty/OodleNetStub/wasm64/libOodleNetStub.a` | 6,612 | `5e1650189ab16e5f35b5711608682ea1b81fee11` | Oodle Network link stubs (`Build/ThirdPartySource/OodleNetStub`), wasm64; emscripten 6.0.10 (frozen cache) | Epic (engine) |
| `Build/ThirdParty/ICU/wasm64/libicu.a` | 6,537,012 | `18920e92ebe98bc9004e4506be7953a60f2565b7` | ICU 78.1 (engine source, BuildForUE CMake stub data, common and i18n lists and defines), `BuildThirdParty.py ICU`, -Os, prefix maps (no machine paths), emscripten 6.0.10 (frozen cache), wasm64; linked only by targets built with `-WasmICU` | Unicode License v3 (ICU; engine TPS) |
| `Build/ThirdParty/libOpus/wasm64/liblibOpus.a` | 480,158 | `3aa8a46329e5a00f0029443c0bebb0b218022e7c` | libOpus 1.1 (engine source, BuildForUE/opus CMake float list), `BuildThirdParty.py libOpus`, wasm64; emscripten 6.0.10 (frozen cache); Voice links it | BSD-3-Clause (Opus; engine TPS) |
| `Build/ThirdParty/emdawnwebgpu/README.md` | 5,334 | `0548dd81c99df6ccc653a53e59b35830085c0e29` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |
| `Build/ThirdParty/emdawnwebgpu/emdawnwebgpu.port.py` | 9,904 | `b4d0d4788ea0ac6929e74ef1c0d74e9aa804f490` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |
| `Build/ThirdParty/emdawnwebgpu/webgpu/include/webgpu/webgpu.h` | 154,665 | `b38e0c9d9e907803c2dbfff716aaf04437154cdf` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |
| `Build/ThirdParty/emdawnwebgpu/webgpu/include/webgpu/webgpu_glfw.h` | 3,406 | `1d3d351494ba2205eda6151f63f876c1aff8e914` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |
| `Build/ThirdParty/emdawnwebgpu/webgpu/src/LICENSE` | 3,291 | `7dd44cf25b824e69face00c171528a64ee88eb82` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |
| `Build/ThirdParty/emdawnwebgpu/webgpu/src/library_webgpu.js` | 148,186 | `40160a618331d0ddbd64012a5600aa6bf0a56d10` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |
| `Build/ThirdParty/emdawnwebgpu/webgpu/src/library_webgpu_enum_tables.js` | 30,013 | `4e0b6d4a5ad63fe66c40366d682d77d268f7b725` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |
| `Build/ThirdParty/emdawnwebgpu/webgpu/src/library_webgpu_generated_sig_info.js` | 12,822 | `7564e7302029e1e9e75f380dee62fe8c69b88afe` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |
| `Build/ThirdParty/emdawnwebgpu/webgpu/src/library_webgpu_generated_struct_info.js` | 36,728 | `a1d7451b66b8648518f78da95db82c6bc86bc462` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |
| `Build/ThirdParty/emdawnwebgpu/webgpu/src/webgpu-externs.js` | 21,207 | `a39cbf16202a14eb40e9084da2749b7582cad7a0` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |
| `Build/ThirdParty/emdawnwebgpu/webgpu/src/webgpu.cpp` | 77,462 | `2f5e3fe35ea82f7ce9f0b8b3a7110fe8054e120c` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |
| `Build/ThirdParty/emdawnwebgpu/webgpu_cpp/LICENSE` | 1,561 | `283759d3f156a0ee2abacd7a74749db86c3921cf` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |
| `Build/ThirdParty/emdawnwebgpu/webgpu_cpp/include/dawn/webgpu_cpp_print.h` | 73,069 | `f79f5a7e3fcf15146352af10774b1a4d927e4e04` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |
| `Build/ThirdParty/emdawnwebgpu/webgpu_cpp/include/webgpu/webgpu.ixx` | 7,679 | `af8444dbce280d61cf75f0d42178606c65539d9d` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |
| `Build/ThirdParty/emdawnwebgpu/webgpu_cpp/include/webgpu/webgpu_cpp.h` | 292,408 | `e410e0133ce4a8b3e1778234fbd15448254fdea0` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |
| `Build/ThirdParty/emdawnwebgpu/webgpu_cpp/include/webgpu/webgpu_cpp_chained_struct.h` | 2,286 | `32bf03f91134cbc1715335690c5d290a260bda5c` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |
| `Build/ThirdParty/emdawnwebgpu/webgpu_cpp/include/webgpu/webgpu_enum_class_bitmasks.h` | 6,167 | `938b974b8cda99cbe88d722f39f64a66f6791b87` | emdawnwebgpu package of Dawn chromium/8059 (the --use-port local port) | BSD-3-Clause (Dawn); webgpu/src/LICENSE: emscripten MIT / UIUC |

## Checks

- `kit-manifest.sha1` must match the tracked files, and the table above the manifest: `python Build/CheckKit.py` from
  `Engine/Platforms/Wasm` on every OS (Windows: the engine's `..\..\Binaries\ThirdParty\Python3\3.13\Win64\python.exe`; Mac:
  `python3`). It reads text rows' files with CRLF as LF, takes a manifest with either line ending, prints one line per row
  and exits 1 if a row, or a sha1 or size in the table, does not match. On Mac and Linux, whose workspaces hold text files
  with LF, `shasum -a 1 -c kit-manifest.sha1` (Mac) or `sha1sum -c kit-manifest.sha1` (Linux) gives the same result for
  an LF manifest; on Windows they fail every text row. After rebuilding a kit file, `python Build/CheckKit.py --write`
  refreshes its sha1 in the manifest and its sha1 and Bytes here (`BuildDawn.ps1`'s Stage and StageLinux steps name the
  files they changed and print this command); `--add <path>` with `--text` or `--binary` adds a row for a new file. Two
  spaces for p4 text files (`<sha1>  <path>`), `*` for binary (`<sha1> *<path>`).
- An archive change is checked with `llvm-nm --undefined-only` against the link's needs.
- Licences: the `.tps` records and `Docs/THIRD-PARTY.md`; the column above is the summary.
