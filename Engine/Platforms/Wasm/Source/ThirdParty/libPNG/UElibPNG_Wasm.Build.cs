// Copyright Epic Games, Inc. All Rights Reserved.
// libPNG 1.6.44 (the engine's source), built by
// Engine/Platforms/Wasm/Build/BuildThirdParty.py libPNG.

using System.IO;
using UnrealBuildTool;

public class UElibPNG_Wasm : UElibPNG
{
	public UElibPNG_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		if (Target.WasmPlatform.bUseWasmExceptions)
		{
			string WasmEhLib = Path.Combine(EngineDirectory, "Platforms", "Wasm", "Intermediate", "ThirdParty", "wasm-eh", "libPNG", "wasm64", "liblibPNG.a");
			if (!File.Exists(WasmEhLib))
			{
				throw new BuildException($"Wasm bUseWasmExceptions requires {WasmEhLib}. Build it with: python Engine/Platforms/Wasm/Build/BuildThirdParty.py FreeType2WasmEH libPNGWasmEH");
			}
			PublicAdditionalLibraries.Add(WasmEhLib);
		}
		else
		{
			PublicAdditionalLibraries.Add(Path.Combine(EngineDirectory, "Platforms", "Wasm", "Build", "ThirdParty", "libPNG", "wasm64", "liblibPNG.a"));
		}
	}
}
