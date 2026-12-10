// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class CaptureManagerUnrealEndpoint : ModuleRules
{
	public CaptureManagerUnrealEndpoint(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		ShortName = "CMUnrealEndpoint";

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"CaptureManagerSettings",
			"CaptureManagerTakeMetadata",
			"CaptureUtils",
			"Engine",
			"LiveLinkHubCaptureMessaging",
			"MessagingCommon",
		});
	}
}
