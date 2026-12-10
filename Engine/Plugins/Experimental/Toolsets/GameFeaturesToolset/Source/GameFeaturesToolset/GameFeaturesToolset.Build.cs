// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class GameFeaturesToolset : ModuleRules
{
	public GameFeaturesToolset(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		IWYUSupport = IWYUSupport.Full;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
			}
			);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetRegistry",
				"AsyncFunctionResult",
				"CoreUObject",
				"Engine",
				"GameFeatures",
				"Json",
				"JsonUtilities",
				"Kismet",
				"PluginUtils",
				"Projects",
				"SourceControl",
				"ToolsetRegistry",
				"ToolsetRegistryEditor",
				"UnrealEd",
			}
			);
	}
}
