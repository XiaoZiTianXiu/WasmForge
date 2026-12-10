// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class PythonScriptPluginTests : ModuleRules
{
	public PythonScriptPluginTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "Private"));

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
			}
			);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AutomationController",
				"BlueprintGraph",
				"ClassViewer",
				"Engine",
				"PythonScriptPlugin",
				"UnrealEd",
			}
			);
	}
}
