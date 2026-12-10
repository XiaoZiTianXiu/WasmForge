// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class MetaHumanDepthGenerator : ModuleRules
{
	public MetaHumanDepthGenerator(ReadOnlyTargetRules Target) : base(Target)
	{
        PublicDependencyModuleNames.AddRange(new string[]
		{
            "Core",
			"CoreUObject",
			"CaptureDataCore"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"SlateCore",
			"Slate",
			"MetaHumanCore",
			"MetaHumanPipelineCore",
			"MetaHumanPipeline",
			"MetaHumanCaptureSource",
			"CameraCalibrationCore",
			"ImgMedia",
			"CaptureDataEditor",
			"CaptureDataUtils",
			"MetaHumanCaptureData",
			"MeshTrackerInterface",
			"AsyncFunctionResult",
			"ToolsetCore",
			"CaptureUtilsEditor", // UCaptureCancellableAsyncResult and its progress toast
			"AssetTools",
			"Projects",
		});

		if (Target.bBuildEditor == true)
		{
			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"ToolMenus",
				"ToolWidgets",
				"ContentBrowser",
				"ContentBrowserData",
				"UnrealEd"
			});
		}
	}
}
