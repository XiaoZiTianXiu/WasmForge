// Copyright Epic Games, Inc. All Rights Reserved.
// webgpu.h. Win64: Dawn chromium/8059 (webgpu_dawn.dll, staged into lib/Win64 by
// Engine/Platforms/Wasm/Build/BuildDawn.ps1 -Stage Stage). Wasm: Dawn's emdawnwebgpu port of the same revision, linked through
// --use-port (Engine/Platforms/Wasm/Build/ThirdParty/emdawnwebgpu).

using System.IO;
using UnrealBuildTool;

public class WebGPU : ModuleRules
{
	public WebGPU(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			PublicSystemIncludePaths.Add(Path.Combine(ModuleDirectory, "include", "Win64"));
			string LibDir = Path.Combine(ModuleDirectory, "lib", "Win64");
			PublicAdditionalLibraries.Add(Path.Combine(LibDir, "webgpu_dawn.lib"));
			PublicDelayLoadDLLs.Add("webgpu_dawn.dll");
			RuntimeDependencies.Add("$(TargetOutputDir)/webgpu_dawn.dll", Path.Combine(LibDir, "webgpu_dawn.dll"));
			// Dawn's D3D backends load FXC from the module's own directory (LoadLibraryEx with LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR
			// fails with error 87 on a bare name), so it ships next to webgpu_dawn.dll as UE's D3D RHIs ship it
			RuntimeDependencies.Add("$(TargetOutputDir)/d3dcompiler_47.dll", "$(EngineDir)/Binaries/ThirdParty/Windows/DirectX/x64/d3dcompiler_47.dll");
			PublicDefinitions.Add("WITH_WEBGPU_DAWN_NATIVE=1");
		}
		else if (Target.Platform.ToString() == "Wasm")
		{
			string Package = Path.Combine(EngineDirectory, "Platforms", "Wasm", "Build", "ThirdParty", "emdawnwebgpu");
			PublicSystemIncludePaths.Add(Path.Combine(Package, "webgpu", "include"));
			// Emscripten settings pass through to em++ (WasmToolChain): the port builds webgpu.cpp and adds the JS library
			PublicSystemLibraries.Add("--use-port=" + Path.Combine(Package, "emdawnwebgpu.port.py").Replace(Path.DirectorySeparatorChar, '/'));
			PublicDefinitions.Add("WITH_WEBGPU_DAWN_NATIVE=0");
		}
	}
}
