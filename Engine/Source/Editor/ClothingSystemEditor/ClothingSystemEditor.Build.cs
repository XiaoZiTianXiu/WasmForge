// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

[SupportedTargetTypes(TargetType.Editor, TargetType.Program)]
public class ClothingSystemEditor : ModuleRules
{
	public ClothingSystemEditor(ReadOnlyTargetRules Target) : base(Target)
	{
        PublicIncludePathModuleNames.Add("UnrealEd");
        PublicIncludePathModuleNames.Add("ClothingSystemRuntimeInterface");
        PublicIncludePathModuleNames.Add("ClothingSystemRuntimeNv");
        PublicIncludePathModuleNames.Add("ClothingSystemEditorInterface");
		PublicIncludePathModuleNames.Add("Persona");

		PrivateDependencyModuleNames.AddRange(
            new string[]
            {
                "Engine",
                "RenderCore"
            }
        );

        PublicDependencyModuleNames.AddRange(
			new string[] { 
				"Core",
				"CoreUObject",
				"ClothingSystemRuntimeInterface",
                "ClothingSystemRuntimeCommon",
                "ClothingSystemRuntimeNv",
                "ContentBrowser",
				"EditorFramework",
                "UnrealEd",
                "SlateCore",
                "Slate",
                "ClothingSystemEditorInterface"
            }
		);

        SetupModulePhysicsSupport(Target);
	}
}
