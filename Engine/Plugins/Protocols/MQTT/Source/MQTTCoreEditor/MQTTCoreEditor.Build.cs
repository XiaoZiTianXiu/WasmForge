// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MQTTCoreEditor : ModuleRules
{
	public MQTTCoreEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new[] {
				"Core",
                "CoreUObject"
            });

		PrivateDependencyModuleNames.AddRange(
			new[] {
				"Engine",
				"MQTTCore",
				"Settings",
				"Slate",
				"SlateCore",
				"UnrealEd"
			});
    }
}
