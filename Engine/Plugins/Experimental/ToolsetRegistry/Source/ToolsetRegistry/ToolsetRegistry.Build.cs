// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ToolsetRegistry : ModuleRules
{
	public ToolsetRegistry(ReadOnlyTargetRules Target) : base(Target)
	{
		// For IWYU audits..
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs; // ..keep
		IWYUSupport = IWYUSupport.Full;  // ..keep, can be None/Minimal/Full
		bUseUnity = true; // ..toggle as needed, use false for IWYU audit


		PublicDefinitions.Add("WITH_AIASSISTANT_EPIC_INTERNAL=1");

		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "Private"));


		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"AsyncFunctionResult",
				"Core",
				"CoreUObject",
				"JsonUtilities",
				"ToolsetCore",
			}
			);


		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetRegistry",
				"DeveloperSettings",
				"ImageCore",
				"ImageWrapper",
				"Json",
				"Projects",
			}
			);

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"ClassViewer",
					"EditorScriptingUtilities",
					"Engine",
					"JsonUtilitiesEditor",
					"PropertyEditor",
					"UnrealEd",
				}
				);
		}
	}
}
