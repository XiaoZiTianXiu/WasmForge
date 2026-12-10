// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class GameplayTagsToolset : ModuleRules
{
	public GameplayTagsToolset(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		IWYUSupport = IWYUSupport.Full;
		bUseUnity = true;

		PublicDependencyModuleNames.Add("Core");

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"AssetRegistry",
			"CoreUObject",
			"DeveloperSettings",
			"EditorScriptingUtilities",
			"Engine",
			"GameplayTags",
			"GameplayTagsEditor",
			"Kismet",
			"SourceControl",
			"ToolsetRegistry",
			"ToolsetRegistryEditor",
			"UnrealEd",
		});
	}
}
