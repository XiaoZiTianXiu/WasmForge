// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class NavMeshToolset : ModuleRules
{
	public NavMeshToolset(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AIModule",
				"CoreUObject",
				"Engine",
				"NavigationSystem",
				"ToolsetRegistry",
			}
		);

		// The tile and poly code consumes WITH_RECAST-only APIs. Targets with
		// bCompileRecast=false compile every implementation file down to no-recast stubs (the
		// tools raise a script error and the module never registers the toolset).
		if (Target.bCompileRecast)
		{
			PrivateDependencyModuleNames.Add("Navmesh");
		}
	}
}
