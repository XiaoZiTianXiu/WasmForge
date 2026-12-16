// Copyright Epic Games, Inc. All Rights Reserved.
// FreeType 2.14.1 (the engine's source), built by
// Engine/Platforms/Wasm/Build/BuildThirdParty.py FreeType2 without bzip2, PNG, HarfBuzz and Brotli.

using System.IO;
using UnrealBuildTool;

public class FreeType2_Wasm : FreeType2
{
	protected override string FreeType2Version { get { return "FreeType2-2.14.1"; } }

	public FreeType2_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
		if (Target.WasmPlatform.bUseWasmExceptions)
		{
			string WasmEhLib = Path.Combine(EngineDirectory, "Platforms", "Wasm", "Intermediate", "ThirdParty", "wasm-eh", "FreeType2", "wasm64", "libFreeType2.a");
			if (!File.Exists(WasmEhLib))
			{
				throw new BuildException($"Wasm bUseWasmExceptions requires {WasmEhLib}. Build it with: python Engine/Platforms/Wasm/Build/BuildThirdParty.py FreeType2WasmEH libPNGWasmEH");
			}
			PublicAdditionalLibraries.Add(WasmEhLib);
		}
		else
		{
			PublicAdditionalLibraries.Add(Path.Combine(EngineDirectory, "Platforms", "Wasm", "Build", "ThirdParty", "FreeType2", "wasm64", "libFreeType2.a"));
		}
	}
}
