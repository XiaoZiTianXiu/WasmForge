// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class CaptureManagerToolset : ModuleRules
{
	public CaptureManagerToolset(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.Add("Core");

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"CoreUObject",
			"Engine",
			"AsyncFunctionResult",
			"ToolsetRegistry",
			"CaptureManagerIngestBlueprint", // FindTakeDirectories / FCaptureManagerTakeDirectoryInfo
			"CaptureDataCore",               // UFootageCaptureData for InspectFootageCapture / ReadFootageCaptureFrame
			"CaptureDataUtils",
			"CaptureDataConverter",          // ECaptureManagerPixelFormat / ECaptureManagerRotation (FCaptureManagerConversionParams members)
			"CaptureMetadataExtraction",
			"DataIngestCore",
			"CaptureManagerTakeMetadata",
			"ImgMedia",
			"ImageCore",
			"ImageWrapper",
			"CaptureManagerEditorSettings",
			"CaptureUtils"
		});
	}
}
