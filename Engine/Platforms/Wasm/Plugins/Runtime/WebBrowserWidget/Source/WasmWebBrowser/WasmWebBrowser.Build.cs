// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;
using System.IO;

public class WasmWebBrowser : ModuleRules
{
	public WasmWebBrowser(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"WebBrowser",
			"WebGPURHI",
			"Slate",
			"SlateCore",
			"RenderCore",
			"RHI",
			"Json",
			"JsonUtilities",
			"InputCore"
		});

		if (Target.Platform == UnrealTargetPlatform.Wasm)
		{
			PublicAdditionalLibraries.Add(Path.Combine(ModuleDirectory, "Private/Bridge/library_wasm_webbrowser.js"));
		}
	}
}
