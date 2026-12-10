// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class VCamCore : ModuleRules
{
	public VCamCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"ApplicationCore",
				"Core",
				"CinematicCamera",
				"DeveloperSettings",
				"EnhancedInput",
				"RemoteSession",
				"LiveLinkInterface",
				"VPUtilities",
				"ViewportWidgetOverlay"
			});
		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"UMG",
				"GameplayTags",
				"MediaIOCore",
				"InputCore",
				"RenderCore",
				"Slate",
				"SlateCore",
				"VPRoles",
				"VPSettings", "ViewportWidgetOverlay"
			});

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Concert",
					"ConcertSyncClient",
					"EditorFramework",
					"InputEditor",
					"LevelEditor",
					"MultiUserClient",
					"Projects",
					"UnrealEd"
				}
			);
		}
	}
}
