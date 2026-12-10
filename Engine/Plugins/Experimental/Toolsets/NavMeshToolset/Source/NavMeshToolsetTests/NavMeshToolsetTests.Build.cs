// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.IO;
using UnrealBuildTool;

public class NavMeshToolsetTests : ModuleRules
{
	public NavMeshToolsetTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AIModule",
				"AsyncFunctionResult",
				"Core",
				"CoreUObject",
				"Engine",
				"NavigationSystem",
				"NavMeshToolset",
				"ToolsetRegistry",
				"UnrealEd",
			}
		);

		// The toolset module keeps every header private; these tests are its only consumer and
		// reach in directly, the same bridge PCGTests uses into PCG's Private.
		PrivateIncludePaths.Add(Path.Combine(GetModuleDirectory("NavMeshToolset"), "Private"));
	}
}
