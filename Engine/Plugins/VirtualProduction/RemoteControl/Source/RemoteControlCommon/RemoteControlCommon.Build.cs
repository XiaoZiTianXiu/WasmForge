// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

/** Shared functionality between RemoteControlUI and RemoteControlProtocolWidgets */
public class RemoteControlCommon : ModuleRules
{
	public RemoteControlCommon(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[] {
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"ApplicationCore",
				"Core",
				"CoreUObject",
				"Engine",
				"InputCore"
			}
		);
		
		if (Target.bBuildEditor)
		{
			PublicDependencyModuleNames.AddRange(
				new string[] {
					"PropertyEditor",
				}
			);

			PrivateDependencyModuleNames.AddRange(
				new string[] {
					"AssetRegistry",
					"AssetTools",
					"BlueprintGraph",
					"DeveloperSettings",
					"EditorWidgets",
					
					"EditorSubsystem",
					"Projects",
					"PropertyEditor",
					"Slate",
					"SlateCore",
					"UnrealEd",
				}
			);
		}
    }
}
