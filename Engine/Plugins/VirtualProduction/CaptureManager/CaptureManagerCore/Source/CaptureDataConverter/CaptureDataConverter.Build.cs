// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class CaptureDataConverter : ModuleRules
{
	public CaptureDataConverter(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CaptureUtils",
			"CaptureManagerTakeMetadata",
			"CaptureManagerPipeline",
			"CaptureManagerMediaRW"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"CoreUObject",
			"Engine",
			"CaptureDataUtils",
			"ImageWrapper",
			"Json",
			"DataIngestCore",
			"Media",
			"NamingTokens"
		});
	}
}
