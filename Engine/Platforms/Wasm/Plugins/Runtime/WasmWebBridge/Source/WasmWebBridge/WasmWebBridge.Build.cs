// Copyright Epic Games, Inc. All Rights Reserved.
// WasmForge clean-room Web Bridge module rules.

using UnrealBuildTool;

public class WasmWebBridge : ModuleRules
{
	public WasmWebBridge(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Json",
			}
		);
	}
}
