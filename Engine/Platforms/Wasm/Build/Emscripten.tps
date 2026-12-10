<?xml version="1.0" encoding="utf-8"?>
<TpsData xmlns:xsd="http://www.w3.org/2001/XMLSchema" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance">
  <Name>Emscripten 6.0.10 runtime and system libraries (d6c521a7f054)</Name>
  <Location>/Engine/Platforms/Wasm (not in the tree: the emsdk, see Config/Wasm_SDK.json)</Location>
  <Function>The JS runtime, musl libc, LLVM libc++/libc++abi/compiler-rt, the allocator, wasmfs and the emscripten zlib port that emcc links into every Wasm (web) build.</Function>
  <Eula>https://github.com/emscripten-core/emscripten/blob/main/LICENSE (MIT / University of Illinois NCSA); musl MIT; LLVM Apache-2.0 with LLVM exception; zlib licence</Eula>
  <RedistributeTo>
    <!-- Empty until Epic's third-party review of the Wasm platform. -->
  </RedistributeTo>
  <LicenseFolder>emsdk: upstream/emscripten/LICENSE, system/lib/libc/musl/COPYRIGHT, system/lib/libcxx/LICENSE.TXT</LicenseFolder>
</TpsData>
