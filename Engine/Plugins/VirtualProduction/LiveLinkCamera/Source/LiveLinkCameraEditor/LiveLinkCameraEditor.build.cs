// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class LiveLinkCameraEditor : ModuleRules
{
	public LiveLinkCameraEditor(ReadOnlyTargetRules Target) : base(Target)
	{		
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CameraCalibrationCore",
				"Core",
				"CoreUObject",
				"DetailCustomizations",
				
				"LiveLinkInterface",
				"LiveLinkCamera",
				"LiveLinkComponents",
				"PropertyEditor",
				"Slate",
				"SlateCore"
			}
		);
	}
}
