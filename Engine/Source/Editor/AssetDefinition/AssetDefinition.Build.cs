// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

[SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
public class AssetDefinition : ModuleRules
{
	public AssetDefinition(ReadOnlyTargetRules Target) : base(Target)
	{		
        PublicDependencyModuleNames.AddRange(
			new string[] { 
				"Core",
				"CoreUObject",
				"AssetRegistry",
				"Engine",
                "InputCore",
				"Slate",
				"SlateCore",
				"EditorSubsystem"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] {
			}
		);
		
		PrivateIncludePaths.AddRange(
        	new string[] {
        	}
        );
	}
}
