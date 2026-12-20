// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;
using System.IO;

public class WasmMovieCapture : ModuleRules
{
	public WasmMovieCapture(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"LevelSequence",
			"MovieScene"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"RenderCore",
			"RHI",
			"WebGPURHI",
			"Slate",
			"SlateCore",
			"AudioMixer",
			"UMG",
			"Json"
		});

		if (Target.Platform == UnrealTargetPlatform.Wasm)
		{
			PublicAdditionalLibraries.Add(Path.Combine(ModuleDirectory, "Private/Bridge/library_wasm_moviecapture.js"));
		}
	}
}
