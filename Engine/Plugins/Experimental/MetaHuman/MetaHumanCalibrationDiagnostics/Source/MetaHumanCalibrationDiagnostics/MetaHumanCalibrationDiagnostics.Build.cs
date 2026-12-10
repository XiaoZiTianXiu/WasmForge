// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MetaHumanCalibrationDiagnostics : ModuleRules
{
	public MetaHumanCalibrationDiagnostics(ReadOnlyTargetRules Target) : base(Target)
	{
		ShortName = "MHStereoCalibDiag";

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"CaptureDataCore",
			"MetaHumanCalibrationCore"
		});

		PrivateDependencyModuleNames.AddRange(new string[] {
			"MetaHumanCalibrationLib",
			"CaptureDataEditor",
			"CaptureDataUtils",
			"SlateCore",
			"Slate",
			"ImageWrapper",
			"ImgMedia",
			"ImageCore",
			"OpenCVHelper",
			"OpenCV",
			"CaptureUtils",
			"MetaHumanImageViewer",
			"SequencerWidgets",
			"Projects",
			"InputCore",
			"OutputLog",
			"Json",
			"JsonUtilities",
			"WorkspaceMenuStructure",
			"ToolsetCore",          // IToolsetProvider on UMetaHumanRobustFeatureMatcher
			"AsyncFunctionResult",  // UMetaHumanDiagnoseCalibrationAsyncResult
			"CaptureUtilsEditor"    // UCaptureCancellableAsyncResult and FCaptureProgressNotifier
		});

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"ToolMenus",
				"ToolWidgets",
				"ContentBrowser",
				"UnrealEd"
			});
		}
	}
}