// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class LiveLinkCapabilities : ModuleRules
{
	public LiveLinkCapabilities(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		ShortName = "LiveLinkCapabilities";

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"CaptureUtils",
			"Core",
			"CaptureManagerUnrealEndpoint", // TODO: Only needed for the ULiveLinkHubIngestClientInfo definition, move it and remove this dependency
			"CaptureManagerTakeMetadata",
			"CaptureDataConverter"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"CaptureManagerMediaRW",
			"Json",
			"LiveLinkDevice",
			"Media",
			"LiveLinkHubCaptureMessaging",
			"SlateCore",
			"Slate",
			"CoreUObject",
			"MediaAssets",
			"MediaFrameworkUtilities",
			"MediaProfile",
			"Engine"
		});

		if (Target.bBuildEditor) 
		{ 
			PrivateDependencyModuleNames.Add("UnrealEd"); 
		}

		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;
	}
}
