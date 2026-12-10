// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class LedWallCalibrationEditor : ModuleRules
{
	public LedWallCalibrationEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		OptimizeCode = CodeOptimization.Never;
		bUseUnity = false;
		PCHUsage = PCHUsageMode.NoPCHs;

		DefaultBuildSettings = BuildSettingsVersion.Latest;

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetRegistry",
				"AssetTools",
				"CameraCalibrationCore",
				"CameraCalibrationCoreEditor",
				"Core",
				"CoreUObject",
				"Engine",
				"LedWallCalibration",
				"OpenCV",
				"OpenCVHelper",
				"Settings",
				"Slate",
				"SlateCore",
				"ToolWidgets",
				"UnrealEd",
			}
		);

		ShortName = "LedWCalEd";
	}
}
