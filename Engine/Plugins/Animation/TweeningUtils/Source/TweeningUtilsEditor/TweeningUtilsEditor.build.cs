// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class TweeningUtilsEditor : ModuleRules
{
	public TweeningUtilsEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		bRequiresPlatformSDK = true;
		
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"CurveEditor",
			"DeveloperSettings",
			"Engine",
			"InputCore",
			"SlateCore",
			"Slate",
			"TweeningUtils",
			"UnrealEd"
		});
		
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			
		});
	}
}
