// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class CameraCalibrationEditor : ModuleRules
	{
		public CameraCalibrationEditor(ReadOnlyTargetRules Target) : base(Target)
		{
			// Enable C++ exceptions for try-catch blocks in calibration solver because it relies on OpenCV and it can produce them when calibrations fail.
			bEnableExceptions = true;
			
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"ApplicationCore",
					"AppFramework",
					"AssetDefinition",
					"AssetRegistry",
					"AssetTools",
					"CameraCalibrationCore",
					"CinematicCamera",
					"ContentBrowserData",
					"Core",
					"CoreUObject",
	                "CurveEditor",
					"DesktopPlatform",
					"DeveloperSettings",
					"EditorStyle",
					"EditorWidgets",
					"Engine",
					"RenderCore",
					"ImageCore",
					"InputCore",
					"Json",
					"JsonUtilities",
					"LensComponent",
					"MediaAssets",
					"MediaProfile",
					"MediaFrameworkUtilities",
					"OpenCV",
					"OpenCVHelper",
					"PlacementMode",
					"PropertyEditor",
					"SequencerWidgets",
					"Settings",
					"Slate",
					"SlateCore",
					"ToolMenus",
					"ToolWidgets",
					"UnrealEd",
					"WorkspaceMenuStructure",
				});
		}
	}
}
