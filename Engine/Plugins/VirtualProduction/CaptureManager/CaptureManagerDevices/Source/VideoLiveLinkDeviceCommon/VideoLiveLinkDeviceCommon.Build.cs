// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class VideoLiveLinkDeviceCommon : ModuleRules
{
	public VideoLiveLinkDeviceCommon(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		ShortName = "VideoLLDCommon";

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"CaptureManagerTakeMetadata",
			"ImageCore",
			"Core",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"CaptureManagerMediaRW",
			"CaptureManagerSettings",
			"CaptureUtils",
			"Engine",
			"Slate",
			"SlateCore",
			"CoreUObject",
			"UnrealEd"
		});
	}
}
