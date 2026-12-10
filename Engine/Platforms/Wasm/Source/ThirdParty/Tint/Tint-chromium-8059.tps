<?xml version="1.0" encoding="utf-8"?>
<TpsData xmlns:xsd="http://www.w3.org/2001/XMLSchema" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance">
  <Name>Dawn / Tint</Name>
  <!-- Software Name and Version  -->
  <!-- Software Name: Dawn / Tint
    Download Link: https://github.com/google/dawn
    Version: Commit 42d0e90fe3552a2a8e95ca8e506bc19bbda12729 (chromium/8059 branch, 2026-10-02)
    Notes: This submission extends the existing Dawn/Tint TPS record (previously covering the Win64 tint.exe build) to cover Tint as built now from the same pinned commit and patches: the ue_tint static library for Win64, Mac and Linux, linked into the engine's web shader compiler. The ue_tint libraries statically include SPIRV-Tools and abseil-cpp, with SPIRV-Headers used at build time, at the revisions Dawn chromium/8059 pins (abseil-cpp 2d78d7ce, SPIRV-Tools d6f63db7, SPIRV-Headers 04fd3caa). SPIRV-Tools carries one Epic patch (Build/ThirdPartySource/dawn-spirv-tools-0001-DefUseManager-builds-its-user-entries-on-first-use.patch); Tint carries the Epic patches Build/ThirdPartySource/dawn-tint-*.patch. This record replaces the earlier placeholder Tint.tps.

Context: this is part of the Wasm/Web platform in UE 5.9 (the platform was named "HTML5" until it was renamed to "Wasm" on 2026-11-03). Wasm is being treated as a fully public platform extension, open to licensees on the same terms as other public platforms (e.g., Windows).

Dawn/Tint ships in engine source and editor/tool binaries only; not in games. The library itself (WebGPU API implementation + shader compiler) makes no network calls and sends no data back to its creator — it operates entirely locally as part of the build/shader-compilation pipeline.

Note RE: being strictly offline vs. online - Dawn/Tint itself (compiler + API shim) doesn't make network calls itself, but the broader web-platform context (browser deployment) is anticipated to have online functionality.
        -->
  <Location>/Engine/Platforms/Wasm/Source/ThirdParty/Tint</Location>
  <Function>Tint, the shader compiler from Google's Dawn project, translates SPIR-V to WGSL when shaders are cooked for the Wasm (web) platform. It is built as the ue_tint static library (Win64, Mac, Linux) and linked into the ShaderFormatWGSL shader compiler module, which runs in the editor and ShaderCompileWorker. Bundled in the library: SPIRV-Tools and abseil-cpp (SPIRV-Headers at build time). Not included in games built with the Wasm platform.</Function>
  <Eula>https://dawn.googlesource.com/dawn/+/42d0e90fe3552a2a8e95ca8e506bc19bbda12729/LICENSE</Eula>
  <RedistributeTo>
    <EndUserGroup>Licensee</EndUserGroup>
    <EndUserGroup>P4</EndUserGroup>
    <EndUserGroup>Git</EndUserGroup>
  </RedistributeTo>
  <LicenseFolder>/Engine/Source/ThirdParty/Licenses</LicenseFolder>
</TpsData>
