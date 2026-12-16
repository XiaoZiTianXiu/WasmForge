// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class WasmBrowserMedia : ModuleRules
{
	public WasmBrowserMedia(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"Media",
				"MediaUtils",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"RenderCore",
				"RHI",
			}
		);
	}
}
