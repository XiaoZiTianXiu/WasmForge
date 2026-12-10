// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class GeometryCacheAbcFile : ModuleRules
{
	public GeometryCacheAbcFile(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[] {
				"AlembicLibrary",
				"Core",
				"CoreUObject",
				"Engine",
				"GeometryCache",
				"RenderCore",
				"RHI"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[] {
				"EditorFramework",
				"GeometryCacheStreamer",
				"PropertyEditor",
				"Slate",
				"SlateCore",
                "UnrealEd"
            }
        );

		if (Target.bBuildWithEditorOnlyData)
		{
			PrivateDependencyModuleNames.Add("DerivedDataCache");
		}
	}
}
