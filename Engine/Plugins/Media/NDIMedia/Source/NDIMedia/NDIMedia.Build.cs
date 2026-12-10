// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class NDIMedia : ModuleRules
{
	public NDIMedia(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
	
		PublicDependencyModuleNames.AddRange(
			new string[] {
				"Core",
				"Engine",
				"MediaAssets",
				"MediaIOCore"
			});

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"CoreUObject",
				"DeveloperSettings",
				"MediaIOCore",
				"MediaUtils",
				"NDIMediaRendering",
				"NDISDK",
				"OpenColorIO",
				"Projects",
				"RenderCore",
				"RHI",
				"Slate",
				"SlateCore",
				"TimeManagement",
				"XmlParser",
			});

		if (Target.bBuildEditor == true)
		{
			PrivateDependencyModuleNames.AddRange(new string[] {
				"UnrealEd",
			});
		}
	}
}
