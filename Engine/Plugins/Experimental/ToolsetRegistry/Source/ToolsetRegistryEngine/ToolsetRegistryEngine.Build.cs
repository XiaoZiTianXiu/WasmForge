// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

// Bridges ToolsetCore's Engine-free world-context seam to UEngine's world lookup.
// Consumers that want registered tools to receive an implicit WorldContextObject during
// dispatch pull in this module; consumers that don't need a game world (headless tools,
// commandlets built without gameplay) can skip this and the resolver stays empty.
public class ToolsetRegistryEngine : ModuleRules
{
	public ToolsetRegistryEngine(ReadOnlyTargetRules Target) : base(Target)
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
				"CoreUObject",
				"Engine",
				"ToolsetCore",
			}
			);
	}
}
