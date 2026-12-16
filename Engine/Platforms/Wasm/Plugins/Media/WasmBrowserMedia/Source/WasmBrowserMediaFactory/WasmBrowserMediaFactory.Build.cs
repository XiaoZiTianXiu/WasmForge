// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class WasmBrowserMediaFactory : ModuleRules
{
	public WasmBrowserMediaFactory(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"Media",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"MediaAssets",
			}
		);

		if (Target.Platform == UnrealTargetPlatform.Wasm)
		{
			PrivateDependencyModuleNames.Add("WasmBrowserMedia");
		}
	}
}
