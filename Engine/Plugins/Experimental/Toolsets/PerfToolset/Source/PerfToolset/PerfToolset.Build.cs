// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class PerfToolset : ModuleRules
{
	public PerfToolset(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
			}
			);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AsyncFunctionResult",
				"CoreUObject",
				"CSVUtils",
				"Engine",
				"Json",
				"Projects",
				"RHI",
				"RenderCore",
				"ToolsetRegistry",
			}
			);

		if (Target.bBuildEditor)
		{
			// UnrealEd: only needed to work around EDA focus stealing during perf capture
			PrivateDependencyModuleNames.Add("UnrealEd");
		}
	}
}
