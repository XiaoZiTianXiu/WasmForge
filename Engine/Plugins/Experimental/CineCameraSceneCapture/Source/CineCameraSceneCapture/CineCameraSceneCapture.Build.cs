// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class CineCameraSceneCapture : ModuleRules
{
	public CineCameraSceneCapture(ReadOnlyTargetRules Target) : base(Target)
	{
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"Slate",
				"SlateCore",
				"CinematicCamera",
				"RenderCore",
				"Renderer",
			}
		);

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"OpenColorIO",
			}
		);
	}
}
