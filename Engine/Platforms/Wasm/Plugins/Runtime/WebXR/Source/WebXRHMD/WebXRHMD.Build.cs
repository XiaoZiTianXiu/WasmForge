// Copyright Epic Games, Inc. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class WebXRHMD : ModuleRules
{
	public WebXRHMD(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"HeadMountedDisplay",
				"XRBase",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore",
				"InputDevice",
				"RHI",
				"RenderCore",
				"Renderer",
				"Slate",
				"SlateCore",
				"ApplicationCore",
				"AugmentedReality",
				"WebGPURHI",
			}
		);

		if (Target.Platform == UnrealTargetPlatform.Wasm)
		{
			PublicAdditionalLibraries.Add(Path.Combine(ModuleDirectory, "Private/Bridge/library_wasm_webxr.js"));
		}
	}
}
